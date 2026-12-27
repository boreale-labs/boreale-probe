// probe_sd — the SD card trial (T29): a large temporary file written, read back
// and checked, timed both ways, then erased; and whether the card takes a file
// of 4 GiB. No libnx: the card is reached through ProbeSdOps, whose calls know
// one file only, so nothing here can touch another. The host tests script a full
// card, a cut write and a wrong read; probe_main.c gives the real calls.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The trial's only file, in the probe's folder. A start that finds it (a run cut
// by a crash or a power-off) erases it, and nothing else.
#define PROBE_SD_NAME "sdtest.tmp"

#define PROBE_SD_BLOCK  (1u << 20)        // one write, one read
#define PROBE_SD_WINDOW (32ull << 20)     // flushed and timed: the slowest one says whether the rate holds
#define PROBE_SD_TARGET (512ull << 20)    // the file, when the card has the room
#define PROBE_SD_MIN    (64ull << 20)     // under this, nothing is written
#define PROBE_SD_MARGIN (1ull << 30)      // left free on the card
#define PROBE_SD_LIMIT  (4ull << 30)      // the first size a FAT32 file cannot reach (Pulka asks the same way)
#define PROBE_SD_SPARE  (64ull << 20)     // beyond it, so a refusal is not for want of room

// Every call returns 0, or the Result of the console.
typedef struct {
    void *ctx;
    bool     (*space)(void *ctx, uint64_t *free_bytes, uint64_t *total_bytes);
    bool     (*remove)(void *ctx);                 // true when the file is gone (or never was)
    uint32_t (*create)(void *ctx);                 // empty, then open for writing and reading
    uint32_t (*resize)(void *ctx, uint64_t size);
    uint32_t (*write)(void *ctx, uint64_t offset, const void *data, size_t len);
    uint32_t (*flush)(void *ctx);
    uint32_t (*read)(void *ctx, uint64_t offset, void *data, size_t len, size_t *got);
    void     (*close)(void *ctx);                  // safe when nothing is open
    uint64_t (*now_us)(void *ctx);
    bool     (*keep_going)(void *ctx);             // false: B, or the program is closing
    bool     (*may_run)(void *ctx, const char *step);   // false: it did not come back last run
    void     (*step)(void *ctx, const char *step);      // written to the card before the step; NULL: none
    void     (*progress)(void *ctx, bool reading, uint64_t done, uint64_t total);
} ProbeSdOps;

typedef enum {
    ProbeSd_NotRun = 0,
    ProbeSd_Ok,             // written, read back the same
    ProbeSd_NoRoom,
    ProbeSd_Unknown,        // the console does not say how much is free
    ProbeSd_CreateFailed,
    ProbeSd_WriteFailed,
    ProbeSd_ReadFailed,
    ProbeSd_Mismatch,       // read back different
    ProbeSd_Cancelled,
} ProbeSdOutcome;

typedef enum { ProbeSdBig_NotTried = 0, ProbeSdBig_Yes, ProbeSdBig_No } ProbeSdBig;

typedef struct {
    ProbeSdOutcome outcome;
    ProbeSdBig     big;           // a file of 4 GiB: accepted (exFAT) or refused (FAT32)
    uint32_t       rc, big_rc;    // of the call that failed
    uint64_t       total, free;   // of the card, before the trial
    uint64_t       size;          // of the test file
    uint64_t       done;          // bytes written, or checked, when it stopped
    // Bytes a second, over the whole file and over its slowest window; 0 not measured.
    uint64_t       write_rate, write_slow, read_rate, read_slow;
    bool           left;          // the file could not be erased
} ProbeSdResult;

// The size of the test file for `free_bytes`; 0 when the card is too full.
uint64_t probe_sd_size(uint64_t free_bytes);
// The bytes of the block at `offset`: different in every block, so a block at the wrong place is seen.
void probe_sd_fill(void *block, size_t len, uint64_t offset);

// The whole trial. `block` holds PROBE_SD_BLOCK bytes. The file is erased before
// and after, whatever happened in between.
void probe_sd_run(const ProbeSdOps *ops, void *block, ProbeSdResult *out);

// The words.
const char *probe_sd_outcome_name(ProbeSdOutcome outcome);
const char *probe_sd_big_name(ProbeSdBig big);             // "yes (exFAT)", "no (FAT32)", "not tried"
void probe_sd_verdict(const ProbeSdResult *r, char *out, size_t cap);   // the result column
// The report's lines, without the key: "59.5 GiB, files over 4 GiB: no (FAT32)", "38.2 MB/s (slowest 30.1)".
void probe_sd_card_line(const ProbeSdResult *r, char *out, size_t cap);
void probe_sd_rate_line(uint64_t rate, uint64_t slow, char *out, size_t cap);   // "" when not measured
// The slowest stretch kept at least half of the average rate.
bool probe_sd_steady(uint64_t rate, uint64_t slow);
// What this card changes for Pulka's downloads, "" when nothing was learnt.
void probe_sd_pulka_line(const ProbeSdResult *r, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
