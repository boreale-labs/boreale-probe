// probe_menu — see probe_menu.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_menu.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bl_kv.h"
#include "bl_log.h"

#define ACTS_LED \
    "Lights the HOME button of each paired controller for a few seconds. It stops by itself and an off pattern is sent at the end."
#define ACTS_HOME \
    "Asks the system to ignore the HOME button for three 10 s windows, then gives it back. Not run on a console yet: if the program is killed inside a window, the block may last until a restart."
#define ACTS_DISPLAY \
    "Draws a moving test picture with the graphics processor for about 8 s, then gives the screen back. Not run on a console yet: if it freezes, hold POWER to turn the console off. The next start says where it stopped."
#define ACTS_NET \
    "Uses the Internet: it fetches from boreale.dev, our site, with no console id and no account. No Nintendo server. On your network it looks for a Lantern server and, if your apps have a broker set, signs in and publishes nothing. B stops it."
#define ACTS_SD \
    "Writes a test file of up to 512 MB in the probe's folder, reads it back and erases it, keeping 1 GB free. It also sizes an empty file at 4 GB to learn the card's format. No other file is touched. B stops it."
#define ACTS_HOMEBREW \
    "Creates /switch/boreale-probe-test with a small file, reads it back and removes both. Left alone if the folder is there already."
#define ACTS_PLUGIN \
    "Starts the boreale-probe plugin you copied to /kaihen/plugins. It only reads. If it freezes, restart the console; it does not start with kaiHEN."
// The writes (probe_write.h). Each one: the value is read and saved on the card,
// written back as it is, changed, then put back, and read back every time.
#define W_HOW " The value in place is saved on the card, written back as it is, changed, then put back. A console that refuses stops it at the first write."
#define ACTS_W_RATING "Changes the rating body, then the VR restriction, for a second each." W_HOW
#define ACTS_W_LEVEL "Changes the restriction level, then the custom age, for a second each: restrictions differ meanwhile." W_HOW
#define ACTS_W_ALARM "Turns the time-is-up alarm the other way, then starts and stops the play timer. Left alone while the timer counts." W_HOW
#define ACTS_W_TIMER "Rewrites the play timer's block, changing the limit of the day after tomorrow only. Needs a PIN; left alone while the timer counts." W_HOW
#define ACTS_W_CLOCK "Moves the network clock 90 s ahead, then back. The console's time shows it for a moment."
#define ACTS_W_UNLOCK "Unlocks parental controls with the PIN stored on the console, then locks again at once. The PIN is never shown or written down."
#define ACTS_W_PIN "Opens the system's PIN screen. A PIN typed there REPLACES yours, or locks a console that had none: type 0000, or leave with B."
#define ACTS_W_PIN_DIRECT "The rescue plugin must answer first. Sets the PIN to 0000; yours is put back after. With NO PIN: 0000 is set, the plugin removes it to prove it can, then 0000 is set again and STAYS (T39 removes it)."
#define ACTS_W_RESCUE "The rescue plugin unlocks with the PIN, then the app locks again. With no PIN it only has to answer. It must answer before every write, this trial ticked or not; if not, nothing more is written."
#define ACTS_W_UNPAIR "Unlinks the phone app from this console. Nothing here can link it again, and Nintendo says unlinking removes the console's restrictions too."
#define ACTS_W_DELETE "Deletes every parental control and the PIN, as the system settings do. Nothing here can put them back: you would set them up again. It also removes a 0000 set by T40."
#define ACTS_LINK \
    "Takes this console off its Wi-Fi for a few minutes: no internet, no FTP, no Home Assistant. Two consoles needed, one on T22 and one on T23. "\
    "It moves 256 MiB each way, twice, keeps nothing, then closes the link and checks that the Wi-Fi is back. Do not press HOME meanwhile."

