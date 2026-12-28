// probe_write — the write trials (T31 to T36): one setting at a time, the value
// in place written back first, then changed, then put back, each step read
// back. Nothing is changed before what is there is saved on the card. No libnx:
// the host tests play the console; probe_write_nx.c is the real one. The app and
// the kaiHEN plugin run the same code.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The settings, from the most harmless to the most sensitive: the order they
// are tried in.
typedef enum {
    ProbeWrite_Rating = 0,  // T31: 1038, the rating organisation
    ProbeWrite_Vr,          // T31: 1063, the VR restriction
    ProbeWrite_Level,       // T32: 1033, the restriction level
    ProbeWrite_Custom,      // T32: 1036, the custom settings (at level Custom)
    ProbeWrite_Alarm,       // T33: 1953, the "time is up" alarm
    ProbeWrite_Counter,     // T33: 1451 / 1452, the play timer started and stopped
    ProbeWrite_Timer,       // T34: 195101, the limits, bedtime and mode (one block)
    ProbeWrite_Clock,       // T35: time:s, the network clock
    ProbeWrite_Unlock,      // T36: 1201 with the stored PIN, then 1007
    ProbeWrite_Count,
} ProbeWriteId;

#define PROBE_WRITE_SIZE_MAX 0x44

typedef struct {
    const char *key;     // "rating": the backup file, the report and the plugin's file use it
    const char *name;    // "the rating body"
    const char *trial;   // "T31"
    uint8_t     size;    // bytes of its value
} ProbeWriteItem;

extern const ProbeWriteItem PROBE_WRITES[ProbeWrite_Count];

typedef enum {
    ProbeWritten_NotRun = 0,
    ProbeWritten_Proven,     // changed, read back changed, put back, read back as before
    ProbeWritten_Refused,    // the console refused a write
    ProbeWritten_Ignored,    // accepted, but the value read back did not change
    ProbeWritten_Blocked,    // not tried: the console's state does not allow it (note says why)
    ProbeWritten_Unread,     // not tried: the value could not be read
    ProbeWritten_NotSaved,   // not tried: the backup could not be written
    ProbeWritten_Fell,       // not tried: it took the program down once
    ProbeWritten_NotBack,    // the value before could NOT be put back
} ProbeWritten;

typedef struct {
    ProbeWritten outcome;
    uint32_t     rc;      // of the read or write that failed, 0 none
    const char  *note;    // NULL, or why it was blocked
} ProbeWriteResult;

// ---- the backup: config/boreale/probe/writes-backup.txt (schema 1) ----
//
//     schema=1
//     pending=level        being written: its value before is below, not yet put back
//     level=03000000       the value read before the first write, in hex
//
// A value still pending when a trial starts is put back first, and is never
// replaced by what the console holds now. A newer schema: nothing is written,
// neither the file nor the console.

#define PROBE_BACKUP_SCHEMA  1u
#define PROBE_BACKUP_MAX     1024

typedef struct {
    bool     newer;
    uint16_t pending;                  // bit i: ProbeWriteId i
    uint16_t saved;                    // bit i: value[i] is known
    uint8_t  value[ProbeWrite_Count][PROBE_WRITE_SIZE_MAX];
} ProbeBackup;

void   probe_backup_parse(const char *text, size_t len, ProbeBackup *out);   // NULL: empty
size_t probe_backup_format(const ProbeBackup *backup, char *out, size_t cap);

// ---- the console ----

typedef struct {
    void *ctx;
    // The value now. A nonzero result code: not read.
    uint32_t (*read)(void *ctx, ProbeWriteId id, uint8_t *value);
    uint32_t (*write)(void *ctx, ProbeWriteId id, const uint8_t *value);
    // Why the setting must not be written now, NULL when it may.
    const char *(*blocked)(void *ctx, ProbeWriteId id);
    bool (*save)(void *ctx, const ProbeBackup *backup);   // on the card, flushed
    bool (*may_run)(void *ctx, const char *step);         // false: it did not come back once
    void (*step)(void *ctx, const char *step);            // before a write; NULL when it came back
    void (*log)(void *ctx, bool warning, const char *line);
} ProbeWriteOps;

