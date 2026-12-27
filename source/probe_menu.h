// probe_menu — the pure half of the probe's screen (probe/): the list of
// trials with what each one does to the console, the selection and the file
// that keeps it, the state of a run, the state of a run and the short
// report written beside the log. No libnx: the host tests render the frames
// into buffers; probe_main.c only draws them and reads the pad.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "probe_text.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- the trials ----

#define PROBE_TEST_MAX 40

typedef struct {
    const char *id;         // "T1"
    const char *title;      // one line, what it asks the console
    const char *warning;    // NULL for a read; for a trial that acts, what it does and how it is undone
    uint8_t     seconds;    // about how long it takes (0 = instant)
    bool        locked;     // always runs (the log's first lines)
    bool        default_on; // ticked when no selection was saved
    bool        person;     // waits for someone at the console to press something
    bool        ask_each;   // T22, T23: ticked only through the confirmation, for one run, one of them at a time
    bool        writes;     // T31 to T37 change a setting: ticked only through the confirmation, for one run
} ProbeTestInfo;

// In the order the probe runs them: cheap and inert first, the ones that act
// (T24, T20 to T23, T26 the display, T29 the SD card and T31 to T37 the writes, from the
// most harmless to the most sensitive) and the long watch last. A trial that acts has a `warning`; it is
// never ticked by default and never restored from the selection file.
extern const ProbeTestInfo PROBE_TESTS[];
extern const size_t        PROBE_TEST_COUNT;

// Index of a trial by its id ("T21"), or PROBE_TEST_COUNT when unknown.
size_t probe_test_index(const char *id);
bool   probe_test_acts(size_t index);
// It changes nothing but speaks on the network: asked for like one that acts, said as what it is.
bool   probe_test_network(size_t index);
// False for a trial about something this console does not have (kaiHEN's, on a
// Switch 1): it is neither listed, run nor reported.
bool   probe_test_applies(size_t index, ProbeHost host);

typedef uint64_t ProbeMask;   // bit i = PROBE_TESTS[i]

ProbeMask probe_mask_defaults(void);                 // locked + default_on
ProbeMask probe_mask_reads(void);                    // every trial that does not act
ProbeMask probe_mask_toggle(ProbeMask mask, size_t index);   // a locked trial stays on
// Ticks a trial that was confirmed; two `ask_each` trials exclude each other (one console, one end of the link).
ProbeMask probe_mask_confirmed(ProbeMask mask, size_t index);
// `mask` without the `ask_each` and `writes` trials: what a list, a resumed run or a run without a screen may start from.
ProbeMask probe_mask_unasked(ProbeMask mask);
bool      probe_mask_has(ProbeMask mask, size_t index);
unsigned  probe_mask_count(ProbeMask mask);
unsigned  probe_mask_seconds(ProbeMask mask);        // the sum of `seconds`
ProbeMask probe_mask_for(ProbeMask mask, ProbeHost host);   // without what does not apply

// ---- the saved selection: /config/boreale/probe/probe.conf (schema 1) ----
//
//     schema=1
//     tests=T1,T2,T3     the reads to run; the ones that act are never read back
//     acts=T20           trials that act, for a run with no screen only: writing it is the consent
//                        (T22, T23 and the writes are not read here: they are only confirmed on the screen)
//     ui=auto            auto (screen unless the last start froze), on, off
//
// Absent, unreadable or of a newer schema: the defaults, and the file is never
// written over. Keys it does not know are written back.

typedef enum {
    ProbeUi_Auto = 0,
    ProbeUi_On,
    ProbeUi_Off,
} ProbeUiMode;

#define PROBE_CONF_SCHEMA 1u
#define PROBE_CONF_KEEP   256

typedef struct {
    ProbeMask   mask;
    ProbeMask   acts;        // `acts=`: used by a headless run, ignored by the screen (which asks)
    ProbeUiMode ui;
    bool        update_daily;         // look for a newer probe once a day (off: only when asked)
    char        update_checked[11];   // YYYY-MM-DD of the last check
    char        update_latest[24];    // the newest release it saw
    bool        found;       // a file was read
    bool        may_write;   // false: newer schema, or lines lost
    char        kept[PROBE_CONF_KEEP];
    size_t      kept_len;
    bool        kept_overflow;
    uint32_t    schema;
    size_t      skipped;
} ProbeConf;

void   probe_conf_defaults(ProbeConf *conf);
void   probe_conf_parse(ProbeConf *conf, const char *text, size_t len);   // NULL text: the defaults
// The file's text for `conf` with `mask` as the selection; 0 when it does not fit.
size_t probe_conf_write(const ProbeConf *conf, ProbeMask mask, char *out, size_t cap);

// The screen froze the last time it was started if the state file still says
// "begin" (it says "ok" once a frame was drawn, "done" after a clean exit). A
// frozen start makes the next one headless, on a build whose screen is not
// proven; `ui=on` overrides it.
bool probe_ui_wanted(ProbeUiMode mode, const char *state_text, bool screen_proven);

// ---- a run that did not come back: /config/boreale/probe/probe.run (schema 1) ----
//
// A call that kills or freezes the program leaves no line saying so. Before each
// trial (and each step of one that has steps, like T1's services) the program
// writes where it is; the next start finds a run still marked active, takes the
// trial (or the step) it was in for the one that fell, and does not run it again
// unless it is ticked on purpose.
//
//     schema=1
//     active=1              1 while a run is going, 0 after a clean end
//     selected=T0,T1,...    what that run was asked to do
//     done=T0,T1            trials that came back
//     current=T4            the trial in progress ("" none)
//     step=capsa            its step in progress ("" none)
//     crashed=T4            trials that did not come back, kept until ticked again
//     crashed_steps=T1:capsa,...   steps that did not come back