const ProbeTestInfo PROBE_TESTS[] = {
    {"T0",  "Context: firmware, model, SD folders, how it was started",       NULL, 0,  true,  true,  false, false, false},
    {"T1",  "Services a session opens on, and the verdict GO / NO-GO",        NULL, 2,  false, true,  false, false, false},
    {"T2",  "Parental controls: the read commands, raw",                      NULL, 1,  false, true,  false, false, false},
    {"T4",  "Play timer: limit, remaining time, state",                       NULL, 1,  false, true,  false, false, false},
    {"T3",  "Play log: the newest entries",                                   NULL, 1,  false, true,  false, false, false},
    {"T14", "Installed applications: id, name, flags",                        NULL, 2,  false, true,  false, false, false},
    {"T25", "Games' content database and key service (ncm, spl:mig)",        NULL, 1,  false, true,  false, false, false},
    {"T30", "Album, saves and clocks: counts and states",                NULL, 2,  false, true,  false, false, false},
    {"T12", "Cores, priorities, memory, largest block",                       NULL, 1,  false, true,  false, false, false},
    {"T17", "Which game runs, by every source an NRO can ask",                NULL, 1,  false, true,  false, false, false},
    {"T18", "Eight harmless supervisor calls",                                 NULL, 1,  false, true,  false, false, false},
    {"T19", "/kaihen/plugin-status.txt and the plugins HEN lists",            NULL, 1,  false, true,  false, false, false},
    {"T27", "Parental controls: every known read, forced",              NULL, 2,  false, false, false, false, false},
    {"T20", "HOME-button LED of the paired controllers (you watch it)",       ACTS_LED,  14, false, false, true, false, false},
    {"T21", "HOME-button block: three windows, you press HOME in each",       ACTS_HOME, 32, false, false, true, false, false},
    {"T26", "Display: a moving scene, as PlayGuard and Pulka draw",           ACTS_DISPLAY, 9, false, false, false, false, false},
    {"T28", "Network: HTTPS, a Lantern server, your MQTT broker",            ACTS_NET,  30, false, false, false, false, false},
    {"T29", "SD card: a large file written, read back, erased",         ACTS_SD,   40, false, false, false, false, false},
    {"T42", "SD card: a homebrew folder added in /switch, then removed",  ACTS_HOMEBREW, 2, false, false, false, false, false},
    {"T40", "WRITE: set PIN 0000 without the system screen",          ACTS_W_PIN_DIRECT, 4, false, false, false, false, true},
    {"T41", "WRITE: unlock through the rescue plugin, lock again",     ACTS_W_RESCUE, 20, false, false, false, false, true},
    {"T31", "WRITE: rating body and VR restriction",                  ACTS_W_RATING,  6, false, false, false, false, true},
    {"T32", "WRITE: restriction level and custom settings",           ACTS_W_LEVEL,   8, false, false, false, false, true},
    {"T33", "WRITE: time-is-up alarm and timer counter",              ACTS_W_ALARM,   6, false, false, false, false, true},
    {"T34", "WRITE: daily limits, bedtime and mode",                  ACTS_W_TIMER,   4, false, false, false, false, true},
    {"T35", "WRITE: the network clock",                               ACTS_W_CLOCK,   4, false, false, false, false, true},
    {"T36", "WRITE: unlock with your PIN, then lock again",           ACTS_W_UNLOCK,  5, false, false, false, false, true},
    {"T37", "WRITE: the system's screen that sets the PIN",           ACTS_W_PIN,    60, false, false, true,  false, true},
    {"T24", "kaiHEN plugin: the services from a program of its own",        ACTS_PLUGIN, 40, false, false, false, false, false},
    {"T38", "WRITE, FINAL: unlink the phone app",                     ACTS_W_UNPAIR,  4, false, false, false, false, true},
    {"T39", "WRITE, FINAL: delete the parental controls",             ACTS_W_DELETE,  4, false, false, false, false, true},
    {"T22", "Direct link, this console OPENS it (T23 on the other one)",      ACTS_LINK, 240, false, false, true, true, false},
    {"T23", "Direct link, this console JOINS it (T22 on the other one)",      ACTS_LINK, 240, false, false, true, true, false},
    {"T13", "Applet type, focus and mode for 45 s (HOME, sleep, dock)",       NULL, 45, false, false, true, false, false},
};
const size_t PROBE_TEST_COUNT = sizeof(PROBE_TESTS) / sizeof(PROBE_TESTS[0]);

