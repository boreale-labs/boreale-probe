// The console probe: a homebrew that asks the console what PlayGuard needs and
// writes the answers, as text, to the SD card (workbench#1048, plan
// plans/playguard/etude-switch2-2026-12-18.md, lot K3). It reads by default: it
// opens and closes sessions and calls read commands. The write trials, T31 to
// T39, are ticked one by one for one run (probe_write.h). Built twice from this file: for the
// Switch (libnx; also the control run on a Switch 1) and for the Switch 2
// (libounce, __SWITCH2__), see docs/guide.md.
//
// T26 (probe_gpu.c) draws a test scene with the apps' graphics library.
// The two HOME-button trials T20 and T21 drive the LED and block HOME for a few
// seconds, then undo it. T22 and T23 (probe_ldn.c) take the console off its Wi-Fi
// to measure a direct link with a second console, then give it back. Nothing else
// is more than a read;
// T28 (probe_netcheck.c) speaks on the network, only when ticked.
//
// Every line is written to the SD as it is made, so a freeze or a reboot
// leaves the log up to the call that did it: the last "begin" has no "end".
//
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <switch.h>
#ifdef __SWITCH2__
#include <kaihen.h>
#endif

#include "core/nacp.h"
#include "core/pctl_ops.h"
#include "probe_pctl.h"
#include "core/sys_platform.h"
#include "probe_apps.h"
#include "probe_gfx.h"
#include "probe_gpu.h"
#include "probe_ldn.h"
#include "probe_menu.h"
#include "probe_net.h"
#include "probe_netcheck.h"
#include "probe_sd.h"
#include "probe_plugin.h"
#include "probe_reads_nx.h"
#include "probe_rescue.h"
#include "probe_write_nx.h"
#include "probe_text.h"
#include "probe_update.h"
#include "probe_scene.h"
#include "probe_view.h"

#ifndef PROBE_VERSION
#define PROBE_VERSION "0.0.0"
#endif

#ifdef __SWITCH2__
#define PROBE_FLAVOR "switch2"
#else
#define PROBE_FLAVOR "switch1"
#endif

// The screen is a linear RGBA framebuffer drawn by probe_view (the display set-up
// follows Civ-Autoloader's Switch 2 updater, which runs on libounce; see
// probe/THIRD_PARTY_NOTICES.md). It has not been run by this probe on either
// console yet, so the first start leaves a mark (ui.state) and a start that
// froze before drawing a frame makes the next one run without the screen
// (probe_ui_wanted). The SD log and the report are the result either way.
#ifdef __SWITCH2__
#define PROBE_SCREEN_PROVEN false
#else
#define PROBE_SCREEN_PROVEN false
#endif

#define LOG_DIR      "/config/boreale/probe"
#define LOG_PATH     LOG_DIR "/probe-" PROBE_FLAVOR ".log"
#define LOG_PREVIOUS LOG_DIR "/probe-" PROBE_FLAVOR ".previous.log"
#define REPORT_PATH  LOG_DIR "/probe-" PROBE_FLAVOR ".report.txt"
#define CONF_PATH    LOG_DIR "/probe.conf"
#define STATE_PATH   LOG_DIR "/ui.state"
#define RUN_PATH     LOG_DIR "/probe.run"
#define SD_TEST_PATH LOG_DIR "/" PROBE_SD_NAME
#define REPORT_STAMPED LOG_DIR "/probe-" PROBE_FLAVOR "-%s.report.txt"

#define WATCH_SECONDS 45   // T13: how long the app is watched for focus and mode changes
#define REPORT_MAX    26000
#define EVENTS_SHOWN  24   // T3: the newest play-log entries listed
#define GAMES_SHOWN   12   // T14: installed applications listed

// ---- the SD log ----

typedef struct {
    FsFileSystem fs;
    FsFile       file;
    s64          size;
    bool         fs_open, file_open;
} SdLog;

static SdLog    s_sd;
static ProbeLog s_log;
static u64      s_t0;
static ProbeRun s_run;
static ProbeConf s_conf;
static ProbeFacts s_facts;      // what the trials of the last run measured
static bool       s_have_run;   // a run ended since the program started
static ProbePlugin s_plugin;   // what T24's plugin measured, when it ran
static bool        s_have_plugin;
static ProbeFacts  s_plugin_facts;
static ProbeHost  s_host;       // Atmosphère or kaiHEN: set at start, decides what is offered

// A reading a trial made, for what the apps could do (probe_apps.h).
static void fact(ProbeFactId id, bool ok, u32 rc, const char *note)
{
    s_facts.reads[id] = (ProbeRead){ok ? ProbeRead_Ok : ProbeRead_Failed, rc, note};
}

// The screen and the pad: s_screen is true while the text console is up.
static bool     s_screen;
static bool     s_window_lost;   // the display trial could not give the window back
static bool     s_have_pad;
static PadState s_pad;
static u64      s_last_draw_ms;
static bool     s_in_run;
static bool     s_skip;      // B pressed: the trial that waits for a person ends early
static bool     s_closing;   // the system asked the program to close

static u64 now_ms(void)
{
    return armTicksToNs(armGetSystemTick() - s_t0) / 1000000ULL;
}

// The log's clock: the local time of day when the run began, then the ticks, so
// it never jumps back during a run.
static u64 s_day_base;

static uint64_t day_ms(void)
{
    return (s_day_base + now_ms()) % 86400000ULL;
}

static void day_start(void)
{
    const time_t t = time(NULL);
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    localtime_r(&t, &tm);
    s_day_base = (u64)(tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec) * 1000ULL;
}

// ---- the display ----

typedef struct {
    Framebuffer fb;
    u32         width, height;
} Display;

typedef enum { Scene_Menu, Scene_Confirm, Scene_Run, Scene_Done, Scene_Apps, Scene_Text, Scene_Journal, Scene_Picker, Scene_Line, Scene_Reports, Scene_Compare, Scene_Share } Scene;

static Display s_display;
static const char *s_self;   // this .nro, from argv[0]
static Font    s_font;
static Font    s_title_font;   // Sora, then the console's face for what it lacks
static struct {
    Scene       scene;
    ProbeMask   mask;
    size_t      cursor;
    const char *notice;
    const char *text;    // Scene_Text: the last report, or the about page
    ProbeTab    tab;     // Scene_Text: the report or the about page
    size_t      first;   // its first visible line
    size_t      lines;
    float       focus;   // where the list's highlight stands, in rows
    size_t      cursor_report;
    const ProbeUpdateView *update;   // the update dialog over the screen
    int         picked;  // the first report chosen, -1 for none
    const ProbeShare *share;   // Scene_Share: the report as QR codes
    size_t      share_page;
} s_view;

// Two reports side by side (probe_compare.h).
static ProbeList   s_reports;
static ProbeDiff   s_diff;
static ProbeListed s_sides[2];   // the two compared, the older first

// The journal screen: a run's log read back from the card.
#define JOURNAL_BYTES (256u * 1024u)
static struct {
    ProbeJournal log;
    char         text[JOURNAL_BYTES + 1];
    int          previous;   // 0: the last run, 1: the one before
    size_t       first, cursor;
    int          column;     // the column row held, -1 for the lines
    const char  *pick_title;
    const char  *pick_options[PROBE_JOURNAL_MODULES + 1];
    size_t       pick_count, pick_cursor;
} s_journal;

static bool try_display(u32 width, u32 height)
{
    NWindow *window = nwindowGetDefault();
    if (R_FAILED(nwindowSetDimensions(window, width, height))) return false;
    memset(&s_display.fb, 0, sizeof(s_display.fb));
    // Two images: with one, the next framebufferBegin waits for a release that never comes.
    if (R_FAILED(framebufferCreate(&s_display.fb, window, width, height, PIXEL_FORMAT_RGBA_8888, 2))) return false;
    if (R_FAILED(framebufferMakeLinear(&s_display.fb))) {
        framebufferClose(&s_display.fb);
        return false;
    }
    s_display.width  = width;
    s_display.height = height;
    return true;
}

static bool start_display(void)
{
    s32 w = 0, h = 0;
    u32 width = 1920, height = 1080;
    if (R_SUCCEEDED(appletGetDefaultDisplayResolution(&w, &h)) && w > 0 && h > 0) {
        width  = (u32)w;
        height = (u32)h;
    }
    if (width > 2560 || height > 1440) {   // a 4K output: 1080p, scaled by the compositor
        width  = 1920;
        height = 1080;
    }
    if (try_display(width, height)) return true;
    if ((width != 1920 || height != 1080) && try_display(1920, 1080)) return true;
    return (width != 1280 || height != 720) ? try_display(1280, 720) : false;
}

static bool start_font(void)
{
    if (R_FAILED(plInitialize(PlServiceType_User))) return false;
    memset(&s_font, 0, sizeof(s_font));
    PlFontData data;
    memset(&data, 0, sizeof(data));
    if (R_SUCCEEDED(plGetSharedFontByType(&data, PlSharedFontType_Standard)) && data.address && data.size)
        font_add_face(&s_font, data.address, data.size);
    if (!s_font.face_count) {
        plExit();
        return false;
    }
    size_t size = 0;
    const void *display = probe_scene_font(&size);
    memset(&s_title_font, 0, sizeof(s_title_font));
    font_add_face(&s_title_font, display, size);
    if (data.address && data.size) font_add_face(&s_title_font, data.address, data.size);
    probe_view_display_font(&s_title_font);
    return true;
}

static ProbeRunState s_state;   // see state_save()

static size_t s_apps_scroll;   // the Apps tab's first row

static void present(bool finished)
{
    if (!s_screen) return;
    u32 stride = 0;
    u32 *pixels = (u32 *)framebufferBegin(&s_display.fb, &stride);
    if (!pixels) return;
    Canvas canvas = {pixels, (int)s_display.width, (int)s_display.height, (int)(stride / sizeof(u32))};
    switch (s_view.scene) {
    case Scene_Text:
        s_view.lines = probe_view_text(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, s_view.tab, s_view.text, s_view.first);
        break;
    case Scene_Reports:
        probe_view_reports(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, &s_reports, s_view.cursor_report, s_view.picked);
        break;
    case Scene_Compare:
        s_view.lines = probe_view_compare(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, &s_diff, &s_sides[0], &s_sides[1], s_view.first);
        break;
    case Scene_Apps:
        probe_view_apps(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, s_have_run ? &s_facts : NULL,
                        s_have_run && s_have_plugin ? &s_plugin_facts : NULL, s_apps_scroll);
        break;
    case Scene_Journal:
    case Scene_Picker:
    case Scene_Line:
        probe_view_journal(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, &s_journal.log, s_journal.previous ? "The one before" : "Last run",
                           s_journal.first, s_journal.cursor, s_journal.column);
        if (s_view.scene == Scene_Picker)
            probe_view_picker(&canvas, &s_font, s_journal.pick_title, s_journal.pick_options, s_journal.pick_count, s_journal.pick_cursor);
        if (s_view.scene == Scene_Line && s_journal.cursor < s_journal.log.shown_count)
            probe_view_line(&canvas, &s_font, &s_journal.log.lines[s_journal.log.shown[s_journal.cursor]]);
        break;
    case Scene_Share:
        probe_view_share(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, s_view.share, s_view.share_page);
        break;
    case Scene_Menu:
    case Scene_Confirm:
        probe_view_menu(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, s_host, s_view.mask, s_state.crashed, s_view.cursor, s_view.focus, s_view.notice);
        if (s_view.scene == Scene_Confirm) probe_view_confirm(&canvas, &s_font, s_view.cursor);
        break;
    default:
        probe_view_run(&canvas, &s_font, PROBE_FLAVOR, PROBE_VERSION, &s_run, finished);
        break;
    }
    if (s_view.update) probe_view_update(&canvas, &s_font, s_view.update);
    framebufferEnd(&s_display.fb);
}

// The screen again after the display trial: the framebuffer it had, on the free window.
static bool start_screen_again(void) { return try_display(s_display.width, s_display.height); }

static void draw_run(bool finished)
{
    if (!s_screen) return;
    s_view.scene = finished ? Scene_Done : Scene_Run;
    present(finished);
    s_last_draw_ms = now_ms();
}

static void sd_write(void *ctx, const char *text, size_t len)
{
    SdLog *sd = (SdLog *)ctx;
    if (sd->file_open) {
        const s64 end = sd->size + (s64)len;
        if (R_SUCCEEDED(fsFileSetSize(&sd->file, (u64)end)) &&
            R_SUCCEEDED(fsFileWrite(&sd->file, sd->size, text, len, FsWriteOption_Flush)))
            sd->size = end;
    }
    if (s_in_run) {
        probe_run_tail(&s_run, text, len);
        if (now_ms() - s_last_draw_ms >= 120) draw_run(false);   // the screen follows, without taking a frame per line
    }
}

// The SD card, mounted once: the log, the report, the selection and the screen's
// state file live in LOG_DIR.
static void sd_mount(void)
{
    if (R_FAILED(fsOpenSdCardFileSystem(&s_sd.fs))) return;
    s_sd.fs_open = true;
    fsFsCreateDirectory(&s_sd.fs, "/config");
    fsFsCreateDirectory(&s_sd.fs, "/config/boreale");
    fsFsCreateDirectory(&s_sd.fs, LOG_DIR);
}

// A new log for a run: the one before is kept as .previous.
static void sd_log_open(void)
{
    if (!s_sd.fs_open) return;
    s_sd.size = 0;
    fsFsDeleteFile(&s_sd.fs, LOG_PREVIOUS);
    fsFsRenameFile(&s_sd.fs, LOG_PATH, LOG_PREVIOUS);   // the run before, if any
    fsFsDeleteFile(&s_sd.fs, LOG_PATH);
    if (R_FAILED(fsFsCreateFile(&s_sd.fs, LOG_PATH, 0, 0))) return;
    if (R_SUCCEEDED(fsFsOpenFile(&s_sd.fs, LOG_PATH, FsOpenMode_Write, &s_sd.file))) s_sd.file_open = true;
}

static void sd_log_close(void)
{
    if (s_sd.file_open) fsFileClose(&s_sd.file);
    s_sd.file_open = false;
}

static void sd_unmount(void)
{
    sd_log_close();
    if (s_sd.fs_open) fsFsClose(&s_sd.fs);
    s_sd.fs_open = false;
}

// A small text file, whole: the bytes read (the buffer is always a C string).
static size_t sd_read_text(const char *path, char *buf, size_t cap)
{
    buf[0] = '\0';
    if (!s_sd.fs_open || cap < 2) return 0;
    FsFile f;
    if (R_FAILED(fsFsOpenFile(&s_sd.fs, path, FsOpenMode_Read, &f))) return 0;
    u64 got = 0;
    const Result rc = fsFileRead(&f, 0, buf, cap - 1, FsReadOption_None, &got);
    fsFileClose(&f);
    if (R_FAILED(rc)) got = 0;
    buf[got] = '\0';
    return (size_t)got;
}

// A small text file, replaced whole: written beside it first, then renamed over
// it, so a freeze or a power cut leaves the old file or the new one, never none.
static bool sd_write_text(const char *path, const char *text, size_t len)
{
    if (!s_sd.fs_open) return false;
    char tmp[96];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    fsFsDeleteFile(&s_sd.fs, tmp);
    if (R_FAILED(fsFsCreateFile(&s_sd.fs, tmp, (s64)len, 0))) return false;
    FsFile f;
    if (R_FAILED(fsFsOpenFile(&s_sd.fs, tmp, FsOpenMode_Write, &f))) return false;
    const Result rc = fsFileWrite(&f, 0, text, len, FsWriteOption_Flush);
    fsFileClose(&f);
    if (R_FAILED(rc)) {
        fsFsDeleteFile(&s_sd.fs, tmp);
        return false;
    }
    fsFsDeleteFile(&s_sd.fs, path);
    return R_SUCCEEDED(fsFsRenameFile(&s_sd.fs, tmp, path));
}

// Where the run is, kept on the SD before each trial (and each step of one) so a
// start after a freeze or a crash knows which call did not come back
// (probe_menu.h, "a run that did not come back"). A failed write is not an error
// of the trial: the run goes on without the safety net.
static void state_save(void)
{
    if (!s_state.may_write) return;
    char text[640];
    const size_t n = probe_state_format(&s_state, text, sizeof(text));
    if (n) sd_write_text(RUN_PATH, text, n);
}

static void state_step(const char *step)
{
    snprintf(s_state.step, sizeof(s_state.step), "%s", step ? step : "");
    state_save();
}

// The previous run, read at start. Returns the trial it fell in (or
// PROBE_TEST_COUNT), `step` the step.
static size_t state_load(char *step)
{
    char text[640];
    const size_t n = sd_read_text(RUN_PATH, text, sizeof(text));
    probe_state_parse(&s_state, n ? text : NULL, n);
    const size_t fell = probe_state_recover(&s_state, step);
    if (fell < PROBE_TEST_COUNT) state_save();   // the fall is kept until ticked again
    return fell;
}

static const char *entry_kind(const char *path);

// Atmosphère or kaiHEN, by boreale-kit's rule. The Switch 2 build only runs
// under kaiHEN; the /kaihen folder tells a Switch 1 build run there.
static ProbeHost probe_host(void)
{
#ifdef __SWITCH2__
    const bool marker = true;
#else
    const bool marker = strcmp(entry_kind("/kaihen"), "dir") == 0;
#endif
    const SysPlatformFacts f = {.is_atmosphere = hosversionIsAtmosphere(), .kaihen_marker = marker};
    switch (sys_platform_classify(&f)) {
    case SysPlatform_Atmosphere: return ProbeHost_Atmosphere;
    case SysPlatform_KaiHen:     return ProbeHost_KaiHen;
    default:                     return ProbeHost_Unknown;
    }
}

// What the console was when the run began, as "key=value" lines: for the head of
// the report and the log. Everything here is read, nothing is asked of a service.
static char s_context[520];

#ifdef __SWITCH2__
// The kaiHEN that runs: its HEN protocol, and what that and the card's
// system.json say of it (boreale-link's rule, CONSOLE_KAIHEN_MIN).
typedef struct {
    uint32_t      protocol;   // 0: HEN could not be asked
    ConsoleKaihen support;
    char          version[32];
} HenRunning;

static HenRunning hen_read(void)
{
    HenRunning out = {0};
    Service ro, hen;
    if (R_SUCCEEDED(kaihenGetRoSession(&ro))) {
        if (R_SUCCEEDED(kaihenOpenHomebrewSession(&ro, &hen))) {
            HenStatus status;
            memset(&status, 0, sizeof(status));
            if (R_SUCCEEDED(henGetStatus(&hen, &status))) out.protocol = status.protocol_version;
            serviceClose(&hen);
        }
        serviceClose(&ro);
    }
    char json[512];
    const size_t got = sd_read_text("/kaihen/system.json", json, sizeof(json));
    if (!console_kaihen_version(json, got, out.version)) out.version[0] = '\0';
    out.support = console_kaihen_support(out.protocol, out.version);
    return out;
}
#endif

