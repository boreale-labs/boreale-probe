// hbgate — a PIN in front of the Switch 2's homebrew menu, a console trial.
// kaiHEN's loader starts sdmc:/hbmenu.nro; the gate takes that place, asks for
// the console's parental controls PIN, then starts the real menu, kept in
// /config/boreale/hbgate/. Only files of the SD card move: no parental control
// setting is written. This half is plain C (stdio), host-tested.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Held by every build of the gate, and by nothing else: how one is told apart
// from a homebrew menu.
#define HBGATE_MARK "boreale-hbgate:mark:1"

// From the card's root ("sdmc:" on the console, a folder in the tests).
#define HBGATE_MENU    "/hbmenu.nro"
#define HBGATE_DIR     "/config/boreale/hbgate"
#define HBGATE_KEPT    HBGATE_DIR "/hbmenu.nro"
#define HBGATE_SESSION HBGATE_DIR "/session"
#define HBGATE_LOG     HBGATE_DIR "/hbgate.log"

typedef enum {
    HbgateFile_Absent = 0,
    HbgateFile_Other,   // there, not an NRO
    HbgateFile_Nro,     // a homebrew that is not the gate
    HbgateFile_Gate,
} HbgateFile;

HbgateFile hbgate_kind(const char *path);

typedef enum {
    Hbgate_Ok = 0,
    Hbgate_NoMenu,     // no homebrew menu to keep (install), or none kept (remove)
    Hbgate_NotAGate,   // the file to install is not the gate
    Hbgate_Untouched,  // /hbmenu.nro is another menu: nothing replaced it
    Hbgate_CopyFailed, // a copy did not read back the same
    Hbgate_Failed,     // the card refused; hbgate_status says where it stands
} HbgateResult;

// Keeps the menu that is at /hbmenu.nro, reads the copy back, then puts `self`
// (the gate) in its place, read back too. With the gate already there, only
// the gate is renewed and the kept menu is left as it is.
HbgateResult hbgate_install(const char *root, const char *self);
// Puts the kept menu back. A menu put there since (a kaiHEN update) stays.
HbgateResult hbgate_remove(const char *root);

typedef enum {
    HbgatePass_Ask = 0,  // ask for the PIN
    HbgatePass_Menu,     // this run of the loader has passed: the menu again
    HbgatePass_Stop,     // the menu came straight back: it did not start
} HbgatePass;

// The gate runs again each time a homebrew returns to the menu: `token` is the
// loader process's own (InfoType_RandomEntropy), `tick_ms` a clock of the boot.
#define HBGATE_BOUNCE_MS 3000
HbgatePass hbgate_session_check(const char *root, const uint64_t token[2], uint64_t tick_ms);
bool hbgate_session_keep(const char *root, const uint64_t token[2], uint64_t tick_ms);

// fopen for writing, without world-writable permissions.
FILE *hbgate_create(const char *path, int append);

