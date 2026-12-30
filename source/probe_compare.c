// probe_compare — see probe_compare.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_compare.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "probe_apps.h"

#define HEAD      "Boreale console probe "
#define SERVICES  "Services T1 tried"
#define APPS      "What the apps could do"

const char *probe_file_kind_why(ProbeFileKind kind)
{
    switch (kind) {
    case ProbeFile_Foreign: return "not a probe report";
    case ProbeFile_Cut:     return "cut short";
    case ProbeFile_Newer:   return "from a newer probe";
    default:                return "";
    }
}

// `n` bytes of `from` into `to`, cut to fit, the trailing spaces dropped.
static void take(char *to, size_t cap, const char *from, size_t n)
{
    while (n && from[n - 1] == ' ') n--;
    if (n >= cap) n = cap - 1;
    memcpy(to, from, n);
    to[n] = '\0';
}

// The next word of a line, into `to`; returns what follows it.
static const char *word(const char *p, char *to, size_t cap)
{
    while (*p == ' ') p++;
    const size_t n = strcspn(p, " ");
    take(to, cap, p, n);
    return p + n;
}

// "key=value" at the start of the line: the value, or NULL.
static const char *value(const char *line, const char *key)
{
    const size_t n = strlen(key);
    return !strncmp(line, key, n) && line[n] == '=' ? line + n + 1 : NULL;
}

static void parse_title(ProbeParsed *out, const char *line)
{
    const char *p = line + strlen(HEAD);
    const char *open = strchr(p, '(');
    const char *close = open ? strchr(open, ')') : NULL;
    if (!close) return;
    take(out->version, sizeof(out->version), p, (size_t)(open - p));
    take(out->flavor, sizeof(out->flavor), open + 1, (size_t)(close - open - 1));
}

static void parse_context(ProbeParsed *out, const char *line)
{
    const char *v;
    if ((v = value(line, "utc"))) take(out->utc, sizeof(out->utc), v, strlen(v));
    else if ((v = value(line, "firmware"))) take(out->firmware, sizeof(out->firmware), v, strlen(v));
    else if ((v = value(line, "kaihen/system.json"))) take(out->hen, sizeof(out->hen), v, strlen(v));
    else if ((v = value(line, "kaihen.protocol"))) take(out->protocol, sizeof(out->protocol), v, strlen(v));
    else if ((v = value(line, "hos"))) {
        take(out->hos, sizeof(out->hos), v, strcspn(v, " "));
        const char *mode = strstr(v, " mode=");
        if (mode) take(out->mode, sizeof(out->mode), mode + 6, strlen(mode + 6));
    }
}

static void parse_trial(ProbeParsed *out, const char *line)
{
    if (line[0] != 'T' || line[1] < '0' || line[1] > '9' || out->trial_count >= PROBE_PARSED_TRIALS) return;
    ProbeParsedTrial *t = &out->trials[out->trial_count];
    const char *p = word(line, t->id, sizeof(t->id));
    p = word(p, t->state, sizeof(t->state));
    if (!t->state[0]) return;
    t->verdict[0] = '\0';
    if (strcmp(t->state, "off") != 0) {
        char skipped[16];
        p = word(p, skipped, sizeof(skipped));   // errors/warnings
        p = word(p, skipped, sizeof(skipped));   // milliseconds
        while (*p == ' ') p++;
        const char *dash = strstr(p, "  -  ");
        if (dash) take(t->verdict, sizeof(t->verdict), p, (size_t)(dash - p));
    }
    out->trial_count++;
}

static void parse_service(ProbeParsed *out, const char *line)
{
    if (out->service_count >= PROBE_PARSED_SERVICES) return;
    ProbeParsedService *s = &out->services[out->service_count];
    const char *p = word(line, s->name, sizeof(s->name));
    while (*p == ' ') p++;
    if (!strncmp(p, "open", 4)) snprintf(s->answer, sizeof(s->answer), "open");
    else if (!strncmp(p, "skipped", 7)) snprintf(s->answer, sizeof(s->answer), "skipped");
    else if (!strncmp(p, "refused ", 8)) {
        const char *end = strchr(p, ')');
        take(s->answer, sizeof(s->answer), p, end ? (size_t)(end - p) + 1 : strlen(p));
    } else {
        return;
    }
    if (s->name[0]) out->service_count++;
}

