// probe_share — see probe_share.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_share.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BODY_MAX 6144
#define LINE_MAX_BYTES 200
#define HEAD_ROOM 40   // for "Boreale probe report, code 8 of 8"

typedef struct {
    char   text[BODY_MAX];
    size_t len;
} Body;

static void put(Body *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Body *b, const char *fmt, ...)
{
    if (b->len + 1 >= sizeof(b->text)) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(b->text + b->len, sizeof(b->text) - b->len, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    b->len += (size_t)n < sizeof(b->text) - b->len ? (size_t)n : sizeof(b->text) - b->len - 1;
}

// "label a, b, c" on as many lines as it takes, the next ones indented.
typedef struct {
    const char *label;
    char        line[LINE_MAX_BYTES];
} List;

static void list_flush(Body *b, List *l)
{
    if (l->line[0]) put(b, "%s\n", l->line);
    l->line[0] = '\0';
}

static void list_add(Body *b, List *l, const char *item)
{
    const size_t n = strlen(l->line);
    if (n && n + strlen(item) + 3 >= 100) {
        list_flush(b, l);
        l->label = "  ";
    }
    const size_t at = strlen(l->line);
    snprintf(l->line + at, sizeof(l->line) - at, "%s%s", at ? ", " : l->label, item);
}

// The result codes a verdict quotes ("0x00000E15", "2021-0007"), and nothing else of it.
static void codes(const char *verdict, char *out, size_t cap)
{
    out[0] = '\0';
    for (const char *p = verdict; *p; p++) {
        size_t n = 0;
        if (p[0] == '0' && p[1] == 'x' && isxdigit((unsigned char)p[2])) {
            n = 2;
            while (isxdigit((unsigned char)p[n])) n++;
        } else if (p[0] == '2' && strspn(p, "0123456789") == 4 && p[4] == '-' && strspn(p + 5, "0123456789") == 4) {
            n = 9;
        }
        if (!n) continue;
        const size_t at = strlen(out);
        if (at + n + 2 < cap) snprintf(out + at, cap - at, " %.*s", (int)n, p);
        p += n - 1;
    }
}

// The verdict's first word when it is one of the probe's marks ("GO", "NO-GO").
static void mark_of(const char *verdict, char *out, size_t cap)
{
    const size_t n = strspn(verdict, "ABCDEFGHIJKLMNOPQRSTUVWXYZ-");
    if (n >= 2 && n < cap && (verdict[n] == ' ' || !verdict[n])) snprintf(out, cap, " %.*s", (int)n, verdict);
    else out[0] = '\0';
}

static void apps_block(Body *b, const ProbeParsed *r, const char *name, const char *prefix)
{
    const size_t pl = strlen(prefix);
    unsigned yes = 0, no = 0, unknown = 0;
    for (size_t i = 0; i < r->app_count; i++) {
        if (strncmp(r->apps[i].key, prefix, pl) != 0) continue;
        if (!strcmp(r->apps[i].can, "possible")) yes++;
        else if (!strcmp(r->apps[i].can, "impossible")) no++;
        else unknown++;
    }
    if (!yes && !no && !unknown) return;
    put(b, "%s: %u possible, %u impossible, %u not measured\n", name, yes, no, unknown);
    static const char *const CANS[] = {"impossible", "not measured"};
    static const char *const LABELS[] = {" no: ", " ?: "};
    for (size_t c = 0; c < 2; c++) {
        List l = {LABELS[c], ""};
        for (size_t i = 0; i < r->app_count; i++)
            if (!strncmp(r->apps[i].key, prefix, pl) && !strcmp(r->apps[i].can, CANS[c])) list_add(b, &l, r->apps[i].key + pl);
        list_flush(b, &l);
    }
}

static void body_of(Body *b, const ProbeParsed *r)
{
    char date[32];
    probe_utc_text(r->utc, date, sizeof(date));
    put(b, "Boreale probe %s (%s)\n", r->version, r->flavor);
    put(b, "%s\n", date);
    put(b, "firmware %s%s%s\n", r->firmware[0] ? r->firmware : r->hos[0] ? r->hos : "unknown", r->mode[0] ? ", " : "", r->mode);
    if (r->platform[0]) put(b, "%s\n", r->platform);

    apps_block(b, r, "PlayGuard", "playguard.");
    apps_block(b, r, "Pulka", "pulka.");

    unsigned ok = 0, warn = 0, fail = 0, skip = 0;
    for (size_t i = 0; i < r->trial_count; i++) {
        if (!strcmp(r->trials[i].state, "ok")) ok++;
        else if (!strcmp(r->trials[i].state, "WARN")) warn++;
        else if (!strcmp(r->trials[i].state, "FAIL")) fail++;
        else if (!strcmp(r->trials[i].state, "skip")) skip++;
    }
    put(b, "Trials: %u ok, %u WARN, %u FAIL, %u skipped\n", ok, warn, fail, skip);
    List ran = {" ok: ", ""};
    for (size_t i = 0; i < r->trial_count; i++)
        if (!strcmp(r->trials[i].state, "ok")) list_add(b, &ran, r->trials[i].id);
    list_flush(b, &ran);
    for (size_t i = 0; i < r->trial_count; i++) {
        const ProbeParsedTrial *t = &r->trials[i];
        char mark[16], quoted[80];
        mark_of(t->verdict, mark, sizeof(mark));
        codes(t->verdict, quoted, sizeof(quoted));
        const bool odd = !strcmp(t->state, "WARN") || !strcmp(t->state, "FAIL") || !strcmp(t->state, "skip");
        if (odd || mark[0] || quoted[0]) put(b, " %s %s%s%s\n", t->id, t->state, mark, quoted);
    }

    unsigned open = 0;
    for (size_t i = 0; i < r->service_count; i++) open += !strcmp(r->services[i].answer, "open");
    if (r->service_count) put(b, "Services open: %u of %u\n", open, (unsigned)r->service_count);
    List refused = {"Refused: ", ""};
    for (size_t i = 0; i < r->service_count; i++) {
        const ProbeParsedService *s = &r->services[i];
        if (strncmp(s->answer, "refused ", 8) != 0) continue;
        char quoted[64], item[96];
        codes(s->answer, quoted, sizeof(quoted));
        snprintf(item, sizeof(item), "%s%s", s->name, quoted);
        list_add(b, &refused, item);
    }
    list_flush(b, &refused);

    if (r->memory[0]) put(b, "memory=%s\n", r->memory);
    if (r->network[0]) put(b, "network=%s\n", r->network);
    if (r->speed[0]) put(b, "speed=%s\n", r->speed);
    if (r->sd_card[0]) put(b, "sdcard=%s\n", r->sd_card);
    if (r->sd_write[0]) put(b, "sdwrite=%s\n", r->sd_write);
    if (r->sd_read[0]) put(b, "sdread=%s\n", r->sd_read);
}

void probe_share_build(ProbeShare *out, const ProbeParsed *report)
{
    out->count = 0;
    out->cut = false;
    if (!report || report->kind != ProbeFile_Ok) return;
    static Body body;
    body.len = 0;
    body.text[0] = '\0';
    body_of(&body, report);

    const bool one = body.len <= PROBE_SHARE_PAGE_MAX;
    const size_t room = one ? PROBE_SHARE_PAGE_MAX : PROBE_SHARE_PAGE_MAX - HEAD_ROOM;
    size_t at = 0;
    size_t start[PROBE_SHARE_PAGES], end[PROBE_SHARE_PAGES];
    while (at < body.len && out->count < PROBE_SHARE_PAGES) {   // whole lines, as many as fit
        size_t stop = at + room < body.len ? at + room : body.len;
        if (stop < body.len) {
            size_t nl = stop;
            while (nl > at && body.text[nl - 1] != '\n') nl--;
            if (nl > at) stop = nl;
        }
        start[out->count] = at;
        end[out->count] = stop;
        out->count++;
        at = stop;
    }
    out->cut = at < body.len;
    for (size_t i = 0; i < out->count; i++) {
        char head[HEAD_ROOM] = "";
        if (out->count > 1)
            snprintf(head, sizeof(head), "Boreale report, code %u of %u\n", (unsigned)i + 1, (unsigned)out->count);
        snprintf(out->page[i], sizeof(out->page[i]), "%s%.*s", head, (int)(end[i] - start[i]), body.text + start[i]);
    }
}

bool probe_share_encode(const char *text, uint8_t qr[PROBE_SHARE_QR_LEN])
{
    uint8_t scratch[PROBE_SHARE_QR_LEN];
    return qrcodegen_encodeText(text, scratch, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, PROBE_SHARE_QR_VERSION,
                                qrcodegen_Mask_AUTO, true);
}
