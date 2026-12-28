// probe_write — see probe_write.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_write.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pure.h"

const ProbeWriteItem PROBE_WRITES[ProbeWrite_Count] = {
    {"rating",  "the rating body",          "T31", 4},
    {"vr",      "the VR restriction",       "T31", 1},
    {"level",   "the restriction level",    "T32", 4},
    {"custom",  "the custom settings",      "T32", 3},
    {"alarm",   "the time-is-up alarm",     "T33", 1},
    {"counter", "the play timer counter",   "T33", 1},
    {"timer",   "limits, bedtime and mode", "T34", 0x44},
    {"clock",   "the network clock",        "T35", 8},
    {"unlock",  "unlock and lock",          "T36", 1},
};

#define LEVEL_CUSTOM  1u
#define CLOCK_STEP_S  90
#define CLOCK_SLACK_S 5

static uint32_t get_u32(const uint8_t *v)
{
    return (uint32_t)v[0] | (uint32_t)v[1] << 8 | (uint32_t)v[2] << 16 | (uint32_t)v[3] << 24;
}

static void put_u32(uint8_t *v, uint32_t x)
{
    for (int i = 0; i < 4; i++) v[i] = (uint8_t)(x >> (8 * i));
}

static int64_t get_s64(const uint8_t *v)
{
    return (int64_t)((uint64_t)get_u32(v) | (uint64_t)get_u32(v + 4) << 32);
}

static void put_s64(uint8_t *v, int64_t x)
{
    put_u32(v, (uint32_t)(uint64_t)x);
    put_u32(v + 4, (uint32_t)((uint64_t)x >> 32));
}

void probe_write_change(ProbeWriteId id, const uint8_t *before, uint8_t *after, unsigned weekday)
{
    memcpy(after, before, PROBE_WRITES[id].size);
    switch (id) {
    case ProbeWrite_Rating: put_u32(after, get_u32(before) == 1 ? 4 : 1); break;
    case ProbeWrite_Level:  put_u32(after, get_u32(before) == 3 ? 4 : 3); break;   // child, or teen
    case ProbeWrite_Custom: after[0] = before[0] == 12 ? 16 : 12; break;           // the age
    case ProbeWrite_Clock:  put_s64(after, get_s64(before) + CLOCK_STEP_S); break;
    case ProbeWrite_Timer: {
        // Another day than today and tomorrow: nothing changes for who plays now.
        uint16_t c[PT_U16_COUNT], days[7];
        memcpy(c, before, sizeof(c));
        pt_decode(c, days);
        const unsigned d = (weekday + 2) % 7;
        days[d] = days[d] == 120 ? 180 : 120;
        pt_encode(c, days);
        memcpy(after, c, sizeof(c));
        break;
    }
    default: after[0] = before[0] ? 0 : 1; break;
    }
}

bool probe_write_same(ProbeWriteId id, const uint8_t *a, const uint8_t *b)
{
    if (id == ProbeWrite_Clock) return llabs((long long)(get_s64(a) - get_s64(b))) <= CLOCK_SLACK_S;
    // The block's first byte is the console's: cleared on a write, set again by itself.
    const size_t from = id == ProbeWrite_Timer ? 1 : 0;
    return memcmp(a + from, b + from, PROBE_WRITES[id].size - from) == 0;
}

// ---- the backup ----

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int write_of(const char *key)
{
    for (int i = 0; i < ProbeWrite_Count; i++)
        if (!strcmp(PROBE_WRITES[i].key, key)) return i;
    return -1;
}