size_t probe_test_index(const char *id)
{
    if (!id) return PROBE_TEST_COUNT;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if (!strcmp(PROBE_TESTS[i].id, id)) return i;
    return PROBE_TEST_COUNT;
}

bool probe_test_acts(size_t index)
{
    return index < PROBE_TEST_COUNT && PROBE_TESTS[index].warning != NULL;
}

bool probe_test_network(size_t index)
{
    return index < PROBE_TEST_COUNT && !strcmp(PROBE_TESTS[index].id, "T28");
}

bool probe_test_applies(size_t index, ProbeHost host)
{
    if (index >= PROBE_TEST_COUNT) return false;
    // T18 compares with the list kaiHEN gives a plugin, T19 reads kaiHEN's plugins.
    const char *id = PROBE_TESTS[index].id;
    return !(host == ProbeHost_Atmosphere && (!strcmp(id, "T18") || !strcmp(id, "T19") || !strcmp(id, "T24")));
}

// ---- the selection ----

ProbeMask probe_mask_defaults(void)
{
    ProbeMask m = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if ((PROBE_TESTS[i].locked || PROBE_TESTS[i].default_on) && !probe_test_acts(i)) m |= (ProbeMask)1u << i;
    return m;
}

ProbeMask probe_mask_reads(void)
{
    ProbeMask m = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if (!probe_test_acts(i)) m |= (ProbeMask)1u << i;
    return m;
}

ProbeMask probe_mask_for(ProbeMask mask, ProbeHost host)
{
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if (!probe_test_applies(i, host)) mask &= ~((ProbeMask)1u << i);
    return mask;
}

bool probe_mask_has(ProbeMask mask, size_t index)
{
    return index < PROBE_TEST_COUNT && (mask >> index & 1u);
}

ProbeMask probe_mask_toggle(ProbeMask mask, size_t index)
{
    if (index >= PROBE_TEST_COUNT || PROBE_TESTS[index].locked) return mask;
    return mask ^ ((ProbeMask)1u << index);
}

ProbeMask probe_mask_unasked(ProbeMask mask)
{
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if (PROBE_TESTS[i].ask_each || PROBE_TESTS[i].writes) mask &= ~((ProbeMask)1u << i);
    return mask;
}

ProbeMask probe_mask_confirmed(ProbeMask mask, size_t index)
{
    if (index >= PROBE_TEST_COUNT) return mask;
    if (PROBE_TESTS[index].ask_each) {
        for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
            if (PROBE_TESTS[i].ask_each) mask &= ~((ProbeMask)1u << i);
    }
    return mask | (ProbeMask)1u << index;
}

unsigned probe_mask_count(ProbeMask mask)
{
    unsigned n = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) n += probe_mask_has(mask, i) ? 1u : 0u;
    return n;
}

unsigned probe_mask_seconds(ProbeMask mask)
{
    unsigned s = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)
        if (probe_mask_has(mask, i)) s += PROBE_TESTS[i].seconds;
    return s;
}

// ---- the saved selection ----

void probe_conf_defaults(ProbeConf *conf)
{
    memset(conf, 0, sizeof(*conf));
    conf->mask      = probe_mask_defaults();
    conf->ui        = ProbeUi_Auto;
    conf->may_write = true;
    conf->schema    = PROBE_CONF_SCHEMA;
}

typedef struct {
    ProbeConf *conf;
    BlKvFile  *file;
} ConfCtx;

