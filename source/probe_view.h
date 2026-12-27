// probe_view — what the probe's screen draws, over the Horizon landscape of the
// apps: the list of trials, the confirmation of a trial that acts, a run, the
// journal and a text file. Pure C over a Canvas, so the host tests draw frames
// and can save them as images.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stddef.h>

#include "probe_apps.h"
#include "probe_compare.h"
#include "probe_font.h"
#include "probe_gfx.h"
#include "probe_journal.h"
#include "probe_menu.h"
#include "probe_share.h"

#ifdef __cplusplus
extern "C" {
#endif

// The screen's tabs, gone round with L and R as in the apps.
typedef enum { ProbeTab_Trials, ProbeTab_Apps, ProbeTab_Journal, ProbeTab_Report, ProbeTab_Compare, ProbeTab_About, ProbeTab_Count } ProbeTab;

// The rows of the journal's column.
typedef enum { ProbeColumn_Run, ProbeColumn_Level, ProbeColumn_Module, ProbeColumn_NextError, ProbeColumn_LastLine, ProbeColumn_Count } ProbeColumn;

// The face of the titles and big figures; NULL: the text face.
void probe_view_display_font(Font *display);

// The frame is laid out in 1280x720 and scaled to the canvas. `focus` is where
// the highlight stands, in rows: the cursor, or between two while it glides.
void probe_view_menu(Canvas *canvas, Font *font, const char *flavor, const char *version, ProbeHost host, ProbeMask mask, ProbeMask crashed, size_t cursor, float focus, const char *notice);
// Over the list: what the trial does, then the two keys.
void probe_view_confirm(Canvas *canvas, Font *font, size_t index);
void probe_view_run(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeRun *run, bool finished);

// What the apps could do, function by function; NULL facts: no run yet.
// `scroll`: the first row shown of each app's list, at most probe_view_apps_scroll_max().
void probe_view_apps(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeFacts *facts, const ProbeFacts *plugin,
                     size_t scroll);
size_t probe_view_apps_scroll_max(void);

// The journal of a run, from row `first`, the line `cursor` highlighted.
void probe_view_journal(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeJournal *journal, const char *source, size_t first, size_t cursor, int column);   // column: the row held there, -1 for the lines
// The most lines the journal shows at once.
#define PROBE_VIEW_JOURNAL_ROWS 22
// Over the journal: a choice among `count` options.
void probe_view_picker(Canvas *canvas, Font *font, const char *title, const char *const *options, size_t count, size_t cursor);
// Over the journal: one line, whole.
void probe_view_line(Canvas *canvas, Font *font, const ProbeJournalLine *line);

// The reports on the card, to choose two of them; `picked`: the first one chosen, -1 for none.
void probe_view_reports(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeList *list, size_t cursor, int picked);
// What differs between `a` (the older) and `b`, from display line `first`.
// Returns the number of lines, section headings included.
size_t probe_view_compare(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeDiff *diff, const ProbeListed *a,
                          const ProbeListed *b, size_t first);
#define PROBE_VIEW_REPORT_ROWS  11
#define PROBE_VIEW_COMPARE_ROWS 14

// A text tab (the last report, about), from line `first`. Returns
// the number of lines of the text, so the caller can keep the scroll in range.
size_t probe_view_text(Canvas *canvas, Font *font, const char *flavor, const char *version, ProbeTab tab, const char *text, size_t first);
// The report as a QR code, page `page` of `share`; no page: says why not.
void probe_view_share(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeShare *share, size_t page);
// The update, in a dialog over the About tab. `progress` under 0: no bar; a
// NULL label: no such button.
typedef struct {
    const char *title, *body;
    float       progress;
    const char *a, *y, *b;
} ProbeUpdateView;
void probe_view_update(Canvas *canvas, Font *font, const ProbeUpdateView *view);
// The most lines probe_view_text shows at once.
#define PROBE_VIEW_TEXT_ROWS 26

// Done and selected trials, for the bar: 0..100.
unsigned probe_view_percent(const ProbeRun *run);

#ifdef __cplusplus
}
#endif