static void build_context(void)
{
    char stamp[24];
    probe_report_stamp((long long)time(NULL), stamp, sizeof(stamp));
    const u32 hos = hosversionGet();
    size_t n = (size_t)snprintf(s_context, sizeof(s_context), "utc=%s\nhos=%u.%u.%u mode=%s\n", stamp, (unsigned)HOSVER_MAJOR(hos),
                                (unsigned)HOSVER_MINOR(hos), (unsigned)HOSVER_MICRO(hos),
                                appletGetOperationMode() == AppletOperationMode_Handheld ? "handheld" : "docked");
    if (n >= sizeof(s_context)) n = sizeof(s_context) - 1;
    // kaiHEN's own description of the build, when the card has it (the file's format is
    // not ours: it is shown as it is, on one line).
    char json[200];
    const size_t got = s_host == ProbeHost_KaiHen ? sd_read_text("/kaihen/system.json", json, sizeof(json)) : 0;
    if (got) {
        for (size_t i = 0; i < got; i++)
            if (json[i] == '\n' || json[i] == '\r' || json[i] == '\t') json[i] = ' ';
        snprintf(s_context + n, sizeof(s_context) - n, "kaihen/system.json=%s\n", json);
    }
#ifdef __SWITCH2__
    const HenRunning hen = hen_read();
    n = strlen(s_context);
    if (hen.protocol) snprintf(s_context + n, sizeof(s_context) - n, "kaihen.protocol=%u\n", (unsigned)hen.protocol);
#endif
}

// The files of the log folder that are stamped reports, beyond the newest PROBE_REPORTS_KEEP.
static void prune_reports(void)
{
    if (!s_sd.fs_open) return;
    FsDir dir;
    if (R_FAILED(fsFsOpenDirectory(&s_sd.fs, LOG_DIR, FsDirOpenMode_ReadFiles, &dir))) return;
    static char names[64][PROBE_REPORT_NAME_MAX];
    size_t count = 0;
    for (;;) {
        static FsDirectoryEntry entries[16];
        s64 got = 0;
        if (R_FAILED(fsDirRead(&dir, &got, 16, entries)) || got <= 0) break;
        for (s64 i = 0; i < got && count < 64; i++)
            if (strlen(entries[i].name) < PROBE_REPORT_NAME_MAX) snprintf(names[count++], PROBE_REPORT_NAME_MAX, "%s", entries[i].name);
    }
    fsDirClose(&dir);
    size_t stale[64];
    const size_t n = probe_report_stale((const char (*)[PROBE_REPORT_NAME_MAX])names, count, PROBE_FLAVOR, PROBE_REPORTS_KEEP, stale);
    for (size_t i = 0; i < n; i++) {
        char path[160];
        snprintf(path, sizeof(path), LOG_DIR "/%s", names[stale[i]]);
        fsFsDeleteFile(&s_sd.fs, path);
    }
}