static ProbeMask parse_tests(const char *value, bool acts)
{
    ProbeMask m = 0;   // the locked trials are added back below
    char id[8];
    size_t n = 0;
    for (const char *p = value;; p++) {
        if (*p == ',' || *p == '\0' || *p == ' ') {
            if (n) {
                id[n] = '\0';
                const size_t i = probe_test_index(id);
                if (i < PROBE_TEST_COUNT && probe_test_acts(i) == acts && !PROBE_TESTS[i].ask_each && !PROBE_TESTS[i].writes) m |= (ProbeMask)1u << i;   // tests=: never one that acts; acts=: only those, but for T22, T23 and the writes
                n = 0;
            }
            if (*p == '\0') break;
        } else if (n + 1 < sizeof(id)) {
            id[n++] = *p;
        } else {
            n = 0;   // too long to be an id: dropped with the rest of its word
        }
    }
    for (size_t i = 0; i < PROBE_TEST_COUNT && !acts; i++)
        if (PROBE_TESTS[i].locked) m |= (ProbeMask)1u << i;
    return m;
}

static void on_kv(void *ctx, const char *key, const char *value)
{
    ConfCtx *c = (ConfCtx *)ctx;
    if (!strcmp(key, "tests")) {
        c->conf->mask = parse_tests(value, false);
    } else if (!strcmp(key, "acts")) {
        c->conf->acts = parse_tests(value, true);
    } else if (!strcmp(key, "ui")) {
        if (!strcmp(value, "on")) c->conf->ui = ProbeUi_On;
        else if (!strcmp(value, "off")) c->conf->ui = ProbeUi_Off;
        else c->conf->ui = ProbeUi_Auto;
    } else if (!strcmp(key, "update_daily")) {
        c->conf->update_daily = !strcmp(value, "on");
    } else if (!strcmp(key, "update_checked")) {
        if (strlen(value) == 10) memcpy(c->conf->update_checked, value, 11);
    } else if (!strcmp(key, "update_latest")) {
        if (strlen(value) < sizeof(c->conf->update_latest)) strcpy(c->conf->update_latest, value);
    } else {
        bl_kv_keep(c->file, key, value);
    }
}

void probe_conf_parse(ProbeConf *conf, const char *text, size_t len)
{
    probe_conf_defaults(conf);
    if (!text || !len) return;
    BlKvFile file;
    bl_kv_file_init(&file, conf->kept, sizeof(conf->kept));
    ConfCtx ctx = {conf, &file};
    bl_kv_read(&file, text, len, on_kv, &ctx);
    conf->found         = true;
    conf->schema        = file.schema;
    conf->skipped       = file.skipped;
    conf->kept_len      = file.len;
    conf->kept_overflow = file.overflow;
    conf->may_write     = bl_kv_may_rewrite(&file, PROBE_CONF_SCHEMA);
    if (file.schema > PROBE_CONF_SCHEMA || file.schema == 0) {
        // A newer file is read for nothing: the defaults, and it is left as it is.
        probe_conf_defaults(conf);
        conf->found     = true;
        conf->schema    = file.schema;
        conf->may_write = false;
    }
}