void probe_backup_parse(const char *text, size_t len, ProbeBackup *out)
{
    memset(out, 0, sizeof(*out));
    for (size_t at = 0; text && at < len;) {
        const char *end = memchr(text + at, '\n', len - at);
        const size_t n = end ? (size_t)(end - (text + at)) : len - at;
        char line[192];
        snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) - 1 ? n : sizeof(line) - 1), text + at);
        at += n + 1;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *value = eq + 1;
        if (!strcmp(line, "schema")) {
            out->newer = strtoul(value, NULL, 10) > PROBE_BACKUP_SCHEMA;
            if (out->newer) return;
        } else if (!strcmp(line, "pending")) {
            const int id = write_of(value);
            if (id >= 0) out->pending |= (uint16_t)(1u << id);
        } else {
            const int id = write_of(line);
            if (id < 0 || strlen(value) != 2u * PROBE_WRITES[id].size) continue;
            bool good = true;
            for (size_t i = 0; i < PROBE_WRITES[id].size; i++) {
                const int hi = hex_digit(value[2 * i]), lo = hex_digit(value[2 * i + 1]);
                if (hi < 0 || lo < 0) { good = false; break; }
                out->value[id][i] = (uint8_t)(hi << 4 | lo);
            }
            if (good) out->saved |= (uint16_t)(1u << id);
        }
    }
    out->pending &= out->saved;   // a value lost cannot be put back
}

size_t probe_backup_format(const ProbeBackup *b, char *out, size_t cap)
{
    size_t len = 0;
#define PUT(...)                                                \
    do {                                                        \
        const int n_ = snprintf(out + len, cap - len, __VA_ARGS__); \
        if (n_ < 0 || (size_t)n_ >= cap - len) {                \
            return 0;                                           \
        }                                                       \
        len += (size_t)n_;                                      \
    } while (0)
    PUT("schema=%u\n", PROBE_BACKUP_SCHEMA);
    for (int i = 0; i < ProbeWrite_Count; i++)
        if (b->pending >> i & 1u) PUT("pending=%s\n", PROBE_WRITES[i].key);
    for (int i = 0; i < ProbeWrite_Count; i++) {
        if (!(b->saved >> i & 1u)) continue;
        PUT("%s=", PROBE_WRITES[i].key);
        for (size_t k = 0; k < PROBE_WRITES[i].size; k++) PUT("%02X", b->value[i][k]);
        PUT("\n");
    }
#undef PUT
    return len;
}

// ---- one setting ----

static void say(const ProbeWriteOps *ops, bool warning, ProbeWriteId id, const char *what, uint32_t rc)
{
    char line[160];
    if (rc) snprintf(line, sizeof(line), "%s: %s rc=0x%08X", PROBE_WRITES[id].key, what, (unsigned)rc);
    else snprintf(line, sizeof(line), "%s: %s", PROBE_WRITES[id].key, what);
    ops->log(ops->ctx, warning, line);
}

// One write, its step on the card while it is out.
static uint32_t write_at(const ProbeWriteOps *ops, ProbeWriteId id, const char *phase, const uint8_t *value)
{
    char step[32];
    snprintf(step, sizeof(step), "%s.%s", PROBE_WRITES[id].key, phase);
    say(ops, false, id, phase, 0);
    ops->step(ops->ctx, step);
    const uint32_t rc = ops->write(ops->ctx, id, value);
    ops->step(ops->ctx, NULL);
    if (rc) say(ops, true, id, "refused", rc);
    return rc;
}

static void say_value(const ProbeWriteOps *ops, ProbeWriteId id, const char *what, const uint8_t *value)
{
    char line[2 * PROBE_WRITE_SIZE_MAX + 64];
    int n = snprintf(line, sizeof(line), "%s: %s ", PROBE_WRITES[id].key, what);
    for (size_t i = 0; i < PROBE_WRITES[id].size && n > 0 && (size_t)n < sizeof(line) - 2; i++)
        n += snprintf(line + n, sizeof(line) - (size_t)n, "%02x", value[i]);
    ops->log(ops->ctx, true, line);
}

static bool reads_as(const ProbeWriteOps *ops, ProbeWriteId id, const uint8_t *want)
{
    uint8_t now[PROBE_WRITE_SIZE_MAX] = {0};
    const uint32_t rc = ops->read(ops->ctx, id, now);
    const bool same = !rc && probe_write_same(id, now, want);
    if (rc) say(ops, true, id, "read back failed", rc);
    else say(ops, !same, id, same ? "read back: as written" : "read back: not what was written", 0);
    // Settings only, never the PIN: what differs is what tells why.
    if (!rc && !same) {
        say_value(ops, id, "written", want);
        say_value(ops, id, "read", now);
    }
    return same;
}

