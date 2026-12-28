// probe_rescue — the rescue plugin's one job (plugin/rescue/main.c): with a
// file on the SD card, lift the parental controls, or delete them. No libnx:
// the host tests run it.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The files that ask for a rescue (the second is what an editor that hides
// extensions makes of the first), and what the run writes.
#define PROBE_RESCUE_FLAG     "/config/boreale/probe/RESCUE"
#define PROBE_RESCUE_FLAG_TXT PROBE_RESCUE_FLAG ".txt"
#define PROBE_RESCUE_REPORT   "/config/boreale/probe/rescue.txt"

typedef enum {
    ProbeRescue_Unlock = 0,   // until the console sleeps, with the console's own PIN
    ProbeRescue_Delete,       // the parental controls, PIN included: cannot be undone
    ProbeRescue_Check,        // nothing changed: says it runs and reads the controls
} ProbeRescueAsk;

// The line that answers a check. A plugin that does not know checks never writes it.
#define PROBE_RESCUE_READY "check: ready"
// A check taken and answered as something else: the plugin in memory predates it.
#define PROBE_RESCUE_OLD   "an older rescue plugin is still running: restart the console"

typedef struct {
    uint32_t (*pin_set)(void *ctx, bool *set);
    uint32_t (*unlocked)(void *ctx, bool *unlocked);
    uint32_t (*unlock)(void *ctx);          // with the stored PIN, never handed here
    uint32_t (*erase)(void *ctx);           // 1043 DeleteSettings
    void     (*line)(void *ctx, const char *text);   // on the card before the next call
    void      *ctx;
} ProbeRescueOps;

// "delete" alone (blank space around it aside) deletes and "check" alone checks;
// anything else, an empty file too, only unlocks.
ProbeRescueAsk probe_rescue_ask(const char *text, size_t len);
// Whether the console ended up as asked, read back.
bool probe_rescue_run(const ProbeRescueOps *ops, ProbeRescueAsk ask);

// ---- T41: the app asks the plugin, as anyone would, and locks again ----

#define PROBE_RESCUE_WAIT_MS 15000u

typedef enum {
    ProbeRescued_Blocked = 0,   // no PIN, or unreadable
    ProbeRescued_Open,          // already unlocked: nothing to prove until it locks again
    ProbeRescued_Unwritten,     // the request could not be written
    ProbeRescued_NoAnswer,      // nobody took the request: the plugin is not running
    ProbeRescued_StillLocked,   // taken, but not unlocked
    ProbeRescued_NotRelocked,   // unlocked, and it stays so until the console sleeps
    ProbeRescued_Proven,
} ProbeRescued;

typedef struct {
    uint32_t (*pin_set)(void *ctx, bool *set);
    uint32_t (*unlocked)(void *ctx, bool *unlocked);
    uint32_t (*relock)(void *ctx);
    bool     (*ask)(void *ctx, const char *word);   // clears the report, writes PROBE_RESCUE_FLAG
    bool     (*answered)(void *ctx, const char *line);   // the report holds that line
    bool     (*pending)(void *ctx);   // the flag is still there
    bool     (*withdraw)(void *ctx);  // removes it
    void     (*wait)(void *ctx, unsigned ms);
    void     (*line)(void *ctx, const char *text);
    void      *ctx;
} ProbeRescueTrialOps;

ProbeRescued probe_rescue_trial(const ProbeRescueTrialOps *ops);
// Whether the plugin runs now and reads the parental controls. Changes nothing.
// `old`: a plugin older than checks took the request.
bool probe_rescue_ping(const ProbeRescueTrialOps *ops, bool *old);
// The plugin removes the PIN, and it reads back as gone. Only for a PIN the
// probe set itself on a console that had no parental controls.
bool probe_rescue_delete_trial(const ProbeRescueTrialOps *ops);
const char *probe_rescued_name(ProbeRescued r);
