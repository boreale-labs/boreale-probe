// The probe's rescue plugin (Switch 2 only). The probe starts it (T41), never
// kaiHEN at boot: it stays until the console restarts, looking for the RESCUE file (source/probe_rescue.h) every two seconds;
// until that file is there it opens no service and touches nothing. A file saying
// check only has it say that it runs and reads the controls. When it is there,
// it removes it, then lifts the parental controls until the console sleeps, or
// deletes them, and writes what it did. It logs no PIN. The card cannot be taken
// out of a running console: the file arrives over FTP or USB.
//
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <stdio.h>
#include <string.h>

#include <switch.h>
#include <kaihen/plugin.h>

#include "probe_rescue.h"
#include "probe_write_nx.h"

// A plugin has no services before pluginRuntimeInitialize (kaihen/plugin.h).
u32 __nx_applet_type = AppletType_None;
size_t __nx_heap_size = 0x200000;
void __appInit(void) {}
void __appExit(void) {}

static FsFileSystem  s_sd;
static FsFile        s_file;
static s64           s_size;
static ProbeWriteOps s_writes;
static ProbeFinalOps s_finals;

static void rescue_line(void *ctx, const char *text)
{
    (void)ctx;
    char out[160];
    const int n = snprintf(out, sizeof(out), "%s\n", text);
    if (n <= 0 || n >= (int)sizeof(out)) return;
    if (R_SUCCEEDED(fsFileSetSize(&s_file, s_size + n)) &&
        R_SUCCEEDED(fsFileWrite(&s_file, s_size, out, (u64)n, FsWriteOption_Flush)))
        s_size += n;
}

static uint32_t rescue_pin_set(void *ctx, bool *set)
{
    (void)ctx;
    return probe_write_pin_set(set);
}

static uint32_t rescue_unlocked(void *ctx, bool *unlocked)
{
    (void)ctx;
    uint8_t value = 0;
    const uint32_t rc = s_writes.read(s_writes.ctx, ProbeWrite_Unlock, &value);
    *unlocked = value != 0;
    return rc;
}

static uint32_t rescue_unlock(void *ctx)
{
    (void)ctx;
    const uint8_t on = 1;
    return s_writes.write(s_writes.ctx, ProbeWrite_Unlock, &on);
}

static uint32_t rescue_erase(void *ctx)
{
    (void)ctx;
    return s_finals.act(s_finals.ctx, ProbeFinal_Delete);
}

// The request, read and then removed: a start that cannot remove it does
// nothing, so that one request is never run twice.
static bool take(const char *path, char *text, size_t cap, u64 *got)
{
    FsFile f;
    *got = 0;
    if (R_FAILED(fsFsOpenFile(&s_sd, path, FsOpenMode_Read, &f))) return false;
    if (R_FAILED(fsFileRead(&f, 0, text, cap, FsReadOption_None, got))) *got = 0;
    fsFileClose(&f);
    return R_SUCCEEDED(fsFsDeleteFile(&s_sd, path));
}

static bool asked(void)
{
    FsDirEntryType type;
    return R_SUCCEEDED(fsFsGetEntryType(&s_sd, PROBE_RESCUE_FLAG, &type)) ||
           R_SUCCEEDED(fsFsGetEntryType(&s_sd, PROBE_RESCUE_FLAG_TXT, &type));
}

static void rescue(void)
{
    char text[64];
    u64 got = 0;
    if (!take(PROBE_RESCUE_FLAG, text, sizeof(text), &got) &&
        !take(PROBE_RESCUE_FLAG_TXT, text, sizeof(text), &got))
        return;

    // The report is wanted, not needed: the rescue runs without it too.
    s_size = 0;
    fsFsDeleteFile(&s_sd, PROBE_RESCUE_REPORT);
    const bool report = R_SUCCEEDED(fsFsCreateFile(&s_sd, PROBE_RESCUE_REPORT, 0, 0)) &&
        R_SUCCEEDED(fsFsOpenFile(&s_sd, PROBE_RESCUE_REPORT, FsOpenMode_Write | FsOpenMode_Append, &s_file));
    if (!report) memset(&s_file, 0, sizeof(s_file));

    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }

    probe_write_console(&s_writes);
    probe_final_console(&s_finals);
    const ProbeRescueOps ops = {
        .pin_set = rescue_pin_set, .unlocked = rescue_unlocked, .unlock = rescue_unlock,
        .erase = rescue_erase, .line = rescue_line,
    };
    const bool done = probe_rescue_run(&ops, probe_rescue_ask(text, (size_t)got));
    rescue_line(NULL, done ? "done" : "not done");
    if (report) fsFileClose(&s_file);
}

static int plugin_main(void *ctx)
{
    (void)ctx;
    Handle ready = INVALID_HANDLE;
    if (R_FAILED(pluginRuntimeInitialize(&ready))) return 0;
    svcSignalEvent(ready);

    if (R_SUCCEEDED(fsInitialize())) {
        if (R_SUCCEEDED(fsOpenSdCardFileSystem(&s_sd))) {
            for (;;) {
                if (asked()) {
                    // A file still arriving: give it time to be whole.
                    svcSleepThread(2000000000ull);
                    rescue();
                }
                svcSleepThread(2000000000ull);
            }
        }
        fsExit();
    }

    pluginRuntimeExit();
    return 0;
}

// kaiHEN 1.0.0 gives a plugin's main thread 8 KiB: the rescue has a stack of its own.
int main(void)
{
    return pluginRunWithStack(plugin_main, NULL, 0);
}
