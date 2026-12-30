// The probe's kaiHEN plugin (Switch 2 only): the same questions as the probe's,
// asked by a program of its own instead of an app, for the parts that would run
// in the background. It opens and closes each service, makes the reads, writes
// the answers to the SD card (source/probe_plugin.h) and returns: nothing stays
// running.
//
// It reads only, unless the request names write trials (ticked in the app): then
// it runs the app's own (source/probe_write.h), with the same backup. No socket,
// no connection. It logs no serial number, account or PIN, and no name of a game.
//
// It runs only when PROBE_PLUGIN_ARM is on the card, removes that file first, and
// never tries again a step that once did not come back.
//
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <switch.h>
#include <kaihen/plugin.h>

#include "core/pctl_ops.h"
#include "probe_pctl.h"
#include "probe_plugin.h"
#include "probe_reads_nx.h"
#include "probe_write_nx.h"

#ifndef PROBE_VERSION
#define PROBE_VERSION "0.0.0"
#endif

#define EVENTS 24
#define RECORDS 32

// A plugin has no services before pluginRuntimeInitialize (kaihen/plugin.h).
u32 __nx_applet_type = AppletType_None;
size_t __nx_heap_size = 0x400000;
void __appInit(void) {}
void __appExit(void) {}

static FsFileSystem s_sd;
static FsFile       s_file;
static s64          s_size;
static ProbePlugin  s_before;   // the last result: what not to try again

// One line, on the card before the next call is made.
static void line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void line(const char *fmt, ...)
{
    char text[224];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(text, sizeof(text) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(text) - 2) n = (int)sizeof(text) - 2;
    text[n++] = '\n';
    if (R_SUCCEEDED(fsFileSetSize(&s_file, s_size + n)) &&
        R_SUCCEEDED(fsFileWrite(&s_file, s_size, text, (u64)n, FsWriteOption_Flush)))
        s_size += n;
}

// Marks the step as tried; false when it must be left alone.
static bool step(const char *name)
{
    if (probe_plugin_skips(&s_before, name)) return false;
    line("trying=%s", name);
    return true;
}

static void read_done(ProbeFactId id, bool ok, Result rc, const char *note)
{
    if (ok) line("read:%s=ok", probe_plugin_read_key(id));
    else if (note) line("read:%s=%s", probe_plugin_read_key(id), note);
    else line("read:%s=0x%08X", probe_plugin_read_key(id), (unsigned)rc);
}

static void services(void)
{
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) {
        char name[PROBE_PLUGIN_STEP_MAX];
        snprintf(name, sizeof(name), "svc:%s", PROBE_SERVICE_NAMES[i]);
        if (!step(name)) continue;
        Service srv;
        const Result rc = smGetService(&srv, PROBE_SERVICE_NAMES[i]);
        if (R_SUCCEEDED(rc)) serviceClose(&srv);
        line("%s=0x%08X", name, (unsigned)rc);
    }
}

// The parental controls' getters PlayGuard calls; no setting is logged.
static void parental(void)
{
    const ProbeFactId id = ProbeFact_PctlRead;
    if (!step("read:parental")) return;
    PctlStatus st;
    memset(&st, 0, sizeof(st));
    pctl_status_fetch(&st);
    const bool answered = R_SUCCEEDED(st.session_rc) && (st.safety_level_ok || st.restriction_enabled_ok);
    read_done(id, answered, st.session_rc, !answered && R_SUCCEEDED(st.session_rc) ? "nocmd" : NULL);
}

static void timer(void)
{
    const ProbeFactId id = ProbeFact_PlayTimer;
    if (!step("read:timer")) return;
    static PtState pt;
    memset(&pt, 0, sizeof(pt));
    pctl_play_timer_query(&pt);
    if (!pt.fw_supported) read_done(id, false, 0, "oldfw");
    else if (!pt.session_valid) read_done(id, false, pt.session_rc, NULL);
    else read_done(id, pt.valid && pt.remaining_valid, pt.valid ? pt.remaining_rc : pt.config_rc, NULL);
}

