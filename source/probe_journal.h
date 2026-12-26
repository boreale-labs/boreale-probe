// probe_journal — the pure half of the journal screen: a log file's text split
// into its records (boreale-link's bl_log format, as the apps' journals) and
// the screen's filters, a level threshold and a module. The same rules as the
// kit's Journal screen (boreale-kit action/log_logic). No libnx.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "bl_log.h"

#define PROBE_JOURNAL_MAX     1500   // the newest lines kept, as the kit's screen
#define PROBE_JOURNAL_MODULES 32

typedef struct {
    char        time[13];   // "HH:MM:SS.mmm", "" when unknown
    BlLogLevel  level;
    char        module[BL_LOG_MODULE_MAX];
    const char *text;       // into the text loaded
} ProbeJournalLine;

typedef struct {
    ProbeJournalLine lines[PROBE_JOURNAL_MAX];
    size_t           count;
    size_t           shown[PROBE_JOURNAL_MAX];   // indices of the lines the filters keep
    size_t           shown_count;
    size_t           errors, warnings;           // among the lines shown
    char             modules[PROBE_JOURNAL_MODULES][BL_LOG_MODULE_MAX];   // sorted
    size_t           module_count;
    BlLogLevel       max_level;                  // the filters
    char             module[BL_LOG_MODULE_MAX];  // "" for all
} ProbeJournal;

// Every level and every module.
void probe_journal_init(ProbeJournal *j);
// Splits `text` in place (it must outlive the journal's use) and applies the filters.
void probe_journal_load(ProbeJournal *j, char *text);
void probe_journal_filter(ProbeJournal *j, BlLogLevel max_level, const char *module);
// The next error shown after row `from`, going round; -1 when there is none.
long probe_journal_next_error(const ProbeJournal *j, size_t from);