// The verdict a trial states for the screen and the report ("GO", "BLOCKED").
static void result(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void result(const char *fmt, ...)
{
    char buf[PROBE_RESULT_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    probe_run_result(&s_run, s_run.current, "%s", buf);
}

// B on the pad ends the wait of a trial that waits for a person (T13, T20 to T23).
static bool skip_requested(void)
{
    if (s_have_pad && !s_skip) {
        padUpdate(&s_pad);
        if (padGetButtonsDown(&s_pad) & HidNpadButton_B) s_skip = true;
    }
    return s_skip;
}

// ---- helpers ----

static const char *rc_str(Result rc, char *buf, size_t size)
{
    probe_rc_text(rc, buf, size);
    return buf;
}

#define RC(rc) rc_str((rc), (char[48]){0}, 48)

static void t_begin(const char *id, const char *what)
{
    probe_log(&s_log, "begin %s %s", id, what);
}

static void t_end(const char *id)
{
    probe_log(&s_log, "end %s", id);
}

static const char *entry_kind(const char *path)
{
    if (!s_sd.fs_open) return "no-sd";
    FsDirEntryType type;
    if (R_FAILED(fsFsGetEntryType(&s_sd.fs, path, &type))) return "absent";
    return type == FsDirEntryType_Dir ? "dir" : "file";
}

// ---- the tests ----

// What this run is, and the signals the kit could tell kaiHEN from Atmosphère by.
static void t0_context(void)
{
    t_begin("T0", "context");
    probe_log(&s_log, "probe=%s flavor=%s", PROBE_VERSION, PROBE_FLAVOR);
#ifdef __SWITCH2__
    probe_log(&s_log, "build: __SWITCH2__ (libounce)");
#else
    probe_log(&s_log, "build: libnx");
#endif
    const u32 hos = hosversionGet();
    probe_log(&s_log, "hos=%u.%u.%u host=%s", (unsigned)HOSVER_MAJOR(hos), (unsigned)HOSVER_MINOR(hos),
              (unsigned)HOSVER_MICRO(hos),
              s_host == ProbeHost_KaiHen ? "kaihen" : s_host == ProbeHost_Atmosphere ? "atmosphere" : "unknown");

    Result rc = setsysInitialize();
    if (R_SUCCEEDED(rc)) {
        SetSysFirmwareVersion fw;
        rc = setsysGetFirmwareVersion(&fw);
        if (R_SUCCEEDED(rc)) {
            probe_log(&s_log, "firmware=%s", fw.display_version);
            // Also in the report's head: hos= there is what the loader said.
            const size_t used = strlen(s_context);
            snprintf(s_context + used, sizeof(s_context) - used, "%sfirmware=%s\n", used && s_context[used - 1] != '\n' ? "\n" : "",
                     fw.display_version);
            // An NRO on the Switch 2 is told 20.0.0 by its loader while set:sys says 23.0.1
            // (seen 2026-12-21), and every service command is gated on that number: the
            // play timer read was skipped as "firmware below 21.0.0". Trust set:sys, like the agent.
            const u32 real = MAKEHOSVERSION(fw.major, fw.minor, fw.micro);
            if (real > (hos & ~BIT(31))) {
                hosversionSet(real | (hos & BIT(31)));
                probe_logl(&s_log, ProbeLevel_Warning, "hos=%u.%u.%u from the loader is below set:sys %u.%u.%u: using set:sys for every gate",
                           (unsigned)HOSVER_MAJOR(hos), (unsigned)HOSVER_MINOR(hos), (unsigned)HOSVER_MICRO(hos),
                           (unsigned)fw.major, (unsigned)fw.minor, (unsigned)fw.micro);
            }
        } else probe_log(&s_log, "firmware rc=%s", RC(rc));
        SetSysProductModel model = (SetSysProductModel)0;
        rc = setsysGetProductModel(&model);
        probe_log(&s_log, "product_model rc=%s value=%d", RC(rc), (int)model);
        setsysExit();
    } else {
        probe_log(&s_log, "set:sys rc=%s", RC(rc));
    }

    // The same lines as the head of the report.
    for (const char *p = s_context; *p;) {
        const char *end = strchr(p, '\n');
        const size_t len = end ? (size_t)(end - p) : strlen(p);
        probe_log(&s_log, "context: %.*s", (int)len, p);
        p += len + (end ? 1 : 0);
    }
    probe_log(&s_log, "tick_freq=%llu", (unsigned long long)armGetSystemTickFreq());
    if (s_host == ProbeHost_KaiHen)
        probe_log(&s_log, "sd: /kaihen=%s /kaihen/plugins=%s /switch=%s", entry_kind("/kaihen"), entry_kind("/kaihen/plugins"),
                  entry_kind("/switch"));
    else
        probe_log(&s_log, "sd: /atmosphere=%s /switch=%s /bootloader=%s", entry_kind("/atmosphere"), entry_kind("/switch"),
                  entry_kind("/bootloader"));

    // T11: how the program was started. A Switch 1 NRO run from a Switch 1 title shows
    // here that it has its own loader environment and process.
    probe_log(&s_log, "env: nso=%d has_heap=%d own_process=0x%08X", envIsNso() ? 1 : 0, envHasHeapOverride() ? 1 : 0,
              (unsigned)envGetOwnProcessHandle());
    const char *next = envHasNextLoad() ? "yes" : "no";
    probe_log(&s_log, "env: next_load_path=%s", next);

#ifdef __SWITCH2__
    // kaiHEN's own session, the signal that can replace the folder heuristic of
    // core/sys_platform (workbench#1048).
    Service ro;
    rc = kaihenGetRoSession(&ro);
    probe_log(&s_log, "kaihen: ldr:ro override rc=%s", RC(rc));
    if (R_SUCCEEDED(rc)) {
        Service hen;
        rc = kaihenOpenHomebrewSession(&ro, &hen);
        probe_log(&s_log, "kaihen: homebrew session rc=%s", RC(rc));
        if (R_SUCCEEDED(rc)) {
            HenStatus status;
            memset(&status, 0, sizeof(status));
            rc = henGetStatus(&hen, &status);
            probe_log(&s_log, "kaihen: status rc=%s protocol=%u init_rc=%s", RC(rc), (unsigned)status.protocol_version,
                      RC(status.initialization_result));
            // What HEN says about LayeredFS and about the last game it saw start. An older HEN
            // does not know these commands: the result code is the answer.
            HenLayeredFsStatus lf;
            memset(&lf, 0, sizeof(lf));
            rc = henGetLayeredFsStatus(&hen, &lf);
            probe_log(&s_log, "kaihen: layeredfs rc=%s phase=%d result=%s aux=0x%llx", RC(rc), (int)lf.phase, RC(lf.result),
                      (unsigned long long)lf.failure_step);
            HenApplicationLaunchStatus ls;
            memset(&ls, 0, sizeof(ls));
            rc = henGetApplicationLaunchStatus(&hen, &ls);
            probe_log(&s_log, "kaihen: launch rc=%s hook=%s resume=%s observed=%u resumed=%u", RC(rc), RC(ls.hook_result),
                      RC(ls.resume_result), (unsigned)ls.observed_count, (unsigned)ls.resumed_count);
            probe_log(&s_log, "kaihen: launch overlay stage=%u result=%s files=%u published=%u route=%u", (unsigned)ls.overlay_stage,
                      RC(ls.overlay_result), (unsigned)ls.overlay_files, (unsigned)ls.overlay_published, (unsigned)ls.overlay_route);
            serviceClose(&hen);
        }
    }
    const HenRunning running = hen_read();
    const char *old = probe_hen_why(running.support);
    probe_logl(&s_log, old ? ProbeLevel_Warning : ProbeLevel_Info, "kaihen: card version \"%s\" fork=%s protocol=%u: %s",
               running.version, console_kaihen_fork(false, running.version), (unsigned)running.protocol,
               old ? old : running.support == ConsoleKaihen_Ok ? "supported" : "unknown");
#endif
    t_end("T0");
}

// T1: which services a session opens on. Opened and closed, nothing sent.
static ProbeService s_services[64];
static size_t       s_service_count;

static void t1_services(void)
{
    t_begin("T1", "services (open, close)");
    size_t n = 0;
    for (size_t i = 0; i < PROBE_SERVICE_COUNT && n < 64; i++) {
        if (!probe_service_applies(PROBE_SERVICE_NAMES[i], s_host)) continue;
        ProbeService *s = &s_services[n++];
        s->name  = PROBE_SERVICE_NAMES[i];
        s->tried = false;   // a service skipped this run is not the answer of the one before
        s->rc    = 0;
        if (probe_state_step_crashed(&s_state, "T1", s->name)) {
            // It took the program down last time: not asked again.
            probe_logl(&s_log, ProbeLevel_Warning, "T1 %-9s skipped: it did not come back last run", s->name);
            continue;
        }
        s->tried = true;
        probe_log(&s_log, "T1 trying %s", s->name);
        state_step(s->name);
        Service srv;
        s->rc = smGetService(&srv, s->name);
        if (R_SUCCEEDED(s->rc)) serviceClose(&srv);
        state_step(NULL);
        const char *hint = probe_sm_hint(s->rc);
        probe_log(&s_log, "T1 %-9s rc=%s%s%s", s->name, RC(s->rc), hint ? " " : "", hint ? hint : "");
    }
    s_service_count = n;
    ProbeVerdict v;
    probe_verdict(s_services, n, &v);
    probe_log(&s_log, "T1 verdict=%s opened=%u refused=%u pctl=%d pdm=%d ns=%d", probe_verdict_name(v.kind), v.opened,
              v.refused, v.pctl ? 1 : 0, v.pdm ? 1 : 0, v.ns ? 1 : 0);
    result("%s (%u opened, %u refused)", probe_verdict_name(v.kind), v.opened, v.refused);
    t_end("T1");
}

// T2: the parental controls' read commands, raw (pctl_dump), then the status.
static char s_report[24 * 1024];

static void t2_pctl_reads(void)
{
    t_begin("T2", "pctl read commands (pctl_dump)");
    s_report[0] = '\0';
    pctl_dump(s_report, sizeof(s_report));
    probe_log_block(&s_log, "pctl", s_report);
    PctlStatus st;
    memset(&st, 0, sizeof(st));
    pctl_status_fetch(&st);
    probe_log(&s_log, "T2 status session=%s safety_level=%d/%u pin_len=%d/%u restriction=%d/%d temp_unlocked=%d/%d pairing=%d/%d",
              RC(st.session_rc), st.safety_level_ok, (unsigned)st.safety_level, st.pin_length_ok, (unsigned)st.pin_length,
              st.restriction_enabled_ok, st.restriction_enabled, st.temp_unlocked_ok, st.temp_unlocked,
              st.pairing_active_ok, st.pairing_active);
    const bool answered = R_SUCCEEDED(st.session_rc) && (st.safety_level_ok || st.restriction_enabled_ok);
    fact(ProbeFact_PctlRead, answered, st.session_rc, !answered && R_SUCCEEDED(st.session_rc) ? "no command answered" : NULL);
    t_end("T2");
}

// T27: every read of probe_pctl.h, sent as it is, whatever firmware it is
// documented for. Each one has its own session and is written down before it is
// sent: the one that takes the program down is not sent again.
static void t27_pctl_forced(void)
{
    t_begin("T27", "pctl reads, forced (probe_pctl)");
    const uint32_t hos = hosversionGet();
    unsigned answered = 0, refused = 0, outside = 0;
    for (size_t i = 0; i < PROBE_PCTL_COUNT && !s_closing; i++) {
        const ProbePctlCmd *c = &PROBE_PCTL_CMDS[i];
        if (probe_state_step_crashed(&s_state, "T27", c->step)) {
            probe_logl(&s_log, ProbeLevel_Warning, "T27 %s skipped: it did not come back once", c->step);
            continue;
        }
        const Result rc = pctl_ops_reinit();
        if (R_FAILED(rc)) {
            probe_logl(&s_log, ProbeLevel_Warning, "T27 no pctl session: rc=%s", RC(rc));
            break;
        }
        probe_log(&s_log, "T27 trying %s", c->step);
        state_step(c->step);
        static ProbePctlReply reply;
        probe_pctl_send(c, &reply);
        state_step(NULL);
        char line[200];
        probe_pctl_line(line, sizeof(line), c, &reply, hos);
        probe_logl(&s_log, reply.rc ? ProbeLevel_Warning : ProbeLevel_Info, "T27 %s", line);
        size_t n;
        for (size_t from = 0; (n = probe_pctl_hex(line, sizeof(line), c, &reply, from)) != 0; from += n)
            probe_log(&s_log, "T27 %s +%02X: %s", c->step, (unsigned)from, line);
        if (reply.rc) refused++;
        else {
            answered++;
            if (probe_pctl_outside(c, hos)) outside++;
        }
    }
    pctl_ops_exit();
    result("%u answered (%u off-version), %u refused", answered, outside, refused);
    t_end("T27");
}

// T4: the play timer as the Parental Controls app set it: set a limit there before the run.
static void t4_play_timer(void)
{
    t_begin("T4", "play timer (read)");
    PtState pt;
    memset(&pt, 0, sizeof(pt));
    pctl_play_timer_query(&pt);
    probe_log(&s_log, "T4 session=%d/%s fw_supported=%d valid=%d/%s enabled=%d/%d restricted=%d/%d unlocked=%d/%d",
              pt.session_valid, RC(pt.session_rc), pt.fw_supported, pt.valid, RC(pt.config_rc), pt.enabled_valid, pt.enabled,
              pt.restricted_valid, pt.restricted, pt.temporary_unlocked_valid, pt.temporary_unlocked);
    probe_log(&s_log, "T4 days_min=%u,%u,%u,%u,%u,%u,%u alarm_only=%d", (unsigned)pt.day_min[0], (unsigned)pt.day_min[1],
              (unsigned)pt.day_min[2], (unsigned)pt.day_min[3], (unsigned)pt.day_min[4], (unsigned)pt.day_min[5],
              (unsigned)pt.day_min[6], pt.alarm_only);
    probe_log(&s_log, "T4 remaining_ns=%lld valid=%d/%s", (long long)pt.remaining_ns, pt.remaining_valid, RC(pt.remaining_rc));
    PtSample sample;
    memset(&sample, 0, sizeof(sample));
    pctl_play_timer_sample(&sample);
    probe_log(&s_log, "T4 sample unlocked=%s enabled=%s restricted=%s block=%s remaining_ns=%lld spent_ns=%llu extra_ns=%llu",
              RC(sample.unlocked_rc), RC(sample.enabled_rc), RC(sample.restricted_rc), RC(sample.block_rc),
              (long long)sample.remaining_ns, (unsigned long long)sample.spent_ns, (unsigned long long)sample.extra_ns);
    if (!pt.session_valid) fact(ProbeFact_PlayTimer, false, pt.session_rc, NULL);
    else if (!pt.fw_supported) fact(ProbeFact_PlayTimer, false, 0, "firmware older than 21.0.0");
    else fact(ProbeFact_PlayTimer, pt.valid && pt.remaining_valid, pt.valid ? pt.remaining_rc : pt.config_rc, NULL);
    t_end("T4");
}

// T3: the play log (pdm:qry), as raw as the types allow. Account events are
// counted, never listed.
static PdmPlayEvent s_events[EVENTS_SHOWN];

static void t3_play_log(void)
{
    t_begin("T3", "play log (pdm:qry)");
    Result rc = pdmqryInitialize();
    probe_log(&s_log, "T3 pdmqryInitialize rc=%s", RC(rc));
    if (R_SUCCEEDED(rc)) {
        s32 total = 0, start = 0, last = 0;
        rc = pdmqryGetAvailablePlayEventRange(&total, &start, &last);
        probe_log(&s_log, "T3 range rc=%s total=%d start=%d end=%d", RC(rc), (int)total, (int)start, (int)last);
        if (R_SUCCEEDED(rc) && total > 0) {
            const s32 n = total < EVENTS_SHOWN ? total : EVENTS_SHOWN;
            s32 got = 0;
            rc = pdmqryQueryPlayEvent(start + total - n, s_events, n, &got);
            probe_log(&s_log, "T3 query newest %d rc=%s got=%d", (int)n, RC(rc), (int)got);
            for (s32 i = 0; R_SUCCEEDED(rc) && i < got && i < n; i++) {
                const PdmPlayEvent *e = &s_events[i];
                if (e->play_event_type == PdmPlayEventType_Applet) {
                    probe_log(&s_log, "T3 [%2d] applet id=%u type=%u policy=%u program=%08X%08X user_ts=%llu steady_ts=%llu", (int)i,
                              (unsigned)e->event_data.applet.applet_id, (unsigned)e->event_data.applet.event_type,
                              (unsigned)e->event_data.applet.log_policy, (unsigned)e->event_data.applet.program_id[0],
                              (unsigned)e->event_data.applet.program_id[1], (unsigned long long)e->timestamp_user,
                              (unsigned long long)e->timestamp_steady);
                } else {
                    probe_log(&s_log, "T3 [%2d] event_type=%u user_ts=%llu steady_ts=%llu", (int)i, (unsigned)e->play_event_type,
                              (unsigned long long)e->timestamp_user, (unsigned long long)e->timestamp_steady);
                }
            }
        }
        fact(ProbeFact_PlayLog, R_SUCCEEDED(rc), rc, NULL);
        pdmqryExit();
    } else {
        fact(ProbeFact_PlayLog, false, rc, NULL);
    }
    t_end("T3");
}

// T14: the installed applications (ns) and their control data, to see what a
// Switch 2 title (a 04... id) shows in the record and the NACP.
static NsApplicationRecord  s_records[GAMES_SHOWN];
static NsApplicationControlData s_control;

static void t14_applications(void)
{
    t_begin("T14", "installed applications (ns:am2) and NACP");
    Result rc = nsInitialize();
    probe_log(&s_log, "T14 nsInitialize rc=%s", RC(rc));
    if (R_SUCCEEDED(rc)) {
        s32 got = 0;
        rc = nsListApplicationRecord(s_records, GAMES_SHOWN, 0, &got);
        probe_log(&s_log, "T14 nsListApplicationRecord rc=%s got=%d", RC(rc), (int)got);
        fact(ProbeFact_AppList, R_SUCCEEDED(rc), rc, NULL);
        u32 lang_index = 0;
        nacp_console_language(&lang_index);
        for (s32 i = 0; R_SUCCEEDED(rc) && i < got && i < GAMES_SHOWN; i++) {
            const u64 id = s_records[i].application_id;
            u64 size = 0;
            const bool ok = nacp_read_control(id, &s_control, false, &size);
            char name[0x40] = "";
            if (ok) nacp_name(&s_control.nacp, sizeof(s_control.nacp), lang_index, name, sizeof(name));
            probe_log(&s_log, "T14 [%2d] id=%016llX class=%02X control=%d size=%llu name=\"%s\" version=\"%s\" attr=0x%X lang=0x%X parental=0x%X",
                      (int)i, (unsigned long long)id, (unsigned)(id >> 56), ok ? 1 : 0, (unsigned long long)size, name,
                      ok ? s_control.nacp.display_version : "", ok ? (unsigned)s_control.nacp.attribute_flag : 0u,
                      ok ? (unsigned)s_control.nacp.supported_language_flag : 0u,
                      ok ? (unsigned)s_control.nacp.parental_control_flag : 0u);
        }
        nsExit();
    } else {
        fact(ProbeFact_AppList, false, rc, NULL);
    }
    t_end("T14");
}

// The heap left: blocks taken until malloc refuses, then all freed. No page is
// written, the heap being mapped whole at start.
static int free_heap_mib(void)
{
    static void *held[256];
    size_t n = 0, total = 0;
    for (size_t mib = 256; mib; mib /= 2)
        while (n < sizeof(held) / sizeof(held[0]) && (held[n] = malloc(mib << 20)) != NULL) {
            n++;
            total += mib;
        }
    while (n) free(held[--n]);
    return (int)total;
}

// T12: the cores and priorities the program runs with, the memory the system
// gives it, and the biggest block it can allocate. An NRO's, as the baseline of
// a plugin's (which is measured by the plugin lot, not here).
static void t12_resources(void)
{
    t_begin("T12", "cores, priorities, memory");
    u64 v = 0;
    Result rc = svcGetInfo(&v, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    probe_log(&s_log, "T12 core_mask rc=%s value=0x%llX", RC(rc), (unsigned long long)v);
    rc = svcGetInfo(&v, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    probe_log(&s_log, "T12 priority_mask rc=%s value=0x%llX", RC(rc), (unsigned long long)v);
    rc = svcGetInfo(&v, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    probe_log(&s_log, "T12 total_memory rc=%s bytes=%llu", RC(rc), (unsigned long long)v);
    rc = svcGetInfo(&v, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    probe_log(&s_log, "T12 used_memory rc=%s bytes=%llu", RC(rc), (unsigned long long)v);
    s32 prio = 0, core = 0;
    u64 affinity = 0;
    rc = svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    probe_log(&s_log, "T12 thread_priority rc=%s value=%d", RC(rc), (int)prio);
    rc = svcGetThreadCoreMask(&core, &affinity, CUR_THREAD_HANDLE);
    probe_log(&s_log, "T12 thread_core rc=%s core=%d affinity=0x%llX current_core=%d", RC(rc), (int)core,
              (unsigned long long)affinity, (int)svcGetCurrentProcessorNumber());
    size_t largest = 0;
    for (size_t mib = 1; mib <= 256; mib *= 2) {
        void *p = malloc(mib << 20);
        if (!p) break;
        free(p);
        largest = mib;
    }
    probe_log(&s_log, "T12 largest_malloc_mib=%u (power of two, up to 256)", (unsigned)largest);
    s_facts.free_mib = free_heap_mib();
    probe_log(&s_log, "T12 heap_free_mib=%d launch=%s heap_override=%d", s_facts.free_mib, probe_launch_name(s_facts.launch),
              envHasHeapOverride() ? 1 : 0);
    result("%d MiB free, %s", s_facts.free_mib, s_facts.launch == ProbeLaunch_Album ? "album" : s_facts.launch == ProbeLaunch_Game ? "over a game" : "?");
    t_end("T12");
}

// ---- T25: the two readings Pulka's installs and checks need ----

// A step that took the program down last time is not tried again in the same
// selection; true when it may run.
static bool step_may_run(const char *test, const char *step)
{
    if (!probe_state_step_crashed(&s_state, test, step)) return true;
    probe_logl(&s_log, ProbeLevel_Warning, "%s %s skipped: it did not come back last run", test, step);
    return false;
}

// The content storage and database of one memory: free room, how many titles'
// records, and 16 bytes of one content file. Nothing is written; no id and no
// byte read is logged.
static Result ncm_read(NcmStorageId id, const char *name)
{
    NcmContentStorage storage;
    Result rc = ncmOpenContentStorage(&storage, id);
    probe_log(&s_log, "T25 ncm %s storage rc=%s", name, RC(rc));
    if (R_FAILED(rc)) return rc;
    s64 room = 0;
    rc = ncmContentStorageGetFreeSpaceSize(&storage, &room);
    probe_log(&s_log, "T25 ncm %s free rc=%s mib=%lld", name, RC(rc), (long long)(room >> 20));
    if (R_SUCCEEDED(rc)) {
        NcmContentId content;
        s32 got = 0;
        rc = ncmContentStorageListContentId(&storage, &content, 1, &got, 0);
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T25 ncm %s list rc=%s got=%d", name, RC(rc), (int)got);
        if (R_SUCCEEDED(rc) && got > 0) {
            u8 bytes[16];
            rc = ncmContentStorageReadContentIdFile(&storage, bytes, sizeof(bytes), &content, 0);
            probe_log(&s_log, "T25 ncm %s read 16 bytes of one content rc=%s", name, RC(rc));
        }
    }
    ncmContentStorageClose(&storage);
    if (R_FAILED(rc)) return rc;
    NcmContentMetaDatabase db;
    rc = ncmOpenContentMetaDatabase(&db, id);
    probe_log(&s_log, "T25 ncm %s database rc=%s", name, RC(rc));
    if (R_FAILED(rc)) return rc;
    NcmContentMetaKey key;
    s32 total = 0, written = 0;
    rc = ncmContentMetaDatabaseList(&db, &total, &written, &key, 1, NcmContentMetaType_Unknown, 0, 0, UINT64_MAX,
                                    NcmContentInstallType_Full);
    probe_log(&s_log, "T25 ncm %s records rc=%s total=%d", name, RC(rc), (int)total);
    ncmContentMetaDatabaseClose(&db);
    return rc;
}

static void t25_reads(void)
{
    t_begin("T25", "games' content database (ncm) and a key derivation (spl:mig)");
    Result ncm_rc = 0, spl_rc = 0;
    if (step_may_run("T25", "ncm")) {
        state_step("ncm");
        ncm_rc = ncmInitialize();
        probe_log(&s_log, "T25 ncmInitialize rc=%s", RC(ncm_rc));
        if (R_SUCCEEDED(ncm_rc)) {
            ncm_rc = ncm_read(NcmStorageId_BuiltInUser, "built-in");
            // A console without a card refuses this one: logged, not a failure.
            ncm_read(NcmStorageId_SdCard, "sd-card");
            ncmExit();
        }
        state_step(NULL);
        fact(ProbeFact_Ncm, R_SUCCEEDED(ncm_rc), ncm_rc, NULL);
    } else {
        fact(ProbeFact_Ncm, false, 0, "the console stopped here last run");
    }
    if (step_may_run("T25", "spl:mig")) {
        state_step("spl:mig");
        spl_rc = splCryptoInitialize();
        probe_log(&s_log, "T25 splCryptoInitialize rc=%s", RC(spl_rc));
        if (R_SUCCEEDED(spl_rc)) {
            // Derived from zeros: it proves the command answers, and yields no key of any use.
            const u8 source[16] = {0};
            u8 sealed[16];
            spl_rc = splCryptoGenerateAesKek(source, 0, 0, sealed);
            probe_log(&s_log, "T25 spl:mig GenerateAesKek rc=%s", RC(spl_rc));
            splCryptoExit();
        }
        state_step(NULL);
        fact(ProbeFact_Spl, R_SUCCEEDED(spl_rc), spl_rc, NULL);
    } else {
        fact(ProbeFact_Spl, false, 0, "the console stopped here last run");
    }
    result("ncm %s, spl:mig %s", s_facts.reads[ProbeFact_Ncm].state == ProbeRead_Ok ? "read" : "refused",
           s_facts.reads[ProbeFact_Spl].state == ProbeRead_Ok ? "read" : "refused");
    t_end("T25");
}

// T30: what only Pulka's save backup and PlayGuard's album and clock read.
static void t30_reads(void)
{
    t_begin("T30", "album, saves and clocks (counts and states)");
    u64 files = 0;
    s32 accounts = 0;
    s64 saves = 0;
    bool automatic = false;
    char said[PROBE_RESULT_MAX] = "";
    if (step_may_run("T30", "album")) {
        state_step("album");
        const Result rc = probe_read_album(&files);
        state_step(NULL);
        probe_logl(&s_log, rc ? ProbeLevel_Warning : ProbeLevel_Info, "T30 album rc=%s files=%llu", RC(rc), (unsigned long long)files);
        fact(ProbeFact_Album, R_SUCCEEDED(rc), rc, NULL);
    }
    if (step_may_run("T30", "saves")) {
        state_step("saves");
        const Result rc = probe_read_saves(&accounts, &saves);
        state_step(NULL);
        probe_logl(&s_log, rc ? ProbeLevel_Warning : ProbeLevel_Info, "T30 saves rc=%s accounts=%d saves=%lld", RC(rc), (int)accounts,
                   (long long)saves);
        fact(ProbeFact_Saves, R_SUCCEEDED(rc), rc, NULL);
    }
    if (step_may_run("T30", "clock")) {
        state_step("clock");
        const Result rc = probe_read_clock(&automatic);
        state_step(NULL);
        probe_logl(&s_log, rc ? ProbeLevel_Warning : ProbeLevel_Info, "T30 clock rc=%s automatic_correction=%d", RC(rc), automatic ? 1 : 0);
        fact(ProbeFact_Clock, R_SUCCEEDED(rc), rc, NULL);
    }
    snprintf(said, sizeof(said), "album %s, saves %s, clock %s",
             s_facts.reads[ProbeFact_Album].state == ProbeRead_Ok ? "read" : "no",
             s_facts.reads[ProbeFact_Saves].state == ProbeRead_Ok ? "read" : "no",
             s_facts.reads[ProbeFact_Clock].state == ProbeRead_Ok ? "read" : "no");
    result("%s", said);
    t_end("T30");
}

// ---- T31 to T39: the writes (probe_write.h) ----

static ProbeBackup s_backup;
static bool        s_backup_taken;   // this run's values were saved

static void backup_load(ProbeBackup *out)
{
    static char text[PROBE_BACKUP_MAX];
    size_t n = sd_read_text(PROBE_BACKUP_PATH, text, sizeof(text));
    // A cut between the delete and the rename of sd_write_text leaves the new file beside.
    if (!n) n = sd_read_text(PROBE_BACKUP_PATH ".tmp", text, sizeof(text));
    probe_backup_parse(n ? text : NULL, n, out);
}

static bool w_save(void *ctx, const ProbeBackup *b)
{
    (void)ctx;
    static char text[PROBE_BACKUP_MAX];
    const size_t n = probe_backup_format(b, text, sizeof(text));
    return n && !b->newer && sd_write_text(PROBE_BACKUP_PATH, text, n);
}

static const char *s_write_trial = "T31";
static bool w_may_run(void *ctx, const char *step) { (void)ctx; return step_may_run(s_write_trial, step); }
static void w_step(void *ctx, const char *step) { (void)ctx; state_step(step); }
static void w_log(void *ctx, bool warning, const char *line)
{
    (void)ctx;
    probe_logl(&s_log, warning ? ProbeLevel_Warning : ProbeLevel_Info, "%s %s", s_write_trial, line);
}

static ProbeWriteOps write_ops(void)
{
    ProbeWriteOps ops = {.save = w_save, .may_run = w_may_run, .step = w_step, .log = w_log};
    probe_write_console(&ops);
    return ops;
}

// The rescue comes first: before each write the plugin answers, and with a PIN
// it has unlocked once in this run. Set when it did not: no write follows.
static bool s_rescue_failed, s_rescue_proven, s_rescue_started, s_rescue_old;
// The plugin did not answer when last asked; the console was found unlocked.
static bool s_rescue_silent, s_rescue_open;
// This run set 0000 on a console that had no PIN.
static bool s_pin_ours;

#define HELD     "held: the rescue is not proven"
#define HELD_OLD "held: restart the console"
#define HELD_OPEN "held: let the console sleep"

static bool rescue_ready(const char *trial);

static const char *held_why(void)
{
    if (s_rescue_old) return HELD_OLD;
    if (s_rescue_open) return HELD_OPEN;
#ifdef __SWITCH2__
    // A kaiHEN too old to start the rescue says so, rather than "not proven".
    const char *old = s_rescue_silent ? probe_hen_why(hen_read().support) : NULL;
    if (old) return old;
#endif
    return HELD;
}

// Whether nothing may be written; the trial is then ended.
static bool write_held(const char *trial)
{
    if (rescue_ready(trial)) return false;
    result("%s", held_why());
    t_end(trial);
    return true;
}

// The settings of one trial, in order. The first write of a run saves every
// value that can be read.
static void write_trial(const char *trial, const char *what, ProbeWriteId first, ProbeWriteId last)
{
    t_begin(trial, what);
    if (write_held(trial)) return;
    s_write_trial = trial;
    const ProbeWriteOps ops = write_ops();
    char said[PROBE_RESULT_MAX] = "";
    if (!s_backup_taken) {
        backup_load(&s_backup);
        s_backup_taken = probe_write_snapshot(&ops, &s_backup);
    }
    if (!s_backup_taken) {
        probe_logl(&s_log, ProbeLevel_Error, "%s nothing written: %s", trial,
                   s_backup.newer ? "the backup file is from a newer probe" : "the backup could not be saved");
        result("no backup, nothing written");
        t_end(trial);
        return;
    }
    size_t len = 0;
    for (int id = first; id <= (int)last && !s_closing; id++) {
        // Asked again before each write after the first.
        if (id != (int)first && !rescue_ready(trial)) break;
        // PlayGuard unlocks to change what the counting timer holds: so does this.
        const bool opened = (id == ProbeWrite_Alarm || id == ProbeWrite_Timer) &&
                            probe_write_open(&ops, &s_backup, (ProbeWriteId)id);
        // The console may only keep the alarm's switch while a limit is set.
        const bool limited = id == ProbeWrite_Alarm && probe_write_limit(&ops, &s_backup, probe_write_weekday());
        const ProbeWriteResult r = probe_write_run(&ops, &s_backup, (ProbeWriteId)id, probe_write_weekday());
        if (limited && !probe_write_unlimit(&ops, &s_backup))
            probe_logl(&s_log, ProbeLevel_Error, "%s the temporary limit was NOT removed: the value before is in %s", trial,
                       PROBE_BACKUP_PATH);
        if (opened && !probe_write_close(&ops, &s_backup))
            probe_logl(&s_log, ProbeLevel_Error, "%s NOT locked again: it locks when the console sleeps", trial);
        probe_facts_write(&s_facts, (ProbeWriteId)id, &r);
        if (r.outcome == ProbeWritten_NotBack)
            probe_logl(&s_log, ProbeLevel_Error, "%s %s was NOT put back: the value before is in %s", trial, PROBE_WRITES[id].name,
                       PROBE_BACKUP_PATH);
        const int n = snprintf(said + len, sizeof(said) - len, "%s%s %s", len ? ", " : "", PROBE_WRITES[id].key,
                               probe_written_name(r.outcome));
        if (n > 0 && (size_t)n < sizeof(said) - len) len += (size_t)n;
    }
    result("%s", said);
    t_end(trial);
}

static void t31_write_rating(void) { write_trial("T31", "write: rating body, VR restriction", ProbeWrite_Rating, ProbeWrite_Vr); }
static void t32_write_level(void) { write_trial("T32", "write: restriction level, custom settings", ProbeWrite_Level, ProbeWrite_Custom); }
static void t33_write_alarm(void) { write_trial("T33", "write: time-is-up alarm, timer counter", ProbeWrite_Alarm, ProbeWrite_Counter); }
static void t34_write_timer(void) { write_trial("T34", "write: limits, bedtime and mode", ProbeWrite_Timer, ProbeWrite_Timer); }
static void t35_write_clock(void) { write_trial("T35", "write: the network clock", ProbeWrite_Clock, ProbeWrite_Clock); }
static void t36_write_unlock(void) { write_trial("T36", "write: unlock with the PIN, lock again", ProbeWrite_Unlock, ProbeWrite_Unlock); }

// T37: the system's own PIN screen. The person types: nothing here sees the PIN,
// and nothing can put the old one back.
static void t37_write_pin(void)
{
    t_begin("T37", "write: the system's PIN screen");
    if (write_held("T37")) return;
    probe_log(&s_log, "T37 if the screen opens, type " PROBE_TEST_PIN " (or leave with B)");
    if (!step_may_run("T37", "pin")) {
        result("skipped: it stopped here once");
        t_end("T37");
        return;
    }
    bool had = false, has = false;
    const uint32_t before = probe_write_pin_set(&had);
    state_step("pin");
    const Result rc = pctl_set_pin();
    state_step(NULL);
    // The read back: whether a PIN is set, never which one.
    const uint32_t after = probe_write_pin_set(&has);
    probe_logl(&s_log, after ? ProbeLevel_Warning : ProbeLevel_Info, "T37 read back: PIN set before=%s after=%s",
               before ? "unread" : had ? "yes" : "no", after ? "unread" : has ? "yes" : "no");
    probe_logl(&s_log, rc ? ProbeLevel_Warning : ProbeLevel_Info, "T37 pctlauthRegisterPasscode rc=%s", RC(rc));
    if (rc == NXM_RC_CANCELLED) {
        s_facts.reads[ProbeFact_WPin] = (ProbeRead){ProbeRead_NotTried, 0, "left with B"};
        result("left with B");
    } else if (R_SUCCEEDED(rc) && (after || !has)) {
        fact(ProbeFact_WPin, false, after, "the screen ran, but no PIN was read back");
        result("the screen ran, no PIN read back");
    } else {
        fact(ProbeFact_WPin, R_SUCCEEDED(rc), rc, NULL);
        result(R_SUCCEEDED(rc) ? "the screen ran, a PIN is set" : "the screen failed");
    }
    t_end("T37");
}

// T40: the PIN set without the system's screen, then yours put back.
static bool rescue_removes(void);
static void rescue_lost(const char *trial);

static void t40_write_pin_direct(void)
{
    t_begin("T40", "write: the test PIN, without the system's screen");
    s_write_trial = "T40";
    if (write_held("T40")) return;
    s_write_trial = "T40";
    ProbePinOps ops = {.may_run = w_may_run, .step = w_step, .log = w_log};
    probe_pin_console(&ops);
    bool had = true;
    if (probe_write_pin_set(&had)) had = true;
    ProbeWriteResult r = probe_pin_run(&ops);
    if (!had && r.outcome == ProbeWritten_Proven) {
        // Removing it is tried at once, before anything restricts; then it is set again.
        s_pin_ours = true;
        if (!rescue_removes()) rescue_lost("T40");
        else {
            r = probe_pin_run(&ops);
            s_pin_ours = r.outcome == ProbeWritten_Proven;
            if (s_pin_ours) rescue_ready("T40");   // the unlock, now that there is a PIN
        }
    }
    probe_facts_pin(&s_facts, &r);
    result(r.outcome == ProbeWritten_NotBack || r.outcome == ProbeWritten_Fell ? "pin %s: try " PROBE_TEST_PIN ", else T39" : "pin %s",
           probe_written_name(r.outcome));
    t_end("T40");
}

// T42: what installing a homebrew takes on the card, and nothing else touched.
#define HOMEBREW_DIR  "/switch/boreale-probe-test"
#define HOMEBREW_FILE HOMEBREW_DIR "/test.nro"

static void t42_homebrew(void)
{
    t_begin("T42", "SD card: a homebrew folder added, read back, removed");
    FsDirEntryType type;
    static const char body[] = "boreale-probe test file";
    ProbeRead *homebrew = &s_facts.reads[ProbeFact_WHomebrew];
    if (!s_sd.fs_open || R_SUCCEEDED(fsFsGetEntryType(&s_sd.fs, HOMEBREW_DIR, &type))) {
        *homebrew = (ProbeRead){ProbeRead_NotTried, 0, "no card, or the test folder is there already"};
        result("left alone");
        t_end("T42");
        return;
    }
    Result rc = fsFsCreateDirectory(&s_sd.fs, HOMEBREW_DIR);
    bool same = false;
    if (R_SUCCEEDED(rc) && sd_write_text(HOMEBREW_FILE, body, sizeof(body) - 1)) {
        char back[sizeof(body)] = {0};
        same = sd_read_text(HOMEBREW_FILE, back, sizeof(back)) == sizeof(body) - 1 && !memcmp(back, body, sizeof(body) - 1);
    }
    fsFsDeleteFile(&s_sd.fs, HOMEBREW_FILE);
    const Result gone = fsFsDeleteDirectory(&s_sd.fs, HOMEBREW_DIR);
    fsFsCommit(&s_sd.fs);
    const bool ok = same && R_SUCCEEDED(gone);
    fact(ProbeFact_WHomebrew, ok, R_FAILED(rc) ? rc : gone, ok ? NULL : same ? "written, but not removed" : "not written as sent");
    probe_logl(&s_log, ok ? ProbeLevel_Info : ProbeLevel_Warning, "T42 create rc=%s read back=%s removed rc=%s", RC(rc),
               same ? "as written" : "no", RC(gone));
    result(ok ? "added and removed" : "failed");
    t_end("T42");
}

// ---- kaiHEN plugins: started from here, never with kaiHEN ----

static bool sd_exists(const char *path);

#define PLUGINS_DIR        "/kaihen/plugins"

#ifdef __SWITCH2__
// Each plugin is in a folder of its own and none starts with kaiHEN
// (flags/manual.flag): this program starts them, once the console is up.
#define PLUGIN_NAME       "boreale-probe"
#define PLUGIN_NSO        PLUGINS_DIR "/" PLUGIN_NAME "/" PLUGIN_NAME ".nso"
#define RESCUE_NAME       "boreale-rescue"
#define RESCUE_NSO        PLUGINS_DIR "/" RESCUE_NAME "/" RESCUE_NAME ".nso"
#define PLUGIN_WAIT_S     40
#define HEN_UNKNOWN       0x1ba0a
#define HEN_TOO_OLD       MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer)

// Asks HEN to start the plugin. 0 once HEN accepted it and the action ended well;
// HEN_TOO_OLD, nothing asked, under a kaiHEN the plugins are not built for.
static Result plugin_start(const char *trial, const char *name)
{
    const char *old = probe_hen_why(hen_read().support);
    if (old) {
        probe_logl(&s_log, ProbeLevel_Warning, "%s %s not started: %s", trial, name, old);
        return HEN_TOO_OLD;
    }
    Service ro, hen;
    Result rc = kaihenGetRoSession(&ro);
    if (R_FAILED(rc)) return rc;
    rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_FAILED(rc)) return rc;
    HenPluginName plugin;
    memset(&plugin, 0, sizeof(plugin));
    snprintf(plugin.name, sizeof(plugin.name), "%s", name);
    rc = henRunPluginAction(&hen, &plugin, HenPluginAction_Start);
    probe_log(&s_log, "%s RunPluginAction(start %s) rc=%s", trial, name, RC(rc));
    for (int i = 0; R_SUCCEEDED(rc) && i < PLUGIN_WAIT_S * 4; i++) {
        HenPluginActionStatus st = {0};
        const Result status_rc = henGetPluginActionStatus(&hen, &st);
        if (R_FAILED(status_rc)) {
            probe_logl(&s_log, ProbeLevel_Warning, "%s action status rc=%s", trial, RC(status_rc));
            break;
        }
        if (st.phase == HenPluginActionPhase_Finished) {
            probe_log(&s_log, "%s action finished stage=%u outcome=%u result=%s", trial, (unsigned)st.stage, (unsigned)st.outcome, RC(st.result));
            rc = st.result;
            break;
        }
        svcSleepThread(250ULL * 1000000ULL);
    }
    serviceClose(&hen);
    return rc;
}
#endif

// T41: the rescue plugin, asked with its file as anyone would ask it.
static uint32_t r_pin_set(void *ctx, bool *set) { (void)ctx; return probe_write_pin_set(set); }

static uint32_t r_unlocked(void *ctx, bool *unlocked)
{
    const ProbeWriteOps *w = ctx;
    uint8_t value = 0;
    const uint32_t rc = w->read(w->ctx, ProbeWrite_Unlock, &value);
    *unlocked = value != 0;
    return rc;
}

static uint32_t r_relock(void *ctx)
{
    const ProbeWriteOps *w = ctx;
    const uint8_t off = 0;
    return w->write(w->ctx, ProbeWrite_Unlock, &off);
}

static bool sd_exists(const char *path)
{
    FsDirEntryType type;
    return s_sd.fs_open && R_SUCCEEDED(fsFsGetEntryType(&s_sd.fs, path, &type));
}

static bool r_ask(void *ctx, const char *word)
{
    (void)ctx;
    char text[16];
    const int n = snprintf(text, sizeof(text), "%s\n", word);
    if (s_sd.fs_open) fsFsDeleteFile(&s_sd.fs, PROBE_RESCUE_REPORT);
    return n > 0 && sd_write_text(PROBE_RESCUE_FLAG, text, (size_t)n);
}
static bool r_answered(void *ctx, const char *line)
{
    (void)ctx;
    char text[512];
    const size_t n = sd_read_text(PROBE_RESCUE_REPORT, text, sizeof(text) - 1);
    text[n < sizeof(text) ? n : sizeof(text) - 1] = '\0';
    return n && strstr(text, line);
}
static bool r_pending(void *ctx) { (void)ctx; return sd_exists(PROBE_RESCUE_FLAG); }
static bool r_withdraw(void *ctx) { (void)ctx; return R_SUCCEEDED(fsFsDeleteFile(&s_sd.fs, PROBE_RESCUE_FLAG)); }
static void r_wait(void *ctx, unsigned ms) { (void)ctx; svcSleepThread((s64)ms * 1000000); }

static void r_line(void *ctx, const char *text) { (void)ctx; w_log(NULL, false, text); }

static ProbeWriteOps s_rescue_writes;

static ProbeRescueTrialOps rescue_ops(void)
{
    s_rescue_writes = write_ops();
    return (ProbeRescueTrialOps){
        .pin_set = r_pin_set, .unlocked = r_unlocked, .relock = r_relock, .ask = r_ask, .answered = r_answered,
        .pending = r_pending, .withdraw = r_withdraw, .wait = r_wait, .line = r_line, .ctx = &s_rescue_writes,
    };
}

// Whether the plugin answers now. A Switch 1 has no plugin to ask.
static bool rescue_answers(void)
{
#ifdef __SWITCH2__
    // Started once: it stays until the console restarts. A start of one that
    // already runs is refused, and the check says whether it answers.
    if (!s_rescue_started) {
        if (!sd_exists(RESCUE_NSO)) {
            probe_logl(&s_log, ProbeLevel_Warning, "%s no %s: copy the plugin to the card first", s_write_trial, RESCUE_NSO);
            return false;
        }
        const Result started = plugin_start(s_write_trial, RESCUE_NAME);
        if (R_FAILED(started))
            probe_logl(&s_log, ProbeLevel_Warning, "%s the rescue plugin was not started rc=%s", s_write_trial, RC(started));
        s_rescue_started = true;
    }
    const ProbeRescueTrialOps ops = rescue_ops();
    return probe_rescue_ping(&ops, &s_rescue_old);
#else
    return true;
#endif
}

// With a PIN: the plugin unlocks, and the app locks again.
static ProbeRescued rescue_unlocks(void)
{
    if (!step_may_run(s_write_trial, "rescue")) return ProbeRescued_NoAnswer;
    const ProbeRescueTrialOps ops = rescue_ops();
    state_step("rescue");
    const ProbeRescued r = probe_rescue_trial(&ops);
    state_step(NULL);
    probe_facts_rescue(&s_facts, r);
    s_rescue_proven = r == ProbeRescued_Proven;
    s_rescue_open = r == ProbeRescued_Open;
    return r;
}

// The plugin removes the 0000 this run set.
static bool rescue_removes(void)
{
#ifdef __SWITCH2__
    if (!step_may_run(s_write_trial, "rescue.delete")) return false;
    const ProbeRescueTrialOps ops = rescue_ops();
    state_step("rescue.delete");
    const bool gone = probe_rescue_delete_trial(&ops);
    state_step(NULL);
    if (gone) s_pin_ours = s_rescue_proven = false;
    return gone;
#else
    return true;
#endif
}

// No write follows, and a PIN this run added is taken away again.
static void rescue_lost(const char *trial)
{
    s_rescue_failed = true;
    probe_logl(&s_log, ProbeLevel_Error, "%s the rescue is not proven: nothing more is written in this run", trial);
    if (!s_pin_ours) return;
    ProbeFinalOps ops = {.may_run = w_may_run, .step = w_step, .log = w_log};
    probe_final_console(&ops);
    const uint32_t rc = ops.act(ops.ctx, ProbeFinal_Delete);
    bool set = true;
    const uint32_t read = probe_write_pin_set(&set);
    s_pin_ours = read || set;
    probe_logl(&s_log, s_pin_ours ? ProbeLevel_Error : ProbeLevel_Info, "%s removing the 0000 set in this run rc=0x%08X: %s",
               trial, (unsigned)rc, s_pin_ours ? "still there, it is " PROBE_TEST_PIN : "removed");
}

static bool rescue_ready(const char *trial)
{
    if (s_rescue_failed) {
        probe_logl(&s_log, ProbeLevel_Warning, "%s nothing written: the rescue is not proven", trial);
        return false;
    }
    s_write_trial = trial;
    bool ready = rescue_answers();
    s_rescue_silent = !ready;
#ifdef __SWITCH2__
    bool set = false;
    if (ready && !s_rescue_proven) {
        if (probe_write_pin_set(&set)) ready = false;
        else if (set) ready = rescue_unlocks() == ProbeRescued_Proven;
    }
#endif
    if (!ready) rescue_lost(trial);
    return ready;
}

static void t41_rescue(void)
{
    t_begin("T41", "write: unlock through the rescue plugin");
    s_write_trial = "T41";
    if (s_rescue_failed && !s_rescue_silent) {
        // The plugin answered: what held the writes stands, not "no answer".
        rescue_lost("T41");
        result("%s", held_why());
    } else if (s_rescue_failed || !rescue_answers()) {
        rescue_lost("T41");
        probe_facts_rescue(&s_facts, ProbeRescued_NoAnswer);
        if (s_rescue_old) result(HELD_OLD);
        else result("rescue %s", probe_rescued_name(ProbeRescued_NoAnswer));
    } else {
        const ProbeRescued r = rescue_unlocks();
        // Blocked with no PIN: the plugin answers, and there is no one to lock out.
        bool set = true;
        if (r != ProbeRescued_Proven && (probe_write_pin_set(&set) || set)) rescue_lost("T41");
        result("rescue %s", probe_rescued_name(r));
    }
    t_end("T41");
}

// T38 and T39: what nothing can put back. The values that can be read are saved
// first, as a record.
static void final_trial(ProbeFinal which, const char *what)
{
    const char *trial = PROBE_FINALS[which].trial;
    t_begin(trial, what);
    // T39 is the way out: it never waits for the rescue.
    if (which != ProbeFinal_Delete && write_held(trial)) return;
    s_write_trial = trial;
    const ProbeWriteOps writes = write_ops();
    if (!s_backup_taken) {
        backup_load(&s_backup);
        s_backup_taken = probe_write_snapshot(&writes, &s_backup);
    }
    ProbeFinalOps ops = {.may_run = w_may_run, .step = w_step, .log = w_log};
    probe_final_console(&ops);
    const ProbeWriteResult r = probe_final_run(&ops, which, s_backup_taken ? &s_backup : NULL);
    probe_facts_final(&s_facts, which, &r);
    result("%s %s", PROBE_FINALS[which].key, probe_written_name(r.outcome));
    t_end(trial);
}

static void t38_final_unpair(void) { final_trial(ProbeFinal_Unpair, "write, final: unlink the phone app"); }
static void t39_final_delete(void) { final_trial(ProbeFinal_Delete, "write, final: delete parental controls"); }

// ---- T26: the display, as the apps draw it ----

static void gpu_step(const char *step) { state_step(step); }

static bool gpu_keep_going(void)
{
    if (!appletMainLoop()) s_closing = true;
    return !s_closing && !skip_requested();
}

static void gpu_drawing(void)
{
    s_facts.shown_mib = free_heap_mib();
    probe_log(&s_log, "T26 memory with the display up: %d MiB free", s_facts.shown_mib);
}

static void t26_display(void)
{
    t_begin("T26", "display: a moving scene with the apps' graphics library");
    const bool had_screen = s_screen;
    if (had_screen) {   // the probe's own framebuffer holds the window
        present(false);
        s_screen = false;
        framebufferClose(&s_display.fb);
    }
    const ProbeGpuHost host = {&s_log, gpu_step, gpu_keep_going, gpu_drawing};
    ProbeGpuResult gpu;
    probe_gpu_run(&host, &gpu);
    if (gpu.stuck) s_window_lost = true;
    else if (had_screen) {
        s_screen = start_screen_again();
        if (!s_screen) {
            s_window_lost = true;
            probe_logl(&s_log, ProbeLevel_Error, "T26 the probe's screen could not be opened again");
        }
    }
    const ProbeFrames *f = &gpu.frames;
    probe_log(&s_log, "T26 %ux%u frames=%u fps=%u worst_ms=%u late=%u", gpu.width, gpu.height, f->count, probe_frames_fps(f),
              (unsigned)(f->worst_ns / 1000000ULL), f->slow);
    char verdict[PROBE_DISPLAY_VERDICT];
    probe_display_verdict(f, gpu.failed, gpu.stuck, s_facts.shown_mib, verdict, sizeof(verdict));
    result("%s", verdict);
    if (gpu.failed) {
        fact(ProbeFact_Display, false, 0, gpu.stuck ? "the GPU stopped answering" : "it could not be set up");
        probe_logl(&s_log, ProbeLevel_Error, "T26 %s", verdict);
    } else if (f->count >= PROBE_FRAMES_ENOUGH) {
        fact(ProbeFact_Display, true, 0, NULL);
        if (!probe_frames_smooth(f)) probe_logl(&s_log, ProbeLevel_Warning, "T26 %s", verdict);
    } else {
        probe_logl(&s_log, ProbeLevel_Warning, "T26 stopped before %d frames: not measured", PROBE_FRAMES_ENOUGH);
    }
    if (s_window_lost)
        probe_logl(&s_log, ProbeLevel_Error, "the screen cannot be given back: the run goes on, the report is on the card; restart the console after it");
    t_end("T26");
}

// ---- T28: the network, as the apps use it ----

static bool net_may_run(const char *step) { return step_may_run("T28", step); }

static void net_step(const char *step) { state_step(step); }

static void t28_network(void)
{
    t_begin("T28", "network: HTTPS to our site, the Lantern question, the broker of link.conf");
    static char conf[4096];
    const size_t n = sd_read_text("/config/boreale/link.conf", conf, sizeof(conf));
    const ProbeNetHost host = {&s_log, net_may_run, net_step, gpu_keep_going};
    ProbeNetResult r;
    probe_netcheck_run(&host, n ? conf : NULL, n, &r);
    memset(conf, 0, sizeof(conf));   // the broker's password was in it
    probe_facts_network(&s_facts, &r);
    char verdict[PROBE_RESULT_MAX], rate[24];
    probe_net_verdict(&r, verdict, sizeof(verdict));
    result("%s", verdict);
    if (probe_net_rate(r.kbps, rate, sizeof(rate))) probe_log(&s_log, "T28 about %s", rate);
    if (probe_net_blocked_elsewhere(&r))
        probe_log(&s_log, "T28 the console says it has no Internet, yet our site answered: expected where Nintendo's servers are blocked");
    if (r.https == ProbeHttps_DnsBlocked) probe_logl(&s_log, ProbeLevel_Warning, "T28 a DNS blocker answers for our site: not a fault of the console");
    else if (r.no_network || (r.https != ProbeHttps_Ok && r.https != ProbeHttps_Cancelled)) probe_logl(&s_log, ProbeLevel_Warning, "T28 %s", verdict);
    else if (r.mqtt != ProbeMqtt_Ok && r.mqtt != ProbeMqtt_NotSet && r.mqtt != ProbeMqtt_Cancelled && r.mqtt != ProbeMqtt_NotTried)
        probe_logl(&s_log, ProbeLevel_Warning, "T28 broker %s", probe_mqtt_name(r.mqtt));
    t_end("T28");
}

// ---- T29: the SD card ----

static FsFile s_sdtest;
static bool   s_sdtest_open;
// A test file of an earlier run was found at start and erased.
static bool   s_sdtest_leftover;

static bool sdtest_space(void *ctx, uint64_t *free_bytes, uint64_t *total_bytes)
{
    (void)ctx;
    s64 room = 0, total = 0;
    Result rc = fsFsGetFreeSpace(&s_sd.fs, "/", &room);
    if (R_SUCCEEDED(rc)) rc = fsFsGetTotalSpace(&s_sd.fs, "/", &total);
    if (R_FAILED(rc)) {
        probe_logl(&s_log, ProbeLevel_Warning, "T29 free space rc=%s", RC(rc));
        return false;
    }
    *free_bytes = (uint64_t)room;
    *total_bytes = (uint64_t)total;
    probe_log(&s_log, "T29 card: %lld MiB free of %lld MiB", (long long)(room >> 20), (long long)(total >> 20));
    return true;
}

static void sdtest_close(void *ctx)
{
    (void)ctx;
    if (s_sdtest_open) fsFileClose(&s_sdtest);
    s_sdtest_open = false;
}

// The trial's file and no other: the path is fixed, and a folder of that name is not a file.
static bool sdtest_remove(void *ctx)
{
    sdtest_close(ctx);
    fsFsDeleteFile(&s_sd.fs, SD_TEST_PATH);
    return strcmp(entry_kind(SD_TEST_PATH), "file") != 0;
}

static uint32_t sdtest_create(void *ctx)
{
    (void)ctx;
    Result rc = fsFsCreateFile(&s_sd.fs, SD_TEST_PATH, 0, 0);
    if (R_SUCCEEDED(rc)) rc = fsFsOpenFile(&s_sd.fs, SD_TEST_PATH, FsOpenMode_Read | FsOpenMode_Write | FsOpenMode_Append, &s_sdtest);
    s_sdtest_open = R_SUCCEEDED(rc);
    if (R_FAILED(rc)) probe_log(&s_log, "T29 create rc=%s", RC(rc));
    return rc;
}

static uint32_t sdtest_resize(void *ctx, uint64_t size)
{
    (void)ctx;
    const Result rc = fsFileSetSize(&s_sdtest, (s64)size);
    probe_log(&s_log, "T29 a file of %llu MiB: rc=%s", (unsigned long long)(size >> 20), RC(rc));
    return rc;
}

static uint32_t sdtest_write(void *ctx, uint64_t offset, const void *data, size_t len)
{
    (void)ctx;
    const Result rc = fsFileWrite(&s_sdtest, (s64)offset, data, len, FsWriteOption_None);
    if (R_FAILED(rc)) probe_log(&s_log, "T29 write at %llu MiB rc=%s", (unsigned long long)(offset >> 20), RC(rc));
    return rc;
}

static uint32_t sdtest_flush(void *ctx)
{
    (void)ctx;
    const Result rc = fsFileFlush(&s_sdtest);
    if (R_FAILED(rc)) probe_log(&s_log, "T29 flush rc=%s", RC(rc));
    return rc;
}

static uint32_t sdtest_read(void *ctx, uint64_t offset, void *data, size_t len, size_t *got)
{
    (void)ctx;
    u64 done = 0;
    const Result rc = fsFileRead(&s_sdtest, (s64)offset, data, len, FsReadOption_None, &done);
    *got = (size_t)done;
    if (R_FAILED(rc)) probe_log(&s_log, "T29 read at %llu MiB rc=%s", (unsigned long long)(offset >> 20), RC(rc));
    return rc;
}

static uint64_t sdtest_now_us(void *ctx)
{
    (void)ctx;
    return armTicksToNs(armGetSystemTick()) / 1000ULL;
}

static bool sdtest_keep_going(void *ctx) { (void)ctx; return gpu_keep_going(); }
static bool sdtest_may_run(void *ctx, const char *step) { (void)ctx; return step_may_run("T29", step); }
static void sdtest_step(void *ctx, const char *step) { (void)ctx; state_step(step); }

static void sdtest_progress(void *ctx, bool reading, uint64_t done, uint64_t total)
{
    (void)ctx;
    // A line every 128 MiB, which also redraws the screen.
    if (done % (128ULL << 20) == 0 || done == total)
        probe_log(&s_log, "T29 %s %llu of %llu MiB", reading ? "read back" : "written", (unsigned long long)(done >> 20),
                  (unsigned long long)(total >> 20));
}

static void t29_sd(void)
{
    t_begin("T29", "SD card: a large file written, read back and erased; a file of 4 GiB sized");
    if (!s_sd.fs_open) {
        probe_logl(&s_log, ProbeLevel_Warning, "T29 the SD card could not be opened");
        result("no card");
        t_end("T29");
        return;
    }
    static u8 block[PROBE_SD_BLOCK] __attribute__((aligned(0x1000)));
    const ProbeSdOps ops = {NULL, sdtest_space, sdtest_remove, sdtest_create, sdtest_resize, sdtest_write, sdtest_flush,
                            sdtest_read, sdtest_close, sdtest_now_us, sdtest_keep_going, sdtest_may_run, sdtest_step,
                            sdtest_progress};
    ProbeSdResult r;
    probe_sd_run(&ops, block, &r);
    probe_facts_sd(&s_facts, &r);
    char verdict[PROBE_RESULT_MAX];
    probe_sd_verdict(&r, verdict, sizeof(verdict));
    result("%s", verdict);
    probe_log(&s_log, "T29 file of 4 GiB: %s", probe_sd_big_name(r.big));
    if (r.write_rate) probe_log(&s_log, "T29 write %s", s_facts.sd_write);
    if (r.read_rate) probe_log(&s_log, "T29 read %s", s_facts.sd_read);
    if (s_facts.sd_pulka[0]) probe_log(&s_log, "T29 Pulka: %s", s_facts.sd_pulka);
    switch (r.outcome) {
    case ProbeSd_Ok:
        if (!probe_sd_steady(r.write_rate, r.write_slow))
            probe_logl(&s_log, ProbeLevel_Warning, "T29 the write rate does not hold: the slowest stretch is under half the average");
        break;
    case ProbeSd_CreateFailed:
    case ProbeSd_WriteFailed:
    case ProbeSd_ReadFailed:
    case ProbeSd_Mismatch:
        probe_logl(&s_log, ProbeLevel_Error, "T29 %s after %llu MiB: rc=%s", probe_sd_outcome_name(r.outcome),
                   (unsigned long long)(r.done >> 20), RC(r.rc));
        break;
    case ProbeSd_NotRun:
        break;
    default:
        probe_logl(&s_log, ProbeLevel_Warning, "T29 %s", probe_sd_outcome_name(r.outcome));
        break;
    }
    if (r.left) probe_logl(&s_log, ProbeLevel_Error, "T29 the test file is still there: " SD_TEST_PATH);
    t_end("T29");
}

// T13: the applet type, and what changes while the program is open: focus and
// operation mode, polled for WATCH_SECONDS. Press HOME, sleep and wake the
// console, dock or undock it meanwhile; the changes are the answer.
static void t13_applet(void)
{
    t_begin("T13", "applet type, focus and mode");
    probe_log(&s_log, "T13 applet_type=%d focus=%d operation_mode=%d", (int)appletGetAppletType(), (int)appletGetFocusState(),
              (int)appletGetOperationMode());
    int focus = (int)appletGetFocusState();
    int mode  = (int)appletGetOperationMode();
    const u64 until = now_ms() + (u64)WATCH_SECONDS * 1000ULL;
    probe_log(&s_log, "T13 watching for %d s: press HOME, sleep and wake, dock or undock now", WATCH_SECONDS);
    bool exit_requested = false;
    while (now_ms() < until) {
        if (!appletMainLoop()) {
            exit_requested = true;
            break;
        }
        if (skip_requested()) {
            probe_log(&s_log, "T13 skipped from the pad");
            break;
        }
        const int f = (int)appletGetFocusState();
        const int m = (int)appletGetOperationMode();
        if (f != focus) probe_log(&s_log, "T13 focus %d -> %d", focus, f);
        if (m != mode) probe_log(&s_log, "T13 operation_mode %d -> %d", mode, m);
        focus = f;
        mode  = m;
        svcSleepThread(250ULL * 1000000ULL);
    }
    probe_log(&s_log, "T13 watch over exit_requested=%d", exit_requested ? 1 : 0);
    t_end("T13");
}

// ---- T17 to T19: the plugin trials (study plans/playguard/etude-haken-plugin-2026-12-20.md, §4) ----
//
// A plugin is not an NRO: pluginRunningApplication() and a plugin's own list of
// supervisor calls belong to the plugin runtime, which this program does not
// link. These trials measure what an NRO can reach of the same questions and
// log the raw answers; the plugin lot (K6a) measures the plugin's side.

#define PLUGIN_STATUS_PATH "/kaihen/plugin-status.txt"
#define STATUS_MAX         4096   // bytes read of plugin-status.txt
#define STATUS_LINES       24     // lines logged
#define PLUGINS_LISTED     24     // names listed, from HEN and from the SD

// T17: which game is running, by every source this program can ask. Run it
// with a game suspended behind it (start the probe from the album, or from a
// game that loads NROs) and again from the Home menu; on a Switch 1 it is the
// control run. kaiHEN's plugin call is the one source left to the plugin lot.
static void t17_running_application(void)
{
    t_begin("T17", "running application: pm:dmnt, pm:info, ro:dmnt, pdm:qry");
    if (s_host == ProbeHost_KaiHen)
        probe_logl(&s_log, ProbeLevel_Debug, "T17 pluginRunningApplication() is a plugin-runtime call: not linked here, measured by the plugin lot (K6a)");

    u64 pid = 0, pm_program = 0;
    Result pm_rc = pmdmntInitialize();
    probe_logl(&s_log, R_SUCCEEDED(pm_rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T17 pmdmntInitialize rc=%s", RC(pm_rc));
    if (R_SUCCEEDED(pm_rc)) {
        pm_rc = pmdmntGetApplicationProcessId(&pid);
        probe_log(&s_log, "T17 pm:dmnt GetApplicationProcessId rc=%s pid=%llu", RC(pm_rc), (unsigned long long)pid);
        pmdmntExit();
    }
    if (R_SUCCEEDED(pm_rc)) {
        Result rc = pminfoInitialize();
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T17 pminfoInitialize rc=%s", RC(rc));
        if (R_SUCCEEDED(rc)) {
            rc = pminfoGetProgramId(&pm_program, pid);
            probe_log(&s_log, "T17 pm:info GetProgramId rc=%s program=%016llX class=%02X", RC(rc),
                      (unsigned long long)pm_program, probe_app_id_class(pm_program));
            if (R_FAILED(rc)) pm_rc = rc;
            pminfoExit();
        } else {
            pm_rc = rc;
        }
    }

#ifdef __SWITCH2__
    // The route a plugin takes to the game's memory (libkaihen/PLUGINS.md): RO's
    // ro:dmnt, with the pid pm:dmnt gave. The handle is closed at once.
    if (pid) {
        Service ro;
        Result rc = kaihenOpenProcessMemoryService(&ro);
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T17 ro:dmnt open rc=%s", RC(rc));
        if (R_SUCCEEDED(rc)) {
            Handle h = INVALID_HANDLE;
            rc = kaihenGetApplicationProcess(&ro, pid, &h);
            probe_log(&s_log, "T17 ro:dmnt GetApplicationProcess rc=%s handle=%d", RC(rc), h != INVALID_HANDLE ? 1 : 0);
            if (h != INVALID_HANDLE) svcCloseHandle(h);
            serviceClose(&ro);
        }
    } else {
        probe_logl(&s_log, ProbeLevel_Debug, "T17 ro:dmnt skipped: pm:dmnt gave no application pid");
    }
#endif

    // The play log's newest applet event with a program id, as the third voice.
    u64 pdm_program = 0;
    Result rc = pdmqryInitialize();
    probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T17 pdmqryInitialize rc=%s", RC(rc));
    if (R_SUCCEEDED(rc)) {
        s32 total = 0, start = 0, last = 0;
        rc = pdmqryGetAvailablePlayEventRange(&total, &start, &last);
        if (R_SUCCEEDED(rc) && total > 0) {
            const s32 n = total < EVENTS_SHOWN ? total : EVENTS_SHOWN;
            s32 got = 0;
            rc = pdmqryQueryPlayEvent(start + total - n, s_events, n, &got);
            probe_logl(&s_log, ProbeLevel_Debug, "T17 pdm:qry newest %d rc=%s got=%d", (int)n, RC(rc), (int)got);
            for (s32 i = got - 1; R_SUCCEEDED(rc) && i >= 0 && !pdm_program; i--) {
                const PdmPlayEvent *e = &s_events[i];
                if (e->play_event_type != PdmPlayEventType_Applet) continue;
                const u64 id = ((u64)e->event_data.applet.program_id[0] << 32) | e->event_data.applet.program_id[1];
                probe_logl(&s_log, ProbeLevel_Verbose, "T17 pdm:qry [%2d] applet id=%u type=%u program=%016llX", (int)i,
                           (unsigned)e->event_data.applet.applet_id, (unsigned)e->event_data.applet.event_type, (unsigned long long)id);
                pdm_program = id;
            }
        } else {
            probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Info : ProbeLevel_Warning, "T17 pdm:qry range rc=%s total=%d", RC(rc), (int)total);
        }
        pdmqryExit();
    }
    probe_log(&s_log, "T17 pdm:qry newest applet program=%016llX class=%02X", (unsigned long long)pdm_program,
              probe_app_id_class(pdm_program));

    const ProbeAppAgreement a = probe_app_agreement((u32)pm_rc, pm_program, pdm_program, false, 0);
    probe_logl(&s_log, a == ProbeApp_Differ ? ProbeLevel_Warning : ProbeLevel_Info,
               "T17 verdict=%s pm=%016llX pdm=%016llX%s", probe_app_agreement_name(a),
               (unsigned long long)pm_program, (unsigned long long)pdm_program,
               s_host == ProbeHost_KaiHen ? " (kaiHEN's plugin call: not measured here)" : "");
    result("%s", probe_app_agreement_name(a));
    if (a == ProbeApp_OnlyOne || a == ProbeApp_NoneSeen)
        probe_logl(&s_log, ProbeLevel_Debug, "T17 read: run it again with a game suspended behind the probe if no game was open");
    t_end("T17");
}

// T18: the supervisor calls this program can make, one harmless read-only call
// each, beside the list kaiHEN gives nx-ovlloader's process (what a plugin
// inherits, or not: the plugin lot measures its own). A refused call is data,
// not an error.
typedef struct {
    unsigned    svc;
    const char *name;
    bool        kills;   // outside the process's own list the kernel kills it: not called (see t18_syscalls)
} SvcTrial;

static const SvcTrial SVC_TRIALS[] = {
    {0x06, "QueryMemory", false},     {0x0B, "SleepThread(0)", false}, {0x0C, "GetThreadPriority", false}, {0x0E, "GetThreadCoreMask", false},
    {0x10, "GetCurrentProcessorNumber", false}, {0x24, "GetProcessId", false}, {0x25, "GetThreadId", false}, {0x29, "GetInfo", false},
    // A debug call: not in an NRO's list. The kernel does not return an error for a call a process
    // may not make, it ends the process: it killed the probe on the Switch 2 (23.0.1, 2026-12-21).
    {0x65, "GetProcessList(0)", true},
};

static Result svc_trial(unsigned svc)
{
    u64 v = 0;
    s32 n = 0;
    switch (svc) {
    case 0x06: {
        MemoryInfo mi;
        u32 page = 0;
        return svcQueryMemory(&mi, &page, (u64)(uintptr_t)&mi);
    }
    case 0x0B: svcSleepThread(0); return 0;
    case 0x0C: return svcGetThreadPriority(&n, CUR_THREAD_HANDLE);
    case 0x0E: {
        s32 core = 0;
        u64 aff = 0;
        return svcGetThreadCoreMask(&core, &aff, CUR_THREAD_HANDLE);
    }
    case 0x10: (void)svcGetCurrentProcessorNumber(); return 0;
    case 0x24: return svcGetProcessId(&v, CUR_PROCESS_HANDLE);
    case 0x25: return svcGetThreadId(&v, CUR_THREAD_HANDLE);
    case 0x29: return svcGetInfo(&v, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    case 0x65: return svcGetProcessList(&n, NULL, 0);
    default: return 0xFFFFFFFFu;
    }
}

static void t18_syscalls(void)
{
    t_begin("T18", "supervisor calls: this program's, beside kaiHEN's overlay list");
    probe_logl(&s_log, ProbeLevel_Debug, "T18 list given to nx-ovlloader's process (kaihen-tools): 0x01-0x29 0x34-0x35 0x40-0x45 0x51-0x52");
    probe_logl(&s_log, ProbeLevel_Debug, "T18 this is an NRO's view: a plugin's own list is measured by the plugin lot");
    unsigned ok = 0, refused = 0, beyond = 0, skipped = 0;
    for (size_t i = 0; i < sizeof(SVC_TRIALS) / sizeof(SVC_TRIALS[0]); i++) {
        const SvcTrial *t = &SVC_TRIALS[i];
        const bool listed = probe_svc_in_overlay_list(t->svc);
        if (t->kills) {
            skipped++;
            probe_logl(&s_log, ProbeLevel_Info, "T18 0x%02X %-26s not called: a call a process may not make ends the process (it did on the Switch 2)", t->svc, t->name);
            continue;
        }
        probe_logl(&s_log, ProbeLevel_Verbose, "T18 trying 0x%02X %s", t->svc, t->name);
        const Result rc = svc_trial(t->svc);
        if (R_SUCCEEDED(rc)) ok++; else refused++;
        if (R_SUCCEEDED(rc) && !listed) beyond++;
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Info : ProbeLevel_Warning, "T18 0x%02X %-26s rc=%s overlay_list=%s", t->svc,
                   t->name, RC(rc), listed ? "yes" : "no");
    }
    probe_log(&s_log, "T18 summary tried=%u ok=%u refused=%u skipped=%u ok_beyond_overlay_list=%u",
              ok + refused, ok, refused, skipped, beyond);
    t_end("T18");
}

// T19: /kaihen/plugin-status.txt, the file HEN writes once every plugin has
// been tried: one line per plugin (running, not listed, not started, with the
// stage and result of a failure). To see a failure, put a truncated .nso in
// /kaihen/plugins/ (an empty file renamed) before a restart,
// then run this. The plugins HEN publishes and the folders on the SD are listed
// beside it, to see what the file leaves out.
static char s_status[STATUS_MAX + 1];

static void t19_plugin_status(void)
{
    t_begin("T19", "plugin-status.txt, HEN's plugin list, the plugins folder");
    const char *kind = entry_kind(PLUGIN_STATUS_PATH);
    probe_log(&s_log, "T19 %s: %s", PLUGIN_STATUS_PATH, kind);
    if (strcmp(kind, "file") == 0) {
        FsFile f;
        Result rc = fsFsOpenFile(&s_sd.fs, PLUGIN_STATUS_PATH, FsOpenMode_Read, &f);
        if (R_FAILED(rc)) {
            probe_logl(&s_log, ProbeLevel_Error, "T19 open rc=%s", RC(rc));
        } else {
            s64 size = 0;
            u64 got = 0;
            fsFileGetSize(&f, &size);
            rc = fsFileRead(&f, 0, s_status, STATUS_MAX, FsReadOption_None, &got);
            fsFileClose(&f);
            probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Error, "T19 read rc=%s size=%lld got=%llu", RC(rc),
                       (long long)size, (unsigned long long)got);
            if (R_SUCCEEDED(rc)) {
                s_status[got] = '\0';
                if (size > STATUS_MAX) probe_logl(&s_log, ProbeLevel_Warning, "T19 file is over %d bytes: the end is not read", STATUS_MAX);
                unsigned lines = 0, running = 0, not_listed = 0, not_started = 0, other = 0;
                for (char *p = s_status; *p;) {
                    char *eol = strchr(p, '\n');
                    if (eol) *eol = '\0';
                    size_t n = strlen(p);
                    if (n && p[n - 1] == '\r') p[n - 1] = '\0';
                    if (p[0]) {
                        const ProbeStatusKind k = probe_status_kind(p);
                        lines++;
                        if (k == ProbeStatus_Running) running++;
                        else if (k == ProbeStatus_NotListed) not_listed++;
                        else if (k == ProbeStatus_NotStarted) not_started++;
                        else other++;
                        if (lines <= STATUS_LINES)
                            probe_logl(&s_log, k == ProbeStatus_Running ? ProbeLevel_Verbose : ProbeLevel_Info, "T19 line [%s] %.200s",
                                       probe_status_kind_name(k), p);
                    }
                    if (!eol) break;
                    p = eol + 1;
                }
                s_facts.plugins_running = (int)running;
                s_facts.plugins_stopped = (int)not_started;
                probe_log(&s_log, "T19 status lines=%u running=%u not_listed=%u not_started=%u other=%u", lines, running,
                          not_listed, not_started, other);
            }
        }
    } else {
        probe_logl(&s_log, ProbeLevel_Info, "T19 no status file: kaiHEN absent, or it has not started its plugins");
    }

#ifdef __SWITCH2__
    Service ro;
    Result rc = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(rc)) {
        Service hen;
        rc = kaihenOpenHomebrewSession(&ro, &hen);
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Warning, "T19 HEN homebrew session rc=%s", RC(rc));
        if (R_SUCCEEDED(rc)) {
            u32 count = 0;
            rc = henGetPluginCount(&hen, &count);
            probe_log(&s_log, "T19 HEN published plugins rc=%s count=%u", RC(rc), (unsigned)count);
            for (u32 i = 0; R_SUCCEEDED(rc) && i < count && i < PLUGINS_LISTED; i++) {
                HenPluginName name;
                memset(&name, 0, sizeof(name));
                rc = henGetPluginName(&hen, i, &name);
                name.name[sizeof(name.name) - 1] = '\0';
                probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Verbose : ProbeLevel_Warning, "T19 HEN published [%u] rc=%s \"%s\"", (unsigned)i,
                           RC(rc), name.name);
            }
            serviceClose(&hen);
        }
    } else {
        probe_logl(&s_log, ProbeLevel_Warning, "T19 no HEN session (ldr:ro override rc=%s)", RC(rc));
    }
#endif

    // The folders on the SD, names only.
    if (s_sd.fs_open) {
        FsDir dir;
        Result rc = fsFsOpenDirectory(&s_sd.fs, PLUGINS_DIR, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &dir);
        if (R_FAILED(rc)) {
            probe_logl(&s_log, ProbeLevel_Info, "T19 %s rc=%s", PLUGINS_DIR, RC(rc));
        } else {
            static FsDirectoryEntry entries[PLUGINS_LISTED + 1];
            s64 read = 0;
            rc = fsDirRead(&dir, &read, PLUGINS_LISTED + 1, entries);
            probe_log(&s_log, "T19 %s rc=%s entries=%d", PLUGINS_DIR, RC(rc), (int)read);
            for (s64 i = 0; R_SUCCEEDED(rc) && i < read && i < PLUGINS_LISTED; i++) {
                probe_logl(&s_log, ProbeLevel_Verbose, "T19 sd [%2d] %s \"%s\"", (int)i,
                           entries[i].type == FsDirEntryType_Dir ? "dir " : "file", entries[i].name);
                // kaiHEN 1.0.0 moves a loose .nso into its folder, over the one there.
                if (entries[i].type == FsDirEntryType_File && !strncmp(entries[i].name, "boreale-", 8) && strstr(entries[i].name, ".nso"))
                    probe_logl(&s_log, ProbeLevel_Warning, "T19 delete %s/%s: kaiHEN would move it over the plugin in its folder",
                               PLUGINS_DIR, entries[i].name);
            }
            if (read > PLUGINS_LISTED) probe_logl(&s_log, ProbeLevel_Debug, "T19 list cut at %d entries", PLUGINS_LISTED);
            fsDirClose(&dir);
        }
    }
    t_end("T19");
}

// ---- T24: the probe's own kaiHEN plugin (plugin/main.c) ----
//
// The same services and reads from a program of its own. The plugin is copied to
// the card by hand and does nothing unless armed: this trial arms it (one run),
// asks HEN to start it and reads its file. HEN starts it
// with its plugin commands (libkaihen/protocol.h).

#ifdef __SWITCH2__
// The result on the card, into s_plugin; false when there is none to show.
static bool plugin_read(void)
{
    static char text[PROBE_PLUGIN_FILE_MAX];
    const size_t n = sd_read_text(PROBE_PLUGIN_RESULT, text, sizeof(text));
    probe_plugin_parse(text, n, &s_plugin);
    return s_plugin.present;
}

#endif

static void t24_plugin(void)
{
    t_begin("T24", "the boreale-probe plugin: services and reads from a program of its own");
#ifdef __SWITCH2__
    if (!sd_exists(PLUGIN_NSO)) {
        probe_logl(&s_log, ProbeLevel_Warning, "T24 no %s: copy the plugin to the card first", PLUGIN_NSO);
        result("plugin not on the card");
        t_end("T24");
        return;
    }
    // The write trials ticked for this run are asked of the plugin too.
    static const char *const WRITE_TRIALS[] = {"T31", "T31", "T32", "T32", "T33", "T33", "T34", "T35", "T36"};
    unsigned writes = 0;
    for (int i = 0; i < ProbeWrite_Count; i++)
        if (probe_mask_has(s_run.mask, probe_test_index(WRITE_TRIALS[i]))) writes |= 1u << i;
    // The plugin's writes wait for the rescue as the app's do.
    if (writes && !rescue_ready("T24")) writes = 0;
    char arm[128];
    const size_t arm_len = probe_plugin_arm_text(arm, sizeof(arm), writes);
    if (writes) probe_log(&s_log, "T24 the plugin is asked for the ticked writes too (0x%03X)", writes);
    if (!sd_write_text(PROBE_PLUGIN_ARM, arm, arm_len)) {
        probe_logl(&s_log, ProbeLevel_Error, "T24 could not write %s", PROBE_PLUGIN_ARM);
        result("could not arm the plugin");
        t_end("T24");
        return;
    }
    const Result rc = plugin_start("T24", PLUGIN_NAME);
    const char *old = rc == HEN_TOO_OLD ? probe_hen_why(hen_read().support) : NULL;
    if (rc == HEN_UNKNOWN)
        probe_logl(&s_log, ProbeLevel_Warning, "T24 this kaiHEN cannot start a plugin from a homebrew (%s can)", CONSOLE_KAIHEN_MIN);
    // The plugin removes the request as it starts, then writes as it goes.
    bool started = !sd_exists(PROBE_PLUGIN_ARM);
    for (int i = 0; rc == 0 && i < PLUGIN_WAIT_S * 4; i++) {
        started = !sd_exists(PROBE_PLUGIN_ARM);
        if (started && plugin_read() && s_plugin.finished) break;
        if (!started && i >= 20) break;   // 5 s and the request is still there
        svcSleepThread(250ULL * 1000000ULL);
    }
    // A request nobody took is withdrawn.
    if (!started) fsFsDeleteFile(&s_sd.fs, PROBE_PLUGIN_ARM);
    s_have_plugin = started && plugin_read();
    if (!s_have_plugin) {
        probe_logl(&s_log, ProbeLevel_Warning, "T24 no result: started=%d rc=%s newer=%d", started ? 1 : 0, RC(rc), s_plugin.newer ? 1 : 0);
        if (old) result("%s", old);
        else result(rc == HEN_UNKNOWN ? "this kaiHEN cannot start it (rc %s)" : "no result (rc %s)", RC(rc));
    } else {
        probe_logl(&s_log, s_plugin.finished ? ProbeLevel_Info : ProbeLevel_Warning, "T24 result finished=%d crashed_in=\"%s\" skipped=%u",
                   s_plugin.finished ? 1 : 0, s_plugin.crashed, (unsigned)s_plugin.skip_count);
        result("%s%s", s_plugin.finished ? "read" : "stopped at ", s_plugin.finished ? "" : s_plugin.crashed);
        static char text[PROBE_PLUGIN_FILE_MAX];
        const size_t n = sd_read_text(PROBE_PLUGIN_RESULT, text, sizeof(text));
        for (size_t at = 0; at < n;) {
            const char *end = memchr(text + at, '\n', n - at);
            if (!end) break;
            const size_t len = (size_t)(end - (text + at));
            if (len > 5 && !strncmp(text + at, "pctl:", 5)) probe_log(&s_log, "T24 %.*s", (int)len, text + at);
            at += len + 1;
        }
    }
#endif
    t_end("T24");
}

// ---- T20, T21: the HOME-button LED and the HOME-button block (lot OQ4 of plans/boreale/etude-oqb-updater-2026-12-20.md) ----
//
// The probe cannot see the LED or press HOME: it sets, waits and logs, and the
// person at the console says what happened (README, workbench#1048). Nothing
// here is persistent: every pattern is finite or carries a timeout, an "off"
// pattern is sent at the end whatever happened, and every block of HOME is
// ended in the same function that began it.

#define LED_PADS_MAX    8
#define LED_PULSE_CYCLES 2                  // the finite pulse: it must stop by itself
#define LED_PULSE_WAIT_MS 6000
#define LED_TIMEOUT_NS  (4ULL * 1000000000ULL)   // the endless pulse: the timeout must stop it
#define LED_TIMEOUT_WAIT_MS 8000
#define HOME_WINDOW_SECONDS 10                // each T21 window

// Waits `ms`, keeping the applet loop alive; false when the system asked the
// program to close.
static bool wait_ms(unsigned ms)
{
    const u64 until = now_ms() + ms;
    while (now_ms() < until) {
        if (!appletMainLoop()) return false;
        if (skip_requested()) return true;   // B: on to the next step, which still ends what this one began
        svcSleepThread(100ULL * 1000000ULL);
    }
    return true;
}

static void led_to_nx(const ProbeLedPattern *in, HidsysNotificationLedPattern *out)
{
    memset(out, 0, sizeof(*out));
    out->baseMiniCycleDuration = in->base_duration;
    out->totalMiniCycles       = in->mini_cycles ? (u8)(in->mini_cycles - 1) : 0;
    out->totalFullCycles       = in->full_cycles;
    out->startIntensity        = in->start_intensity;
    for (unsigned i = 0; i < 16; i++) {
        out->miniCycles[i].ledIntensity     = in->intensity[i];
        out->miniCycles[i].transitionSteps  = in->steps[i];
        out->miniCycles[i].finalStepDuration = in->hold[i];
    }
}

static void led_off_all(const HidsysUniquePadId *pads, s32 count)
{
    ProbeLedPattern off;
    probe_led_off(&off);
    HidsysNotificationLedPattern nx;
    led_to_nx(&off, &nx);
    for (s32 i = 0; i < count; i++) {
        const Result rc = hidsysSetNotificationLedPattern(&nx, pads[i]);
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Verbose : ProbeLevel_Warning, "T20 off pad[%d] rc=%s", (int)i, RC(rc));
    }
}

// T20: a pattern on the HOME button of each controller hidsys lists: first a
// finite pulse (it must stop on its own), then an endless one with a timeout (the
// timeout must stop it), then off. Watch the controllers: the log says when each
// should start and stop, and the verdict is what the person sees.
static HidsysUniquePadId s_pads[LED_PADS_MAX];

static void t20_led(void)
{
    t_begin("T20", "HOME-button LED (hidsys)");
    probe_log(&s_log, "T20 applet_type=%d hos=%u.%u.%u (LED needs 7.0.0+, the timeout form 9.0.0+)", (int)appletGetAppletType(),
              (unsigned)HOSVER_MAJOR(hosversionGet()), (unsigned)HOSVER_MINOR(hosversionGet()), (unsigned)HOSVER_MICRO(hosversionGet()));
    Result rc = hidsysInitialize();
    probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Debug : ProbeLevel_Error, "T20 hidsysInitialize rc=%s", RC(rc));
    if (R_FAILED(rc)) {
        probe_log(&s_log, "T20 verdict=REFUSED (no hidsys session: the LED cannot be driven from this program)");
        t_end("T20");
        return;
    }

    s32 count = 0;
    rc = hidsysGetUniquePadIds(s_pads, LED_PADS_MAX, &count);
    probe_log(&s_log, "T20 hidsysGetUniquePadIds rc=%s count=%d", RC(rc), (int)count);
    if (R_FAILED(rc) || count <= 0) {
        probe_logl(&s_log, ProbeLevel_Warning, "T20 no controller to light: pair a Joy-Con or a Pro Controller and run again");
        hidsysExit();
        t_end("T20");
        return;
    }
    if (count > LED_PADS_MAX) count = LED_PADS_MAX;
    for (s32 i = 0; i < count; i++) {
        HidsysUniquePadType type = (HidsysUniquePadType)0;
        HidNpadInterfaceType iface = (HidNpadInterfaceType)0;
        const Result rt = hidsysGetUniquePadType(s_pads[i], &type);
        const Result ri = hidsysGetUniquePadInterface(s_pads[i], &iface);
        probe_log(&s_log, "T20 pad[%d] type rc=%s value=%d interface rc=%s value=%d", (int)i, RC(rt), (int)type, RC(ri), (int)iface);
    }

    ProbeLedPattern pulse, endless;
    probe_led_pulse(&pulse, LED_PULSE_CYCLES);
    probe_led_pulse(&endless, 0);
    if (!probe_led_pattern_ok(&pulse) || !probe_led_pattern_finite(&pulse) || !probe_led_pattern_ok(&endless)) {
        probe_logl(&s_log, ProbeLevel_Error, "T20 internal: the pattern is not valid, nothing sent");
        hidsysExit();
        t_end("T20");
        return;
    }
    HidsysNotificationLedPattern nx_pulse, nx_endless;
    led_to_nx(&pulse, &nx_pulse);
    led_to_nx(&endless, &nx_endless);

    // (a) the finite pulse, on every pad at once.
    unsigned a_ok = 0;
    probe_log(&s_log, "T20 (a) finite pulse, %d full cycles, base=%u: expect a fade up and down, then dark by itself within %d s",
              LED_PULSE_CYCLES, (unsigned)pulse.base_duration, LED_PULSE_WAIT_MS / 1000);
    for (s32 i = 0; i < count; i++) {
        probe_logl(&s_log, ProbeLevel_Verbose, "T20 (a) setting pad[%d]", (int)i);
        rc = hidsysSetNotificationLedPattern(&nx_pulse, s_pads[i]);
        if (R_SUCCEEDED(rc)) a_ok++;
        probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Info : ProbeLevel_Warning, "T20 (a) pad[%d] rc=%s", (int)i, RC(rc));
    }
    bool alive = wait_ms(LED_PULSE_WAIT_MS);
    probe_log(&s_log, "T20 (a) done accepted=%u/%d: was the light off again by now? (the person notes it)", a_ok, (int)count);

    // (b) the endless pulse with a timeout.
    unsigned b_ok = 0;
    if (alive) {
        probe_log(&s_log, "T20 (b) endless pulse with a %d s timeout: expect it to run, then stop by itself near %d s",
                  (int)(LED_TIMEOUT_NS / 1000000000ULL), (int)(LED_TIMEOUT_NS / 1000000000ULL));
        for (s32 i = 0; i < count; i++) {
            probe_logl(&s_log, ProbeLevel_Verbose, "T20 (b) setting pad[%d]", (int)i);
            rc = hidsysSetNotificationLedPatternWithTimeout(&nx_endless, s_pads[i], LED_TIMEOUT_NS);
            if (R_SUCCEEDED(rc)) b_ok++;
            probe_logl(&s_log, R_SUCCEEDED(rc) ? ProbeLevel_Info : ProbeLevel_Warning, "T20 (b) pad[%d] rc=%s", (int)i, RC(rc));
        }
        alive = wait_ms(LED_TIMEOUT_WAIT_MS);
        probe_log(&s_log, "T20 (b) done accepted=%u/%d: did it stop by itself near the timeout? (the person notes it)", b_ok, (int)count);
    }

    // Whatever happened: dark.
    led_off_all(s_pads, count);
    probe_log(&s_log, "T20 summary pads=%d finite_ok=%u timeout_ok=%u off_sent=1 exit_requested=%d", (int)count, a_ok, b_ok, alive ? 0 : 1);
    result("%d pad(s), calls ok %u/%u: say what you saw", (int)count, a_ok, b_ok);
    hidsysExit();
    t_end("T20");
}

