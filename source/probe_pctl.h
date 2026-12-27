// probe_pctl — T27 and the plugin: the parental controls' read commands, sent
// as they are to the service, whatever firmware they are documented for. The
// list is closed: a command is in it only when its number and its reading role
// are documented (switchbrew "Parental Control services", libnx). Never a
// write, never one that takes a PIN or returns it, never one about an account
// or the console's identity, never a guessed number (docs/guide.md says what
// was left out, and why). No libnx: the host tests check the list;
// probe_pctl_nx.c sends it.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A firmware as libnx's MAKEHOSVERSION packs it.
#define PROBE_HOS(a, b, c) (((uint32_t)(a) << 16) | ((uint32_t)(b) << 8) | (uint32_t)(c))

typedef enum {
    ProbePctl_Out = 0,      // no input, `size` bytes out (0: the result code is the answer)
    ProbePctl_InU32,        // `in` as a u32, `size` bytes out
    ProbePctl_InU8,         // `in` as a u8, `size` bytes out
    ProbePctl_PinLength,    // a u32 out, of which only "set" or "none" is kept
    ProbePctl_List,         // an offset in, a count out: the entries are never kept
} ProbePctlKind;

typedef struct {
    const char   *step;    // unique, what a crash is recorded as: "1034.2"
    uint32_t      cmd;
    const char   *name;    // switchbrew's
    uint32_t      since;   // documented from (PROBE_HOS), 0: the first firmware
    uint32_t      until;   // documented up to, 0: still there
    ProbePctlKind kind;
    uint8_t       size;    // bytes asked back
    uint8_t       in;
} ProbePctlCmd;

#define PROBE_PCTL_OUT_MAX 0x44

typedef struct {
    uint32_t rc;
    uint8_t  data[PROBE_PCTL_OUT_MAX];
    uint32_t count;    // ProbePctl_List and ProbePctl_PinLength
} ProbePctlReply;

extern const ProbePctlCmd PROBE_PCTL_CMDS[];
extern const size_t       PROBE_PCTL_COUNT;

// Whether `hos` is outside the versions the command is documented for.
bool probe_pctl_outside(const ProbePctlCmd *cmd, uint32_t hos);
// The answer on one line, without the bytes: "1456 GetPlayTimerSettingsOld [1.0.0-20.5.0] rc=0x00000000 52 bytes, outside its versions".
void probe_pctl_line(char *out, size_t cap, const ProbePctlCmd *cmd, const ProbePctlReply *reply, uint32_t hos);
// The reply's bytes from `from`, 16 at most, in hex. Returns how many were put: 0 when there are none left to show.
size_t probe_pctl_hex(char *out, size_t cap, const ProbePctlCmd *cmd, const ProbePctlReply *reply, size_t from);

#ifdef __SWITCH__
// Sends the command on the parental controls' session the caller opened (pctl_ops).
void probe_pctl_send(const ProbePctlCmd *cmd, ProbePctlReply *reply);
#endif

#ifdef __cplusplus
}
#endif