size_t probe_conf_write(const ProbeConf *conf, ProbeMask mask, char *out, size_t cap)
{
    if (!conf || !out || !cap) return 0;
    int n = snprintf(out, cap, "# Boreale probe: what the screen runs (boreale-probe, docs/guide.md).\nschema=%u\ntests=", (unsigned)PROBE_CONF_SCHEMA);
    if (n < 0 || (size_t)n >= cap) return 0;
    size_t len = (size_t)n;
    bool first = true;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!probe_mask_has(mask, i) || probe_test_acts(i) || PROBE_TESTS[i].locked) continue;
        n = snprintf(out + len, cap - len, "%s%s", first ? "" : ",", PROBE_TESTS[i].id);
        if (n < 0 || (size_t)n >= cap - len) return 0;
        len += (size_t)n;
        first = false;
    }
    if (conf->acts) {
        n = snprintf(out + len, cap - len, "\nacts=");
        if (n < 0 || (size_t)n >= cap - len) return 0;
        len += (size_t)n;
        first = true;
        for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
            if (!probe_mask_has(conf->acts, i)) continue;
            n = snprintf(out + len, cap - len, "%s%s", first ? "" : ",", PROBE_TESTS[i].id);
            if (n < 0 || (size_t)n >= cap - len) return 0;
            len += (size_t)n;
            first = false;
        }
    }
    const char *ui = conf->ui == ProbeUi_On ? "on" : conf->ui == ProbeUi_Off ? "off" : "auto";
    n = snprintf(out + len, cap - len, "\nui=%s\n", ui);
    if (n < 0 || (size_t)n >= cap - len) return 0;
    len += (size_t)n;
    // The update settings, only once they say something.
    const char *const extra[3][2] = {{"update_daily", conf->update_daily ? "on" : ""},
                                     {"update_checked", conf->update_checked},
                                     {"update_latest", conf->update_latest}};
    for (int i = 0; i < 3; i++) {
        if (!extra[i][1][0]) continue;
        n = snprintf(out + len, cap - len, "%s=%s\n", extra[i][0], extra[i][1]);
        if (n < 0 || (size_t)n >= cap - len) return 0;
        len += (size_t)n;
    }
    BlKvFile kept;
    memset(&kept, 0, sizeof(kept));
    kept.kept = (char *)conf->kept;
    kept.cap  = sizeof(conf->kept);
    kept.len  = conf->kept_len;
    return bl_kv_write_kept(&kept, out, cap, len);
}

bool probe_ui_wanted(ProbeUiMode mode, const char *state_text, bool screen_proven)
{
    if (mode == ProbeUi_On) return true;
    if (mode == ProbeUi_Off) return false;
    if (screen_proven) return true;
    // Not proven: only a state that says the last start got as far as a frame.
    return state_text == NULL || strncmp(state_text, "begin", 5) != 0;
}

// ---- a run that did not come back ----

void probe_state_init(ProbeRunState *st)
{
    memset(st, 0, sizeof(*st));
    st->current   = PROBE_TEST_COUNT;
    st->may_write = true;
}

static void put_ids(char *out, size_t cap, size_t *len, ProbeMask mask)
{
    bool first = true;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!probe_mask_has(mask, i)) continue;
        const int n = snprintf(out + *len, cap - *len, "%s%s", first ? "" : ",", PROBE_TESTS[i].id);
        if (n < 0 || (size_t)n >= cap - *len) return;
        *len += (size_t)n;
        first = false;
    }
}

size_t probe_state_format(const ProbeRunState *st, char *out, size_t cap)
{
    if (!st || !out || cap < 16) return 0;
    size_t len = 0;
    int n = snprintf(out, cap, "schema=%u\nactive=%d\nselected=", (unsigned)PROBE_RUN_SCHEMA, st->active ? 1 : 0);
    if (n < 0 || (size_t)n >= cap) return 0;
    len = (size_t)n;
    put_ids(out, cap, &len, st->selected);
    n = snprintf(out + len, cap - len, "\ndone=");
    if (n < 0 || (size_t)n >= cap - len) return 0;
    len += (size_t)n;
    put_ids(out, cap, &len, st->done);
    n = snprintf(out + len, cap - len, "\ncurrent=%s\nstep=%s\ncrashed=", st->current < PROBE_TEST_COUNT ? PROBE_TESTS[st->current].id : "", st->step);
    if (n < 0 || (size_t)n >= cap - len) return 0;
    len += (size_t)n;
    put_ids(out, cap, &len, st->crashed);
    n = snprintf(out + len, cap - len, "\ncrashed_steps=%s\n", st->crashed_steps);
    if (n < 0 || (size_t)n >= cap - len) return 0;
    return len + (size_t)n;
}