// One window of T21: HOME_WINDOW_SECONDS during which the person presses HOME
// (a short press, then a long one) while the loop counts focus changes. A press
// that goes through takes the focus away from the program.
static unsigned home_window(const char *tag, bool *exit_requested)
{
    unsigned changes = 0;
    int focus = (int)appletGetFocusState();
    const u64 until = now_ms() + (u64)HOME_WINDOW_SECONDS * 1000ULL;
    probe_log(&s_log, "T21 %s window %d s: press HOME now (a short press, then a long one)", tag, HOME_WINDOW_SECONDS);
    while (now_ms() < until) {
        if (!appletMainLoop()) {
            *exit_requested = true;
            probe_logl(&s_log, ProbeLevel_Warning, "T21 %s: the system asked the program to close", tag);
            break;
        }
        if (skip_requested()) {
            probe_log(&s_log, "T21 %s: skipped from the pad", tag);
            break;
        }
        const int f = (int)appletGetFocusState();
        if (f != focus) {
            changes++;
            probe_log(&s_log, "T21 %s focus %d -> %d (change %u)", tag, focus, f, changes);
            focus = f;
        }
        svcSleepThread(100ULL * 1000000ULL);
    }
    probe_log(&s_log, "T21 %s window over focus_changes=%u", tag, changes);
    return changes;
}