static void play_log(void)
{
    if (!step("read:play-log")) return;
    static PdmPlayEvent events[EVENTS];
    Result rc = pdmqryInitialize();
    if (R_SUCCEEDED(rc)) {
        s32 total = 0, start = 0, end = 0, got = 0;
        rc = pdmqryGetAvailablePlayEventRange(&total, &start, &end);
        if (R_SUCCEEDED(rc) && total > 0) {
            const s32 n = total < EVENTS ? total : EVENTS;
            rc = pdmqryQueryPlayEvent(start + total - n, events, n, &got);
        }
        line("info:play-events=%d", (int)total);
        pdmqryExit();
    }
    read_done(ProbeFact_PlayLog, R_SUCCEEDED(rc), rc, NULL);
}

static void applications(void)
{
    if (!step("read:apps")) return;
    static NsApplicationRecord records[RECORDS];
    Result rc = nsInitialize();
    if (R_SUCCEEDED(rc)) {
        s32 got = 0;
        rc = nsListApplicationRecord(records, RECORDS, 0, &got);
        line("info:apps-listed=%d", (int)got);
        nsExit();
    }
    read_done(ProbeFact_AppList, R_SUCCEEDED(rc), rc, NULL);
}

// The content database of the user's storage: what tells updates and add-ons.
static void contents(void)
{
    if (!step("info:ncm")) return;
    Result rc = ncmInitialize();
    s32 total = 0, written = 0;
    if (R_SUCCEEDED(rc)) {
        NcmContentMetaDatabase db;
        rc = ncmOpenContentMetaDatabase(&db, NcmStorageId_BuiltInUser);
        if (R_SUCCEEDED(rc)) {
            NcmContentMetaKey key;
            rc = ncmContentMetaDatabaseList(&db, &total, &written, &key, 1, NcmContentMetaType_Unknown, 0, 0, UINT64_MAX,
                                            NcmContentInstallType_Full);
            ncmContentMetaDatabaseClose(&db);
        }
        ncmExit();
    }
    line("info:ncm=0x%08X entries=%d", (unsigned)rc, (int)total);
}

// What nifm says of the link, asked of the console only: nothing is sent.
static void network(void)
{
    if (!step("info:network")) return;
    Result rc = nifmInitialize(NifmServiceType_User);
    NifmInternetConnectionType type = 0;
    u32 strength = 0;
    NifmInternetConnectionStatus status = 0;
    if (R_SUCCEEDED(rc)) {
        rc = nifmGetInternetConnectionStatus(&type, &strength, &status);
        nifmExit();
    }
    line("info:network=0x%08X type=%d status=%d", (unsigned)rc, (int)type, (int)status);
}

// What the plugin's process is given, to set beside T12's figures for an app.
static void resources(void)
{
    if (!step("info:resources")) return;
    u64 cores = 0, priorities = 0, total = 0, used = 0;
    svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&priorities, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    line("info:resources=cores=0x%llX priorities=0x%llX memory=%llu used=%llu", (unsigned long long)cores,
         (unsigned long long)priorities, (unsigned long long)total, (unsigned long long)used);
}

// Which game pm:dmnt says runs. kaiHEN's own answer (pluginRunningApplication)
// only reaches a plugin that publishes a service, which this one does not.
static void running_application(void)
{
    if (!step("info:running-app")) return;
    u64 pid = 0, program = 0;
    Result rc = pmdmntInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = pmdmntGetApplicationProcessId(&pid);
        if (R_SUCCEEDED(rc)) rc = pmdmntGetProgramId(&program, pid);
        pmdmntExit();
    }
    line("info:running-app=%016llX rc=0x%08X", (unsigned long long)program, (unsigned)rc);
}

// The firmware set:sys reports, which every libnx version gate is checked against.
static void firmware(void)
{
    if (R_FAILED(setsysInitialize())) return;
    SetSysFirmwareVersion fw;
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) {
        hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        line("hos=%u.%u.%u", (unsigned)fw.major, (unsigned)fw.minor, (unsigned)fw.micro);
    }
    setsysExit();
}