// Every id in a list, whatever the trial is: the run state records what happened.
static ProbeMask parse_ids(const char *value)
{
    ProbeMask m = 0;
    char id[8];
    size_t n = 0;
    for (const char *p = value;; p++) {
        if (*p == ',' || *p == '\0' || *p == ' ') {
            if (n) {
                id[n] = '\0';
                const size_t i = probe_test_index(id);
                if (i < PROBE_TEST_COUNT) m |= (ProbeMask)1u << i;
                n = 0;
            }
            if (*p == '\0') break;
        } else if (n + 1 < sizeof(id)) {
            id[n++] = *p;
        } else {
            n = 0;
        }
    }
    return m;
}

static void on_state_kv(void *ctx, const char *key, const char *value)
{
    ProbeRunState *st = (ProbeRunState *)ctx;
    if (!strcmp(key, "active")) st->active = value[0] == '1';
    else if (!strcmp(key, "selected")) st->selected = parse_ids(value);
    else if (!strcmp(key, "done")) st->done = parse_ids(value);
    else if (!strcmp(key, "crashed")) st->crashed = parse_ids(value);
    else if (!strcmp(key, "current")) st->current = probe_test_index(value);
    else if (!strcmp(key, "step")) snprintf(st->step, sizeof(st->step), "%s", value);
    else if (!strcmp(key, "crashed_steps")) snprintf(st->crashed_steps, sizeof(st->crashed_steps), "%s", value);
}

void probe_state_parse(ProbeRunState *st, const char *text, size_t len)
{
    probe_state_init(st);
    if (!text || !len) return;
    BlKvFile file;
    char kept[8];
    bl_kv_file_init(&file, kept, sizeof(kept));
    bl_kv_read(&file, text, len, on_state_kv, st);
    if (file.schema != PROBE_RUN_SCHEMA) {
        // A newer (or unreadable) file is not ours to read or to write over.
        probe_state_init(st);
        st->may_write = false;
    }
}

size_t probe_state_recover(ProbeRunState *st, char *step_out)
{
    size_t fell = PROBE_TEST_COUNT;
    if (step_out) step_out[0] = '\0';
    if (st->active && st->current < PROBE_TEST_COUNT) {
        fell = st->current;
        if (st->step[0]) {
            const size_t have = strlen(st->crashed_steps);
            const int n = snprintf(st->crashed_steps + have, sizeof(st->crashed_steps) - have, "%s%s:%s", have ? "," : "",
                                   PROBE_TESTS[fell].id, st->step);
            if (n < 0 || (size_t)n >= sizeof(st->crashed_steps) - have) st->crashed_steps[have] = '\0';   // full: not recorded
            if (step_out) snprintf(step_out, PROBE_STEP_MAX, "%s", st->step);
        } else {
            st->crashed |= (ProbeMask)1u << fell;
        }
    }
    st->active  = false;
    st->current = PROBE_TEST_COUNT;
    st->step[0] = '\0';
    return fell;
}

bool probe_state_step_crashed(const ProbeRunState *st, const char *test_id, const char *step)
{
    char key[PROBE_STEP_MAX + 8];
    snprintf(key, sizeof(key), "%s:%s", test_id, step);
    const size_t kl = strlen(key);
    for (const char *p = st->crashed_steps; *p;) {
        const char *end = strchr(p, ',');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n == kl && !strncmp(p, key, kl)) return true;
        if (!end) break;
        p = end + 1;
    }
    return false;
}

ProbeMask probe_state_resume(const ProbeRunState *st)
{
    return st->selected & ~st->done & ~st->crashed;
}

void probe_state_forgive(ProbeRunState *st, ProbeMask ticked)
{
    st->crashed &= ~ticked;
}

// ---- a run ----

void probe_run_init(ProbeRun *run, ProbeMask mask)
{
    memset(run, 0, sizeof(*run));
    run->mask    = mask;
    run->current = PROBE_TEST_COUNT;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) run->status[i] = probe_mask_has(mask, i) ? ProbeRun_Pending : ProbeRun_Off;
}