// T21: does appletBeginBlockingHomeButton make HOME ignored? A window with the
// block, one with the short-and-long form, and a control window without any, to
// show that a press does move the focus here.
static void t21_home_block(void)
{
    t_begin("T21", "HOME-button block (applet)");
    probe_log(&s_log, "T21 applet_type=%d focus=%d (the block belongs to the application functions: a refusal is an answer)",
              (int)appletGetAppletType(), (int)appletGetFocusState());
    bool exit_requested = false;

    probe_logl(&s_log, ProbeLevel_Debug, "T21 appletBeginBlockingHomeButton(0)");
    const Result rc_a = appletBeginBlockingHomeButton(0);
    probe_logl(&s_log, R_SUCCEEDED(rc_a) ? ProbeLevel_Info : ProbeLevel_Warning, "T21 appletBeginBlockingHomeButton rc=%s", RC(rc_a));
    unsigned changes_a = 0;
    if (R_SUCCEEDED(rc_a)) {
        changes_a = home_window("block", &exit_requested);
        const Result re = appletEndBlockingHomeButton();   // always paired with the begin above
        probe_logl(&s_log, R_SUCCEEDED(re) ? ProbeLevel_Debug : ProbeLevel_Warning, "T21 appletEndBlockingHomeButton rc=%s", RC(re));
    }

    unsigned changes_b = 0;
    Result rc_b = 0;
    if (!exit_requested) {
        probe_logl(&s_log, ProbeLevel_Debug, "T21 appletBeginBlockingHomeButtonShortAndLongPressed(0)");
        rc_b = appletBeginBlockingHomeButtonShortAndLongPressed(0);
        probe_logl(&s_log, R_SUCCEEDED(rc_b) ? ProbeLevel_Info : ProbeLevel_Warning, "T21 appletBeginBlockingHomeButtonShortAndLongPressed rc=%s",
                   RC(rc_b));
        if (R_SUCCEEDED(rc_b)) {
            changes_b = home_window("block-short-long", &exit_requested);
            const Result re = appletEndBlockingHomeButtonShortAndLongPressed();
            probe_logl(&s_log, R_SUCCEEDED(re) ? ProbeLevel_Debug : ProbeLevel_Warning, "T21 appletEndBlockingHomeButtonShortAndLongPressed rc=%s",
                       RC(re));
        }
    }

    unsigned changes_c = 0;
    if (!exit_requested) changes_c = home_window("control", &exit_requested);

    const ProbeHomeVerdict va = probe_home_verdict((u32)rc_a, changes_a, changes_c);
    const ProbeHomeVerdict vb = probe_home_verdict((u32)rc_b, changes_b, changes_c);
    result("block=%s short-long=%s", probe_home_verdict_name(va), probe_home_verdict_name(vb));
    probe_logl(&s_log, va == ProbeHome_NotBlocked ? ProbeLevel_Warning : ProbeLevel_Info,
               "T21 verdict block=%s block-short-long=%s control_changes=%u (UNKNOWN: no press seen in the control window)",
               probe_home_verdict_name(va), probe_home_verdict_name(vb), changes_c);
    t_end("T21");
}