// Writes `value` until it reads back, twice at most.
static bool put_back(const ProbeWriteOps *ops, ProbeWriteId id, const uint8_t *value)
{
    for (int tries = 0; tries < 2; tries++) {
        write_at(ops, id, "restore", value);
        if (reads_as(ops, id, value)) return true;
    }
    say(ops, true, id, "NOT PUT BACK: check it in the system settings", 0);
    return false;
}

static bool may(const ProbeWriteOps *ops, ProbeWriteId id)
{
    static const char *const PHASES[] = {"same", "change", "restore"};
    for (size_t i = 0; i < 3; i++) {
        char step[32];
        snprintf(step, sizeof(step), "%s.%s", PROBE_WRITES[id].key, PHASES[i]);
        if (!ops->may_run(ops->ctx, step)) return false;
    }
    return true;
}

static bool keep(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id, const uint8_t *value)
{
    memcpy(backup->value[id], value, PROBE_WRITES[id].size);
    backup->saved |= (uint16_t)(1u << id);
    backup->pending |= (uint16_t)(1u << id);
    if (ops->save(ops->ctx, backup)) return true;
    backup->pending &= (uint16_t)~(1u << id);
    return false;
}

static void released(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id)
{
    backup->pending &= (uint16_t)~(1u << id);
    ops->save(ops->ctx, backup);
}

static ProbeWriteResult one(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id, unsigned weekday)
{
    ProbeWriteResult r = {ProbeWritten_NotRun, 0, NULL};
    uint8_t before[PROBE_WRITE_SIZE_MAX] = {0}, after[PROBE_WRITE_SIZE_MAX] = {0};
    if (!may(ops, id)) {
        r.outcome = ProbeWritten_Fell;
        return r;
    }
    r.note = ops->blocked(ops->ctx, id);
    if (r.note) {
        r.outcome = ProbeWritten_Blocked;
        return r;
    }
    if (backup->pending >> id & 1u) {   // left changed by a run that did not end
        say(ops, true, id, "left changed by an earlier run: putting it back first", 0);
        if (!put_back(ops, id, backup->value[id])) {
            r.outcome = ProbeWritten_NotBack;
            return r;
        }
        released(ops, backup, id);
    }
    r.rc = ops->read(ops->ctx, id, before);
    if (r.rc) {
        r.outcome = ProbeWritten_Unread;
        return r;
    }
    if (!keep(ops, backup, id, before)) {
        r.outcome = ProbeWritten_NotSaved;
        return r;
    }
    // The value in place first: a console that refuses it is not changed at all.
    r.rc = write_at(ops, id, "same", before);
    if (r.rc || !reads_as(ops, id, before)) {
        if (!r.rc && !put_back(ops, id, before)) {
            r.outcome = ProbeWritten_NotBack;
            return r;
        }
        r.outcome = r.rc ? ProbeWritten_Refused : ProbeWritten_Ignored;
        released(ops, backup, id);
        return r;
    }
    probe_write_change(id, before, after, weekday);
    r.rc = write_at(ops, id, "change", after);
    r.outcome = r.rc ? ProbeWritten_Refused : reads_as(ops, id, after) ? ProbeWritten_Proven : ProbeWritten_Ignored;
    if (!put_back(ops, id, before)) {
        r.outcome = ProbeWritten_NotBack;
        return r;
    }
    released(ops, backup, id);
    return r;
}

bool probe_write_open(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id)
{
    if (backup->newer || !ops->blocked(ops->ctx, id) || ops->blocked(ops->ctx, ProbeWrite_Unlock)) return false;
    uint8_t locked[PROBE_WRITE_SIZE_MAX] = {0}, open[PROBE_WRITE_SIZE_MAX] = {1};
    if (!may(ops, ProbeWrite_Unlock) || ops->read(ops->ctx, ProbeWrite_Unlock, locked) || locked[0]) return false;
    if (!keep(ops, backup, ProbeWrite_Unlock, locked)) return false;
    if (!write_at(ops, ProbeWrite_Unlock, "change", open) && reads_as(ops, ProbeWrite_Unlock, open)) return true;
    probe_write_close(ops, backup);
    return false;
}