void probe_run_begin(ProbeRun *run, size_t index, const ProbeLog *log)
{
    if (index >= PROBE_TEST_COUNT) return;
    run->current        = index;
    run->status[index]  = ProbeRun_Running;
    run->base_errors    = log ? log->by_level[ProbeLevel_Error] : 0;
    run->base_warnings  = log ? log->by_level[ProbeLevel_Warning] : 0;
}

void probe_run_end(ProbeRun *run, size_t index, const ProbeLog *log, bool skipped, uint32_t elapsed_ms)
{
    if (index >= PROBE_TEST_COUNT) return;
    const unsigned e = log ? log->by_level[ProbeLevel_Error] - run->base_errors : 0;
    const unsigned w = log ? log->by_level[ProbeLevel_Warning] - run->base_warnings : 0;
    run->errors[index]   = e;
    run->warnings[index] = w;
    run->ms[index]       = elapsed_ms;
    run->total_ms       += elapsed_ms;
    run->status[index]   = skipped ? ProbeRun_Skipped : e ? ProbeRun_Fail : w ? ProbeRun_Warn : ProbeRun_Ok;
    run->current         = PROBE_TEST_COUNT;
}

void probe_run_result(ProbeRun *run, size_t index, const char *fmt, ...)
{
    if (index >= PROBE_TEST_COUNT) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(run->result[index], PROBE_RESULT_MAX, fmt, ap);
    va_end(ap);
}

void probe_run_tail(ProbeRun *run, const char *line, size_t len)
{
    char copy[PROBE_TAIL_WIDTH + 64];
    if (len > sizeof(copy) - 1) len = sizeof(copy) - 1;
    memcpy(copy, line, len);
    copy[len] = '\0';
    while (len && (copy[len - 1] == '\n' || copy[len - 1] == '\r')) copy[--len] = '\0';

    BlLogLine parsed;
    const bool record = bl_log_parse(copy, &parsed);
    const unsigned at = run->tail_total % PROBE_TAIL_LINES;
    snprintf(run->tail[at], sizeof(run->tail[at]), "%.*s", PROBE_TAIL_WIDTH, record ? parsed.text : copy);
    run->tail_level[at] = record ? bl_log_level_char(parsed.level) : 'I';
    snprintf(run->tail_module[at], sizeof(run->tail_module[at]), "%s", record ? parsed.module : "");
    run->tail_time[at][0] = '\0';
    if (record && parsed.time_known)
        snprintf(run->tail_time[at], sizeof(run->tail_time[at]), "%02u:%02u:%02u.%03u", parsed.h % 24u, parsed.m % 60u, parsed.s % 60u, parsed.ms % 1000u);
    run->tail_total++;
}

const char *probe_run_status_name(ProbeRunStatus status)
{
    switch (status) {
    case ProbeRun_Pending: return "wait";
    case ProbeRun_Running: return "...";
    case ProbeRun_Ok:      return "ok";
    case ProbeRun_Warn:    return "WARN";
    case ProbeRun_Fail:    return "FAIL";
    case ProbeRun_Skipped: return "skip";
    default:               return "";
    }
}

ProbeRunStatus probe_run_worst(const ProbeRun *run)
{
    ProbeRunStatus worst = ProbeRun_Ok;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        const ProbeRunStatus s = run->status[i];
        if (s == ProbeRun_Fail) return ProbeRun_Fail;
        if (s == ProbeRun_Warn) worst = ProbeRun_Warn;
    }
    return worst;
}

// ---- the report ----

typedef struct {
    char  *out;
    size_t cap, len;
} Out;