// ---- T22, T23: the direct link between two consoles (probe_ldn.c; study plans/playshelf/etude-liaison-directe-2026-12-22) ----

static bool link_alive(void)
{
    if (!appletMainLoop()) s_closing = true;   // said once: kept
    return !s_closing && !skip_requested();
}

static bool link_closing(void)
{
    if (!appletMainLoop()) s_closing = true;
    return s_closing;
}

static void direct_link(ProbeLdnRole role, const char *id, const char *what)
{
    t_begin(id, what);
    const ProbeLdnHost host = {&s_log, now_ms, link_alive, link_closing};
    char verdict[PROBE_RESULT_MAX] = "";
    probe_ldn_run(role, &host, verdict, sizeof(verdict));
    result("%s", verdict);
    t_end(id);
}

static void t22_link_open(void)
{
    direct_link(ProbeLdnRole_Open, "T22", "direct link (ldn), opening side");
}

static void t23_link_join(void)
{
    direct_link(ProbeLdnRole_Join, "T23", "direct link (ldn), joining side");
}

// ---- the screen: the list, the confirmation, the run ----

typedef void (*TestFn)(void);

// The order of PROBE_TESTS (probe_menu.c).
static const TestFn TEST_FNS[] = {
    t0_context, t1_services, t2_pctl_reads, t4_play_timer, t3_play_log, t14_applications, t25_reads, t30_reads, t12_resources,
    t17_running_application, t18_syscalls, t19_plugin_status, t27_pctl_forced, t20_led, t21_home_block, t26_display,
    t28_network, t29_sd, t42_homebrew, t40_write_pin_direct, t41_rescue, t31_write_rating, t32_write_level, t33_write_alarm, t34_write_timer, t35_write_clock, t36_write_unlock,
    t37_write_pin, t24_plugin, t38_final_unpair, t39_final_delete, t22_link_open, t23_link_join,
    t13_applet,
};