static void parse_app(ProbeParsed *out, const char *line)
{
    // "platform=kaihen: Switch 2 under kaiHEN, 4 plugins running" heads the list.
    if (!strncmp(line, "platform=", 9)) {
        const char *where = strstr(line, ": ");
        if (where) take(out->platform, sizeof(out->platform), where + 2, strlen(where + 2));
        return;
    }
    if (!strncmp(line, "network=", 8)) {
        take(out->network, sizeof(out->network), line + 8, strlen(line + 8));
        return;
    }
    if (!strncmp(line, "speed=", 6)) {
        take(out->speed, sizeof(out->speed), line + 6, strlen(line + 6));
        return;
    }
    if (!strncmp(line, "sdcard=", 7)) {
        take(out->sd_card, sizeof(out->sd_card), line + 7, strlen(line + 7));
        return;
    }
    if (!strncmp(line, "sdwrite=", 8)) {
        take(out->sd_write, sizeof(out->sd_write), line + 8, strlen(line + 8));
        return;
    }
    if (!strncmp(line, "sdread=", 7)) {
        take(out->sd_read, sizeof(out->sd_read), line + 7, strlen(line + 7));
        return;
    }
    if (!strncmp(line, "memory=", 7)) {
        take(out->memory, sizeof(out->memory), line + 7, strlen(line + 7));
        return;
    }
    if (strncmp(line, "  ", 2) != 0 || out->app_count >= PROBE_PARSED_APPS) return;
    ProbeParsedApp *a = &out->apps[out->app_count];
    const char *p = word(line, a->key, sizeof(a->key));
    while (*p == ' ') p++;
    static const char *const CANS[] = {"not measured", "possible", "impossible"};
    for (size_t i = 0; i < 3; i++)
        if (!strncmp(p, CANS[i], strlen(CANS[i]))) {
            snprintf(a->can, sizeof(a->can), "%s", CANS[i]);
            out->app_count++;
            return;
        }
}

ProbeFileKind probe_report_parse(ProbeParsed *out, const char *text, size_t len)
{
    memset(out, 0, sizeof(*out));
    out->kind = ProbeFile_Foreign;
    if (!text || len >= PROBE_REPORT_FILE_MAX || len < strlen(HEAD) || strncmp(text, HEAD, strlen(HEAD)) != 0 || memchr(text, '\0', len))
        return out->kind;

    enum { Head, Trials, Services, Apps, Plugin, End } part = Head;
    bool ended = false, newer = false;
    for (size_t at = 0; at < len;) {
        const char *eol = memchr(text + at, '\n', len - at);
        const size_t n = eol ? (size_t)(eol - (text + at)) : len - at;
        char line[320];
        take(line, sizeof(line), text + at, n && text[at + n - 1] == '\r' ? n - 1 : n);
        const bool first = at == 0;
        at += n + 1;

        if (first) parse_title(out, line);
        else if (!strncmp(line, "Overall: ", 9)) {
            ended = eol && strstr(line, " ms") != NULL;   // the last line, whole
            part  = End;
        } else if (part == Head) {
            const char *v = value(line, "schema");
            if (v) newer = strtoul(v, NULL, 10) > PROBE_REPORT_SCHEMA;
            else if (!strncmp(line, "id ", 3)) part = Trials;
            else parse_context(out, line);
        } else if (!strncmp(line, SERVICES, strlen(SERVICES))) part = Services;
        else if (!strncmp(line, APPS, strlen(APPS))) part = Apps;
        else if (!strncmp(line, "From a plugin", 13)) part = Plugin;   // read by eye, not compared
        else if (part == Trials) parse_trial(out, line);
        else if (part == Services) parse_service(out, line);
        else if (part == Apps) parse_app(out, line);
    }
    if (newer) out->kind = ProbeFile_Newer;
    else if (!ended || !out->trial_count || !out->flavor[0]) out->kind = ProbeFile_Cut;
    else out->kind = ProbeFile_Ok;
    return out->kind;
}

// ---- the reports on the card ----

bool probe_list_is_report(const char *name)
{
    const size_t n = name ? strlen(name) : 0, t = strlen(".report.txt");
    return n > t && n < PROBE_REPORT_NAME_MAX && !strcmp(name + n - t, ".report.txt") && name[0] != '.';
}

static const char *console_name(const char *flavor)
{
    if (!strcmp(flavor, "switch2")) return "Switch 2";
    if (!strcmp(flavor, "switch1")) return "Switch 1";
    return flavor;
}