// Every read of probe_pctl.h, sent as it is: the run's last questions, so that
// one that takes the plugin down costs no other answer.
static void forced_parental(void)
{
    const u32 hos = hosversionGet();
    for (size_t i = 0; i < PROBE_PCTL_COUNT; i++) {
        const ProbePctlCmd *c = &PROBE_PCTL_CMDS[i];
        char name[PROBE_PLUGIN_STEP_MAX];
        snprintf(name, sizeof(name), "pctl:%s", c->step);
        if (R_FAILED(pctl_ops_reinit())) break;
        if (!step(name)) continue;
        static ProbePctlReply reply;
        probe_pctl_send(c, &reply);
        char text[160];
        probe_pctl_line(text, sizeof(text), c, &reply, hos);
        line("%s=%s", name, text);
        size_t n;
        for (size_t from = 0; (n = probe_pctl_hex(text, sizeof(text), c, &reply, from)) != 0; from += n)
            line("%s+%02X=%s", name, (unsigned)from, text);
    }
    pctl_ops_exit();
}

// T30's reads.
static void extras(void)
{
    u64 files = 0;
    s32 accounts = 0;
    s64 saves = 0;
    bool automatic = false;
    if (step("read:album")) {
        const Result rc = probe_read_album(&files);
        read_done(ProbeFact_Album, R_SUCCEEDED(rc), rc, NULL);
    }
    if (step("read:saves")) {
        const Result rc = probe_read_saves(&accounts, &saves);
        read_done(ProbeFact_Saves, R_SUCCEEDED(rc), rc, NULL);
    }
    if (step("read:clock")) {
        const Result rc = probe_read_clock(&automatic);
        read_done(ProbeFact_Clock, R_SUCCEEDED(rc), rc, NULL);
    }
}

// ---- the writes the request asks for ----

static char s_step[PROBE_PLUGIN_STEP_MAX];

static bool w_may_run(void *ctx, const char *phase)
{
    (void)ctx;
    char name[PROBE_PLUGIN_STEP_MAX];
    snprintf(name, sizeof(name), "w:%s", phase);
    return !probe_plugin_skips(&s_before, name);
}

static void w_step(void *ctx, const char *phase)
{
    (void)ctx;
    if (phase) {
        snprintf(s_step, sizeof(s_step), "w:%s", phase);
        line("trying=%s", s_step);
    } else {
        line("%s=back", s_step);
    }
}

static void w_log(void *ctx, bool warning, const char *text)
{
    (void)ctx;
    line("info:%s%s", warning ? "warn " : "", text);
}

static bool w_save(void *ctx, const ProbeBackup *b)
{
    (void)ctx;
    static char text[PROBE_BACKUP_MAX];
    const size_t n = probe_backup_format(b, text, sizeof(text));
    if (!n || b->newer) return false;
    const char *tmp = PROBE_BACKUP_PATH ".tmp";
    fsFsDeleteFile(&s_sd, tmp);
    FsFile f;
    if (R_FAILED(fsFsCreateFile(&s_sd, tmp, (s64)n, 0)) || R_FAILED(fsFsOpenFile(&s_sd, tmp, FsOpenMode_Write, &f))) return false;
    const Result rc = fsFileWrite(&f, 0, text, n, FsWriteOption_Flush);
    fsFileClose(&f);
    if (R_FAILED(rc)) return false;
    fsFsDeleteFile(&s_sd, PROBE_BACKUP_PATH);
    return R_SUCCEEDED(fsFsRenameFile(&s_sd, tmp, PROBE_BACKUP_PATH));
}

static size_t read_file(const char *path, char *text, size_t cap)
{
    FsFile f;
    u64 got = 0;
    if (R_FAILED(fsFsOpenFile(&s_sd, path, FsOpenMode_Read, &f))) return 0;
    if (R_FAILED(fsFileRead(&f, 0, text, cap, FsReadOption_None, &got))) got = 0;
    fsFileClose(&f);
    return (size_t)got;
}