static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Out *o, const char *fmt, ...)
{
    if (o->len + 1 >= o->cap) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(o->out + o->len, o->cap - o->len, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    o->len += (size_t)n < o->cap - o->len ? (size_t)n : o->cap - o->len - 1;
}

size_t probe_report(char *out, size_t cap, const char *flavor, const char *version, const char *context, const char *services, const char *apps, const ProbeRun *run, unsigned log_lines)
{
    Out o = {out, cap, 0};
    if (!out || !cap) return 0;
    out[0] = '\0';
    put(&o, "Boreale console probe %s (%s): summary\n", version ? version : "?", flavor ? flavor : "?");
    put(&o, "Detail: the log next to this file (%u lines). Paste both in workbench#1048.\n", log_lines);
    put(&o, "schema=%u\n", PROBE_REPORT_SCHEMA);
    if (context && context[0]) put(&o, "%s%s", context, context[strlen(context) - 1] == '\n' ? "" : "\n");
    put(&o, "\n");
    put(&o, "%-4s %-5s %-5s %-6s %s\n", "id", "state", "E/W", "ms", "verdict / what it asks");
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!probe_test_applies(i, run->host)) continue;
        if (run->status[i] == ProbeRun_Off) {
            put(&o, "%-4s %-5s\n", PROBE_TESTS[i].id, "off");
            continue;
        }
        char ew[16];
        snprintf(ew, sizeof(ew), "%u/%u", run->errors[i], run->warnings[i]);
        put(&o, "%-4s %-5s %-5s %-6u %s%s%s\n", PROBE_TESTS[i].id, probe_run_status_name(run->status[i]), ew, (unsigned)run->ms[i],
               run->result[i], run->result[i][0] ? "  -  " : "", PROBE_TESTS[i].title);
    }
    if (services && services[0]) put(&o, "\nServices T1 tried (what each is for in our programs):\n%s", services);
    if (apps && apps[0]) put(&o, "\nWhat the apps could do on this console (from the results above; a session that opens is not a write that works):\n%s", apps);
    put(&o, "\nOverall: %s in %u ms\n", probe_run_status_name(probe_run_worst(run)), (unsigned)run->total_ms);
    return o.len;
}

// ---- the reports kept ----

void probe_report_stamp(long long t, char *out, size_t cap)
{
    if (!out || !cap) return;
    if (t < 1672531200LL) {   // 2023-01-01: the console's clock was never set
        snprintf(out, cap, "nodate");
        return;
    }
    long long days = t / 86400, rem = t % 86400;
    // Civil from days (H. Hinnant): days since 1970-01-01 to y-m-d.
    days += 719468;
    const long long era = days / 146097, doe = days % 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long d = doy - (153 * mp + 2) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    snprintf(out, cap, "%04lld%02lld%02lld-%02lld%02lld%02lld", y, m, d, rem / 3600, rem % 3600 / 60, rem % 60);
}

bool probe_report_is_stamped(const char *name, const char *flavor)
{
    char head[40];
    snprintf(head, sizeof(head), "probe-%s-", flavor);
    const size_t hl = strlen(head), nl = strlen(name), tl = strlen(".report.txt");
    if (nl <= hl + tl || strncmp(name, head, hl) != 0) return false;
    if (strcmp(name + nl - tl, ".report.txt") != 0) return false;
    return nl - hl - tl <= 15;   // the stamp: 15 characters, or "nodate"
}

size_t probe_report_stale(const char (*names)[PROBE_REPORT_NAME_MAX], size_t count, const char *flavor, size_t keep, size_t *stale_out)
{
    size_t idx[64], n = 0;
    for (size_t i = 0; i < count && n < 64; i++)
        if (probe_report_is_stamped(names[i], flavor)) idx[n++] = i;
    if (n <= keep) return 0;
    // Oldest first: by name, which is by stamp; "nodate" sorts after the digits, so it is moved ahead.
    for (size_t a = 1; a < n; a++) {
        const size_t v = idx[a];
        size_t b = a;
        while (b > 0) {
            const bool vn = strstr(names[v], "-nodate.") != NULL, pn = strstr(names[idx[b - 1]], "-nodate.") != NULL;
            const bool before = vn != pn ? vn : strcmp(names[v], names[idx[b - 1]]) < 0;
            if (!before) break;
            idx[b] = idx[b - 1];
            b--;
        }
        idx[b] = v;
    }
    const size_t stale = n - keep;
    for (size_t i = 0; i < stale; i++) stale_out[i] = idx[i];
    return stale;
}