void probe_list_add(ProbeList *list, const char *name, const char *text, size_t len, ProbeParsed *parsed)
{
    probe_report_parse(parsed, text, len);
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < len; i++) hash = (hash ^ (unsigned char)text[i]) * 16777619u;

    ProbeListed *item = NULL;
    for (size_t i = 0; i < list->count; i++)
        if (list->items[i].hash == hash) {
            if (strlen(name) < strlen(list->items[i].name)) snprintf(list->items[i].name, sizeof(list->items[i].name), "%s", name);
            return;
        }
    if (list->count >= PROBE_LIST_MAX) {
        list->more++;
        return;
    }
    item = &list->items[list->count++];
    memset(item, 0, sizeof(*item));
    snprintf(item->name, sizeof(item->name), "%s", name);
    item->kind = parsed->kind;
    item->hash = hash;
    if (parsed->kind != ProbeFile_Ok) return;
    snprintf(item->console, sizeof(item->console), "%s", console_name(parsed->flavor));
    snprintf(item->firmware, sizeof(item->firmware), "%s", parsed->firmware[0] ? parsed->firmware : parsed->hos);
    snprintf(item->utc, sizeof(item->utc), "%s", parsed->utc);
    snprintf(item->version, sizeof(item->version), "%s", parsed->version);
}

// A stamp starts with a digit; "nodate" or nothing is older than any.
static const char *when(const char *utc) { return utc[0] >= '0' && utc[0] <= '9' ? utc : ""; }

static int by_newest(const void *pa, const void *pb)
{
    const ProbeListed *a = pa, *b = pb;
    if ((a->kind == ProbeFile_Ok) != (b->kind == ProbeFile_Ok)) return a->kind == ProbeFile_Ok ? -1 : 1;
    const int d = strcmp(when(b->utc), when(a->utc));
    return d ? d : strcmp(a->name, b->name);
}

void probe_list_sort(ProbeList *list) { qsort(list->items, list->count, sizeof(list->items[0]), by_newest); }

bool probe_parsed_newer(const ProbeParsed *a, const ProbeParsed *b) { return strcmp(when(a->utc), when(b->utc)) > 0; }

void probe_utc_text(const char *utc, char *out, size_t cap)
{
    if (strlen(utc) >= 13 && utc[8] == '-' && when(utc)[0])
        snprintf(out, cap, "%.4s-%.2s-%.2s %.2s:%.2s UTC", utc, utc + 4, utc + 6, utc + 9, utc + 11);
    else
        snprintf(out, cap, "no date");
}

// ---- the comparison ----

const char *probe_section_name(ProbeSection section)
{
    static const char *const NAMES[ProbeSection_Count] = {"For PlayGuard and Pulka", "Console and firmware", "Services", "Trials",
                                                          "Measured on one side only (not a difference)"};
    return (unsigned)section < ProbeSection_Count ? NAMES[section] : "";
}

static void add(ProbeDiff *d, ProbeSection section, const char *label, const char *a, ProbeTone ta, const char *b, ProbeTone tb)
{
    if (d->count >= PROBE_DIFF_MAX) return;
    ProbeDiffRow *r = &d->rows[d->count++];
    r->section = section;
    snprintf(r->label, sizeof(r->label), "%s", label);
    snprintf(r->a, sizeof(r->a), "%s", a);
    snprintf(r->b, sizeof(r->b), "%s", b);
    r->tone_a = ta;
    r->tone_b = tb;
    d->in_section[section]++;
    if (section != ProbeSection_Unmeasured) d->differences++;
}

// A value one side only has, in the last section.
static void one_side(ProbeDiff *d, const char *label, const char *a, const char *b)
{
    add(d, ProbeSection_Unmeasured, label, a ? a : "not measured", a ? ProbeTone_Plain : ProbeTone_Faint, b ? b : "not measured",
        b ? ProbeTone_Plain : ProbeTone_Faint);
}

// ---- apps ----

static const ProbeParsedApp *app_of(const ProbeParsed *p, const char *key)
{
    for (size_t i = 0; i < p->app_count; i++)
        if (!strcmp(p->apps[i].key, key)) return &p->apps[i];
    return NULL;
}

static void app_label(const char *key, char *out, size_t cap)
{
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        if (!strcmp(PROBE_FEATURES[i].key, key)) {
            snprintf(out, cap, "%s · %s", probe_product_name(PROBE_FEATURES[i].app), PROBE_FEATURES[i].name);
            return;
        }
    snprintf(out, cap, "%s", key);
}

static ProbeTone can_tone(const char *can) { return !strcmp(can, "possible") ? ProbeTone_Good : ProbeTone_Bad; }