bool probe_write_close(const ProbeWriteOps *ops, ProbeBackup *backup)
{
    const uint8_t locked[PROBE_WRITE_SIZE_MAX] = {0};
    if (!put_back(ops, ProbeWrite_Unlock, locked)) return false;
    released(ops, backup, ProbeWrite_Unlock);
    return true;
}

bool probe_write_limit(const ProbeWriteOps *ops, ProbeBackup *backup, unsigned weekday)
{
    if (backup->newer || ops->blocked(ops->ctx, ProbeWrite_Timer) || !may(ops, ProbeWrite_Timer)) return false;
    if (backup->pending >> ProbeWrite_Timer & 1u && !probe_write_unlimit(ops, backup)) return false;
    uint8_t before[PROBE_WRITE_SIZE_MAX] = {0}, after[PROBE_WRITE_SIZE_MAX] = {0};
    if (ops->read(ops->ctx, ProbeWrite_Timer, before)) return false;
    uint16_t block[PT_U16_COUNT];
    memcpy(block, before, sizeof(block));
    if (pt_configured(block) || !keep(ops, backup, ProbeWrite_Timer, before)) return false;
    probe_write_change(ProbeWrite_Timer, before, after, weekday);
    if (!write_at(ops, ProbeWrite_Timer, "change", after) && reads_as(ops, ProbeWrite_Timer, after)) return true;
    probe_write_unlimit(ops, backup);
    return false;
}

bool probe_write_unlimit(const ProbeWriteOps *ops, ProbeBackup *backup)
{
    if (!put_back(ops, ProbeWrite_Timer, backup->value[ProbeWrite_Timer])) return false;
    released(ops, backup, ProbeWrite_Timer);
    return true;
}

ProbeWriteResult probe_write_run(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id, unsigned weekday)
{
    ProbeWriteResult r = {ProbeWritten_NotRun, 0, NULL};
    if (backup->newer) {
        r.outcome = ProbeWritten_NotSaved;
        r.note = "the backup file is from a newer probe";
    } else if (id != ProbeWrite_Custom) {
        r = one(ops, backup, id, weekday);
    } else {
        // The custom settings only count at the level Custom: held there, then
        // the level put back.
        uint8_t level[4] = {0}, custom[4] = {0};
        put_u32(custom, LEVEL_CUSTOM);
        if (backup->pending >> ProbeWrite_Level & 1u) memcpy(level, backup->value[ProbeWrite_Level], 4);
        else r.rc = ops->read(ops->ctx, ProbeWrite_Level, level);
        r.note = ops->blocked(ops->ctx, ProbeWrite_Custom);
        if (r.note) r.outcome = ProbeWritten_Blocked;
        else if (r.rc) r.outcome = ProbeWritten_Unread;
        else if (!may(ops, ProbeWrite_Level) || !may(ops, id)) r.outcome = ProbeWritten_Fell;
        else if (get_u32(level) == LEVEL_CUSTOM) r = one(ops, backup, id, weekday);
        else if (!keep(ops, backup, ProbeWrite_Level, level)) r.outcome = ProbeWritten_NotSaved;
        else {
            r.rc = write_at(ops, ProbeWrite_Level, "change", custom);
            if (r.rc) r.outcome = ProbeWritten_Refused;
            else if (!reads_as(ops, ProbeWrite_Level, custom)) r.outcome = ProbeWritten_Ignored;
            else r = one(ops, backup, id, weekday);
            if (put_back(ops, ProbeWrite_Level, level)) released(ops, backup, ProbeWrite_Level);
            else r.outcome = ProbeWritten_NotBack;
        }
    }
    char line[96];
    probe_write_line(line, sizeof(line), id, &r);
    ops->log(ops->ctx, r.outcome != ProbeWritten_Proven, line);
    return r;
}