// ---- what cannot be undone (T38, T39): one call, read before and after ----

typedef enum {
    ProbeFinal_Unpair = 0,  // T38: 1941, the phone app unlinked
    ProbeFinal_Delete,      // T39: 1043, every parental control deleted
    ProbeFinal_Count,
} ProbeFinal;

typedef struct { const char *key, *name, *trial; } ProbeFinalItem;

extern const ProbeFinalItem PROBE_FINALS[ProbeFinal_Count];

typedef struct {
    void *ctx;
    // Whether the thing to remove is there. A nonzero result code: not read.
    uint32_t (*present)(void *ctx, ProbeFinal which, bool *there);
    uint32_t (*act)(void *ctx, ProbeFinal which);
    bool (*may_run)(void *ctx, const char *step);
    void (*step)(void *ctx, const char *step);
    void (*log)(void *ctx, bool warning, const char *line);
} ProbeFinalOps;

// `backup`: what was saved of the settings before, NULL when it could not be.
ProbeWriteResult probe_final_run(const ProbeFinalOps *ops, ProbeFinal which, const ProbeBackup *backup);

// ---- T40: the PIN set without the system's screen ----
// The PIN read before lives in memory only, long enough to be put back: it is
// never written to the card, logged or shown. The one set is PROBE_TEST_PIN.

#define PROBE_TEST_PIN "0000"
#define PROBE_PIN_MAX  32

typedef struct {
    void *ctx;
    // The PIN now into `pin` (PROBE_PIN_MAX bytes), empty when none is set.
    uint32_t (*get)(void *ctx, char *pin);
    uint32_t (*set)(void *ctx, const char *pin);
    bool (*may_run)(void *ctx, const char *step);
    void (*step)(void *ctx, const char *step);
    void (*log)(void *ctx, bool warning, const char *line);
} ProbePinOps;

ProbeWriteResult probe_pin_run(const ProbePinOps *ops);

// The value to try in place of `before`: always a different one.
void probe_write_change(ProbeWriteId id, const uint8_t *before, uint8_t *after, unsigned weekday);
// Whether two values are the same setting (the clock, within a few seconds).
bool probe_write_same(ProbeWriteId id, const uint8_t *a, const uint8_t *b);

// Tries one setting. `weekday`: today, 0 Sunday (the play timer changes another day).
ProbeWriteResult probe_write_run(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id, unsigned weekday);
// Unlocks with the stored PIN when `id` is held back only because the console is
// locked. True: it did, and probe_write_close must follow.
bool probe_write_open(const ProbeWriteOps *ops, ProbeBackup *backup, ProbeWriteId id);
// Locks again. False: still unlocked, until the console sleeps.
bool probe_write_close(const ProbeWriteOps *ops, ProbeBackup *backup);
// Puts a limit on the day after tomorrow when no limit and no bedtime is set,
// for the alarm to have something to warn of. True: probe_write_unlimit follows.
bool probe_write_limit(const ProbeWriteOps *ops, ProbeBackup *backup, unsigned weekday);
bool probe_write_unlimit(const ProbeWriteOps *ops, ProbeBackup *backup);

// "proven", "refused", "ignored", "blocked", "unread", "not-saved", "fell", "NOT-PUT-BACK", "not-run".
const char *probe_written_name(ProbeWritten outcome);
ProbeWritten probe_written_from(const char *name);
// "rating: proven", "level: refused (0x0000F601)", "timer: blocked, no PIN is set".
void probe_write_line(char *out, size_t cap, ProbeWriteId id, const ProbeWriteResult *result);

#ifdef __cplusplus
}
#endif