static void run_selected(ProbeMask mask)
{
    sd_log_open();
    s_t0 = armGetSystemTick();   // the run's clock starts with the run, not with the screen
    day_start();
    probe_log_init(&s_log, sd_write, &s_sd, day_ms);
    mask = probe_mask_for(mask, s_host);
    probe_run_init(&s_run, mask);
    s_run.host = s_host;
    probe_facts_init(&s_facts);
    s_have_run = false;
    s_have_plugin = false;
    s_backup_taken = false;
    s_rescue_failed = s_rescue_proven = s_pin_ours = false;
    s_rescue_started = s_rescue_old = s_rescue_silent = s_rescue_open = false;
    build_context();
    s_facts.host = s_host;
    s_facts.launch = probe_launch_from_applet((int)appletGetAppletType());
    s_in_run = true;
    probe_log(&s_log, "Boreale probe %s (%s). Send this file and the report back.", PROBE_VERSION, PROBE_FLAVOR);
    probe_log(&s_log, "selected %u trials, ui=%s", probe_mask_count(mask), s_screen ? "screen" : "headless");
    if (!s_sd.file_open) probe_logl(&s_log, ProbeLevel_Warning, "the SD log could not be opened (%s)", LOG_PATH);
    if (s_sdtest_leftover) probe_logl(&s_log, ProbeLevel_Warning, "T29 the test file of a run that did not end was erased at start");
    probe_logl(&s_log, ProbeLevel_Debug, "mask=0x%06x conf found=%d schema=%u may_write=%d ui_mode=%d", (unsigned)mask, s_conf.found,
               (unsigned)s_conf.schema, s_conf.may_write, (int)s_conf.ui);
    if (s_screen) probe_logl(&s_log, ProbeLevel_Debug, "screen %ux%u", (unsigned)s_display.width, (unsigned)s_display.height);
    draw_run(false);

    // Ticking a trial that fell last time is trying it again.
    probe_state_forgive(&s_state, mask);
    s_state.active   = true;
    s_state.selected = mask;
    s_state.done     = 0;
    s_state.current  = PROBE_TEST_COUNT;
    s_state.step[0]  = '\0';
    state_save();

    const size_t n = sizeof(TEST_FNS) / sizeof(TEST_FNS[0]);
    if (n != PROBE_TEST_COUNT) probe_logl(&s_log, ProbeLevel_Error, "internal: %u functions for %u trials", (unsigned)n, (unsigned)PROBE_TEST_COUNT);
    for (size_t i = 0; i < n && i < PROBE_TEST_COUNT && !s_closing; i++) {
        if (!probe_mask_has(mask, i)) continue;
        s_skip = false;
        probe_log_module(&s_log, PROBE_TESTS[i].id);
        probe_run_begin(&s_run, i, &s_log);
        draw_run(false);
        s_state.current = i;
        s_state.step[0] = '\0';
        state_save();   // before the first call of the trial: a fall is blamed on it
        const u64 t = now_ms();
        TEST_FNS[i]();
        probe_run_end(&s_run, i, &s_log, s_skip, (uint32_t)(now_ms() - t));
        probe_logl(&s_log, ProbeLevel_Debug, "%s in %u ms, %u errors, %u warnings", probe_run_status_name(s_run.status[i]), (unsigned)s_run.ms[i],
                   s_run.errors[i], s_run.warnings[i]);
        probe_log_module(&s_log, NULL);
        s_state.done |= (ProbeMask)1u << i;
        s_state.current = PROBE_TEST_COUNT;
        s_state.step[0] = '\0';
        state_save();
        if (!appletMainLoop()) s_closing = true;
    }

    probe_log(&s_log, "done lines=%u cut=%u errors=%u warnings=%u", s_log.lines, s_log.cut, s_log.by_level[ProbeLevel_Error],
              s_log.by_level[ProbeLevel_Warning]);
    static char report[REPORT_MAX];
    static char svc[3000];
    svc[0] = '\0';
    if (s_run.status[probe_test_index("T1")] != ProbeRun_Off)
        probe_services_table(svc, sizeof(svc), s_services, s_service_count);
    if (s_run.status[probe_test_index("T1")] != ProbeRun_Off) {
        s_facts.services = s_services;
        s_facts.count    = s_service_count;
    }
    s_have_run = true;
    static char apps[PROBE_APPS_TEXT_MAX + 8192];
    probe_apps_text(apps, PROBE_APPS_TEXT_MAX, &s_facts);
    probe_log_block(&s_log, "apps", apps);
    if (s_have_plugin) {
        probe_plugin_facts(&s_plugin, &s_plugin_facts);
        static char side[8192];
        probe_plugin_compare(side, sizeof(side), &s_facts, &s_plugin);
        probe_log_block(&s_log, "plugin", side);
        const size_t used = strlen(apps);
        snprintf(apps + used, sizeof(apps) - used, "\n%s", side);
    }
    const size_t rn = probe_report(report, sizeof(report), PROBE_FLAVOR, PROBE_VERSION, s_context, svc, apps, &s_run, s_log.lines);
    probe_logl(&s_log, ProbeLevel_Verbose, "report %u bytes", (unsigned)rn);
    if (!sd_write_text(REPORT_PATH, report, rn)) probe_logl(&s_log, ProbeLevel_Warning, "the report could not be written (%s)", REPORT_PATH);
    {   // a copy that keeps its place when the next run takes the newest one's
        char stamp[24], path[160];
        probe_report_stamp((long long)time(NULL), stamp, sizeof(stamp));
        snprintf(path, sizeof(path), REPORT_STAMPED, stamp);
        if (sd_write_text(path, report, rn)) prune_reports();
    }
    s_state.active  = false;
    s_state.current = PROBE_TEST_COUNT;
    state_save();   // a clean end: the next start has nothing to recover
    s_in_run = false;
    sd_log_close();
    draw_run(true);
}

typedef enum {
    PKey_None, PKey_Up, PKey_Down, PKey_Left, PKey_Right, PKey_A, PKey_B, PKey_X, PKey_Y, PKey_L, PKey_R, PKey_ZL, PKey_ZR, PKey_Plus
} PKey;

#define REPEAT_AFTER_MS 350
#define REPEAT_EVERY_MS 60

// Waits for a press, Up and Down repeating while held; PKey_B when the system
// asks the program to close.
static PKey wait_key(void)
{
    static u64 next_repeat;
    for (;;) {
        if (!appletMainLoop()) {
            s_closing = true;
            return PKey_B;
        }
        padUpdate(&s_pad);
        u64 d = padGetButtonsDown(&s_pad);
        const u64 held = padGetButtons(&s_pad) & (HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_Down | HidNpadButton_StickLDown);
        const u64 now = now_ms();
        if (d & (HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_Down | HidNpadButton_StickLDown)) next_repeat = now + REPEAT_AFTER_MS;
        else if (held && now >= next_repeat) {
            d |= held;
            next_repeat = now + REPEAT_EVERY_MS;
        }
        if (d & (HidNpadButton_Up | HidNpadButton_StickLUp)) return PKey_Up;
        if (d & (HidNpadButton_Down | HidNpadButton_StickLDown)) return PKey_Down;
        if (d & (HidNpadButton_Left | HidNpadButton_StickLLeft)) return PKey_Left;
        if (d & (HidNpadButton_Right | HidNpadButton_StickLRight)) return PKey_Right;
        if (d & HidNpadButton_A) return PKey_A;
        if (d & (HidNpadButton_B | HidNpadButton_Minus)) return PKey_B;
        if (d & HidNpadButton_X) return PKey_X;
        if (d & HidNpadButton_Y) return PKey_Y;
        if (d & HidNpadButton_L) return PKey_L;
        if (d & HidNpadButton_R) return PKey_R;
        if (d & HidNpadButton_ZL) return PKey_ZL;
        if (d & HidNpadButton_ZR) return PKey_ZR;
        if (d & HidNpadButton_Plus) return PKey_Plus;
        svcSleepThread(16ULL * 1000000ULL);
    }
}

// L and R go round the tabs, as in the apps.
static ProbeTab tab_beside(ProbeTab tab, PKey key)
{
    return (ProbeTab)(((int)tab + (key == PKey_R ? 1 : ProbeTab_Count - 1)) % ProbeTab_Count);
}

// ---- the journal ----

// The end of a run's log, from a whole line.
static void journal_read(void)
{
    const char *path = s_journal.previous ? LOG_PREVIOUS : LOG_PATH;
    size_t got = 0;
    bool cut = false;
    FsFile f;
    if (s_sd.fs_open && R_SUCCEEDED(fsFsOpenFile(&s_sd.fs, path, FsOpenMode_Read, &f))) {
        s64 size = 0;
        if (R_SUCCEEDED(fsFileGetSize(&f, &size)) && size > 0) {
            const s64 from = size > (s64)JOURNAL_BYTES ? size - (s64)JOURNAL_BYTES : 0;
            u64 read = 0;
            if (R_SUCCEEDED(fsFileRead(&f, from, s_journal.text, JOURNAL_BYTES, FsReadOption_None, &read))) got = (size_t)read;
            cut = from > 0;
        }
        fsFileClose(&f);
    }
    s_journal.text[got] = '\0';
    char *start = s_journal.text;
    if (cut && (start = strchr(s_journal.text, '\n'))) start++;
    probe_journal_load(&s_journal.log, start);
}

static void journal_to(size_t row)
{
    const size_t n = s_journal.log.shown_count;
    s_journal.cursor = n && row < n ? row : n ? n - 1 : 0;
    if (s_journal.cursor < s_journal.first) s_journal.first = s_journal.cursor;
    if (s_journal.cursor >= s_journal.first + PROBE_VIEW_JOURNAL_ROWS) s_journal.first = s_journal.cursor + 1 - PROBE_VIEW_JOURNAL_ROWS;
    if (s_journal.first + PROBE_VIEW_JOURNAL_ROWS > n) s_journal.first = n > PROBE_VIEW_JOURNAL_ROWS ? n - PROBE_VIEW_JOURNAL_ROWS : 0;
}

static void journal_last(void) { journal_to(s_journal.log.shown_count); }

// A choice over the journal: the index, or -1.
static int journal_pick(const char *title, size_t count, size_t cursor)
{
    s_journal.pick_title  = title;
    s_journal.pick_count  = count;
    s_journal.pick_cursor = cursor < count ? cursor : 0;
    for (;;) {
        s_view.scene = Scene_Picker;
        present(false);
        const PKey k = wait_key();
        if (k == PKey_Up) s_journal.pick_cursor = (s_journal.pick_cursor + count - 1) % count;
        else if (k == PKey_Down) s_journal.pick_cursor = (s_journal.pick_cursor + 1) % count;
        else if (k == PKey_A) return (int)s_journal.pick_cursor;
        else if (k == PKey_B || s_closing) return -1;
    }
}

static void journal_level(void)
{
    static const char *const NAMES[] = {"Error", "Warning", "Info", "Debug", "Verbose"};
    for (int i = 0; i < 5; i++) s_journal.pick_options[i] = NAMES[i];
    const int i = journal_pick("Level shown", 5, (size_t)s_journal.log.max_level);
    if (i < 0) return;
    probe_journal_filter(&s_journal.log, (BlLogLevel)i, s_journal.log.module);
    journal_last();
}

static void journal_module(void)
{
    s_journal.pick_options[0] = "All";
    size_t at = 0;
    for (size_t i = 0; i < s_journal.log.module_count; i++) {
        s_journal.pick_options[i + 1] = s_journal.log.modules[i];
        if (!strcmp(s_journal.log.modules[i], s_journal.log.module)) at = i + 1;
    }
    const int i = journal_pick("Module", s_journal.log.module_count + 1, at);
    if (i < 0) return;
    char module[BL_LOG_MODULE_MAX];
    snprintf(module, sizeof(module), "%s", i ? s_journal.log.modules[i - 1] : "");
    probe_journal_filter(&s_journal.log, s_journal.log.max_level, module);
    journal_last();
}

static void journal_next_error(void)
{
    const long at = probe_journal_next_error(&s_journal.log, s_journal.cursor);
    if (at >= 0) journal_to((size_t)at);
}

// Returns the tab to go to; ProbeTab_Trials for B.
static ProbeTab view_journal(void)
{
    static bool started;
    if (!started) {
        probe_journal_init(&s_journal.log);
        started = true;
    }
    s_journal.previous = 0;
    s_journal.column   = -1;
    journal_read();
    journal_last();
    for (;;) {
        s_view.scene = Scene_Journal;
        present(false);
        const PKey k = wait_key();
        if (s_closing || k == PKey_B) return ProbeTab_Trials;
        const bool column = s_journal.column >= 0;
        switch (k) {
        case PKey_L:
        case PKey_R:     return tab_beside(ProbeTab_Journal, k);
        case PKey_Left:  s_journal.column = -1; break;
        case PKey_Right: if (!column) s_journal.column = ProbeColumn_Run; break;
        case PKey_Up:
            if (column) s_journal.column = (s_journal.column + ProbeColumn_Count - 1) % ProbeColumn_Count;
            else if (s_journal.cursor) journal_to(s_journal.cursor - 1);
            break;
        case PKey_Down:
            if (column) s_journal.column = (s_journal.column + 1) % ProbeColumn_Count;
            else journal_to(s_journal.cursor + 1);
            break;
        case PKey_ZL:    journal_level(); break;
        case PKey_ZR:    journal_module(); break;
        case PKey_X:     journal_read(); journal_last(); break;
        case PKey_A:
            if (!column) {
                if (s_journal.cursor >= s_journal.log.shown_count) break;
                s_view.scene = Scene_Line;
                present(false);
                for (PKey c = wait_key(); c != PKey_A && c != PKey_B && !s_closing; c = wait_key()) {}
            } else if (s_journal.column == ProbeColumn_Run) {
                s_journal.previous = !s_journal.previous;
                journal_read();
                journal_last();
            } else if (s_journal.column == ProbeColumn_Level) journal_level();
            else if (s_journal.column == ProbeColumn_Module) journal_module();
            else if (s_journal.column == ProbeColumn_NextError) journal_next_error();
            else journal_last();
            break;
        default:         break;
        }
    }
}

// ---- the report and the about page ----

// What the apps could do, from the last run of this start.
static ProbeTab view_apps(void)
{
    s_view.scene = Scene_Apps;
    for (;;) {
        present(false);
        const PKey k = wait_key();
        if (s_closing || k == PKey_B) return ProbeTab_Trials;
        if (k == PKey_L || k == PKey_R) return tab_beside(ProbeTab_Apps, k);
        if (k == PKey_Up && s_apps_scroll) s_apps_scroll--;
        if (k == PKey_Down && s_apps_scroll < probe_view_apps_scroll_max()) s_apps_scroll++;
    }
}

// The newest report as QR codes, until B.
static void view_share(void)
{
    static ProbeShare share;
    static ProbeParsed parsed;
    static char text[PROBE_REPORT_FILE_MAX + 1];
    const size_t n = sd_read_text(REPORT_PATH, text, sizeof(text));
    probe_report_parse(&parsed, text, n);
    probe_share_build(&share, &parsed);
    s_view.share = &share;
    s_view.share_page = 0;
    s_view.scene = Scene_Share;
    for (;;) {
        present(false);
        const PKey k = wait_key();
        if (s_closing || k == PKey_B) break;
        if (k == PKey_Left && s_view.share_page) s_view.share_page--;
        else if (k == PKey_Right && s_view.share_page + 1 < share.count) s_view.share_page++;
    }
    s_view.scene = Scene_Text;
}

// Scrolls a text tab until the person leaves it.
static ProbeTab view_scroll(ProbeTab tab, const char *text)
{
    s_view.tab   = tab;
    s_view.text  = text;
    s_view.first = 0;
    s_view.scene = Scene_Text;
    for (;;) {
        present(false);
        const PKey k = wait_key();
        if (s_closing || k == PKey_B) return ProbeTab_Trials;
        if (k == PKey_L || k == PKey_R) return tab_beside(tab, k);
        if (k == PKey_Y && tab == ProbeTab_Report) view_share();
        else if (k == PKey_Up && s_view.first) s_view.first--;
        else if (k == PKey_Down && s_view.first + PROBE_VIEW_TEXT_ROWS < s_view.lines) s_view.first++;
    }
}

// The newest report, and where the last run stopped, read on the console.
static ProbeTab view_report(void)
{
    static char text[REPORT_MAX + 640];
    size_t n = sd_read_text(REPORT_PATH, text, REPORT_MAX);
    char run[640];
    const size_t rn = probe_state_format(&s_state, run, sizeof(run));
    if (rn && n + rn + 40 < sizeof(text)) n += (size_t)snprintf(text + n, sizeof(text) - n, "\n\nprobe.run (where the last run stood):\n%s", run);
    return view_scroll(ProbeTab_Report, text);
}

// ---- updates ----

// The settings and what was last seen, kept in probe.conf.
static void conf_save(void)
{
    if (!s_conf.may_write) return;
    static char text[768];
    const size_t n = probe_conf_write(&s_conf, s_conf.mask, text, sizeof(text));
    if (n) sd_write_text(CONF_PATH, text, n);
}

static void today(char out[11])
{
    const time_t now = time(NULL);
    struct tm day;
    out[0] = '\0';
    if (localtime_r(&now, &day)) strftime(out, 11, "%Y-%m-%d", &day);
}