static void writes(unsigned asked)
{
    if (!asked) return;
    static ProbeBackup backup;
    static char text[PROBE_BACKUP_MAX];
    size_t n = read_file(PROBE_BACKUP_PATH, text, sizeof(text));
    if (!n) n = read_file(PROBE_BACKUP_PATH ".tmp", text, sizeof(text));
    probe_backup_parse(n ? text : NULL, n, &backup);
    ProbeWriteOps ops = {.save = w_save, .may_run = w_may_run, .step = w_step, .log = w_log};
    probe_write_console(&ops);
    if (!probe_write_snapshot(&ops, &backup)) {
        line("info:no backup, nothing written");
        return;
    }
    for (int i = 0; i < ProbeWrite_Count; i++) {
        if (!(asked >> i & 1u)) continue;
        const ProbeWriteResult r = probe_write_run(&ops, &backup, (ProbeWriteId)i, probe_write_weekday());
        line("write:%s=%s", PROBE_WRITES[i].key, probe_written_name(r.outcome));
    }
}

// The last result is read for the steps it never came back from, then kept
// aside; false when there is no file to write to, or it is a newer probe's.
static bool open_result(void)
{
    static char text[PROBE_PLUGIN_FILE_MAX];
    u64 got = 0;
    FsFile old;
    if (R_SUCCEEDED(fsFsOpenFile(&s_sd, PROBE_PLUGIN_RESULT, FsOpenMode_Read, &old))) {
        if (R_FAILED(fsFileRead(&old, 0, text, sizeof(text), FsReadOption_None, &got))) got = 0;
        fsFileClose(&old);
    }
    probe_plugin_parse(text, (size_t)got, &s_before);
    if (s_before.newer) return false;
    if (got) {
        fsFsDeleteFile(&s_sd, PROBE_PLUGIN_PREVIOUS);
        fsFsRenameFile(&s_sd, PROBE_PLUGIN_RESULT, PROBE_PLUGIN_PREVIOUS);
    }
    fsFsDeleteFile(&s_sd, PROBE_PLUGIN_RESULT);
    if (R_FAILED(fsFsCreateFile(&s_sd, PROBE_PLUGIN_RESULT, 0, 0))) return false;
    return R_SUCCEEDED(fsFsOpenFile(&s_sd, PROBE_PLUGIN_RESULT, FsOpenMode_Write | FsOpenMode_Append, &s_file));
}

static void run(unsigned asked)
{
    line("schema=%d", PROBE_PLUGIN_SCHEMA);
    line("probe=%s", PROBE_VERSION);
    for (size_t i = 0; i < s_before.skip_count; i++) line("skip=%s", s_before.skipped[i]);
    if (s_before.present && !s_before.finished && s_before.crashed[0]) line("skip=%s", s_before.crashed);
    firmware();
    services();
    parental();
    timer();
    play_log();
    applications();
    contents();
    network();
    resources();
    running_application();
    extras();
    forced_parental();
    writes(asked);   // last: a fall here costs no read
    line("end=1");
}

static int plugin_main(void *ctx)
{
    (void)ctx;
    // No service: nothing to ask it, and it leaves as soon as the run is over.
    Handle ready = INVALID_HANDLE;
    if (R_FAILED(pluginRuntimeInitialize(&ready))) return 0;
    svcSignalEvent(ready);

    if (R_SUCCEEDED(fsInitialize())) {
        if (R_SUCCEEDED(fsOpenSdCardFileSystem(&s_sd))) {
            // Armed once, run once: a start that cannot remove the file does nothing.
            char request[128];
            const size_t n = read_file(PROBE_PLUGIN_ARM, request, sizeof(request));
            const unsigned asked = probe_plugin_arm_writes(request, n);
            if (R_SUCCEEDED(fsFsDeleteFile(&s_sd, PROBE_PLUGIN_ARM)) && open_result()) {
                run(asked);
                fsFileClose(&s_file);
            }
            fsFsClose(&s_sd);
        }
        fsExit();
    }

    pluginRuntimeExit();
    return 0;
}

// kaiHEN 1.0.0 gives a plugin's main thread 8 KiB: the run has a stack of its own.
int main(void)
{
    return pluginRunWithStack(plugin_main, NULL, 0);
}
