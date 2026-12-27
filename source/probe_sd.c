// probe_sd — see probe_sd.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_sd.h"

#include <stdio.h>
#include <string.h>

uint64_t probe_sd_size(uint64_t free_bytes)
{
    if (free_bytes < PROBE_SD_MARGIN + PROBE_SD_MIN) return 0;
    const uint64_t room = free_bytes - PROBE_SD_MARGIN;
    const uint64_t size = room < PROBE_SD_TARGET ? room : PROBE_SD_TARGET;
    return size - size % PROBE_SD_BLOCK;
}

// splitmix64 over the position of each word.
static uint64_t word_at(uint64_t at)
{
    uint64_t z = at + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

void probe_sd_fill(void *block, size_t len, uint64_t offset)
{
    unsigned char *p = (unsigned char *)block;
    for (size_t i = 0; i < len; i += sizeof(uint64_t)) {
        const uint64_t w = word_at((offset + i) / sizeof(uint64_t));
        memcpy(p + i, &w, len - i < sizeof(w) ? len - i : sizeof(w));
    }
}

static bool matches(const void *block, size_t len, uint64_t offset)
{
    const unsigned char *p = (const unsigned char *)block;
    for (size_t i = 0; i < len; i += sizeof(uint64_t)) {
        const uint64_t w = word_at((offset + i) / sizeof(uint64_t));
        if (memcmp(p + i, &w, len - i < sizeof(w) ? len - i : sizeof(w)) != 0) return false;
    }
    return true;
}

// The time spent in the card's calls, over the file and per window: making and
// checking the bytes is not the card's.
typedef struct {
    uint64_t bytes, us, window_bytes, window_us, slow;
} Meter;

static uint64_t per_second(uint64_t bytes, uint64_t us) { return us ? bytes * 1000000ULL / us : 0; }

static void meter_window(Meter *m)
{
    const uint64_t rate = per_second(m->window_bytes, m->window_us);
    // A short last window says more about its size than about the card.
    if (rate && (m->window_bytes >= PROBE_SD_WINDOW || !m->slow) && (!m->slow || rate < m->slow)) m->slow = rate;
    m->window_bytes = m->window_us = 0;
}

static void meter_add(Meter *m, uint64_t bytes, uint64_t us)
{
    m->bytes += bytes;
    m->us += us;
    m->window_bytes += bytes;
    m->window_us += us;
}

static ProbeSdOutcome write_file(const ProbeSdOps *ops, void *block, ProbeSdResult *out)
{
    Meter m = {0, 0, 0, 0, 0};
    for (uint64_t at = 0; at < out->size;) {
        if (!ops->keep_going(ops->ctx)) return ProbeSd_Cancelled;
        const size_t len = out->size - at < PROBE_SD_BLOCK ? (size_t)(out->size - at) : PROBE_SD_BLOCK;
        probe_sd_fill(block, len, at);
        const bool flush = m.window_bytes + len >= PROBE_SD_WINDOW || at + len == out->size;
        const uint64_t before = ops->now_us(ops->ctx);
        out->rc = ops->write(ops->ctx, at, block, len);
        if (!out->rc && flush) out->rc = ops->flush(ops->ctx);
        if (out->rc) return ProbeSd_WriteFailed;
        meter_add(&m, len, ops->now_us(ops->ctx) - before);
        at += len;
        out->done = at;
        if (flush) {
            meter_window(&m);
            ops->progress(ops->ctx, false, at, out->size);
        }
    }
    out->write_rate = per_second(m.bytes, m.us);
    out->write_slow = m.slow;
    return ProbeSd_Ok;
}

static ProbeSdOutcome read_file(const ProbeSdOps *ops, void *block, ProbeSdResult *out)
{
    Meter m = {0, 0, 0, 0, 0};
    out->done = 0;
    for (uint64_t at = 0; at < out->size;) {
        if (!ops->keep_going(ops->ctx)) return ProbeSd_Cancelled;
        const size_t len = out->size - at < PROBE_SD_BLOCK ? (size_t)(out->size - at) : PROBE_SD_BLOCK;
        size_t got = 0;
        const uint64_t before = ops->now_us(ops->ctx);
        out->rc = ops->read(ops->ctx, at, block, len, &got);
        const uint64_t us = ops->now_us(ops->ctx) - before;
        if (out->rc || got != len) return ProbeSd_ReadFailed;
        if (!matches(block, len, at)) return ProbeSd_Mismatch;
        meter_add(&m, len, us);
        at += len;
        out->done = at;
        if (m.window_bytes >= PROBE_SD_WINDOW || at == out->size) {
            meter_window(&m);
            ops->progress(ops->ctx, true, at, out->size);
        }
    }
    out->read_rate = per_second(m.bytes, m.us);
    out->read_slow = m.slow;
    return ProbeSd_Ok;
}

// A file of 4 GiB, sized and not written. Too little room: not tried.
static void try_big(const ProbeSdOps *ops, ProbeSdResult *out)
{
    if (out->free < PROBE_SD_LIMIT + PROBE_SD_SPARE || !ops->may_run(ops->ctx, "4gib")) return;
    ops->step(ops->ctx, "4gib");
    out->big_rc = ops->create(ops->ctx);
    if (!out->big_rc) {
        out->big_rc = ops->resize(ops->ctx, PROBE_SD_LIMIT);
        out->big = out->big_rc ? ProbeSdBig_No : ProbeSdBig_Yes;
        ops->close(ops->ctx);
    }
    if (!ops->remove(ops->ctx)) out->left = true;
    ops->step(ops->ctx, NULL);
}

void probe_sd_run(const ProbeSdOps *ops, void *block, ProbeSdResult *out)
{
    memset(out, 0, sizeof(*out));
    ops->remove(ops->ctx);   // one left by a run cut short
    if (!ops->space(ops->ctx, &out->free, &out->total)) {
        out->outcome = ProbeSd_Unknown;
        return;
    }
    try_big(ops, out);
    out->size = probe_sd_size(out->free);
    if (!out->size) {
        out->outcome = ProbeSd_NoRoom;
        return;
    }
    if (!ops->keep_going(ops->ctx)) {
        out->outcome = ProbeSd_Cancelled;
        return;
    }
    if (!ops->may_run(ops->ctx, "file")) return;
    ops->step(ops->ctx, "file");
    out->rc = ops->create(ops->ctx);
    if (out->rc) {
        out->outcome = ProbeSd_CreateFailed;
    } else {
        out->outcome = write_file(ops, block, out);
        if (out->outcome == ProbeSd_Ok) out->outcome = read_file(ops, block, out);
        ops->close(ops->ctx);
    }
    if (!ops->remove(ops->ctx)) out->left = true;
    ops->step(ops->ctx, NULL);
}

const char *probe_sd_outcome_name(ProbeSdOutcome outcome)
{
    switch (outcome) {
    case ProbeSd_Ok:           return "written and read back";
    case ProbeSd_NoRoom:       return "card too full";
    case ProbeSd_Unknown:      return "free space not told";
    case ProbeSd_CreateFailed: return "the file could not be made";
    case ProbeSd_WriteFailed:  return "write failed";
    case ProbeSd_ReadFailed:   return "read failed";
    case ProbeSd_Mismatch:     return "read back wrong";
    case ProbeSd_Cancelled:    return "stopped";
    default:                   return "not run";
    }
}

const char *probe_sd_big_name(ProbeSdBig big)
{
    return big == ProbeSdBig_Yes ? "yes (exFAT)" : big == ProbeSdBig_No ? "no (FAT32)" : "not tried";
}

void probe_sd_verdict(const ProbeSdResult *r, char *out, size_t cap)
{
    if (!out || !cap) return;
    if (r->outcome != ProbeSd_Ok) {
        snprintf(out, cap, "%s", probe_sd_outcome_name(r->outcome));
        return;
    }
    snprintf(out, cap, "W %u, R %u MB/s%s", (unsigned)((r->write_rate + 500000) / 1000000),
             (unsigned)((r->read_rate + 500000) / 1000000),
             r->big == ProbeSdBig_Yes ? ", exFAT" : r->big == ProbeSdBig_No ? ", FAT32" : "");
}

void probe_sd_card_line(const ProbeSdResult *r, char *out, size_t cap)
{
    if (!out || !cap) return;
    out[0] = '\0';
    if (!r->total) return;
    const unsigned tenths = (unsigned)(r->total * 10 / (1ULL << 30));
    snprintf(out, cap, "%u.%u GiB, files over 4 GiB: %s", tenths / 10, tenths % 10, probe_sd_big_name(r->big));
}

void probe_sd_rate_line(uint64_t rate, uint64_t slow, char *out, size_t cap)
{
    if (!out || !cap) return;
    out[0] = '\0';
    if (!rate) return;
    const unsigned a = (unsigned)(rate / 100000), b = (unsigned)(slow / 100000);
    snprintf(out, cap, "%u.%u MB/s (slowest %u.%u)", a / 10, a % 10, b / 10, b % 10);
}

bool probe_sd_steady(uint64_t rate, uint64_t slow) { return slow >= rate / 2; }

void probe_sd_pulka_line(const ProbeSdResult *r, char *out, size_t cap)
{
    if (!out || !cap) return;
    out[0] = '\0';
    const char *card = r->big == ProbeSdBig_No ? "a nup package of 4 GiB or more is kept in parts"
                       : r->big == ProbeSdBig_Yes ? "a nup package of 4 GiB or more stays one file"
                                                  : NULL;
    if (r->write_rate) {
        const unsigned s = (unsigned)((1000000000ULL + r->write_rate - 1) / r->write_rate);
        snprintf(out, cap, "1 GB takes %u s to write at least%s%s", s, card ? "; " : "", card ? card : "");
    } else if (card) {
        snprintf(out, cap, "%s", card);
    }
}