// ---- words ----

static const char *const NAMES[] = {"not-run", "proven", "refused", "ignored", "blocked", "unread", "not-saved", "fell",
                                    "NOT-PUT-BACK"};

const char *probe_written_name(ProbeWritten outcome)
{
    return (unsigned)outcome <= ProbeWritten_NotBack ? NAMES[outcome] : "?";
}

ProbeWritten probe_written_from(const char *name)
{
    for (int i = 0; i <= ProbeWritten_NotBack; i++)
        if (!strcmp(NAMES[i], name)) return (ProbeWritten)i;
    return ProbeWritten_NotRun;
}

void probe_write_line(char *out, size_t cap, ProbeWriteId id, const ProbeWriteResult *r)
{
    const char *key = (unsigned)id < ProbeWrite_Count ? PROBE_WRITES[id].key : "?";
    if (r->note) snprintf(out, cap, "%s: %s, %s", key, probe_written_name(r->outcome), r->note);
    else if (r->rc) snprintf(out, cap, "%s: %s (0x%08X)", key, probe_written_name(r->outcome), (unsigned)r->rc);
    else snprintf(out, cap, "%s: %s", key, probe_written_name(r->outcome));
}

// ---- what cannot be undone ----

const ProbeFinalItem PROBE_FINALS[ProbeFinal_Count] = {
    {"unpair", "the phone app link",    "T38"},
    {"delete", "the parental controls", "T39"},
};

static void told(const ProbeFinalOps *ops, bool warning, ProbeFinal which, const char *what, uint32_t rc)
{
    char line[160];
    if (rc) snprintf(line, sizeof(line), "%s: %s rc=0x%08X", PROBE_FINALS[which].key, what, (unsigned)rc);
    else snprintf(line, sizeof(line), "%s: %s", PROBE_FINALS[which].key, what);
    ops->log(ops->ctx, warning, line);
}

ProbeWriteResult probe_final_run(const ProbeFinalOps *ops, ProbeFinal which, const ProbeBackup *backup)
{
    ProbeWriteResult r = {ProbeWritten_NotRun, 0, NULL};
    bool there = false;
    if (!backup) r.outcome = ProbeWritten_NotSaved;
    else if (which != ProbeFinal_Delete && backup->pending) {
        r.outcome = ProbeWritten_Blocked;
        r.note = "a value is still to be put back: tick its write trial first";
    } else if (!ops->may_run(ops->ctx, PROBE_FINALS[which].key)) r.outcome = ProbeWritten_Fell;
    else if ((r.rc = ops->present(ops->ctx, which, &there)) != 0) r.outcome = ProbeWritten_Unread;
    else if (!there) {
        r.outcome = ProbeWritten_Blocked;
        r.note = which == ProbeFinal_Unpair ? "no phone app is linked" : "no parental controls are set";
    } else {
        told(ops, true, which, "sent: this cannot be undone", 0);
        ops->step(ops->ctx, PROBE_FINALS[which].key);
        r.rc = ops->act(ops->ctx, which);
        ops->step(ops->ctx, NULL);
        // Read back whatever the console answered.
        const uint32_t read = ops->present(ops->ctx, which, &there);
        if (read) told(ops, true, which, "read back failed", read);
        else told(ops, there, which, there ? "read back: still there" : "read back: gone", 0);
        if (r.rc) r.outcome = ProbeWritten_Refused;
        else if (read) {
            r.outcome = ProbeWritten_Unread;
            r.rc = read;
            r.note = "sent, but not read back";
        } else r.outcome = there ? ProbeWritten_Ignored : ProbeWritten_Proven;
    }
    char line[128];
    if (r.note) snprintf(line, sizeof(line), "%s: %s, %s", PROBE_FINALS[which].key, probe_written_name(r.outcome), r.note);
    else if (r.rc) snprintf(line, sizeof(line), "%s: %s (0x%08X)", PROBE_FINALS[which].key, probe_written_name(r.outcome), (unsigned)r.rc);
    else snprintf(line, sizeof(line), "%s: %s", PROBE_FINALS[which].key, probe_written_name(r.outcome));
    ops->log(ops->ctx, r.outcome != ProbeWritten_Proven, line);
    return r;
}

