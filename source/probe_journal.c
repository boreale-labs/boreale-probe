// probe_journal — see probe_journal.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_journal.h"

#include <stdio.h>
#include <string.h>

void probe_journal_init(ProbeJournal *j)
{
    memset(j, 0, sizeof(*j));
    j->max_level = BL_LOG_VERBOSE;
}

static void note_module(ProbeJournal *j, const char *module)
{
    if (!*module) return;
    size_t at = 0;
    while (at < j->module_count && strcmp(j->modules[at], module) < 0) at++;
    if (at < j->module_count && !strcmp(j->modules[at], module)) return;
    if (j->module_count == PROBE_JOURNAL_MODULES) return;
    memmove(j->modules[at + 1], j->modules[at], (j->module_count - at) * sizeof(j->modules[0]));
    snprintf(j->modules[at], sizeof(j->modules[at]), "%s", module);
    j->module_count++;
}

void probe_journal_load(ProbeJournal *j, char *text)
{
    size_t total = 0;
    j->module_count = 0;
    for (char *p = text; p && *p;) {
        char *end = strchr(p, '\n');
        if (end) *end = '\0';
        size_t n = strlen(p);
        if (n && p[n - 1] == '\r') p[--n] = '\0';
        if (n) {
            BlLogLine parsed;
            const bool record = bl_log_parse(p, &parsed);
            ProbeJournalLine *l = &j->lines[total % PROBE_JOURNAL_MAX];   // a ring while reading
            memset(l, 0, sizeof(*l));
            l->level = record ? parsed.level : BL_LOG_INFO;
            l->text = record ? parsed.text : p;
            if (record) {
                snprintf(l->module, sizeof(l->module), "%s", parsed.module);
                if (parsed.time_known)
                    snprintf(l->time, sizeof(l->time), "%02u:%02u:%02u.%03u", parsed.h % 24u, parsed.m % 60u, parsed.s % 60u, parsed.ms % 1000u);
            }
            total++;
        }
        p = end ? end + 1 : NULL;
    }
    j->count = total < PROBE_JOURNAL_MAX ? total : PROBE_JOURNAL_MAX;
    // Oldest first again: the ring is turned in place, by three reversals.
    const size_t first = total > PROBE_JOURNAL_MAX ? total % PROBE_JOURNAL_MAX : 0;
    if (first) {
        const size_t ranges[3][2] = {{0, first}, {first, j->count}, {0, j->count}};
        for (int r = 0; r < 3; r++)
            for (size_t a = ranges[r][0], b = ranges[r][1]; a + 1 < b; a++, b--) {
                const ProbeJournalLine t = j->lines[a];
                j->lines[a] = j->lines[b - 1];
                j->lines[b - 1] = t;
            }
    }
    for (size_t i = 0; i < j->count; i++) note_module(j, j->lines[i].module);
    char module[BL_LOG_MODULE_MAX];
    memcpy(module, j->module, sizeof(module));
    probe_journal_filter(j, j->max_level, module);
}

void probe_journal_filter(ProbeJournal *j, BlLogLevel max_level, const char *module)
{
    j->max_level = max_level;
    snprintf(j->module, sizeof(j->module), "%s", module ? module : "");
    j->shown_count = j->errors = j->warnings = 0;
    for (size_t i = 0; i < j->count; i++) {
        const ProbeJournalLine *l = &j->lines[i];
        if (l->level > max_level || (*j->module && strcmp(l->module, j->module))) continue;
        j->shown[j->shown_count++] = i;
        if (l->level == BL_LOG_ERROR) j->errors++;
        if (l->level == BL_LOG_WARN) j->warnings++;
    }
}

long probe_journal_next_error(const ProbeJournal *j, size_t from)
{
    for (size_t step = 1; step <= j->shown_count; step++) {
        const size_t at = (from + step) % j->shown_count;
        if (j->lines[j->shown[at]].level == BL_LOG_ERROR) return (long)at;
    }
    return -1;
}