#define PROBE_STEP_MAX    32
#define PROBE_STEPS_KEEP  192
#define PROBE_RUN_SCHEMA  1u

typedef struct {
    bool      active;
    ProbeMask selected, done, crashed;
    size_t    current;                       // PROBE_TEST_COUNT when none
    char      step[PROBE_STEP_MAX];
    char      crashed_steps[PROBE_STEPS_KEEP];   // "T1:capsa,T1:avm"
    bool      may_write;                     // false: a newer schema, left alone
} ProbeRunState;

void probe_state_init(ProbeRunState *st);
void probe_state_parse(ProbeRunState *st, const char *text, size_t len);   // NULL: empty
size_t probe_state_format(const ProbeRunState *st, char *out, size_t cap);
// A run still active is one that did not come back: its current trial (or step)
// is recorded as fallen, the run closed. The trial's index, or PROBE_TEST_COUNT
// when there was nothing to blame; `step_out` (PROBE_STEP_MAX) gets the step.
size_t probe_state_recover(ProbeRunState *st, char *step_out);
bool   probe_state_step_crashed(const ProbeRunState *st, const char *test_id, const char *step);
// The selection after a fallen run: what was asked, not done, not fallen.
ProbeMask probe_state_resume(const ProbeRunState *st);
// Ticking a fallen trial again means trying it again.
void probe_state_forgive(ProbeRunState *st, ProbeMask ticked);

// ---- a run ----

typedef enum {
    ProbeRun_Off = 0,       // not selected
    ProbeRun_Pending,
    ProbeRun_Running,
    ProbeRun_Ok,           // no line above Info
    ProbeRun_Warn,         // at least one W line: a refusal, which is an answer
    ProbeRun_Fail,         // at least one E line
    ProbeRun_Skipped,      // the person skipped it, or the system asked to close
} ProbeRunStatus;

#define PROBE_RESULT_MAX 44
#define PROBE_TAIL_LINES 24
#define PROBE_TAIL_WIDTH 150

typedef struct {
    ProbeRunStatus status[PROBE_TEST_MAX];
    char           result[PROBE_TEST_MAX][PROBE_RESULT_MAX];   // the verdict a trial states ("GO", "BLOCKED")
    unsigned       errors[PROBE_TEST_MAX], warnings[PROBE_TEST_MAX];
    uint32_t       ms[PROBE_TEST_MAX];
    unsigned       base_errors, base_warnings;
    size_t         current;                  // PROBE_TEST_COUNT when none
    ProbeHost      host;                     // set after probe_run_init; Unknown: every trial applies
    ProbeMask      mask;
    char           tail[PROBE_TAIL_LINES][PROBE_TAIL_WIDTH + 1];
    char           tail_level[PROBE_TAIL_LINES];   // E W I D V
    char           tail_time[PROBE_TAIL_LINES][13];   // "HH:MM:SS.mmm"
    char           tail_module[PROBE_TAIL_LINES][12];
    unsigned       tail_total;
    uint32_t       total_ms;
} ProbeRun;

void probe_run_init(ProbeRun *run, ProbeMask mask);
void probe_run_begin(ProbeRun *run, size_t index, const ProbeLog *log);
void probe_run_end(ProbeRun *run, size_t index, const ProbeLog *log, bool skipped, uint32_t elapsed_ms);
void probe_run_result(ProbeRun *run, size_t index, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
// The newest log line, for the screen's tail: split into the time, the level,
// the module and the text (bl_log), the line break dropped, the text cut.
void probe_run_tail(ProbeRun *run, const char *line, size_t len);

const char *probe_run_status_name(ProbeRunStatus status);   // "ok", "warn", "FAIL", "skip", "..."
// "ok" / "WARN" / "FAIL" over the whole run: the worst status of a trial that ran.
ProbeRunStatus probe_run_worst(const ProbeRun *run);

// ---- the report ----

#define PROBE_REPORT_SCHEMA 1u   // the report's `schema=` line: probe_compare.h reads it back

// The report written to the SD: a summary a person can paste into the issue,
// the log being the detail.
// `context`: what the console was when the run began (time, firmware, mode...),
// printed under the title, one "key=value" per line; NULL for none.
// `services`: T1's table (probe_services_table), printed under the trials; NULL
// when T1 did not run.
// `apps`: what the apps could do (probe_apps_text), printed after them; NULL for none.
size_t probe_report(char *out, size_t cap, const char *flavor, const char *version, const char *context, const char *services, const char *apps, const ProbeRun *run, unsigned log_lines);

// ---- the reports kept on the SD card ----
//
// probe-<flavor>.report.txt is always the newest. Each run also leaves
// probe-<flavor>-<YYYYMMDD-HHMMSS>.report.txt (UTC), so a second run (the other
// console, docked after handheld) does not take the first one's place; the
// oldest ones go beyond PROBE_REPORTS_KEEP.

#define PROBE_REPORTS_KEEP     5
#define PROBE_REPORT_NAME_MAX  64

// "20261221-004530" for a Unix time in UTC; "nodate" when the clock was never
// set (before 2023).
void probe_report_stamp(long long unix_utc, char *out, size_t cap);
// Whether `name` is one of ours with a stamp: probe-<flavor>-<stamp>.report.txt.
bool probe_report_is_stamped(const char *name, const char *flavor);
// Of `count` file names, the indices of the stamped reports to delete so that
// `keep` remain (the oldest by name; "nodate" ones first). Returns how many.
size_t probe_report_stale(const char (*names)[PROBE_REPORT_NAME_MAX], size_t count, const char *flavor, size_t keep, size_t *stale_out);

#ifdef __cplusplus
}
#endif