// ---- the PIN, directly ----

// One write of the PIN, read back. `what`: for the log, never the PIN read.
static uint32_t pin_set(const ProbePinOps *ops, const char *pin, const char *what, bool *kept)
{
    char now[PROBE_PIN_MAX] = {0}, line[128];
    ops->step(ops->ctx, "pin.direct");
    const uint32_t rc = ops->set(ops->ctx, pin);
    ops->step(ops->ctx, NULL);
    const uint32_t read = ops->get(ops->ctx, now);
    *kept = !read && !strcmp(now, pin);
    if (rc) snprintf(line, sizeof(line), "pin: %s refused rc=0x%08X", what, (unsigned)rc);
    else if (read) snprintf(line, sizeof(line), "pin: %s, read back failed rc=0x%08X", what, (unsigned)read);
    else snprintf(line, sizeof(line), "pin: %s, read back: %s", what, *kept ? "as written" : "not what was written");
    ops->log(ops->ctx, rc || !*kept, line);
    volatile char *wipe = now;
    for (size_t i = 0; i < sizeof(now); i++) wipe[i] = 0;
    return rc;
}

#define PIN_LOST "pin: yours was NOT put back: try " PROBE_TEST_PIN "; if refused, T39 removes parental controls without it"

// A PIN as the system's screen makes them: 4 to 8 digits.
static bool pin_usable(const char *pin)
{
    const size_t n = strspn(pin, "0123456789");
    return n >= 4 && n <= 8 && !pin[n];
}

ProbeWriteResult probe_pin_run(const ProbePinOps *ops)
{
    ProbeWriteResult r = {ProbeWritten_NotRun, 0, NULL};
    char old[PROBE_PIN_MAX] = {0};
    bool kept = false;
    if (!ops->may_run(ops->ctx, "pin.direct")) r.outcome = ProbeWritten_Fell;
    else if ((r.rc = ops->get(ops->ctx, old)) != 0) r.outcome = ProbeWritten_Unread;
    else if (!old[0]) {   // none: the known one is set, and stays, so that it can be undone by hand
        ops->log(ops->ctx, true, "pin: none is set. Setting " PROBE_TEST_PIN " and leaving it: that is your PIN from now");
        r.rc = pin_set(ops, PROBE_TEST_PIN, "the test PIN " PROBE_TEST_PIN, &kept);
        r.outcome = r.rc ? ProbeWritten_Refused : kept ? ProbeWritten_Proven : ProbeWritten_Ignored;
    } else if (!pin_usable(old)) r.outcome = ProbeWritten_Unread;
    else if ((r.rc = pin_set(ops, old, "yours written back", &kept)) != 0 || !kept) {
        // The value in place first: a console that refuses it is not changed.
        // One that no longer reads as before was changed by it.
        r.outcome = !kept ? ProbeWritten_NotBack : ProbeWritten_Refused;
        if (!kept) ops->log(ops->ctx, true, PIN_LOST);
    } else {
        // Said before it is done: the log is what is left if the console stops here.
        ops->log(ops->ctx, true, "pin: setting " PROBE_TEST_PIN " now. If the run stops here, your PIN is " PROBE_TEST_PIN);
        r.rc = pin_set(ops, PROBE_TEST_PIN, "the test PIN " PROBE_TEST_PIN, &kept);
        r.outcome = r.rc ? ProbeWritten_Refused : kept ? ProbeWritten_Proven : ProbeWritten_Ignored;
        bool back = false;
        for (int tries = 0; tries < 2 && !back; tries++) pin_set(ops, old, "yours put back", &back);
        if (!back) {
            r.outcome = ProbeWritten_NotBack;
            ops->log(ops->ctx, true, PIN_LOST);
        }
    }
    volatile char *wipe = old;
    for (size_t i = 0; i < sizeof(old); i++) wipe[i] = 0;
    return r;
}
