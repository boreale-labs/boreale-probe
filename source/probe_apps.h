// probe_apps — what PlayGuard and Pulka could do on this console, function by
// function, read from what the trials already measured. It asks the console
// nothing. No libnx: the host tests feed it made-up results.
//
// The rule, for each function: a refusal of every service that leads to it, or a
// reading that failed, is "impossible"; a reading a trial made is "possible";
// anything else is "not measured": a trial that did not run, a service T1 does
// not try, or a write no trial makes. A write is "possible" only once its trial
// changed the setting and put it back. A session that opens is
// never enough to say "possible".
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "probe_rescue.h"
#include "probe_display.h"
#include "probe_nettest.h"
#include "probe_sd.h"
#include "probe_text.h"
#include "probe_write.h"

#ifdef __cplusplus
extern "C" {
#endif

// The readings the trials make.
typedef enum {
    ProbeFact_PctlRead = 0,   // T2: the parental controls' status
    ProbeFact_PlayTimer,      // T4: the play timer's settings and time left
    ProbeFact_PlayLog,        // T3: the play log
    ProbeFact_AppList,        // T14: the installed applications
    ProbeFact_Ncm,            // T25: the games' content database and storage
    ProbeFact_Spl,            // T25: a key derived through spl:mig
    ProbeFact_Display,        // T26: the scene drawn
    ProbeFact_Https,          // T28: our site over HTTPS
    ProbeFact_Lantern,        // T28: a server answered on the network
    ProbeFact_Mqtt,           // T28: the broker accepted the connection
    ProbeFact_SdFile,         // T29: a large file written and read back
    ProbeFact_Album,          // T30: the screenshots counted
    ProbeFact_Saves,          // T30: the saves counted
    ProbeFact_Clock,          // T30: the clocks read
    // The writes (probe_write.h), in ProbeWriteId's order, then T37's.
    ProbeFact_WRating,
    ProbeFact_WVr,
    ProbeFact_WLevel,
    ProbeFact_WCustom,
    ProbeFact_WAlarm,
    ProbeFact_WCounter,
    ProbeFact_WTimer,
    ProbeFact_WClock,
    ProbeFact_WUnlock,
    ProbeFact_WPin,
    // T38 and T39, in ProbeFinal's order.
    ProbeFact_WUnpair,
    ProbeFact_WDelete,
    ProbeFact_WPinDirect,  // T40
    ProbeFact_WRescue,     // T41
    ProbeFact_WHomebrew,   // T42
    ProbeFact_Count,
} ProbeFactId;

typedef enum { ProbeRead_NotTried = 0, ProbeRead_Ok, ProbeRead_Failed } ProbeReadState;

typedef struct {
    ProbeReadState state;
    uint32_t       rc;     // of a failed reading; 0 when `note` says why
    const char    *note;   // NULL, or why it failed without a code; with NotTried, why the trial could not say
} ProbeRead;

typedef struct {
    const ProbeService *services;   // T1's answers; NULL when T1 did not run
    size_t              count;
    ProbeRead           reads[ProbeFact_Count];
    ProbeHost           host;
    bool                from_plugin;       // measured by the plugin (probe_plugin.h), not by the app
    int                 plugins_running;   // kaiHEN's, as T19 read them; -1: not read
    int                 plugins_stopped;   // listed by kaiHEN as not started; -1: not read
    ProbeLaunch         launch;            // from the album, or over a game
    int                 free_mib;          // the heap left, as T12 read it; -1: not read
    int                 shown_mib;         // the same with a screen up (T26); -1: not read
    char                network[128];      // T28's line; "" not run
    unsigned            net_kbps;          // T28's rate; 0 not measured
    // T29's lines, each "" when it did not run or did not measure it.
    ProbeSdBig          sd_big;            // a file of 4 GiB
    char                sd_card[64];       // size and that answer
    uint32_t            sd_free_mib;       // before the trial; 0 not read
    char                sd_write[48], sd_read[48];
    char                sd_pulka[112];     // what it changes for Pulka's downloads
} ProbeFacts;

// What T28 found. Only a refused certificate disproves HTTPS: a network that is
// away, a blocker or a broker that is off say nothing of the console.
void probe_facts_network(ProbeFacts *facts, const ProbeNetResult *result);
// What T29 found. A stopped trial or a full card says nothing of the console.
void probe_facts_sd(ProbeFacts *facts, const ProbeSdResult *result);
// What a write trial found. Proven is a success, refused and ignored are not;
// one that was not tried says why.
void probe_facts_write(ProbeFacts *facts, ProbeWriteId id, const ProbeWriteResult *result);
// The same, for T40.
void probe_facts_pin(ProbeFacts *facts, const ProbeWriteResult *result);
// The same, for T41.
void probe_facts_rescue(ProbeFacts *facts, ProbeRescued result);
// The same, for T38 and T39.
void probe_facts_final(ProbeFacts *facts, ProbeFinal which, const ProbeWriteResult *result);
// Nothing measured yet.
void probe_facts_init(ProbeFacts *facts);
// "Switch 2 under kaiHEN, 4 plugins running, 1 not started".
void probe_platform_line(const ProbeFacts *facts, char *out, size_t cap);

typedef enum { ProbeProduct_PlayGuard = 0, ProbeProduct_Pulka, ProbeProduct_Count } ProbeProduct;

typedef enum { ProbeCan_NotMeasured = 0, ProbeCan_Yes, ProbeCan_No } ProbeCan;

#define PROBE_NEEDS_MAX 5

typedef struct {
    ProbeProduct app;
    const char  *key;     // stable, "playguard.timer-read": two reports are compared by it
    const char  *name;
    // Every entry is needed; an entry lists the services any one of which will do ("pctl:a,pctl:s").
    const char  *needs[PROBE_NEEDS_MAX];
    int          read;    // the ProbeFactId that proves (or disproves) it, -1 for none; from
                          // ProbeFact_WRating, a write trial's
    bool         writes;  // it changes the console or the card: only a write trial proves it
    const char  *untried; // why no trial proves a function that has no reading and writes nothing
} ProbeFeature;

extern const ProbeFeature PROBE_FEATURES[];
extern const size_t       PROBE_FEATURE_COUNT;

// The memory (MiB) a function needs beside its screen, 0 when no figure is
// known. Pulka's own (source/lantern_app/range_source.cpp): 128 for the largest
// window of a compressed content, 64 for the screens and a fetch ahead.
int probe_feature_needs_mib(const ProbeFeature *feature);

#define PROBE_WHY_MAX       96
#define PROBE_APPS_TEXT_MAX 8192

// The verdict on one function, its reason in `why`.
ProbeCan    probe_feature_verdict(const ProbeFeature *feature, const ProbeFacts *facts, char *why, size_t cap);
const char *probe_can_name(ProbeCan can);       // "possible", "impossible", "not measured"
const char *probe_product_name(ProbeProduct app);
// How many functions of `app` got each verdict, indexed by ProbeCan.
void        probe_apps_count(const ProbeFacts *facts, ProbeProduct app, unsigned counts[3]);
// The report's section: a count per app, then one line per function. Returns the length.
size_t      probe_apps_text(char *out, size_t cap, const ProbeFacts *facts);

#ifdef __cplusplus
}
#endif