// The dialog on screen while a transfer runs: B stops it.
typedef struct {
    ProbeUpdateView view;
    u64             drawn;
} Busy;

static bool busy_tick(void *ctx, uint64_t got, uint64_t total)
{
    Busy *busy = (Busy *)ctx;
    padUpdate(&s_pad);
    if ((padGetButtonsDown(&s_pad) & HidNpadButton_B) || !appletMainLoop()) return false;
    const u64 now = now_ms();
    if (now - busy->drawn < 100) return true;
    busy->drawn = now;
    busy->view.progress = busy->view.progress >= 0.0f && total ? (float)((double)got / (double)total) : busy->view.progress;
    s_view.update = &busy->view;
    present(false);
    return true;
}

// Asks GitHub for the latest release, and remembers what it said.
static ProbeCheck update_check(ProbeManifest *m, char *err, size_t errcap)
{
    static char json[4096];
    Busy busy = {{"Updates", "Checking for updates\xe2\x80\xa6", -1.0f, NULL, NULL, "cancel"}, 0};
    busy_tick(&busy, 0, 0);
    ProbeGet get = {.url = PROBE_MANIFEST_URL, .buf = json, .cap = sizeof(json), .tick = busy_tick, .ctx = &busy};
    const long status = probe_net_get(&get, err, errcap);
    s_view.update = NULL;
    if (!status) return ProbeCheck_Failed;
    ProbeCheck check = ProbeCheck_None;
    if (status == 200) {
        if (!probe_manifest_parse(m, json, get.len, strcmp(PROBE_FLAVOR, "switch2") ? "switch" : "switch2")) {
            snprintf(err, errcap, "the release could not be read");
            return ProbeCheck_Failed;
        }
        check = probe_version_compare(m->version, PROBE_VERSION) > 0 ? ProbeCheck_Newer : ProbeCheck_Latest;
    } else if (status != 404) {
        snprintf(err, errcap, "the server answered %ld", status);
        return ProbeCheck_Failed;
    }
    today(s_conf.update_checked);
    snprintf(s_conf.update_latest, sizeof(s_conf.update_latest), "%s", status == 200 ? m->version : "");
    conf_save();
    return check;
}

// Downloads beside this file, checks, swaps. True when the new one is in place.
static bool update_install(const ProbeManifest *m, char *err, size_t errcap)
{
    const size_t len = s_self ? strlen(s_self) : 0;
    char fresh[300], url[256];
    if (len < 4 || strcasecmp(s_self + len - 4, ".nro") || (size_t)snprintf(fresh, sizeof(fresh), "%s.new", s_self) >= sizeof(fresh) ||
        !probe_update_url(m, url, sizeof(url))) {
        snprintf(err, errcap, "this start does not say which file to replace");
        return false;
    }
    Busy busy = {{"Updates", "Downloading\xe2\x80\xa6", 0.0f, NULL, NULL, "cancel"}, 0};
    busy_tick(&busy, 0, 0);
    ProbeGet get = {.url = url, .file = fresh, .max = m->size, .tick = busy_tick, .ctx = &busy};
    const long status = probe_net_get(&get, err, errcap);
    s_view.update = NULL;
    bool done = false;
    if (status == 200) {
        const char *bad = probe_update_check_file(fresh, m);
        if (bad) snprintf(err, errcap, "%s", bad);
        else if (!(done = probe_update_install(fresh, s_self))) snprintf(err, errcap, "the file could not be replaced");
    } else if (status) {
        snprintf(err, errcap, "the server answered %ld", status);
    }
    if (!done) remove(fresh);
    return done;
}

// The update dialog over the About tab. `check` is what is already known.
static void update_dialog(ProbeCheck check)
{
    ProbeManifest m = {0};
    char err[96] = "", body[320], last[64];
    for (;;) {
        probe_update_body(body, sizeof(body), check, PROBE_VERSION, m.version[0] ? m.version : s_conf.update_latest, err);
        last[0] = '\0';
        if (s_conf.update_checked[0]) snprintf(last, sizeof(last), " Last checked %s.", s_conf.update_checked);
        const size_t n = strlen(body);
        snprintf(body + n, sizeof(body) - n, "%s\nCheck for updates every day: %s.", last, s_conf.update_daily ? "on" : "off");
        const ProbeUpdateView view = {"Updates", body, -1.0f, check == ProbeCheck_Newer && m.version[0] ? "update now" : "check now",
                                      s_conf.update_daily ? "every day: off" : "every day: on", "later"};
        s_view.update = &view;
        present(false);
        const PKey k = wait_key();
        s_view.update = NULL;
        if (s_closing || k == PKey_B) return;
        if (k == PKey_Y) {
            s_conf.update_daily = !s_conf.update_daily;
            conf_save();
        } else if (k == PKey_A && check == ProbeCheck_Newer && m.version[0]) {
            snprintf(body, sizeof(body),
                     "Boreale probe will download version %s, check it, put it in place of this one and restart on it. Your settings are kept.",
                     m.version);
            const ProbeUpdateView confirm = {"Update now", body, -1.0f, "update now", NULL, "later"};
            s_view.update = &confirm;
            present(false);
            PKey c = wait_key();
            while (c != PKey_A && c != PKey_B && !s_closing) c = wait_key();
            s_view.update = NULL;
            if (c != PKey_A) continue;
            if (update_install(&m, err, sizeof(err))) {
                if (envHasNextLoad()) envSetNextLoad(s_self, s_self);
                s_closing = true;   // the new one takes over (or the menu, to start it)
                return;
            }
            check = ProbeCheck_Failed;
        } else if (k == PKey_A) {
            err[0] = '\0';
            check = update_check(&m, err, sizeof(err));
        }
    }
}

// The standard facts of a homebrew: name, version, author, licence, source, credits.
static ProbeTab view_about(void)
{
    static char text[2048];
    probe_about_text(text, sizeof(text), PROBE_FLAVOR, PROBE_VERSION);
    s_view.first = 0;
    for (;;) {
        s_view.tab   = ProbeTab_About;
        s_view.text  = text;
        s_view.scene = Scene_Text;
        present(false);
        const PKey k = wait_key();
        if (s_closing || k == PKey_B) return ProbeTab_Trials;
        if (k == PKey_L || k == PKey_R) return tab_beside(ProbeTab_About, k);
        if (k == PKey_Up && s_view.first) s_view.first--;
        else if (k == PKey_Down && s_view.first + PROBE_VIEW_TEXT_ROWS < s_view.lines) s_view.first++;
        else if (k == PKey_A) update_dialog(probe_update_known(PROBE_VERSION, s_conf.update_latest));
        if (s_closing) return ProbeTab_Trials;
    }
}

// ---- two reports ----

static char       s_report_file[PROBE_REPORT_FILE_MAX + 1];
static ProbeParsed s_parsed[2];

static size_t report_read(const char *name)
{
    char path[160];
    snprintf(path, sizeof(path), LOG_DIR "/%.63s", name);
    return sd_read_text(path, s_report_file, sizeof(s_report_file));
}

// Every report on the card, the newest first. Files only: no service is asked.
static void reports_read(void)
{
    memset(&s_reports, 0, sizeof(s_reports));
    if (!s_sd.fs_open) return;
    FsDir dir;
    if (R_FAILED(fsFsOpenDirectory(&s_sd.fs, LOG_DIR, FsDirOpenMode_ReadFiles, &dir))) return;
    for (;;) {
        static FsDirectoryEntry entries[16];
        s64 got = 0;
        if (R_FAILED(fsDirRead(&dir, &got, 16, entries)) || got <= 0) break;
        for (s64 i = 0; i < got; i++) {
            if (!probe_list_is_report(entries[i].name)) continue;
            const size_t len = report_read(entries[i].name);
            probe_list_add(&s_reports, entries[i].name, s_report_file, len, &s_parsed[0]);
        }
    }
    fsDirClose(&dir);
    probe_list_sort(&s_reports);
}

// Both files again, the older on the left. False when one is no longer readable.
static bool reports_compare(size_t first, size_t second)
{
    const size_t pick[2] = {first, second};
    for (int i = 0; i < 2; i++) {
        s_sides[i] = s_reports.items[pick[i]];
        const size_t len = report_read(s_sides[i].name);
        if (probe_report_parse(&s_parsed[i], s_report_file, len) != ProbeFile_Ok) return false;
    }
    int a = probe_parsed_newer(&s_parsed[0], &s_parsed[1]) ? 1 : 0;
    probe_compare(&s_diff, &s_parsed[a], &s_parsed[!a]);
    if (a) {
        const ProbeListed t = s_sides[0];
        s_sides[0] = s_sides[1];
        s_sides[1] = t;
    }
    return true;
}

static ProbeTab view_compare(void)
{
    reports_read();
    s_view.cursor_report = 0;
    s_view.picked = -1;
    bool shown = false;   // the comparison is on screen
    for (;;) {
        s_view.scene = shown ? Scene_Compare : Scene_Reports;
        present(false);
        const PKey k = wait_key();
        if (s_closing) return ProbeTab_Trials;
        if (k == PKey_L || k == PKey_R) return tab_beside(ProbeTab_Compare, k);
        if (shown) {
            if (k == PKey_B) {
                shown = false;
                s_view.picked = -1;
            } else if (k == PKey_Up && s_view.first) s_view.first--;
            else if (k == PKey_Down && s_view.first + PROBE_VIEW_COMPARE_ROWS < s_view.lines) s_view.first++;
            continue;
        }
        const size_t n = s_reports.count;
        if (k == PKey_B) {
            if (s_view.picked < 0) return ProbeTab_Trials;
            s_view.picked = -1;
        } else if (k == PKey_X) {
            reports_read();
            s_view.cursor_report = 0;
            s_view.picked = -1;
        } else if (k == PKey_Up && n) s_view.cursor_report = (s_view.cursor_report + n - 1) % n;
        else if (k == PKey_Down && n) s_view.cursor_report = (s_view.cursor_report + 1) % n;
        else if (k == PKey_A && n && s_reports.items[s_view.cursor_report].kind == ProbeFile_Ok) {
            if (s_view.picked < 0) s_view.picked = (int)s_view.cursor_report;
            else if ((size_t)s_view.picked == s_view.cursor_report) s_view.picked = -1;
            else if (reports_compare((size_t)s_view.picked, s_view.cursor_report)) {
                shown = true;
                s_view.first = 0;
            } else {
                reports_read();
                s_view.cursor_report = 0;
                s_view.picked = -1;
            }
        }
    }
}

// The other tabs, until the person comes back to the trials.
static void tabs(ProbeTab tab)
{
    while (tab != ProbeTab_Trials && !s_closing)
        tab = tab == ProbeTab_Apps ? view_apps() : tab == ProbeTab_Journal ? view_journal() : tab == ProbeTab_Report ? view_report() :
              tab == ProbeTab_Compare ? view_compare() : view_about();
}

// The highlight glides to the cursor's row.
static void glide(void)
{
    const float from = s_view.focus, to = (float)s_view.cursor;
    s_view.scene = Scene_Menu;
    if (from - to <= 1.0f && to - from <= 1.0f)
        for (int i = 1; i < 5; i++) {
            const float t = 1.0f - (float)i / 5.0f;
            s_view.focus = to + (from - to) * t * t;
            present(false);
        }
    s_view.focus = to;
}

// The list. Returns the mask to run, or 0 to leave.
static ProbeMask menu(const char *notice, ProbeMask start)
{
    s_view.mask   = probe_mask_for(start, s_host);
    s_view.cursor = 0;
    s_view.focus  = 0.0f;
    s_view.notice = notice;
    for (;;) {
        s_view.scene = Scene_Menu;
        present(false);
        const PKey k = wait_key();
        switch (k) {
        case PKey_Up:
            do s_view.cursor = s_view.cursor ? s_view.cursor - 1 : PROBE_TEST_COUNT - 1;
            while (!probe_test_applies(s_view.cursor, s_host));
            glide();
            break;
        case PKey_Down:
            do s_view.cursor = s_view.cursor + 1 < PROBE_TEST_COUNT ? s_view.cursor + 1 : 0;
            while (!probe_test_applies(s_view.cursor, s_host));
            glide();
            break;
        case PKey_X:    s_view.mask = probe_mask_for(probe_mask_defaults(), s_host); break;
        case PKey_Y: {
            const ProbeMask reads = probe_mask_for(probe_mask_reads(), s_host);
            s_view.mask = (s_view.mask & reads) == reads ? probe_mask_for(probe_mask_defaults(), s_host) : reads;
            break;
        }
        case PKey_ZR:   // every trial one console can run; each that acts still asks
            for (size_t i = 0; i < PROBE_TEST_COUNT && !s_closing; i++) {
                if (!probe_test_applies(i, s_host) || PROBE_TESTS[i].ask_each || probe_mask_has(s_view.mask, i)) continue;
                if (!probe_test_acts(i)) {
                    s_view.mask = probe_mask_toggle(s_view.mask, i);
                    continue;
                }
                s_view.cursor = i;
                s_view.focus = (float)i;
                s_view.scene = Scene_Confirm;
                present(false);
                PKey c = wait_key();
                while (c != PKey_A && c != PKey_B && c != PKey_Plus && !s_closing) c = wait_key();
                if (c == PKey_Plus) break;
                if (c == PKey_A) s_view.mask = probe_mask_confirmed(s_view.mask, i);
            }
            break;
        case PKey_A:
            if (probe_test_acts(s_view.cursor) && !probe_mask_has(s_view.mask, s_view.cursor)) {
                s_view.scene = Scene_Confirm;   // a trial that acts is ticked only after this
                present(false);
                PKey c = wait_key();
                while (c != PKey_A && c != PKey_B && !s_closing) c = wait_key();
                if (c == PKey_A) s_view.mask = probe_mask_confirmed(s_view.mask, s_view.cursor);
            } else {
                s_view.mask = probe_mask_toggle(s_view.mask, s_view.cursor);
            }
            break;
        case PKey_L:
        case PKey_R:    tabs(tab_beside(ProbeTab_Trials, k)); break;
        case PKey_Plus: return s_view.mask;
        case PKey_B:    return 0;
        default:        break;
        }
        if (s_closing) return 0;
    }
}

// The screen's state file: "begin" before the console is touched, "ok" once a
// frame was drawn, "done" after a clean exit.
static void ui_state(const char *word)
{
    sd_write_text(STATE_PATH, word, strlen(word));
}

int main(int argc, char **argv)
{
    s_self = argc > 0 && argv[0] ? argv[0] : NULL;
    s_t0 = armGetSystemTick();
    smInitialize();   // libnx's default init closes it again
    sd_mount();
    // A run cut inside T29 left its file: it goes now, by its exact name.
    if (strcmp(entry_kind(SD_TEST_PATH), "file") == 0) s_sdtest_leftover = sdtest_remove(NULL);
    {
        char text[768];
        const size_t n = sd_read_text(CONF_PATH, text, sizeof(text));
        probe_conf_parse(&s_conf, n ? text : NULL, n);
    }
    s_host = probe_host();
    // A run that did not come back: blame it, and start from what it had left.
    char fell_step[PROBE_STEP_MAX];
    const size_t fell = state_load(fell_step);
    ProbeMask start = s_conf.mask & ~s_state.crashed;
    static char fell_notice[200];
    const char *notice = NULL;
    if (fell < PROBE_TEST_COUNT) {
        start = probe_mask_unasked(probe_state_resume(&s_state)) ? probe_mask_unasked(probe_state_resume(&s_state)) : start;
        if (fell_step[0])
            snprintf(fell_notice, sizeof(fell_notice), "The last run stopped in %s at %s: skipped now. The rest is ticked.",
                     PROBE_TESTS[fell].id, fell_step);
        else
            snprintf(fell_notice, sizeof(fell_notice), "The last run stopped in %s: unticked. The trials it had not run are ticked.",
                     PROBE_TESTS[fell].id);
        notice = fell_notice;
    }
    // A write that did not end: said before anything else. Nothing is put back here:
    // ticking its trial again does that first.
    backup_load(&s_backup);
    if (s_backup.pending) {
        static char unfinished[200];
        for (int i = 0; i < ProbeWrite_Count; i++) {
            if (!(s_backup.pending >> i & 1u)) continue;
            snprintf(unfinished, sizeof(unfinished), "%s was left changed. Check parental controls, or tick %s again to put it back.",
                     PROBE_WRITES[i].name, PROBE_WRITES[i].trial);
            unfinished[0] = (char)toupper((unsigned char)unfinished[0]);
            notice = unfinished;
            break;
        }
    }
    // Said over everything else: whoever does not know it is locked out.
    if (fell == probe_test_index("T40"))
        notice = "The last run stopped while setting the PIN. Try PIN " PROBE_TEST_PIN "; if refused, T39 removes parental controls.";
    char state[16];
    sd_read_text(STATE_PATH, state, sizeof(state));
    const bool want_screen = probe_ui_wanted(s_conf.ui, state[0] ? state : NULL, PROBE_SCREEN_PROVEN);

    if (want_screen) {
        ui_state("begin");
        if (start_font() && start_display()) {
            padConfigureInput(1, HidNpadStyleSet_NpadStandard);
            padInitializeDefault(&s_pad);
            s_screen   = true;
            s_have_pad = true;
            // A first frame proves the display: only then is the mark moved on.
            s_view.scene  = Scene_Menu;
            s_view.focus  = 0.0f;
            s_view.mask   = start;
            s_view.notice = notice;
            present(false);
            ui_state("ok");
        } else {
            ui_state("done");   // it failed cleanly: not a freeze, the next start tries again
        }
    }

    if (s_screen) {
        // The daily look, only when the person turned it on; offline it says nothing.
        char day[11];
        today(day);
        if (day[0] && probe_update_due(s_conf.update_daily, s_conf.update_checked, day)) {
            ProbeManifest m = {0};
            char err[96] = "";
            update_check(&m, err, sizeof(err));
        }
        if (!notice && probe_update_known(PROBE_VERSION, s_conf.update_latest) == ProbeCheck_Newer) {
            static char newer[96];
            snprintf(newer, sizeof(newer), "Boreale probe %s is available: press A on the About tab.", s_conf.update_latest);
            notice = newer;
        }
        if (!notice && !s_conf.found) notice = "No saved selection yet: the defaults are ticked.";
        for (;;) {
            const ProbeMask mask = menu(notice, start);
            if (!mask || s_closing) break;
            s_conf.mask = mask;   // the reads only are written: a trial that acts is never kept
            conf_save();
            run_selected(mask);
            if (s_closing) break;
            if (s_window_lost) {   // nothing can be drawn any more: any button leaves
                wait_key();
                break;
            }
            notice = "The previous log was kept as probe-" PROBE_FLAVOR ".previous.log.";
            start  = probe_mask_unasked(mask);   // the direct link is confirmed for each run
            // A: back to the list; X: what the apps could do; R: the run's journal; + or B: quit.
            PKey k = wait_key();
            while (k != PKey_A && k != PKey_X && k != PKey_R && k != PKey_Plus && k != PKey_B && !s_closing) k = wait_key();
            if (k == PKey_X) tabs(ProbeTab_Apps);
            else if (k == PKey_R) tabs(ProbeTab_Journal);
            else if (k != PKey_A) break;
        }
    } else {
        // No screen: the saved reads, and the trials that act only if the file asks for them.
        run_selected((s_conf.mask | s_conf.acts) & ~s_state.crashed);
    }

    if (s_screen || s_window_lost) {
        ui_state("done");
        if (s_screen) framebufferClose(&s_display.fb);
        font_close(&s_font);
        probe_view_display_font(NULL);
        font_close(&s_title_font);
        probe_scene_close();
        plExit();
    }
    sd_unmount();
    smExit();
    return 0;
}
