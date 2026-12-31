// boreale-hbgate, a console trial (docs/guide.md, "A PIN in front of the
// homebrew menu"). One .nro, two uses: started as sdmc:/hbmenu.nro it is the
// gate; started from the menu it installs or removes itself. It installs only
// once this very build has shown the system's PIN screen, taken the PIN and
// told a B apart, so the way back is proven before anything is replaced. The
// gate opens the menu whenever it cannot ask: it must not lock its owner out.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <switch.h>

#include "hbgate.h"

#define ROOT "sdmc:"
// The system's PIN screen left with B (boreale-link's pctl_ops.c).
#define RC_AUTH_CANCELLED 0x1ba8e

extern u32 __nx_applet_exit_mode;

// Kept in the file whatever the linker drops: hbgate_kind looks for it.
__attribute__((used)) static const char s_mark[] = HBGATE_MARK;

static void note(const char *fmt, ...)
{
    FILE *f = hbgate_create(ROOT HBGATE_LOG, 1);
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

typedef enum { Asked_Ok, Asked_Cancelled, Asked_NoPin, Asked_Error } Asked;

static Asked ask_pin(void)
{
    Result rc = pctlInitialize();
    u32 length = 0;
    if (R_SUCCEEDED(rc)) rc = serviceDispatchOut(pctlGetServiceSession_Service(), 1206, length);
    // The PIN screen opens its own privileged session: ours must be closed.
    pctlExit();
    if (R_FAILED(rc)) {
        note("pin length unread rc=0x%x", (unsigned)rc);
        return Asked_Error;
    }
    if (length == 0) return Asked_NoPin;
    rc = pctlauthShowForConfiguration();
    note("pin screen rc=0x%x", (unsigned)rc);
    if (R_SUCCEEDED(rc)) return Asked_Ok;
    return rc == RC_AUTH_CANCELLED ? Asked_Cancelled : Asked_Error;
}

static u64 pressed(PadState *pad)
{
    consoleUpdate(NULL);
    while (appletMainLoop()) {
        padUpdate(pad);
        const u64 down = padGetButtonsDown(pad);
        if (down) return down;
        consoleUpdate(NULL);
    }
    return HidNpadButton_Plus;
}

// ---- the gate ----

static void open_menu(const uint64_t token[2], u64 now)
{
    hbgate_session_keep(ROOT, token, now);
    envSetNextLoad(ROOT HBGATE_KEPT, "\"" ROOT HBGATE_KEPT "\"");
}

static void gate(void)
{
    uint64_t token[2] = { 0, 0 };
    svcGetInfo(&token[0], InfoType_RandomEntropy, INVALID_HANDLE, 0);
    svcGetInfo(&token[1], InfoType_RandomEntropy, INVALID_HANDLE, 1);
    const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
    const HbgatePass pass = hbgate_session_check(ROOT, token, now);
    const bool kept = hbgate_kind(ROOT HBGATE_KEPT) == HbgateFile_Nro;
    if (kept && pass == HbgatePass_Menu) {
        open_menu(token, now);
        return;
    }
    if (kept && pass == HbgatePass_Ask) {
        const Asked asked = ask_pin();
        if (asked == Asked_Cancelled) {
            __nx_applet_exit_mode = 1;   // the HOME Menu
            return;
        }
        note("menu opened (%s)", asked == Asked_Ok ? "PIN" : asked == Asked_NoPin ? "no PIN set" : "PIN screen failed");
        open_menu(token, now);
        return;
    }
    // No menu to hand over to, or it came straight back.
    note("menu not started (kept=%d pass=%d last=0x%x)", kept, (int)pass, (unsigned)envGetLastLoadResult());
    consoleInit(NULL);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    printf("\n boreale-hbgate: the homebrew menu did not start.\n\n"
           " On a computer, copy %s of the SD card\n over %s.\n\n + to leave.\n", HBGATE_KEPT, HBGATE_MENU);
    while (!(pressed(&pad) & HidNpadButton_Plus)) {}
    consoleExit(NULL);
    __nx_applet_exit_mode = 1;
}

// ---- the installer ----

static const char *state_of(HbgateFile f)
{
    switch (f) {
    case HbgateFile_Gate: return "the PIN is in front of it";
    case HbgateFile_Nro: return "no PIN (the menu itself is there)";
    case HbgateFile_Other: return "not a homebrew";
    default: return "missing";
    }
}

static const char *said(HbgateResult r)
{
    switch (r) {
    case Hbgate_Ok: return "done, read back";
    case Hbgate_NoMenu: return "no homebrew menu to keep or to put back";
    case Hbgate_NotAGate: return "this file is not the gate";
    case Hbgate_Untouched: return "another menu is at /hbmenu.nro: left as it is";
    case Hbgate_CopyFailed: return "the copy did not read back: nothing replaced";
    default: return "the SD card refused";
    }
}

static void installer(const char *self)
{
    consoleInit(NULL);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    bool proven = false;
    char last[256] = "";
    for (;;) {
        consoleClear();
        printf("\n Boreale: a PIN in front of the homebrew menu (console trial)\n\n"
               " /hbmenu.nro: %s\n\n"
               " A  try the PIN screen (needed before installing)\n"
               " Y  install\n"
               " X  remove\n"
               " +  leave\n\n %s\n", state_of(hbgate_kind(ROOT HBGATE_MENU)), last);
        const u64 down = pressed(&pad);
        if (down & HidNpadButton_Plus) break;
        if (down & HidNpadButton_A) {
            printf("\n First: type your PIN.\n");
            consoleUpdate(NULL);
            const Asked right = ask_pin();
            Asked back = Asked_Error;
            if (right == Asked_Ok) {
                printf(" Now leave the screen with B.\n");
                consoleUpdate(NULL);
                back = ask_pin();
            }
            proven = right == Asked_Ok && back == Asked_Cancelled;
            snprintf(last, sizeof(last), "%s", proven ? "PIN screen proven: Y installs."
                     : right == Asked_NoPin ? "No PIN on this console: set one first."
                                            : "Not proven (see hbgate.log): nothing to install.");
        } else if (down & HidNpadButton_Y) {
            if (!proven) snprintf(last, sizeof(last), "Try the PIN screen first (A).");
            else {
                const HbgateResult r = hbgate_install(ROOT, self);
                note("install: %s", said(r));
                snprintf(last, sizeof(last), "Install: %s.", said(r));
            }
        } else if (down & HidNpadButton_X) {
            const HbgateResult r = hbgate_remove(ROOT);
            note("remove: %s", said(r));
            snprintf(last, sizeof(last), "Remove: %s.", said(r));
        }
    }
    consoleExit(NULL);
}

int main(int argc, char *argv[])
{
    const char *self = argc > 0 ? argv[0] : "";
    mkdir(ROOT "/config", 0777);
    mkdir(ROOT "/config/boreale", 0777);
    mkdir(ROOT HBGATE_DIR, 0777);
    if (!strcasecmp(self, ROOT HBGATE_MENU) || !strcasecmp(self, HBGATE_MENU)) gate();
    else installer(self);
    return 0;
}