static void compare_app(ProbeDiff *d, const char *key, const ProbeParsedApp *a, const ProbeParsedApp *b)
{
    const bool ma = a && strcmp(a->can, "not measured") != 0, mb = b && strcmp(b->can, "not measured") != 0;
    char label[72];
    app_label(key, label, sizeof(label));
    if (ma && mb) {
        if (strcmp(a->can, b->can) != 0) add(d, ProbeSection_Apps, label, a->can, can_tone(a->can), b->can, can_tone(b->can));
    } else if (ma || mb) {
        one_side(d, label, ma ? a->can : NULL, mb ? b->can : NULL);
    }
}

static void compare_apps(ProbeDiff *d, const ProbeParsed *a, const ProbeParsed *b)
{
    if (!a->app_count || !b->app_count) {
        if (a->app_count || b->app_count) one_side(d, "What the apps could do", a->app_count ? "listed" : NULL, b->app_count ? "listed" : NULL);
        return;
    }
    for (size_t i = 0; i < a->app_count; i++) compare_app(d, a->apps[i].key, &a->apps[i], app_of(b, a->apps[i].key));
    for (size_t i = 0; i < b->app_count; i++)
        if (!app_of(a, b->apps[i].key)) compare_app(d, b->apps[i].key, NULL, &b->apps[i]);
}

// ---- console ----

static void console_row(ProbeDiff *d, const char *label, const char *a, const char *b)
{
    if (a[0] && b[0]) {
        if (strcmp(a, b) != 0) add(d, ProbeSection_Console, label, a, ProbeTone_Plain, b, ProbeTone_Plain);
    } else if (a[0] || b[0]) {
        one_side(d, label, a[0] ? a : NULL, b[0] ? b : NULL);
    }
}

// A rate is never twice the same: only one apart by a third or more says something.
static void rate_row(ProbeDiff *d, const char *label, const char *a, const char *b)
{
    const double one = strtod(a, NULL), two = strtod(b, NULL);
    if (one > 0 && two > 0 && (one > two * 1.5 || two > one * 1.5)) console_row(d, label, a, b);
}

static void compare_console(ProbeDiff *d, const ProbeParsed *a, const ProbeParsed *b)
{
    console_row(d, "Console", console_name(a->flavor), console_name(b->flavor));
    // set:sys's version where both reports have it; else the loader's, which both do.
    if (a->firmware[0] && b->firmware[0]) console_row(d, "Firmware", a->firmware, b->firmware);
    else console_row(d, "System version", a->hos, b->hos);
    console_row(d, "Mode", a->mode, b->mode);
    // Reports from before the line have nothing to set beside it.
    if (a->platform[0] && b->platform[0]) console_row(d, "System software", a->platform, b->platform);
    if (a->memory[0] && b->memory[0]) console_row(d, "Memory", a->memory, b->memory);
    if (a->network[0] && b->network[0]) console_row(d, "Network", a->network, b->network);
    rate_row(d, "Download rate", a->speed, b->speed);
    if (a->sd_card[0] && b->sd_card[0]) console_row(d, "SD card", a->sd_card, b->sd_card);
    rate_row(d, "SD card write", a->sd_write, b->sd_write);
    rate_row(d, "SD card read", a->sd_read, b->sd_read);
    if (a->protocol[0] && b->protocol[0]) console_row(d, "HEN protocol", a->protocol, b->protocol);
    // kaiHEN's own line: absent means the card had no such file.
    // A long line is shown from just before where the two part, so the difference is on screen.
    if (strcmp(a->hen, b->hen) != 0) {
        size_t same = 0;
        while (a->hen[same] && a->hen[same] == b->hen[same]) same++;
        const size_t from = a->hen[0] && b->hen[0] && same > 24 ? same - 12 : 0;
        char ha[64], hb[64];
        snprintf(ha, sizeof(ha), "%s%.56s", from ? "..." : "", a->hen[0] ? a->hen + from : "none");
        snprintf(hb, sizeof(hb), "%s%.56s", from ? "..." : "", b->hen[0] ? b->hen + from : "none");
        add(d, ProbeSection_Console, "kaiHEN", ha, ProbeTone_Plain, hb, ProbeTone_Plain);
    }
}

// ---- services ----

static const ProbeParsedService *service_of(const ProbeParsed *p, const char *name)
{
    for (size_t i = 0; i < p->service_count; i++)
        if (!strcmp(p->services[i].name, name)) return &p->services[i];
    return NULL;
}

