// probe_compare — two reports of the probe side by side: only what differs.
// It reads the text the probe wrote (probe_menu.h, probe_report) and nothing
// else: no trial runs and no service is asked. No libnx: the host tests feed it
// made-up reports.
//
// A report of an older version lacks some keys, and a trial one side did not run
// is "not measured", never a difference. A file that is not a report, is cut
// short or was written by a newer schema is not compared.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "probe_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PROBE_REPORT_FILE_MAX 16384   // a report is under 12 KiB; a longer file is not one

#define PROBE_PARSED_TRIALS   40
#define PROBE_PARSED_SERVICES 64
#define PROBE_PARSED_APPS     48

typedef enum {
    ProbeFile_Ok = 0,
    ProbeFile_Foreign,   // not a probe report
    ProbeFile_Cut,       // it starts like one and does not end
    ProbeFile_Newer,     // a schema this probe does not read
} ProbeFileKind;

const char *probe_file_kind_why(ProbeFileKind kind);   // "" for Ok

typedef struct {
    char id[5], state[6];   // "T1", "ok" / "WARN" / "FAIL" / "skip" / "off"
    char verdict[PROBE_RESULT_MAX];
} ProbeParsedTrial;

typedef struct {
    char name[12];
    char answer[36];        // "open", "skipped", "refused 0x... (....-....)"
} ProbeParsedService;

typedef struct {
    char key[32];
    char can[13];           // probe_can_name
} ProbeParsedApp;

typedef struct {
    ProbeFileKind kind;
    char          version[40], flavor[12];
    char          utc[24], hos[16], firmware[24], mode[12], hen[200], protocol[8];
    char          memory[96];     // the apps' "memory=" line: how it was started, what was left
    char          platform[96];   // the apps' "platform=" line: the system, and kaiHEN's plugins
    char          network[128], speed[24];   // T28's lines
    char          sd_card[64], sd_write[48], sd_read[48];   // T29's
    size_t        trial_count, service_count, app_count;
    ProbeParsedTrial   trials[PROBE_PARSED_TRIALS];
    ProbeParsedService services[PROBE_PARSED_SERVICES];
    ProbeParsedApp     apps[PROBE_PARSED_APPS];
} ProbeParsed;

ProbeFileKind probe_report_parse(ProbeParsed *out, const char *text, size_t len);

// ---- the reports on the card ----

#define PROBE_LIST_MAX 24

typedef struct {
    char          name[PROBE_REPORT_NAME_MAX];
    ProbeFileKind kind;
    char          console[12];   // "Switch 1", "Switch 2", ""
    char          firmware[24];
    char          utc[24];
    char          version[40];
    uint32_t      hash;          // of the text: the newest report and its dated copy are one
} ProbeListed;

typedef struct {
    ProbeListed items[PROBE_LIST_MAX];
    size_t      count, more;     // `more`: files that did not fit
} ProbeList;

bool probe_list_is_report(const char *name);   // "*.report.txt"
// Adds one file; `parsed` is scratch. The same text under two names stays once,
// under the shorter name.
void probe_list_add(ProbeList *list, const char *name, const char *text, size_t len, ProbeParsed *parsed);
// The newest first, the files that cannot be compared last.
void probe_list_sort(ProbeList *list);

// ---- the comparison ----

typedef enum {
    ProbeSection_Apps = 0,   // what changes for PlayGuard and Pulka
    ProbeSection_Console,
    ProbeSection_Services,
    ProbeSection_Trials,
    ProbeSection_Unmeasured, // measured on one side only: not a difference
    ProbeSection_Count,
} ProbeSection;

typedef enum { ProbeTone_Plain = 0, ProbeTone_Good, ProbeTone_Bad, ProbeTone_Warn, ProbeTone_Faint } ProbeTone;

#define PROBE_DIFF_MAX 200

typedef struct {
    ProbeSection section;
    char         label[72];
    char         a[64], b[64];
    ProbeTone    tone_a, tone_b;
} ProbeDiffRow;

typedef struct {
    ProbeDiffRow rows[PROBE_DIFF_MAX];   // grouped by section, in the order above
    size_t       count;
    size_t       in_section[ProbeSection_Count];
    size_t       differences;            // every row but the unmeasured ones
} ProbeDiff;

// `a` is the reference, `b` the other one; both parsed as Ok.
void probe_compare(ProbeDiff *diff, const ProbeParsed *a, const ProbeParsed *b);
// Whether `a` was written after `b` (nodate first), so the older one goes on the left.
bool probe_parsed_newer(const ProbeParsed *a, const ProbeParsed *b);
const char *probe_section_name(ProbeSection section);
// "2026-12-21 00:45 UTC", or "no date".
void probe_utc_text(const char *utc, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