static ProbeTone answer_tone(const char *answer) { return !strcmp(answer, "open") ? ProbeTone_Good : ProbeTone_Bad; }

static void compare_service(ProbeDiff *d, const char *name, const ProbeParsedService *a, const ProbeParsedService *b)
{
    const bool ma = a && strcmp(a->answer, "skipped") != 0, mb = b && strcmp(b->answer, "skipped") != 0;
    if (ma && mb) {
        if (strcmp(a->answer, b->answer) != 0)
            add(d, ProbeSection_Services, name, a->answer, answer_tone(a->answer), b->answer, answer_tone(b->answer));
    } else if (ma || mb) {
        one_side(d, name, ma ? a->answer : NULL, mb ? b->answer : NULL);
    }
}

static void compare_services(ProbeDiff *d, const ProbeParsed *a, const ProbeParsed *b)
{
    if (!a->service_count || !b->service_count) {
        if (a->service_count || b->service_count)
            one_side(d, "Services (T1)", a->service_count ? "tried" : NULL, b->service_count ? "tried" : NULL);
        return;
    }
    for (size_t i = 0; i < a->service_count; i++)
        compare_service(d, a->services[i].name, &a->services[i], service_of(b, a->services[i].name));
    for (size_t i = 0; i < b->service_count; i++)
        if (!service_of(a, b->services[i].name)) compare_service(d, b->services[i].name, NULL, &b->services[i]);
}

// ---- trials ----

static const ProbeParsedTrial *trial_of(const ProbeParsed *p, const char *id)
{
    for (size_t i = 0; i < p->trial_count; i++)
        if (!strcmp(p->trials[i].id, id)) return &p->trials[i];
    return NULL;
}

static bool trial_measured(const ProbeParsedTrial *t)
{
    return t && (!strcmp(t->state, "ok") || !strcmp(t->state, "WARN") || !strcmp(t->state, "FAIL"));
}

static void trial_text(const ProbeParsedTrial *t, char *out, size_t cap)
{
    snprintf(out, cap, "%s%s%s", t->state, t->verdict[0] ? "  " : "", t->verdict);
}

static ProbeTone state_tone(const char *state)
{
    return !strcmp(state, "ok") ? ProbeTone_Good : !strcmp(state, "FAIL") ? ProbeTone_Bad : ProbeTone_Warn;
}

static void compare_trial(ProbeDiff *d, const char *id, const ProbeParsedTrial *a, const ProbeParsedTrial *b)
{
    const bool ma = trial_measured(a), mb = trial_measured(b);
    if (!ma && !mb) return;
    char label[72], ta[64], tb[64];
    const size_t at = probe_test_index(id);
    snprintf(label, sizeof(label), "%s%s%s", id, at < PROBE_TEST_COUNT ? "  " : "", at < PROBE_TEST_COUNT ? PROBE_TESTS[at].title : "");
    if (ma) trial_text(a, ta, sizeof(ta));
    if (mb) trial_text(b, tb, sizeof(tb));
    if (ma && mb) {
        if (strcmp(ta, tb) != 0) add(d, ProbeSection_Trials, label, ta, state_tone(a->state), tb, state_tone(b->state));
    } else {
        one_side(d, label, ma ? ta : NULL, mb ? tb : NULL);
    }
}

static void compare_trials(ProbeDiff *d, const ProbeParsed *a, const ProbeParsed *b)
{
    for (size_t i = 0; i < a->trial_count; i++) compare_trial(d, a->trials[i].id, &a->trials[i], trial_of(b, a->trials[i].id));
    for (size_t i = 0; i < b->trial_count; i++)
        if (!trial_of(a, b->trials[i].id)) compare_trial(d, b->trials[i].id, NULL, &b->trials[i]);
}

void probe_compare(ProbeDiff *diff, const ProbeParsed *a, const ProbeParsed *b)
{
    memset(diff, 0, sizeof(*diff));
    compare_apps(diff, a, b);
    compare_console(diff, a, b);
    compare_services(diff, a, b);
    compare_trials(diff, a, b);
    // Grouped by section; the order within one is kept (a stable insertion sort).
    for (size_t i = 1; i < diff->count; i++) {
        const ProbeDiffRow row = diff->rows[i];
        size_t j = i;
        while (j && diff->rows[j - 1].section > row.section) {
            diff->rows[j] = diff->rows[j - 1];
            j--;
        }
        diff->rows[j] = row;
    }
}
