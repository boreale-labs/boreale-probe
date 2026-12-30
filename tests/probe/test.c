// probe_text: the log line writer, the Result names and the verdict of the console probe.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "check.h"
#include "probe_apps.h"
#include "probe_compare.h"
#include "probe_pctl.h"
#include "probe_sd.h"
#include "probe_plugin.h"
#include "probe_menu.h"
#include "probe_nettest.h"
#include "probe_text.h"

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char     text[2048];
    size_t   len;
    unsigned writes;
} Mem;

static void mem_sink(void *ctx, const char *s, size_t n)
{
    Mem *m = (Mem *)ctx;
    if (m->len + n < sizeof(m->text)) {
        memcpy(m->text + m->len, s, n);
        m->len += n;
        m->text[m->len] = '\0';
    }
    m->writes++;
}

static uint64_t fake_clock(void) { return 1234; }

static void test_lines(void)
{
    Mem m = {{0}, 0, 0};
    ProbeLog log;
    probe_log_init(&log, mem_sink, &m, fake_clock);
    probe_log(&log, "T1 %s rc=%u", "pctl:s", 7u);
    CHECK(m.writes == 1 && log.lines == 1 && log.cut == 0);
    CHECK(strcmp(m.text, "00:00:01.234 I probe T1 pctl:s rc=7\n") == 0);
    probe_log_module(&log, "T1");
    m.len = 0;
    probe_log(&log, "T1 pctl:s rc=%u", 7u);   // the module is not said twice
    CHECK(strcmp(m.text, "00:00:01.234 I T1 pctl:s rc=7\n") == 0);

    // No clock: the time is unknown.
    Mem n = {{0}, 0, 0};
    probe_log_init(&log, mem_sink, &n, NULL);
    probe_log(&log, "plain");
    CHECK(strcmp(n.text, "--:--:--.--- I probe plain\n") == 0);

    // A line over the limit is cut, ends with a newline, and is counted.
    Mem c = {{0}, 0, 0};
    probe_log_init(&log, mem_sink, &c, NULL);
    char big[PROBE_LINE_MAX * 2];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    probe_log(&log, "%s", big);
    CHECK(c.len == PROBE_LINE_MAX - 1);
    CHECK(c.text[c.len - 1] == '\n');
    CHECK(log.cut == 1 && log.lines == 1);

    // Without a sink nothing is written, and nothing crashes.
    probe_log_init(&log, NULL, NULL, NULL);
    probe_log(&log, "nowhere");
    CHECK(log.lines == 1);
}

static void test_levels(void)
{
    Mem m = {{0}, 0, 0};
    ProbeLog log;
    probe_log_init(&log, mem_sink, &m, NULL);
    probe_logl(&log, ProbeLevel_Error, "e");
    probe_logl(&log, ProbeLevel_Warning, "w");
    probe_logl(&log, ProbeLevel_Info, "i");
    probe_logl(&log, ProbeLevel_Debug, "d");
    probe_logl(&log, ProbeLevel_Verbose, "v");
    CHECK(strcmp(m.text, "--:--:--.--- E probe e\n--:--:--.--- W probe w\n--:--:--.--- I probe i\n--:--:--.--- D probe d\n--:--:--.--- V probe v\n") == 0);
    CHECK(log.lines == 5);
    CHECK(probe_level_letter((ProbeLevel)99) == 'I');
}

static void test_block(void)
{
    Mem m = {{0}, 0, 0};
    ProbeLog log;
    probe_log_init(&log, mem_sink, &m, NULL);
    probe_log_block(&log, "pctl", "1006 a\n1031 b\n\nlast");
    CHECK(strcmp(m.text, "--:--:--.--- I probe pctl 1006 a\n--:--:--.--- I probe pctl 1031 b\n--:--:--.--- I probe pctl \n--:--:--.--- I probe pctl last\n") == 0);
    CHECK(log.lines == 4);
    probe_log_block(&log, NULL, NULL);
    CHECK(log.lines == 4);
}

static void test_rc(void)
{
    char s[48];
    probe_rc_text(0, s, sizeof(s));
    CHECK(strcmp(s, "0x00000000 ok") == 0);
    probe_rc_text(0xE15, s, sizeof(s));                  // module 21, description 7
    CHECK(strcmp(s, "0x00000E15 (2021-0007)") == 0);
    probe_rc_text(0x1015, s, sizeof(s));
    CHECK(strcmp(s, "0x00001015 (2021-0008)") == 0);
    char tiny[6];
    probe_rc_text(0xE15, tiny, sizeof(tiny));            // truncated, still terminated
    CHECK(strlen(tiny) == 5);
    probe_rc_text(1, NULL, 0);                           // no crash

    CHECK(probe_sm_hint(0xE15) && strcmp(probe_sm_hint(0xE15), "service not registered") == 0);
    CHECK(probe_sm_hint(0x1015) && strcmp(probe_sm_hint(0x1015), "not allowed") == 0);
    CHECK(probe_sm_hint(0x415) && strcmp(probe_sm_hint(0x415), "sm not initialized") == 0);
    CHECK(probe_sm_hint(0x202) == NULL);                 // module 2 is not sm
    CHECK(probe_sm_hint(0x1415) == NULL);                // description 10: unknown
    CHECK(probe_sm_hint(0) == NULL);
}

static void test_services(void)
{
    // The table: no empty, over-long (sm names are 8 bytes) or repeated name.
    CHECK(PROBE_SERVICE_COUNT > 20);
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) {
        const char *n = PROBE_SERVICE_NAMES[i];
        CHECK(n && n[0] && strlen(n) <= 8);
        for (size_t j = i + 1; j < PROBE_SERVICE_COUNT; j++) CHECK(strcmp(n, PROBE_SERVICE_NAMES[j]) != 0);
    }
    // What the verdict looks for is in the table.
    bool pctl = false, pdm = false, ns = false;
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) {
        pctl = pctl || strncmp(PROBE_SERVICE_NAMES[i], "pctl", 4) == 0;
        pdm  = pdm || strcmp(PROBE_SERVICE_NAMES[i], "pdm:qry") == 0;
        ns   = ns || strcmp(PROBE_SERVICE_NAMES[i], "ns:am2") == 0;
    }
    CHECK(pctl && pdm && ns);
}

static void test_verdict(void)
{
    ProbeVerdict v;
    ProbeService all_open[] = { {"pctl:s", 0, true}, {"pdm:qry", 0, true}, {"ns:am2", 0, true}, {"psm", 0xE15, true} };
    probe_verdict(all_open, 4, &v);
    CHECK(v.kind == ProbeVerdict_Go && v.pctl && v.pdm && v.ns);
    CHECK(v.tried == 4 && v.opened == 3 && v.refused == 1);
    CHECK(strcmp(probe_verdict_name(v.kind), "GO") == 0);

    ProbeService only_pctl[] = { {"pctl:a", 0, true}, {"pdm:qry", 0x1015, true} };
    probe_verdict(only_pctl, 2, &v);
    CHECK(v.kind == ProbeVerdict_Partial && v.pctl && !v.pdm);
    CHECK(strcmp(probe_verdict_name(v.kind), "PARTIAL") == 0);

    // Only inert services open: still a partial answer, not a go.
    ProbeService only_set[] = { {"set:sys", 0, true}, {"pctl:s", 0x1015, true}, {"pdm:qry", 0x1015, true} };
    probe_verdict(only_set, 3, &v);
    CHECK(v.kind == ProbeVerdict_Partial && v.opened == 1);

    ProbeService none[] = { {"pctl:s", 0x1015, true}, {"pdm:qry", 0xE15, true} };
    probe_verdict(none, 2, &v);
    CHECK(v.kind == ProbeVerdict_NoGo && v.opened == 0 && v.refused == 2);
    CHECK(strcmp(probe_verdict_name(v.kind), "NO-GO") == 0);

    // A service not tried does not count either way (the probe stopped early).
    ProbeService skipped[] = { {"pctl:s", 0, false}, {"pdm:qry", 0, false} };
    probe_verdict(skipped, 2, &v);
    CHECK(v.kind == ProbeVerdict_NoGo && v.tried == 0);

    probe_verdict(NULL, 0, &v);
    CHECK(v.kind == ProbeVerdict_NoGo);
}

static void test_app_agreement(void)
{
    const uint64_t sw1 = 0x0100000000001000ULL, sw2 = 0x0400000000001000ULL;
    CHECK(probe_app_id_class(sw1) == 0x01 && probe_app_id_class(sw2) == 0x04 && probe_app_id_class(0) == 0);
    CHECK(probe_app_agreement(0, sw2, sw2, false, 0) == ProbeApp_Agree);
    CHECK(probe_app_agreement(0, sw2, sw2, true, sw2) == ProbeApp_Agree);
    CHECK(probe_app_agreement(0, sw1, sw2, false, 0) == ProbeApp_Differ);
    CHECK(probe_app_agreement(0, sw2, sw2, true, sw1) == ProbeApp_Differ);
    // pm:dmnt refused (the Switch 2 case of the precedent): only the others speak.
    CHECK(probe_app_agreement(0x1015, 0, sw2, false, 0) == ProbeApp_OnlyOne);
    CHECK(probe_app_agreement(0x1015, sw2, sw2, false, 0) == ProbeApp_OnlyOne);   // rc wins over a stale program
    CHECK(probe_app_agreement(0, sw2, 0, true, sw2) == ProbeApp_OnlyOne);
    CHECK(probe_app_agreement(0x1015, 0, 0, false, 0) == ProbeApp_NoneSeen);
    CHECK(strcmp(probe_app_agreement_name(ProbeApp_Agree), "AGREE") == 0);
    CHECK(strcmp(probe_app_agreement_name(ProbeApp_Differ), "DIFFER") == 0);
    CHECK(strcmp(probe_app_agreement_name(ProbeApp_OnlyOne), "ONLY-ONE") == 0);
    CHECK(strcmp(probe_app_agreement_name(ProbeApp_NoneSeen), "NONE") == 0);
}

static void test_svc_list(void)
{
    CHECK(!probe_svc_in_overlay_list(0x00));
    CHECK(probe_svc_in_overlay_list(0x01) && probe_svc_in_overlay_list(0x29));
    CHECK(!probe_svc_in_overlay_list(0x2A) && !probe_svc_in_overlay_list(0x33));
    CHECK(probe_svc_in_overlay_list(0x34) && probe_svc_in_overlay_list(0x35) && !probe_svc_in_overlay_list(0x36));
    CHECK(probe_svc_in_overlay_list(0x40) && probe_svc_in_overlay_list(0x45) && !probe_svc_in_overlay_list(0x46));
    CHECK(probe_svc_in_overlay_list(0x51) && probe_svc_in_overlay_list(0x52) && !probe_svc_in_overlay_list(0x53));
    CHECK(!probe_svc_in_overlay_list(0x65));   // svcGetProcessList
}

static void test_status_lines(void)
{
    CHECK(probe_status_kind("sys-haze: running") == ProbeStatus_Running);
    CHECK(probe_status_kind("BAD-ONE: Not Started (stage load, rc 0x1234)") == ProbeStatus_NotStarted);
    CHECK(probe_status_kind("x: not listed (not ready after 5 s)") == ProbeStatus_NotListed);
    CHECK(probe_status_kind("not started but running?") == ProbeStatus_NotStarted);   // the failure wins
    CHECK(probe_status_kind("") == ProbeStatus_Other);
    CHECK(probe_status_kind(NULL) == ProbeStatus_Other);
    CHECK(strcmp(probe_status_kind_name(ProbeStatus_Running), "running") == 0);
    CHECK(strcmp(probe_status_kind_name(ProbeStatus_NotListed), "not-listed") == 0);
    CHECK(strcmp(probe_status_kind_name(ProbeStatus_NotStarted), "not-started") == 0);
    CHECK(strcmp(probe_status_kind_name(ProbeStatus_Other), "other") == 0);
}

static void test_led(void)
{
    ProbeLedPattern p;
    probe_led_pulse(&p, 3);
    CHECK(probe_led_pattern_ok(&p) && probe_led_pattern_finite(&p));
    CHECK(p.full_cycles == 3 && p.mini_cycles == 2);
    probe_led_pulse(&p, 99);   // clamped to the nibble
    CHECK(p.full_cycles == 15 && probe_led_pattern_ok(&p));
    probe_led_pulse(&p, 0);    // endless: valid, not finite
    CHECK(probe_led_pattern_ok(&p) && !probe_led_pattern_finite(&p));
    probe_led_off(&p);
    CHECK(probe_led_pattern_ok(&p) && probe_led_pattern_finite(&p));
    probe_led_pulse(&p, 2);
    p.intensity[1] = 16;
    CHECK(!probe_led_pattern_ok(&p));
    probe_led_pulse(&p, 2);
    p.mini_cycles = 17;
    CHECK(!probe_led_pattern_ok(&p));
    CHECK(!probe_led_pattern_ok(NULL) && !probe_led_pattern_finite(NULL));
    probe_led_pulse(NULL, 1);
    probe_led_off(NULL);
}

static void test_home_verdict(void)
{
    CHECK(probe_home_verdict(0x1234, 0, 3) == ProbeHome_Refused);
    CHECK(probe_home_verdict(0, 0, 0) == ProbeHome_Unknown);
    CHECK(probe_home_verdict(0, 0, 2) == ProbeHome_Blocked);
    CHECK(probe_home_verdict(0, 1, 2) == ProbeHome_NotBlocked);
    CHECK(strcmp(probe_home_verdict_name(ProbeHome_Blocked), "BLOCKED") == 0);
    CHECK(strcmp(probe_home_verdict_name(ProbeHome_NotBlocked), "NOT-BLOCKED") == 0);
    CHECK(strcmp(probe_home_verdict_name(ProbeHome_Unknown), "UNKNOWN") == 0);
    CHECK(strcmp(probe_home_verdict_name(ProbeHome_Refused), "REFUSED") == 0);
}

// ---- the screen (probe_menu) ----

static void test_trials_and_mask(void)
{
    CHECK(PROBE_TEST_COUNT <= PROBE_TEST_MAX && PROBE_TEST_COUNT <= 8 * sizeof(ProbeMask));
    CHECK(probe_test_index("T21") < PROBE_TEST_COUNT && probe_test_index("T99") == PROBE_TEST_COUNT && probe_test_index(NULL) == PROBE_TEST_COUNT);
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++)   // every id once
        for (size_t j = i + 1; j < PROBE_TEST_COUNT; j++) CHECK(strcmp(PROBE_TESTS[i].id, PROBE_TESTS[j].id) != 0);
    const size_t t0 = probe_test_index("T0"), t20 = probe_test_index("T20"), t21 = probe_test_index("T21"), t13 = probe_test_index("T13");
    CHECK(PROBE_TESTS[t0].locked && !probe_test_acts(t0));
    CHECK(probe_test_acts(t20) && probe_test_acts(t21) && !probe_test_acts(t13));
    CHECK(!probe_test_acts(PROBE_TEST_COUNT));

    // The defaults: the reads, never a trial that acts, never one that waits for a person.
    const ProbeMask d = probe_mask_defaults();
    CHECK(probe_mask_has(d, t0) && probe_mask_has(d, probe_test_index("T1")));
    CHECK(!probe_mask_has(d, t20) && !probe_mask_has(d, t21) && !probe_mask_has(d, t13));
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) CHECK(!(probe_mask_has(d, i) && PROBE_TESTS[i].person));
    // "Every read" adds the watch, still not the ones that act.
    const ProbeMask r = probe_mask_reads();
    CHECK(probe_mask_has(r, t13) && !probe_mask_has(r, t20) && !probe_mask_has(r, t21));
    // A locked trial cannot be unticked; another toggles.
    CHECK(probe_mask_toggle(d, t0) == d);
    CHECK(!probe_mask_has(probe_mask_toggle(d, probe_test_index("T1")), probe_test_index("T1")));
    CHECK(probe_mask_toggle(d, 99) == d);
    // The direct link: it acts, it is asked for each time, and one console holds one end of it.
    const size_t t22 = probe_test_index("T22"), t23 = probe_test_index("T23");
    CHECK(probe_test_acts(t22) && probe_test_acts(t23) && PROBE_TESTS[t22].ask_each && PROBE_TESTS[t23].ask_each && !PROBE_TESTS[t20].ask_each);
    CHECK(!probe_mask_has(d, t22) && !probe_mask_has(d, t23) && !probe_mask_has(r, t22) && !probe_mask_has(r, t23));
    const ProbeMask opens = probe_mask_confirmed(probe_mask_confirmed(d, t20), t22), joins = probe_mask_confirmed(opens, t23);
    CHECK(probe_mask_has(opens, t22) && probe_mask_has(opens, t20) && !probe_mask_has(opens, t23));
    CHECK(probe_mask_has(joins, t23) && probe_mask_has(joins, t20) && !probe_mask_has(joins, t22));
    CHECK(probe_mask_unasked(joins) == probe_mask_confirmed(d, t20) && probe_mask_confirmed(d, 99) == d);
    CHECK(probe_mask_count(d) > 5 && probe_mask_seconds(d) < 30 && probe_mask_seconds(probe_mask_toggle(d, t21)) > probe_mask_seconds(d));
}

static void test_conf(void)
{
    ProbeConf c;
    probe_conf_parse(&c, NULL, 0);
    CHECK(!c.found && c.may_write && c.mask == probe_mask_defaults() && c.ui == ProbeUi_Auto);

    // A saved selection; T21 (acts) is never read back, T0 stays, unknown ids are dropped, an unknown key is kept.
    const char *text = "schema=1\ntests=T1, T3,T21,T99,T13\nui=off\nfuture=yes\n";
    probe_conf_parse(&c, text, strlen(text));
    CHECK(c.found && c.may_write && c.ui == ProbeUi_Off);
    CHECK(probe_mask_has(c.mask, probe_test_index("T0")) && probe_mask_has(c.mask, probe_test_index("T1")));
    CHECK(probe_mask_has(c.mask, probe_test_index("T3")) && probe_mask_has(c.mask, probe_test_index("T13")));
    CHECK(!probe_mask_has(c.mask, probe_test_index("T21")) && !probe_mask_has(c.mask, probe_test_index("T2")));
    char out[512];
    ProbeMask want = c.mask | ((ProbeMask)1u << probe_test_index("T20"));   // the screen ticked T20 for this run only
    size_t n = probe_conf_write(&c, want, out, sizeof(out));
    CHECK(n > 0 && strstr(out, "schema=1\n") && strstr(out, "tests=T1,T3,T13\n") && strstr(out, "ui=off\n") && strstr(out, "future=yes\n"));
    CHECK(!strstr(out, "T20") && !strstr(out, "T21"));
    ProbeConf back;
    probe_conf_parse(&back, out, n);
    CHECK(back.mask == c.mask && back.ui == ProbeUi_Off);
    CHECK(probe_conf_write(&c, want, out, 10) == 0);   // does not fit

    // acts= is the explicit consent of a headless run: only trials that act, kept on a rewrite.
    const char *acts = "schema=1\ntests=T1\nacts=T20, T1,T21,T22,T23\n";   // the direct link is confirmed on the screen or not at all
    probe_conf_parse(&c, acts, strlen(acts));
    CHECK(c.acts == (((ProbeMask)1u << probe_test_index("T20")) | ((ProbeMask)1u << probe_test_index("T21"))));
    CHECK(!probe_mask_has(c.mask, probe_test_index("T20")));
    n = probe_conf_write(&c, c.mask, out, sizeof(out));
    CHECK(n > 0 && strstr(out, "acts=T20,T21") && strstr(out, "tests=T1\n"));

    // A newer schema: read for nothing, never written over.
    const char *newer = "schema=2\ntests=T1\nui=on\n";
    probe_conf_parse(&c, newer, strlen(newer));
    CHECK(c.found && !c.may_write && c.mask == probe_mask_defaults() && c.ui == ProbeUi_Auto);
    // An unreadable schema is taken as newer too.
    const char *junk = "schema=abc\ntests=T1\n";
    probe_conf_parse(&c, junk, strlen(junk));
    CHECK(!c.may_write && c.mask == probe_mask_defaults());
    // Garbage values: the defaults of each key.
    const char *bad = "tests=\nui=sideways\n";
    probe_conf_parse(&c, bad, strlen(bad));
    CHECK(c.may_write && c.ui == ProbeUi_Auto && probe_mask_count(c.mask) == 1);   // an empty list: only the locked trial
}

static void test_conf_update(void)
{
    ProbeConf c;
    char out[512];
    // Off and unknown by default, and then not written.
    probe_conf_parse(&c, NULL, 0);
    CHECK(!c.update_daily && !c.update_checked[0] && !c.update_latest[0]);
    CHECK(probe_conf_write(&c, c.mask, out, sizeof(out)) > 0 && !strstr(out, "update_"));
    const char *text = "schema=1\ntests=T1\nupdate_daily=on\nupdate_checked=2026-12-27\nupdate_latest=0.2.0\n";
    probe_conf_parse(&c, text, strlen(text));
    CHECK(c.update_daily && !strcmp(c.update_checked, "2026-12-27") && !strcmp(c.update_latest, "0.2.0"));
    const size_t n = probe_conf_write(&c, c.mask, out, sizeof(out));
    CHECK(n > 0 && strstr(out, "update_daily=on\n") && strstr(out, "update_checked=2026-12-27\n") && strstr(out, "update_latest=0.2.0\n"));
    ProbeConf back;
    probe_conf_parse(&back, out, n);
    CHECK(back.update_daily && !strcmp(back.update_latest, "0.2.0"));
    const char *bad = "update_daily=maybe\nupdate_checked=yesterday-or-so\nupdate_latest=0123456789012345678901234567890\n";
    probe_conf_parse(&c, bad, strlen(bad));
    CHECK(!c.update_daily && !c.update_checked[0] && !c.update_latest[0]);
}

static void test_ui_wanted(void)
{
    CHECK(probe_ui_wanted(ProbeUi_Auto, NULL, true));            // a proven screen: always
    CHECK(probe_ui_wanted(ProbeUi_Auto, "begin\n", true));
    CHECK(probe_ui_wanted(ProbeUi_Auto, NULL, false));           // never started: try it
    CHECK(probe_ui_wanted(ProbeUi_Auto, "ok\n", false));
    CHECK(probe_ui_wanted(ProbeUi_Auto, "done\n", false));
    CHECK(!probe_ui_wanted(ProbeUi_Auto, "begin\n", false));     // the last start froze: headless
    CHECK(probe_ui_wanted(ProbeUi_On, "begin\n", false));        // forced
    CHECK(!probe_ui_wanted(ProbeUi_Off, "ok\n", true));
}

static ProbeMask bit(const char *id) { return (ProbeMask)1u << probe_test_index(id); }

// A run that did not come back: the trial (or the step) it was in is blamed, once.
static void test_run_state(void)
{
    ProbeRunState st;
    char step[PROBE_STEP_MAX];
    probe_state_parse(&st, NULL, 0);
    CHECK(!st.active && st.may_write && st.current == PROBE_TEST_COUNT && !st.crashed);
    CHECK(probe_state_recover(&st, step) == PROBE_TEST_COUNT);   // nothing to blame

    // A run that stopped in T4: T4 fell, T0 came back, T2 never started.
    probe_state_init(&st);
    st.active   = true;
    st.selected = bit("T0") | bit("T2") | bit("T4");
    st.done     = bit("T0");
    st.current  = probe_test_index("T4");
    char text[640];
    size_t n = probe_state_format(&st, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "schema=1\n") && strstr(text, "active=1\n") && strstr(text, "current=T4\n"));
    ProbeRunState back;
    probe_state_parse(&back, text, n);
    CHECK(back.active && back.selected == st.selected && back.done == st.done && back.current == st.current);
    CHECK(probe_state_recover(&back, step) == probe_test_index("T4") && !step[0]);
    CHECK(!back.active && back.crashed == bit("T4") && back.current == PROBE_TEST_COUNT);
    CHECK(probe_state_resume(&back) == bit("T2"));   // asked, not done, not fallen
    // Recovered once: the file written after it has nothing active, the fall stays.
    n = probe_state_format(&back, text, sizeof(text));
    probe_state_parse(&st, text, n);
    CHECK(!st.active && st.crashed == bit("T4") && probe_state_recover(&st, step) == PROBE_TEST_COUNT);
    // Ticking it again is trying it again.
    probe_state_forgive(&st, bit("T4") | bit("T2"));
    CHECK(!st.crashed);

    // A step that fell: the step is blamed, not the whole trial.
    probe_state_init(&st);
    st.active  = true;
    st.current = probe_test_index("T1");
    snprintf(st.step, sizeof(st.step), "caps:a");
    n = probe_state_format(&st, text, sizeof(text));
    probe_state_parse(&back, text, n);
    CHECK(probe_state_recover(&back, step) == probe_test_index("T1") && !strcmp(step, "caps:a"));
    CHECK(!back.crashed && probe_state_step_crashed(&back, "T1", "caps:a"));
    CHECK(!probe_state_step_crashed(&back, "T1", "caps") && !probe_state_step_crashed(&back, "T2", "caps:a"));
    n = probe_state_format(&back, text, sizeof(text));
    probe_state_parse(&st, text, n);
    CHECK(probe_state_step_crashed(&st, "T1", "caps:a"));   // kept across starts

    // A newer schema is left alone: nothing blamed, nothing written.
    const char *newer = "schema=2\nactive=1\ncurrent=T4\n";
    probe_state_parse(&st, newer, strlen(newer));
    CHECK(!st.may_write && !st.active && probe_state_recover(&st, step) == PROBE_TEST_COUNT);
    // Keys it does not know are skipped.
    const char *extra = "schema=1\nactive=0\nfuture=1\n";
    probe_state_parse(&st, extra, strlen(extra));
    CHECK(st.may_write && !st.active);
}

static void test_run(void)
{
    Mem m = {{0}, 0, 0};
    ProbeLog log;
    probe_log_init(&log, mem_sink, &m, fake_clock);
    ProbeRun run;
    probe_run_init(&run, probe_mask_defaults());
    const size_t t1 = probe_test_index("T1"), t2 = probe_test_index("T2"), t3 = probe_test_index("T3"), t20 = probe_test_index("T20");
    CHECK(run.status[t1] == ProbeRun_Pending && run.status[t20] == ProbeRun_Off && run.current == PROBE_TEST_COUNT);

    probe_logl(&log, ProbeLevel_Error, "before the trial: not counted");
    probe_run_begin(&run, t1, &log);
    CHECK(run.status[t1] == ProbeRun_Running && run.current == t1);
    probe_log(&log, "fine");
    probe_logl(&log, ProbeLevel_Warning, "refused");
    probe_run_result(&run, t1, "%s", "PARTIAL");
    probe_run_end(&run, t1, &log, false, 12);
    CHECK(run.status[t1] == ProbeRun_Warn && run.warnings[t1] == 1 && run.errors[t1] == 0 && run.ms[t1] == 12);
    CHECK(strcmp(run.result[t1], "PARTIAL") == 0);

    probe_run_begin(&run, t2, &log);
    probe_logl(&log, ProbeLevel_Error, "boom");
    probe_logl(&log, ProbeLevel_Warning, "and a warning");
    probe_run_end(&run, t2, &log, false, 3);
    CHECK(run.status[t2] == ProbeRun_Fail && run.errors[t2] == 1 && run.warnings[t2] == 1);

    probe_run_begin(&run, t3, &log);
    probe_run_end(&run, t3, &log, true, 1);
    CHECK(run.status[t3] == ProbeRun_Skipped && run.total_ms == 16);
    CHECK(probe_run_worst(&run) == ProbeRun_Fail);
    CHECK(strcmp(probe_run_status_name(ProbeRun_Warn), "WARN") == 0 && strcmp(probe_run_status_name(ProbeRun_Fail), "FAIL") == 0);
    probe_run_begin(&run, 99, &log);   // out of range: ignored
    probe_run_end(&run, 99, &log, false, 1);
    probe_run_result(&run, 99, "x");

    // The tail keeps the newest lines, without the time prefix or the line break.
    probe_run_tail(&run, "00:00:01.234 I T1 pctl:s rc=7\n", 30);
    CHECK(strcmp(run.tail[0], "pctl:s rc=7") == 0 && strcmp(run.tail_module[0], "T1") == 0 && run.tail_total == 1 && run.tail_level[0] == 'I');
    for (int i = 0; i < 10; i++) {
        char l[64];
        int k = snprintf(l, sizeof(l), "00:00:02.000 I probe line %d\n", i);
        probe_run_tail(&run, l, (size_t)k);
    }
    CHECK(run.tail_total == 11 && strcmp(run.tail[1], "line 0") == 0);
    char longline[200];
    memset(longline, 'x', sizeof(longline));
    probe_run_tail(&run, longline, sizeof(longline));
    CHECK(strlen(run.tail[(run.tail_total - 1) % PROBE_TAIL_LINES]) == PROBE_TAIL_WIDTH);
}

#include "probe_scene.h"
#include "probe_view.h"
#include "third_party/quirc/quirc.h"

static unsigned long hash_canvas(const Canvas *c)
{
    unsigned long h = 1469598103934665603ul;
    for (int y = 0; y < c->height; y++)
        for (int x = 0; x < c->width; x++) h = (h ^ c->pixels[y * c->stride + x]) * 1099511628211ul;
    return h;
}

static void save_ppm(const Canvas *c, const char *name)
{
    // Frames for a person to look at: written only where build/probe-shots exists.
    char path[128];
    snprintf(path, sizeof(path), "build/probe-shots/%s.ppm", name);
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", c->width, c->height);
    for (int y = 0; y < c->height; y++)
        for (int x = 0; x < c->width; x++) {
            const uint32_t p = c->pixels[y * c->stride + x];
            fputc((int)(p & 255), f);
            fputc((int)(p >> 8 & 255), f);
            fputc((int)(p >> 16 & 255), f);
        }
    fclose(f);
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(*size);
    if (b && fread(b, 1, *size, f) != *size) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

// The QR code in a drawn frame, read as a camera would.
static bool read_qr(const Canvas *c, char *out, size_t cap)
{
    struct quirc *q = quirc_new();
    REQUIRE(q && quirc_resize(q, c->width, c->height) == 0);
    uint8_t *grey = quirc_begin(q, NULL, NULL);
    for (int y = 0; y < c->height; y++)
        for (int x = 0; x < c->width; x++) {
            const uint32_t p = c->pixels[y * c->stride + x];
            grey[y * c->width + x] = (uint8_t)(((p & 255) * 77 + (p >> 8 & 255) * 150 + (p >> 16 & 255) * 29) >> 8);
        }
    quirc_end(q);
    bool found = false;
    for (int i = 0; i < quirc_count(q) && !found; i++) {
        static struct quirc_code code;
        static struct quirc_data data;
        quirc_extract(q, i, &code);
        if (quirc_decode(&code, &data) != QUIRC_SUCCESS || (size_t)data.payload_len >= cap) continue;
        memcpy(out, data.payload, (size_t)data.payload_len);
        out[data.payload_len] = '\0';
        found = true;
    }
    quirc_destroy(q);
    return found;
}

// A report as the probe writes it, with `services` refused ones to make it long.
static size_t share_report(char *out, size_t cap, int services)
{
    static ProbeRun run;
    probe_run_init(&run, probe_mask_defaults());
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) run.status[i] = ProbeRun_Ok;
    run.host = ProbeHost_KaiHen;
    run.status[probe_test_index("T2")] = ProbeRun_Fail;
    snprintf(run.result[probe_test_index("T2")], sizeof(run.result[0]), "NO-GO rc=0x00000415 (2021-0002)");
    snprintf(run.result[probe_test_index("T3")], sizeof(run.result[0]), "24 events, newest SECRET-GAME 2026-12-20");
    static char svc[4096];
    svc[0] = '\0';
    for (int i = 0; i < services; i++)
        snprintf(svc + strlen(svc), sizeof(svc) - strlen(svc), "  svc%02d       refused 0x00000415 (2021-0002)\n", i);
    const char *context = "utc=20261227-010203\nhos=23.6.0 mode=handheld\nfirmware=23.6.0\nkaihen/system.json={\"note\":\"SECRET-HEN\"}\n";
    const char *apps = "platform=kaihen: Switch 2 under kaiHEN, 4 plugins running\n"
                       "  playguard.play_log      impossible\n  playguard.timer         possible\n  pulka.download          not measured\n";
    return probe_report(out, cap, "switch2", "1.2.3", context, svc, apps, &run, 10);
}

static void test_share(Canvas *c, Font *font, const char *sfx)
{
    static char text[PROBE_REPORT_FILE_MAX + 1];
    static ProbeParsed parsed;
    static ProbeShare share;
    for (int pass = 0; pass < 2; pass++) {
        const size_t n = share_report(text, sizeof(text), pass ? 60 : 4);
        CHECK(probe_report_parse(&parsed, text, n) == ProbeFile_Ok);
        probe_share_build(&share, &parsed);
        CHECK(pass ? share.count > 1 : share.count == 1);
        CHECK(!share.cut);
        for (size_t i = 0; i < share.count; i++) {
            CHECK(strlen(share.page[i]) <= PROBE_SHARE_PAGE_MAX);
            CHECK(!strstr(share.page[i], "SECRET"));   // no free text of a trial, nothing of system.json
            probe_view_share(c, font, "switch2", "1.2.3", &share, i);
            static char got[2048];
            CHECK(read_qr(c, got, sizeof(got)));
            CHECK(!strcmp(got, share.page[i]));
            char name[64];
            snprintf(name, sizeof(name), "share%d-%u%s", pass + 1, (unsigned)i + 1, sfx);
            save_ppm(c, name);
        }
        if (!pass) {
            CHECK(strstr(share.page[0], "firmware 23.6.0, handheld\n"));
            CHECK(strstr(share.page[0], "PlayGuard: 1 possible, 1 impossible, 0 not measured\n no: play_log\n"));
            CHECK(strstr(share.page[0], " T2 FAIL NO-GO 0x00000415 2021-0002\n"));
            CHECK(strstr(share.page[0], "svc03 0x00000415 2021-0002"));
        }
    }
    // Not a whole report: no code, and the screen says so.
    CHECK(probe_report_parse(&parsed, "nothing", 7) != ProbeFile_Ok);
    probe_share_build(&share, &parsed);
    CHECK(share.count == 0);
    probe_view_share(c, font, "switch2", "1.2.3", &share, 0);
    char got[64];
    CHECK(!read_qr(c, got, sizeof(got)));
}

static void test_view(void)
{
    // A face is needed to measure and draw text: any TrueType file will do (the
    // console gives the shared font). Without one on this host, only the shapes are checked.
    size_t dsize = 0;
    const void *ddata = probe_scene_font(&dsize);
    static Font display;
    CHECK(font_add_face(&display, ddata, dsize));
    probe_view_display_font(&display);
    size_t fsize = 0;
    unsigned char *fdata = read_file("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", &fsize);
    Font font;
    memset(&font, 0, sizeof(font));
    if (fdata) CHECK(font_add_face(&font, fdata, fsize));
    else fprintf(stderr, "probe: no TrueType font on this host, the view test draws without text\n");

    for (int pass = 0; pass < 2; pass++) {   // 1280x720 and the 1080p the console may give
        const int w = pass ? 1920 : 1280, h = pass ? 1080 : 720;
        uint32_t *px = calloc((size_t)w * (size_t)h, sizeof(uint32_t));
        REQUIRE(px);
        Canvas c = {px, w, h, w};
        const char *sfx = pass ? "-1080" : "";
        char name[64];

        test_share(&c, &font, sfx);
        probe_view_menu(&c, &font, "switch2", "1.2.3", ProbeHost_KaiHen, probe_mask_defaults(), 0, probe_test_index("T22"), (float)probe_test_index("T22"), "No saved selection yet: the defaults are ticked.");
        CHECK(px[0] != 0 && px[(h / 2) * w + w / 2] != 0);   // the page is painted
        const unsigned long menu_hash = hash_canvas(&c);
        snprintf(name, sizeof(name), "menu%s", sfx);
        save_ppm(&c, name);
        probe_view_menu(&c, &font, "switch2", "1.2.3", ProbeHost_KaiHen, probe_mask_defaults(), (ProbeMask)1u << probe_test_index("T4"), probe_test_index("T1"), (float)probe_test_index("T1"), NULL);
        CHECK(hash_canvas(&c) != menu_hash);   // the cursor and the warning moved

        const unsigned long before = hash_canvas(&c);
        // Under Atmosphère the list is shorter.
        probe_view_menu(&c, &font, "switch", "1.2.3", ProbeHost_Atmosphere, probe_mask_defaults(), 0, probe_test_index("T20"), (float)probe_test_index("T20"), NULL);
        snprintf(name, sizeof(name), "menu-sw1%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T22"));   // the longest warning
        CHECK(hash_canvas(&c) != before);
        snprintf(name, sizeof(name), "confirm%s", sfx);
        save_ppm(&c, name);
        probe_view_menu(&c, &font, "switch", "1.2.3", ProbeHost_Atmosphere, probe_mask_defaults(), 0, probe_test_index("T29"), (float)probe_test_index("T29"), NULL);
        snprintf(name, sizeof(name), "menu-sd%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T29"));
        snprintf(name, sizeof(name), "confirm-sd%s", sfx);
        save_ppm(&c, name);
        const unsigned long same = hash_canvas(&c);
        probe_view_confirm(&c, &font, probe_test_index("T1"));   // not a trial that acts: nothing drawn
        CHECK(hash_canvas(&c) == same);

        Mem m = {{0}, 0, 0};
        ProbeLog log;
        probe_log_init(&log, mem_sink, &m, NULL);
        ProbeRun run;
        probe_run_init(&run, probe_mask_defaults());
        const char *lines[] = {
            "00:00:00.120 I probe begin T1 services (open, close)",
            "00:00:00.130 I T1 trying pctl:s",
            "00:00:00.140 W T1 pdm:ntfy rc=0x00000415 (2021-0002)",
            "00:00:00.150 I T1 verdict=GO opened=24 refused=2",
            "00:00:00.160 E T2 something failed",
            "00:00:00.170 D T2 raw bytes 00 01 02",
            "00:00:01.210 I probe begin T4 play timer",
            "00:00:01.260 I T4 limit=02:00 remaining=01:14 state=running",
            "00:00:02.310 I probe begin T3 play log",
            "00:00:02.330 I T3 24 events, newest 2026-12-20",
            "00:00:03.400 I probe begin T14 installed applications",
        };
        for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {   // some trials done, to show the bar
            if (!probe_mask_has(run.mask, i) || i > 2) continue;
            probe_run_begin(&run, i, &log);
            probe_run_end(&run, i, &log, false, 7);
        }
        for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) probe_run_tail(&run, lines[i], strlen(lines[i]));
        probe_run_begin(&run, probe_test_index("T2"), &log);
        probe_view_run(&c, &font, "switch", "1.2.3", &run, false);
        snprintf(name, sizeof(name), "run%s", sfx);
        save_ppm(&c, name);
        const unsigned long running = hash_canvas(&c);
        probe_run_end(&run, probe_test_index("T2"), &log, false, 3);
        probe_view_run(&c, &font, "switch", "1.2.3", &run, true);
        CHECK(hash_canvas(&c) != running);
        snprintf(name, sizeof(name), "finished%s", sfx);
        save_ppm(&c, name);
        // The journal of a run: the lines, the column, the picker and a line whole.
        static char jt[] = "10:42:07.315 I probe Boreale probe 1.2.3 (switch).\n"
                           "10:42:07.320 I T1 begin T1 services (open, close)\n"
                           "10:42:07.410 W T1 pdm:ntfy rc=0x00000415 (2021-0002)\n"
                           "10:42:07.530 I T1 verdict=GO opened=24 refused=2\n"
                           "10:42:08.110 E T2 something failed\n"
                           "10:42:08.170 D T2 raw bytes 00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f, and a long tail that must be cut at the edge of the panel\n"
                           "10:42:08.200 V T2 session closed\n";
        static ProbeJournal journal;
        static bool loaded;
        if (!loaded) {
            probe_journal_init(&journal);
            probe_journal_load(&journal, jt);
            loaded = true;
        }
        probe_view_journal(&c, &font, "switch", "1.2.3", &journal, "This run", 0, 4, -1);
        snprintf(name, sizeof(name), "journal%s", sfx);
        save_ppm(&c, name);
        const unsigned long on_lines = hash_canvas(&c);
        probe_view_journal(&c, &font, "switch", "1.2.3", &journal, "This run", 0, 4, ProbeColumn_Level);
        CHECK(hash_canvas(&c) != on_lines);
        static const char *const LEVELS[] = {"Error", "Warning", "Info", "Debug", "Verbose"};
        // What the apps could do: before any run, then with a mix of answers.
        probe_view_apps(&c, &font, "switch2", "1.2.3", NULL, NULL, 0);
        const unsigned long none = hash_canvas(&c);
        static ProbeService svc[64];
        for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) svc[i] = (ProbeService){PROBE_SERVICE_NAMES[i], 0, true};
        for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
            if (!strcmp(svc[i].name, "time:s") || !strcmp(svc[i].name, "es") || !strcmp(svc[i].name, "pctl:a") || !strcmp(svc[i].name, "pctl:s"))
                svc[i].rc = 0x1015;
        ProbeFacts facts = {.services = svc, .count = PROBE_SERVICE_COUNT, .host = ProbeHost_KaiHen, .plugins_running = 4, .plugins_stopped = 1};
        facts.reads[ProbeFact_PlayLog].state = ProbeRead_Ok;
        facts.reads[ProbeFact_AppList].state = ProbeRead_Ok;
        facts.reads[ProbeFact_PlayTimer].state = ProbeRead_Ok;
        probe_view_apps(&c, &font, "switch2", "1.2.3", &facts, NULL, 0);
        CHECK(hash_canvas(&c) != none);
        snprintf(name, sizeof(name), "apps%s", sfx);
        save_ppm(&c, name);
        // With the plugin's answers, a chip on each function says what it gets there.
        const unsigned long alone = hash_canvas(&c);
        ProbeFacts from = facts;
        from.from_plugin = true;
        from.reads[ProbeFact_PctlRead].state = ProbeRead_Ok;
        probe_view_apps(&c, &font, "switch2", "1.2.3", &facts, &from, 0);
        CHECK(hash_canvas(&c) != alone);
        snprintf(name, sizeof(name), "apps-plugin%s", sfx);
        save_ppm(&c, name);
        // After the network trial.
        ProbeFacts networked = facts;
        const ProbeNetResult net = {.https = ProbeHttps_Ok, .kbps = 24300, .lantern = ProbeLantern_Found, .servers = 1,
                                    .mqtt = ProbeMqtt_NotSet, .system_online = true};
        probe_facts_network(&networked, &net);
        probe_view_apps(&c, &font, "switch2", "1.2.3", &networked, NULL, 0);
        snprintf(name, sizeof(name), "apps-network%s", sfx);
        save_ppm(&c, name);
        probe_view_menu(&c, &font, "switch2", "1.2.3", ProbeHost_KaiHen, probe_mask_defaults(), 0, probe_test_index("T28"), (float)probe_test_index("T28"), NULL);
        snprintf(name, sizeof(name), "menu-network%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T28"));
        snprintf(name, sizeof(name), "confirm-network%s", sfx);
        save_ppm(&c, name);
        probe_view_apps(&c, &font, "switch2", "1.2.3", NULL, NULL, 0);
        snprintf(name, sizeof(name), "apps-empty%s", sfx);
        save_ppm(&c, name);
        // The writes: the list, their confirmations, and what they prove.
        probe_view_menu(&c, &font, "switch2", "1.2.3", ProbeHost_KaiHen, probe_mask_defaults(), 0, probe_test_index("T34"), (float)probe_test_index("T34"), NULL);
        snprintf(name, sizeof(name), "menu-writes%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T34"));
        snprintf(name, sizeof(name), "confirm-write%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T37"));
        snprintf(name, sizeof(name), "confirm-pin%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T39"));
        snprintf(name, sizeof(name), "confirm-delete%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T40"));
        snprintf(name, sizeof(name), "confirm-pin-direct%s", sfx);
        save_ppm(&c, name);
        probe_view_confirm(&c, &font, probe_test_index("T41"));
        snprintf(name, sizeof(name), "confirm-rescue%s", sfx);
        save_ppm(&c, name);
        ProbeFacts written = facts;
        probe_facts_write(&written, ProbeWrite_Rating, &(ProbeWriteResult){ProbeWritten_Proven, 0, NULL});
        probe_facts_write(&written, ProbeWrite_Vr, &(ProbeWriteResult){ProbeWritten_Proven, 0, NULL});
        probe_facts_write(&written, ProbeWrite_Level, &(ProbeWriteResult){ProbeWritten_Refused, 0xF601, NULL});
        probe_facts_write(&written, ProbeWrite_Timer, &(ProbeWriteResult){ProbeWritten_Blocked, 0, "the timer counts: unlock it first"});
        probe_view_apps(&c, &font, "switch2", "1.2.3", &written, NULL, 0);
        snprintf(name, sizeof(name), "apps-writes%s", sfx);
        save_ppm(&c, name);
        CHECK(probe_view_apps_scroll_max() > 0);
        probe_view_apps(&c, &font, "switch2", "1.2.3", &written, NULL, probe_view_apps_scroll_max());
        snprintf(name, sizeof(name), "apps-end%s", sfx);
        save_ppm(&c, name);

        probe_view_picker(&c, &font, "Level shown", LEVELS, 5, 4);
        snprintf(name, sizeof(name), "picker%s", sfx);
        save_ppm(&c, name);
        probe_view_journal(&c, &font, "switch", "1.2.3", &journal, "This run", 0, 5, -1);
        probe_view_line(&c, &font, &journal.lines[5]);
        snprintf(name, sizeof(name), "line%s", sfx);
        save_ppm(&c, name);
        // The last report, read on the console.
        static char rep[3072];
        probe_report(rep, sizeof(rep), "switch", "1.2.3", "utc=20261221-004530\nhos=23.0.1 mode=handheld\nkaihen/system.json={\"build\":\"20261208.1\"}", "pctl:s open\n", NULL, &run, 61);
        const size_t rep_lines = probe_view_text(&c, &font, "switch", "1.2.3", ProbeTab_Report, rep, 0);
        CHECK(rep_lines > 10 && rep_lines < 60);
        const unsigned long top = hash_canvas(&c);
        snprintf(name, sizeof(name), "report%s", sfx);
        save_ppm(&c, name);
        probe_view_text(&c, &font, "switch", "1.2.3", ProbeTab_Report, rep, 3);
        CHECK(hash_canvas(&c) != top);   // scrolling moves the rep_lines
        CHECK(probe_view_text(&c, &font, "switch", "1.2.3", ProbeTab_Report, "", 0) == 0);
        // The about page.
        static char about[2048];
        probe_about_text(about, sizeof(about), "switch", "1.2.3");
        const size_t about_lines = probe_view_text(&c, &font, "switch", "1.2.3", ProbeTab_About, about, 0);
        CHECK(about_lines > 10 && about_lines <= PROBE_VIEW_TEXT_ROWS);   // it fits on one screen
        snprintf(name, sizeof(name), "about%s", sfx);
        save_ppm(&c, name);
        // The update dialog, over the about page.
        const ProbeUpdateView found = {"Updates", "Boreale probe 1.3.0 is available. You have Boreale probe 1.2.3. Last checked 2026-12-27.\nCheck for updates every day: off.",
                                       -1.0f, "update now", "every day: on", "later"};
        probe_view_update(&c, &font, &found);
        snprintf(name, sizeof(name), "update%s", sfx);
        save_ppm(&c, name);
        const ProbeUpdateView loading = {"Updates", "Downloading\xe2\x80\xa6", 0.6f, NULL, NULL, "cancel"};
        probe_view_text(&c, &font, "switch", "1.2.3", ProbeTab_About, about, 0);
        probe_view_update(&c, &font, &loading);
        snprintf(name, sizeof(name), "download%s", sfx);
        save_ppm(&c, name);
        free(px);
    }
    CHECK(probe_view_percent(&(ProbeRun){0}) == 0);
    ProbeRun r;
    probe_run_init(&r, probe_mask_defaults());
    CHECK(probe_view_percent(&r) == 0);
    const size_t t1 = probe_test_index("T1");
    Mem m2 = {{0}, 0, 0};
    ProbeLog l2;
    probe_log_init(&l2, mem_sink, &m2, NULL);
    probe_run_begin(&r, t1, &l2);
    probe_run_end(&r, t1, &l2, false, 1);
    const unsigned p = probe_view_percent(&r);
    CHECK(p > 0 && p < 100);
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (r.status[i] == ProbeRun_Pending) {
            probe_run_begin(&r, i, &l2);
            probe_run_end(&r, i, &l2, false, 1);
        }
    }
    CHECK(probe_view_percent(&r) == 100);
    font_close(&font);
    probe_view_display_font(NULL);
    font_close(&display);
    probe_scene_close();
    free(fdata);
}

static void test_journal(void)
{
    static ProbeJournal j;
    probe_journal_init(&j);
    char text[] = "10:42:07.315 I T1 one\r\n\n10:42:07.316 E T2 two\n--:--:--.--- W probe three\nnot a record\n10:42:07.317 D T1 four";
    probe_journal_load(&j, text);
    CHECK(j.count == 5 && j.shown_count == 5 && j.errors == 1 && j.warnings == 1);
    CHECK(strcmp(j.lines[0].text, "one") == 0 && strcmp(j.lines[0].time, "10:42:07.315") == 0);
    CHECK(j.lines[2].time[0] == '\0' && strcmp(j.lines[3].text, "not a record") == 0);
    CHECK(j.module_count == 3 && strcmp(j.modules[0], "T1") == 0 && strcmp(j.modules[2], "probe") == 0);
    probe_journal_filter(&j, BL_LOG_WARN, "");
    CHECK(j.shown_count == 2);
    probe_journal_filter(&j, BL_LOG_VERBOSE, "T1");
    CHECK(j.shown_count == 2 && j.errors == 0);
    CHECK(probe_journal_next_error(&j, 0) == -1);
    probe_journal_filter(&j, BL_LOG_VERBOSE, "");
    CHECK(probe_journal_next_error(&j, 0) == 1 && probe_journal_next_error(&j, 1) == 1);

    // Only the newest are kept, oldest first.
    static char many[(PROBE_JOURNAL_MAX + 7) * 40];
    size_t n = 0;
    for (int i = 0; i < PROBE_JOURNAL_MAX + 7; i++) {
        const int w = snprintf(many + n, sizeof(many) - n, "10:00:00.000 I T1 %d\n", i);
        CHECK(w > 0 && (size_t)w < sizeof(many) - n);
        if (w <= 0 || (size_t)w >= sizeof(many) - n) break;
        n += (size_t)w;
    }
    probe_journal_load(&j, many);
    CHECK(j.count == PROBE_JOURNAL_MAX);
    CHECK(strcmp(j.lines[0].text, "7") == 0 && atoi(j.lines[PROBE_JOURNAL_MAX - 1].text) == PROBE_JOURNAL_MAX + 6);
    CHECK(atoi(j.lines[PROBE_JOURNAL_MAX / 2].text) == 7 + PROBE_JOURNAL_MAX / 2);
    probe_journal_load(&j, NULL);
    CHECK(j.count == 0 && j.shown_count == 0);
}

static void test_about_text(void)
{
    char out[2048];
    const size_t n = probe_about_text(out, sizeof(out), "switch2", "1.2.3");
    CHECK(n > 0 && n == strlen(out));
    CHECK(strstr(out, "Boreale probe") != NULL);
    CHECK(strstr(out, "Version  1.2.3 (switch2 build)") != NULL);
    CHECK(strstr(out, "JigSawFr") != NULL);
    CHECK(strstr(out, "GPLv3-or-later") != NULL);
    CHECK(strstr(out, "Civ-Autoloader") != NULL);
    // a short buffer is cut, terminated, and never overrun
    char tiny[16];
    const size_t t = probe_about_text(tiny, sizeof(tiny), "switch", "0");
    CHECK(t == sizeof(tiny) - 1 && tiny[t] == '\0');
    // no version or flavour still prints
    CHECK(probe_about_text(out, sizeof(out), NULL, NULL) > 0 && strstr(out, "Version  ? (? build)") != NULL);
    CHECK(probe_about_text(NULL, 0, "x", "y") == 0);
}

static void test_services_table(void)
{
    CHECK(probe_service_use("pctl:s") && strstr(probe_service_use("pctl:s"), "parental"));
    CHECK(probe_service_use("pdm:qry") && !probe_service_use("pdm:ntfy") && !probe_service_use(NULL));
    ProbeService sv[3] = {{"pctl:s", 0, true}, {"avm", 0x00000E15, true}, {"caps:a", 0, false}};
    char t[512];
    const size_t n = probe_services_table(t, sizeof(t), sv, 3);
    CHECK(n == strlen(t) && strstr(t, "pctl:s") && strstr(t, " open ") && strstr(t, "parental controls"));
    CHECK(strstr(t, "avm") && strstr(t, "refused 0x00000E15 (2021-0007)"));
    CHECK(strstr(t, "caps:a") && strstr(t, "skipped"));
    char small[40];
    CHECK(probe_services_table(small, sizeof(small), sv, 3) < sizeof(small));   // cut at a line, never past the buffer
    CHECK(probe_services_table(small, sizeof(small), NULL, 0) == 0);
}

static void test_report_files(void)
{
    char st[32];
    probe_report_stamp(1766277930LL, st, sizeof(st));   // 2025-12-21 00:45:30 UTC
    CHECK(strcmp(st, "20251221-004530") == 0);
    probe_report_stamp(1798676130LL, st, sizeof(st));   // 2026-12-31 00:15:30 UTC
    CHECK(strcmp(st, "20261231-001530") == 0);
    probe_report_stamp(1709164800LL, st, sizeof(st));   // 2024-02-29 00:00:00 UTC, a leap day
    CHECK(strcmp(st, "20240229-000000") == 0);
    probe_report_stamp(0, st, sizeof(st));
    CHECK(strcmp(st, "nodate") == 0);

    CHECK(probe_report_is_stamped("probe-switch2-20261221-004530.report.txt", "switch2"));
    CHECK(probe_report_is_stamped("probe-switch2-nodate.report.txt", "switch2"));
    CHECK(!probe_report_is_stamped("probe-switch2.report.txt", "switch2"));   // the newest copy is never pruned
    CHECK(!probe_report_is_stamped("probe-switch1-20261221-004530.report.txt", "switch2"));
    CHECK(!probe_report_is_stamped("probe-switch2-20261221-004530.log", "switch2"));
    CHECK(!probe_report_is_stamped("probe-switch2-this-is-far-too-long-to-be-a-stamp.report.txt", "switch2"));

    char names[8][PROBE_REPORT_NAME_MAX] = {
        "probe-switch2.report.txt", "probe-switch2-20261221-100000.report.txt", "probe-switch2.log",
        "probe-switch2-20261219-100000.report.txt", "probe-switch2-nodate.report.txt",
        "probe-switch2-20261220-100000.report.txt", "probe-switch1-20200101-000000.report.txt", "ui.state"};
    size_t stale[64];
    CHECK(probe_report_stale((const char (*)[PROBE_REPORT_NAME_MAX])names, 8, "switch2", 4, stale) == 0);   // four stamped: all kept
    CHECK(probe_report_stale((const char (*)[PROBE_REPORT_NAME_MAX])names, 8, "switch2", 3, stale) == 1 && stale[0] == 4);   // nodate first
    CHECK(probe_report_stale((const char (*)[PROBE_REPORT_NAME_MAX])names, 8, "switch2", 1, stale) == 3);
    CHECK(stale[0] == 4 && stale[1] == 3 && stale[2] == 5);   // nodate, then oldest first; the newest stays
}

static void test_report(void)
{
    char rep[2048];
    Mem m = {{0}, 0, 0};
    ProbeLog log;
    probe_log_init(&log, mem_sink, &m, NULL);
    ProbeRun run;
    probe_run_init(&run, probe_mask_defaults());
    const size_t t1 = probe_test_index("T1");
    probe_run_begin(&run, t1, &log);
    probe_run_result(&run, t1, "GO");
    probe_run_end(&run, t1, &log, false, 5);
    const size_t n = probe_report(rep, sizeof(rep), "switch2", "9.9", "utc=2026-12-21T00:45:30Z\nmode=handheld", "pctl:s      open   x\n", "pg.x  possible\n", &run, 42);
    CHECK(n > 0 && strstr(rep, "(switch2)") && strstr(rep, "42 lines") && strstr(rep, "T1   ok") && strstr(rep, "GO  -  "));
    CHECK(strstr(rep, "T21  off") && strstr(rep, "Overall: ok"));
    CHECK(strstr(rep, "What the apps could do") && strstr(rep, "pg.x  possible"));
    // The tail keeps the level and the time, and the newest lines.
    probe_run_tail(&run, "00:00:01.234 W T1 refused\n", 26);
    CHECK(strcmp(run.tail[0], "refused") == 0 && run.tail_level[0] == 'W' && strcmp(run.tail_time[0], "00:00:01.234") == 0);
}

// ---- what the apps could do ----

static const ProbeFeature *feature(const char *key)
{
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        if (!strcmp(PROBE_FEATURES[i].key, key)) return &PROBE_FEATURES[i];
    return NULL;
}

static ProbeCan can(const char *key, const ProbeFacts *f, char *why)
{
    char scratch[PROBE_WHY_MAX];
    const ProbeFeature *ft = feature(key);
    REQUIRE(ft);
    return probe_feature_verdict(ft, f, why ? why : scratch, PROBE_WHY_MAX);
}

static void test_display(void)
{
    ProbeFrames fr = {0};
    char out[PROBE_DISPLAY_VERDICT];
    probe_display_verdict(&fr, NULL, false, -1, out, sizeof(out));
    CHECK(!strcmp(out, "stopped early") && probe_frames_fps(&fr) == 0);
    for (int i = 0; i < 120; i++) probe_frames_add(&fr, 16666667ULL);
    CHECK(probe_frames_fps(&fr) == 60 && probe_frames_smooth(&fr) && fr.slow == 0);
    probe_display_verdict(&fr, NULL, false, 330, out, sizeof(out));
    CHECK(!strcmp(out, "60 fps, 330 MiB free"));
    for (int i = 0; i < 60; i++) probe_frames_add(&fr, 50000000ULL);
    CHECK(!probe_frames_smooth(&fr) && fr.slow == 60 && fr.worst_ns == 50000000ULL);
    probe_display_verdict(&fr, NULL, false, 330, out, sizeof(out));
    CHECK(!strncmp(out, "slow: ", 6) && strstr(out, "(60 late)"));
    probe_display_verdict(&fr, "shaders", false, -1, out, sizeof(out));
    CHECK(!strcmp(out, "stopped at shaders"));
    probe_display_verdict(&fr, "frames", true, -1, out, sizeof(out));
    CHECK(!strcmp(out, "GPU stopped answering"));

    CHECK(probe_launch_from_applet(0) == ProbeLaunch_Game && probe_launch_from_applet(2) == ProbeLaunch_Album);
    CHECK(probe_launch_from_applet(-1) == ProbeLaunch_Unknown);
    char line[96];
    CHECK(!probe_memory_line(ProbeLaunch_Album, -1, -1, line, sizeof(line)) && !line[0]);
    CHECK(probe_memory_line(ProbeLaunch_Album, 400, 330, line, sizeof(line)));
    CHECK(!strcmp(line, "album (applet mode), 400 MiB free, 330 MiB with a screen up"));

    const size_t t25 = probe_test_index("T26");
    CHECK(probe_test_acts(t25) && !probe_mask_has(probe_mask_defaults(), t25) && !probe_mask_has(probe_mask_reads(), t25));
    CHECK(probe_mask_has(probe_mask_defaults(), probe_test_index("T25")));

    // The memory is read back from a report and compared.
    static ProbeParsed p;
    const char *report = "Boreale console probe 1.0.0 (switch1)\n\nid x\nT0 off\n"
                         "\nWhat the apps could do on this console (from the results above; a session that opens is not a write that works):\nmemory=album (applet mode), 400 MiB free\n\nOverall: ok in 1 ms\n";
    probe_report_parse(&p, report, strlen(report));
    CHECK(!strcmp(p.memory, "album (applet mode), 400 MiB free"));
}

static void test_apps(void)
{
    char why[PROBE_WHY_MAX];
    ProbeFacts f;

    // Nothing ran: nothing is possible, nothing is impossible.
    memset(&f, 0, sizeof(f));
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        CHECK(probe_feature_verdict(&PROBE_FEATURES[i], &f, why, sizeof(why)) == ProbeCan_NotMeasured && why[0]);
    CHECK(can("playguard.timer-read", &f, why) == ProbeCan_NotMeasured && strstr(why, "T1"));

    // Every service T1 tries opens, no reading made: still nothing is "possible".
    static ProbeService all[64];
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) all[i] = (ProbeService){PROBE_SERVICE_NAMES[i], 0, true};
    f.services = all;
    f.count    = PROBE_SERVICE_COUNT;
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        CHECK(probe_feature_verdict(&PROBE_FEATURES[i], &f, why, sizeof(why)) == ProbeCan_NotMeasured);
    CHECK(can("playguard.timer-read", &f, why) == ProbeCan_NotMeasured && strstr(why, "T4"));
    CHECK(can("playguard.parental-write", &f, why) == ProbeCan_NotMeasured && strstr(why, "write"));
    CHECK(can("pulka.updates", &f, why) == ProbeCan_NotMeasured && strstr(why, "T25"));

    // The readings make the reads possible, and only them.
    for (int i = 0; i < ProbeFact_Count; i++) f.reads[i].state = ProbeRead_Ok;
    CHECK(can("playguard.timer-read", &f, why) == ProbeCan_Yes && strstr(why, "T4"));
    CHECK(can("playguard.play-log", &f, why) == ProbeCan_Yes && strstr(why, "T3"));
    CHECK(can("playguard.games", &f, why) == ProbeCan_Yes && strstr(why, "T14"));
    CHECK(can("pulka.comm", &f, why) == ProbeCan_Yes && strstr(why, "T2"));
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        if (PROBE_FEATURES[i].writes && PROBE_FEATURES[i].read < ProbeFact_WRating)
            CHECK(probe_feature_verdict(&PROBE_FEATURES[i], &f, why, sizeof(why)) != ProbeCan_Yes);
    // A write is possible only once its trial changed the setting and put it back.
    CHECK(can("playguard.timer-write", &f, why) == ProbeCan_Yes && strstr(why, "T34 changed it"));
    probe_facts_write(&f, ProbeWrite_Vr, &(ProbeWriteResult){ProbeWritten_Ignored, 0, NULL});
    CHECK(can("playguard.rating-write", &f, why) == ProbeCan_No && strstr(why, "not kept"));
    probe_facts_write(&f, ProbeWrite_Level, &(ProbeWriteResult){ProbeWritten_Refused, 0xF601, NULL});
    CHECK(can("playguard.parental-write", &f, why) == ProbeCan_No && strstr(why, "0x0000F601"));
    probe_facts_write(&f, ProbeWrite_Timer, &(ProbeWriteResult){ProbeWritten_Blocked, 0, "no PIN is set"});
    CHECK(can("playguard.timer-write", &f, why) == ProbeCan_NotMeasured && strstr(why, "no PIN"));
    f.reads[ProbeFact_WDelete] = (ProbeRead){ProbeRead_NotTried, 0, NULL};
    CHECK(can("playguard.parental-delete", &f, why) == ProbeCan_NotMeasured && strstr(why, "T39"));
    probe_facts_final(&f, ProbeFinal_Delete, &(ProbeWriteResult){ProbeWritten_Proven, 0, NULL});
    CHECK(can("playguard.parental-delete", &f, why) == ProbeCan_Yes && strstr(why, "read it back gone"));
    probe_facts_final(&f, ProbeFinal_Unpair, &(ProbeWriteResult){ProbeWritten_Ignored, 0, NULL});
    CHECK(can("playguard.unpair", &f, why) == ProbeCan_No);
    CHECK(probe_test_index("T37") < probe_test_index("T38") && probe_test_index("T38") < probe_test_index("T39"));
    CHECK(!(probe_mask_unasked((ProbeMask)1u << probe_test_index("T39"))));
    probe_facts_pin(&f, &(ProbeWriteResult){ProbeWritten_Proven, 0, NULL});
    CHECK(can("playguard.pin-direct", &f, why) == ProbeCan_Yes && strstr(why, "T40 changed it"));
    for (int i = 0; i < ProbeFact_Count; i++) f.reads[i] = (ProbeRead){ProbeRead_Ok, 0, NULL};

    // The screens, and the functions that need two readings.
    CHECK(can("pulka.screen", &f, why) == ProbeCan_Yes && strstr(why, "T26 drew it"));
    CHECK(can("playguard.games-check", &f, NULL) == ProbeCan_Yes);
    f.reads[ProbeFact_AppList].state = ProbeRead_NotTried;
    CHECK(can("playguard.games-check", &f, why) == ProbeCan_NotMeasured && strstr(why, "T14"));
    f.reads[ProbeFact_AppList].state = ProbeRead_Ok;
    f.reads[ProbeFact_Spl] = (ProbeRead){ProbeRead_Failed, 0x1015, NULL};
    CHECK(can("pulka.install", &f, why) == ProbeCan_No && strstr(why, "T25") && strstr(why, "0x00001015"));
    CHECK(can("pulka.updates", &f, NULL) == ProbeCan_Yes);
    f.reads[ProbeFact_Spl] = (ProbeRead){ProbeRead_Ok, 0, NULL};
    // Too little memory left with a screen up: what Pulka's own figures ask for.
    f.launch    = ProbeLaunch_Album;
    f.shown_mib = 100;
    CHECK(can("pulka.screen", &f, NULL) == ProbeCan_Yes && can("playguard.screen", &f, NULL) == ProbeCan_Yes);
    CHECK(can("pulka.install", &f, why) == ProbeCan_No && strstr(why, "192 MiB") && strstr(why, "album"));
    f.shown_mib = 30;
    CHECK(can("pulka.screen", &f, why) == ProbeCan_No && strstr(why, "64 MiB"));
    f.shown_mib = -1;

    // A reading alone is enough (T1 unticked).
    f.services = NULL;
    f.count    = 0;
    CHECK(can("playguard.timer-read", &f, NULL) == ProbeCan_Yes);
    CHECK(can("playguard.games-delete", &f, NULL) == ProbeCan_NotMeasured);

    // A failed reading: impossible, with its code or its note.
    f.reads[ProbeFact_PlayTimer] = (ProbeRead){ProbeRead_Failed, 0xf601, NULL};
    CHECK(can("playguard.timer-read", &f, why) == ProbeCan_No && strstr(why, "T4") && strstr(why, "0x0000F601"));
    f.reads[ProbeFact_PlayTimer] = (ProbeRead){ProbeRead_Failed, 0, "firmware older than 21.0.0"};
    CHECK(can("playguard.timer-read", &f, why) == ProbeCan_No && strstr(why, "21.0.0"));

    // A refused service: impossible only when every way in is refused.
    f.services = all;
    f.count    = PROBE_SERVICE_COUNT;
    memset(f.reads, 0, sizeof(f.reads));
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(all[i].name, "pctl:a")) all[i].rc = 0x1015;
    CHECK(can("playguard.parental-write", &f, NULL) == ProbeCan_NotMeasured);   // pctl:s still opens
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(all[i].name, "pctl:s")) all[i].rc = 0x1015;
    CHECK(can("playguard.parental-write", &f, why) == ProbeCan_No && strstr(why, "pctl:a, pctl:s refused"));
    CHECK(can("playguard.parental-read", &f, NULL) == ProbeCan_NotMeasured);   // pctl:r reads
    // A service skipped (it took the program down) is not a refusal.
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(all[i].name, "pctl:s")) all[i].tried = false;
    CHECK(can("playguard.parental-write", &f, why) == ProbeCan_NotMeasured && strstr(why, "pctl:s"));
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(all[i].name, "es")) all[i].rc = 0x1015;
    CHECK(can("pulka.install", &f, why) == ProbeCan_No && strstr(why, "es refused"));

    // The text: both apps, one stable key per function, the counts.
    static char text[PROBE_APPS_TEXT_MAX];
    const size_t n = probe_apps_text(text, sizeof(text), &f);
    CHECK(n > 0 && n < sizeof(text) - 1 && text[n - 1] == '\n');
    CHECK(strstr(text, "PlayGuard:") && strstr(text, "Pulka:") && strstr(text, "impossible"));
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) CHECK(strstr(text, PROBE_FEATURES[i].key));
    unsigned by[3], total = 0;
    for (int app = 0; app < ProbeProduct_Count; app++) {
        probe_apps_count(&f, (ProbeProduct)app, by);
        total += by[ProbeCan_NotMeasured] + by[ProbeCan_Yes] + by[ProbeCan_No];
    }
    CHECK(total == PROBE_FEATURE_COUNT);
    char small[64];
    CHECK(probe_apps_text(small, sizeof(small), &f) < sizeof(small));
}

// A report as the probe writes it, from a made-up run.
static size_t make_report(char *out, size_t cap, const char *flavor, const char *context, uint32_t pdm_rc, ProbeRunStatus t13, bool apps)
{
    static ProbeRun run;
    probe_run_init(&run, probe_mask_defaults());
    memset(run.status, 0, sizeof(run.status));
    run.status[probe_test_index("T0")] = ProbeRun_Ok;
    run.status[probe_test_index("T1")] = pdm_rc ? ProbeRun_Warn : ProbeRun_Ok;
    run.status[probe_test_index("T3")] = pdm_rc ? ProbeRun_Fail : ProbeRun_Ok;
    run.status[probe_test_index("T13")] = t13;
    snprintf(run.result[probe_test_index("T1")], PROBE_RESULT_MAX, "%s", pdm_rc ? "PARTIAL" : "GO");

    static ProbeService services[64];
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        services[i] = (ProbeService){PROBE_SERVICE_NAMES[i], strcmp(PROBE_SERVICE_NAMES[i], "pdm:qry") ? 0 : pdm_rc, true};
    static char table[3000], text[PROBE_APPS_TEXT_MAX];
    probe_services_table(table, sizeof(table), services, PROBE_SERVICE_COUNT);
    ProbeFacts facts;
    probe_facts_init(&facts);
    facts.host     = !strcmp(flavor, "switch2") ? ProbeHost_KaiHen : ProbeHost_Atmosphere;
    facts.services = services;
    facts.count    = PROBE_SERVICE_COUNT;
    facts.reads[ProbeFact_PlayLog] = (ProbeRead){pdm_rc ? ProbeRead_Failed : ProbeRead_Ok, pdm_rc, NULL};
    probe_apps_text(text, sizeof(text), &facts);
    return probe_report(out, cap, flavor, "0.2.0", context, table, apps ? text : NULL, &run, 61);
}

static const ProbeDiffRow *row_of(const ProbeDiff *d, const char *part)
{
    for (size_t i = 0; i < d->count; i++)
        if (strstr(d->rows[i].label, part)) return &d->rows[i];
    return NULL;
}

static void test_compare(void)
{
    static char one[PROBE_REPORT_FILE_MAX], two[PROBE_REPORT_FILE_MAX], other[PROBE_REPORT_FILE_MAX + 64];
    static ProbeParsed a, b;
    static ProbeDiff d;

    const size_t n1 = make_report(one, sizeof(one), "switch1", "utc=20261201-101500\nhos=20.1.0 mode=docked\nfirmware=20.1.0\n", 0, ProbeRun_Ok, true);
    CHECK(probe_report_parse(&a, one, n1) == ProbeFile_Ok);
    CHECK(!strcmp(a.flavor, "switch1") && !strcmp(a.version, "0.2.0") && !strcmp(a.hos, "20.1.0") && !strcmp(a.mode, "docked"));
    CHECK(a.trial_count == PROBE_TEST_COUNT && a.service_count == PROBE_SERVICE_COUNT && a.app_count == PROBE_FEATURE_COUNT);

    // The same report against itself, and against one that only took longer.
    probe_compare(&d, &a, &a);
    CHECK(d.count == 0 && d.differences == 0);

    // Another console: what differs, and nothing else.
    const size_t n2 = make_report(two, sizeof(two), "switch2", "utc=20261220-090000\nhos=20.0.0 mode=docked\nfirmware=23.0.1\n", 0x1015, ProbeRun_Off, true);
    CHECK(probe_report_parse(&b, two, n2) == ProbeFile_Ok);
    CHECK(probe_parsed_newer(&b, &a) && !probe_parsed_newer(&a, &b));
    probe_compare(&d, &a, &b);
    CHECK(row_of(&d, "Console") && !strcmp(row_of(&d, "Console")->a, "Switch 1") && !strcmp(row_of(&d, "Console")->b, "Switch 2"));
    CHECK(row_of(&d, "Firmware") && !strcmp(row_of(&d, "Firmware")->b, "23.0.1"));
    CHECK(!row_of(&d, "Mode") && !row_of(&d, "System version"));
    // The plugin's section, at the end of a report, is not read as the apps' list.
    static char sided[PROBE_REPORT_FILE_MAX];
    static ProbeParsed with_side;
    const char *overall = strstr(two, "\nOverall:");
    const int ns = snprintf(sided, sizeof(sided), "%.*s\nFrom a plugin (1.0.0, firmware 23.0.1): the run finished\n"
                            "  playguard.games          not measured | possible     T14 read it\n%s",
                            (int)(overall - two), two, overall);
    CHECK(probe_report_parse(&with_side, sided, (size_t)ns) == ProbeFile_Ok && with_side.app_count == b.app_count);
    CHECK(probe_test_applies(probe_test_index("T24"), ProbeHost_KaiHen) && !probe_test_applies(probe_test_index("T24"), ProbeHost_Atmosphere));
    CHECK(probe_test_acts(probe_test_index("T24")) && !probe_mask_has(probe_mask_reads(), probe_test_index("T24")));

    // Where each run was, from the head of the apps' list.
    const ProbeDiffRow *host = row_of(&d, "System software");
    CHECK(host && host->section == ProbeSection_Console && strstr(host->a, "Atmosphère") && strstr(host->b, "kaiHEN"));
    const ProbeDiffRow *r = row_of(&d, "pdm:qry");
    CHECK(r && r->section == ProbeSection_Services && !strcmp(r->a, "open") && !strncmp(r->b, "refused 0x00001015", 18));
    r = row_of(&d, "PlayGuard · Show the play time per game");
    CHECK(r && r->section == ProbeSection_Apps && !strcmp(r->a, "possible") && !strcmp(r->b, "impossible"));
    CHECK(row_of(&d, "Pulka · Show the time spent per game"));
    r = row_of(&d, "T1  ");
    CHECK(r && r->section == ProbeSection_Trials && !strcmp(r->a, "ok  GO") && !strcmp(r->b, "WARN  PARTIAL"));
    // A trial only one side ran is "not measured", not a difference.
    r = row_of(&d, "T13");
    CHECK(r && r->section == ProbeSection_Unmeasured && !strcmp(r->b, "not measured"));
    CHECK(d.differences == d.count - d.in_section[ProbeSection_Unmeasured] && d.in_section[ProbeSection_Unmeasured] >= 1);
    for (size_t i = 1; i < d.count; i++) CHECK(d.rows[i - 1].section <= d.rows[i].section);

    // An older report: no schema, no firmware, no apps section. Copied through Windows: CRLF.
    size_t k = make_report(two, sizeof(two), "switch1", "utc=20261001-000000\nhos=20.1.0 mode=docked\n", 0, ProbeRun_Ok, false);
    char *s = strstr(two, "schema=1\n");
    REQUIRE(s);
    memmove(s, s + 9, strlen(s + 9) + 1);
    size_t m = 0;
    for (k = 0; two[k]; k++) {
        if (two[k] == '\n') other[m++] = '\r';
        other[m++] = two[k];
    }
    CHECK(probe_report_parse(&b, other, m) == ProbeFile_Ok && b.app_count == 0 && !b.firmware[0]);
    probe_compare(&d, &b, &a);
    CHECK(d.differences == 0 && d.count == 1);   // the apps: one side only; the firmware by hos=
    CHECK(row_of(&d, "What the apps could do") && !row_of(&d, "Firmware"));

    // An unknown key is skipped; a newer schema is not read.
    k = make_report(two, sizeof(two), "switch1", "utc=20261201-101500\nnewkey=1\nhos=20.1.0 mode=docked\n", 0, ProbeRun_Ok, true);
    CHECK(probe_report_parse(&b, two, k) == ProbeFile_Ok);
    s = strstr(two, "schema=1\n");
    REQUIRE(s);
    s[7] = '2';
    CHECK(probe_report_parse(&b, two, k) == ProbeFile_Newer);

    // Cut short, foreign, empty, too long, binary.
    CHECK(probe_report_parse(&b, one, n1 / 2) == ProbeFile_Cut);
    CHECK(probe_report_parse(&b, one, n1 - 3) == ProbeFile_Cut);
    CHECK(probe_report_parse(&b, "schema=1\ntests=T1\n", 18) == ProbeFile_Foreign);
    CHECK(probe_report_parse(&b, NULL, 0) == ProbeFile_Foreign && probe_report_parse(&b, "", 0) == ProbeFile_Foreign);
    memset(other, 'x', sizeof(other));
    memcpy(other, one, n1);
    CHECK(probe_report_parse(&b, other, PROBE_REPORT_FILE_MAX) == ProbeFile_Foreign);
    memcpy(other, one, n1);
    other[n1 / 2] = '\0';
    CHECK(probe_report_parse(&b, other, n1) == ProbeFile_Foreign);

    // Plugins are held under a kaiHEN older than the one they are built for.
    CHECK(probe_hen_why(ConsoleKaihen_Ok) == NULL && probe_hen_why(ConsoleKaihen_Unknown) == NULL);
    CHECK(strstr(probe_hen_why(ConsoleKaihen_Old), "1.0.0"));
    CHECK(strstr(probe_hen_why(ConsoleKaihen_Restart), "restart"));

    // A long kaiHEN line is shown from where the two part.
    CHECK(probe_report_parse(&a, one, n1) == ProbeFile_Ok);
    b = a;
    snprintf(a.hen, sizeof(a.hen), "{\"name\":\"a long description that both share\",\"build\":\"1\"}");
    snprintf(b.hen, sizeof(b.hen), "{\"name\":\"a long description that both share\",\"build\":\"2\"}");
    probe_compare(&d, &a, &b);
    r = row_of(&d, "kaiHEN");
    CHECK(d.count == 1 && r && !strncmp(r->a, "...", 3) && strstr(r->a, "\"1\"") && strstr(r->b, "\"2\""));

    // The list: the newest and its dated copy are one; the newest first, the unreadable last.
    static ProbeList list;
    CHECK(probe_list_is_report("probe-switch1.report.txt") && probe_list_is_report("autre.report.txt"));
    CHECK(!probe_list_is_report("probe-switch1.log") && !probe_list_is_report(".report.txt") && !probe_list_is_report("a.report.txt.tmp"));
    memset(&list, 0, sizeof(list));
    probe_list_add(&list, "notes.report.txt", "hello", 5, &b);
    probe_list_add(&list, "probe-switch1-20261201-101500.report.txt", one, n1, &b);
    probe_list_add(&list, "probe-switch1.report.txt", one, n1, &b);
    k = make_report(two, sizeof(two), "switch2", "utc=20261220-090000\nhos=23.0.1 mode=handheld\n", 0, ProbeRun_Ok, true);
    probe_list_add(&list, "probe-switch2.report.txt", two, k, &b);
    probe_list_sort(&list);
    CHECK(list.count == 3 && !strcmp(list.items[0].console, "Switch 2") && !strcmp(list.items[1].name, "probe-switch1.report.txt"));
    CHECK(list.items[2].kind == ProbeFile_Foreign);

    // The screens.
    static uint32_t px[1280 * 720];
    Canvas c = {px, 1280, 720, 1280};
    static Font font;
    size_t fsize = 0;
    unsigned char *fdata = read_file("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", &fsize);
    if (fdata) CHECK(font_add_face(&font, fdata, fsize));
    static Font display;
    size_t dsize = 0;
    const void *ddata = probe_scene_font(&dsize);
    CHECK(font_add_face(&display, ddata, dsize));
    probe_view_display_font(&display);
    probe_view_reports(&c, &font, "switch1", "0.2.0", &list, 0, -1);
    const unsigned long none = hash_canvas(&c);
    save_ppm(&c, "reports");
    probe_view_reports(&c, &font, "switch1", "0.2.0", &list, 1, 0);
    CHECK(hash_canvas(&c) != none);
    save_ppm(&c, "reports-picked");

    CHECK(probe_report_parse(&a, one, n1) == ProbeFile_Ok);
    k = make_report(two, sizeof(two), "switch2", "utc=20261220-090000\nhos=20.0.0 mode=handheld\nfirmware=23.0.1\nkaihen/system.json={\"build\":\"20261208.1\"}\n",
                    0x1015, ProbeRun_Off, true);
    CHECK(probe_report_parse(&b, two, k) == ProbeFile_Ok);
    probe_compare(&d, &a, &b);
    const size_t lines = probe_view_compare(&c, &font, "switch1", "0.2.0", &d, &list.items[1], &list.items[0], 0);
    CHECK(lines > d.count);
    const unsigned long top = hash_canvas(&c);
    save_ppm(&c, "compare");
    if (lines > PROBE_VIEW_COMPARE_ROWS) {
        probe_view_compare(&c, &font, "switch1", "0.2.0", &d, &list.items[1], &list.items[0], lines - PROBE_VIEW_COMPARE_ROWS);
        CHECK(hash_canvas(&c) != top);
        save_ppm(&c, "compare-end");
    }
    probe_compare(&d, &a, &a);
    CHECK(probe_view_compare(&c, &font, "switch1", "0.2.0", &d, &list.items[1], &list.items[1], 0) == 0);
    save_ppm(&c, "compare-same");
    static ProbeList lone;
    probe_list_add(&lone, "probe-switch1.report.txt", one, n1, &b);
    probe_view_reports(&c, &font, "switch1", "0.2.0", &lone, 0, -1);
    save_ppm(&c, "reports-one");
    probe_view_display_font(NULL);
    font_close(&display);
    font_close(&font);
    free(fdata);
}

// ---- Switch 2 under kaiHEN, Switch 1 under Atmosphère ----

static void test_apps_platform(void)
{
    char why[PROBE_WHY_MAX], line[PROBE_WHY_MAX];
    static ProbeService all[64];
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) all[i] = (ProbeService){PROBE_SERVICE_NAMES[i], 0, true};
    ProbeFacts f;
    probe_facts_init(&f);
    f.services = all;
    f.count    = PROBE_SERVICE_COUNT;

    // The background agent is a module on Switch 1, a plugin nobody built on Switch 2.
    f.host = ProbeHost_Atmosphere;
    CHECK(can("playguard.agent", &f, why) == ProbeCan_NotMeasured && strstr(why, "Atmosphère module"));
    f.host = ProbeHost_KaiHen;
    CHECK(can("playguard.agent", &f, why) == ProbeCan_NotMeasured && strstr(why, "kaiHEN plugin") && !strstr(why, "Atmosph"));
    f.plugins_running = 4;
    CHECK(can("playguard.agent", &f, why) == ProbeCan_NotMeasured && strstr(why, "4 plugins"));

    // A refusal to this program says nothing of a plugin's access, but it does of a module's.
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(all[i].name, "ssl")) all[i].rc = 0x1015;
    CHECK(can("playguard.agent", &f, NULL) == ProbeCan_NotMeasured);
    f.host = ProbeHost_Atmosphere;
    CHECK(can("playguard.agent", &f, why) == ProbeCan_No && strstr(why, "Atmosphère"));
    // An app's refusal names the system it was refused under.
    f.host = ProbeHost_KaiHen;
    CHECK(can("pulka.server", &f, why) == ProbeCan_No && strstr(why, "ssl refused under kaiHEN"));

    // The line that says where the run was.
    probe_facts_init(&f);
    CHECK(f.plugins_running < 0 && f.plugins_stopped < 0);
    probe_platform_line(&f, line, sizeof(line));
    CHECK(strstr(line, "not identified"));
    f.host = ProbeHost_KaiHen;
    probe_platform_line(&f, line, sizeof(line));
    CHECK(strstr(line, "Switch 2 under kaiHEN") && strstr(line, "plugins not read (T19)"));
    f.plugins_running = 4;
    f.plugins_stopped = 1;
    probe_platform_line(&f, line, sizeof(line));
    CHECK(strstr(line, "4 plugins running, 1 not started"));
    f.plugins_running = 1;
    f.plugins_stopped = 0;
    probe_platform_line(&f, line, sizeof(line));
    CHECK(strstr(line, "1 plugin running") && !strstr(line, "not started"));
    f.host = ProbeHost_Atmosphere;
    probe_platform_line(&f, line, sizeof(line));
    CHECK(strstr(line, "Switch 1 under Atmosphère") && !strstr(line, "plugin") && !strstr(line, "kaiHEN"));

    // The report's section opens with it, under a stable key.
    static char text[PROBE_APPS_TEXT_MAX];
    f.host = ProbeHost_KaiHen;
    probe_apps_text(text, sizeof(text), &f);
    CHECK(!strncmp(text, "platform=kaihen: Switch 2 under kaiHEN", 38));
}

// Each console is offered only what it has.
static void test_applicable(void)
{
    const size_t t1 = probe_test_index("T1"), t18 = probe_test_index("T18"), t19 = probe_test_index("T19");
    CHECK(probe_test_applies(t19, ProbeHost_KaiHen) && probe_test_applies(t18, ProbeHost_KaiHen));
    CHECK(!probe_test_applies(t19, ProbeHost_Atmosphere) && !probe_test_applies(t18, ProbeHost_Atmosphere));
    CHECK(probe_test_applies(t1, ProbeHost_Atmosphere) && probe_test_applies(t19, ProbeHost_Unknown));

    const ProbeMask all = probe_mask_reads();
    CHECK(probe_mask_for(all, ProbeHost_KaiHen) == all);
    CHECK(!probe_mask_has(probe_mask_for(all, ProbeHost_Atmosphere), t19));
    CHECK(probe_mask_count(probe_mask_for(all, ProbeHost_Atmosphere)) == probe_mask_count(all) - 2);

    CHECK(!probe_service_applies("ldr:ro", ProbeHost_Atmosphere));
    CHECK(probe_service_applies("ldr:ro", ProbeHost_KaiHen) && probe_service_applies("pctl:s", ProbeHost_Atmosphere));

    // The report does not list a trial the console has no use for.
    static ProbeRun run;
    static char out[8192];
    probe_run_init(&run, probe_mask_for(all, ProbeHost_Atmosphere));
    run.host = ProbeHost_Atmosphere;
    probe_report(out, sizeof(out), "switch1", "1.2.3", NULL, NULL, NULL, &run, 0);
    CHECK(strstr(out, "\nT1 ") && !strstr(out, "\nT19 ") && !strstr(out, "kaihen") && !strstr(out, "kaiHEN"));
    run.host = ProbeHost_KaiHen;
    probe_report(out, sizeof(out), "switch2", "1.2.3", NULL, NULL, NULL, &run, 0);
    CHECK(strstr(out, "\nT19 "));

    probe_about_text(out, sizeof(out), "switch1", "1.2.3");
    CHECK(strstr(out, "Atmosph") && !strstr(out, "kaiHEN"));
    probe_about_text(out, sizeof(out), "switch2", "1.2.3");
    CHECK(strstr(out, "kaiHEN") && !strstr(out, "Atmosph"));
}

// The plugin's result file.
static ProbePlugin s_plugin;

static void parse(const char *text) { probe_plugin_parse(text, strlen(text), &s_plugin); }

static const ProbeService *service(const char *name)
{
    for (size_t i = 0; i < s_plugin.service_count; i++)
        if (!strcmp(s_plugin.services[i].name, name)) return &s_plugin.services[i];
    return NULL;
}

static void test_plugin(void)
{
    static char out[8192];

    // Absent, another file, and a newer schema, which is kept.
    probe_plugin_parse(NULL, 0, &s_plugin);
    CHECK(!s_plugin.present && !s_plugin.newer);
    parse("hello\n");
    CHECK(!s_plugin.present && !s_plugin.newer);
    parse("schema=2\nend=1\n");
    CHECK(!s_plugin.present && s_plugin.newer && !s_plugin.finished);
    probe_plugin_compare(out, sizeof(out), NULL, &s_plugin);
    CHECK(strstr(out, "newer probe"));

    // A finished run; a key and a service this build does not know are skipped.
    parse("schema=1\nprobe=0.1.0\nhos=23.0.1\nfuture=1\ntrying=svc:pctl:s\nsvc:pctl:s=0x00000000\nsvc:new:x=0x00000000\n"
          "trying=svc:pctl:r\nsvc:pctl:r=0x00000415\ntrying=read:parental\nread:parental=ok\ntrying=read:timer\nread:timer=0x0000F601\n"
          "trying=read:play-log\nread:play-log=nocmd\nend=1\n");
    CHECK(s_plugin.present && s_plugin.finished && !s_plugin.crashed[0]);
    CHECK(!strcmp(s_plugin.hos, "23.0.1") && !strcmp(s_plugin.version, "0.1.0"));
    CHECK(service("pctl:s")->tried && service("pctl:s")->rc == 0);
    CHECK(service("pctl:r")->tried && service("pctl:r")->rc == 0x415);
    CHECK(!service("pdm:qry")->tried);
    CHECK(s_plugin.reads[ProbeFact_PctlRead].state == ProbeRead_Ok);
    CHECK(s_plugin.reads[ProbeFact_PlayTimer].state == ProbeRead_Failed && s_plugin.reads[ProbeFact_PlayTimer].rc == 0xF601);
    CHECK(s_plugin.reads[ProbeFact_PlayLog].state == ProbeRead_Failed && s_plugin.reads[ProbeFact_PlayLog].note);
    CHECK(s_plugin.reads[ProbeFact_AppList].state == ProbeRead_NotTried);
    CHECK(!probe_plugin_skips(&s_plugin, "svc:pctl:s"));

    // A crash: the step tried and never answered, cut line included. It is not tried again,
    // and a later run carries that forward.
    parse("schema=1\ntrying=svc:pctl:s\nsvc:pctl:s=0x00000000\ntrying=svc:es\nsvc:es=0x000");
    CHECK(s_plugin.present && !s_plugin.finished && !strcmp(s_plugin.crashed, "svc:es"));
    CHECK(probe_plugin_skips(&s_plugin, "svc:es") && !probe_plugin_skips(&s_plugin, "svc:pctl:s"));
    probe_plugin_compare(out, sizeof(out), NULL, &s_plugin);
    CHECK(strstr(out, "stopped while trying svc:es"));
    parse("schema=1\nskip=svc:es\nskip=svc:es\nend=1\n");
    CHECK(s_plugin.skip_count == 1 && probe_plugin_skips(&s_plugin, "svc:es"));

    // App beside plugin: only the services that differ, and both verdicts.
    static ProbeService mine[64];
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++) mine[i] = (ProbeService){PROBE_SERVICE_NAMES[i], 0, true};
    ProbeFacts app = {.services = mine, .count = PROBE_SERVICE_COUNT};
    parse("schema=1\nsvc:pctl:s=0x00000415\nsvc:pctl:a=0x00000415\nsvc:pctl:r=0x00000415\nsvc:pctl=0x00000415\nsvc:es=0x00000000\nend=1\n");
    probe_plugin_compare(out, sizeof(out), &app, &s_plugin);
    CHECK(strstr(out, "pctl:s    opened     | 0x00000415"));
    CHECK(!strstr(out, "  es "));
    CHECK(strstr(out, "playguard.parental-read  not measured | impossible"));
    // Seen from a plugin, the background part is judged on the plugin's own services.
    ProbeFacts from;
    probe_plugin_facts(&s_plugin, &from);
    CHECK(from.host == ProbeHost_KaiHen && from.from_plugin && from.plugins_running == -1);
    char why[PROBE_WHY_MAX];
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        if (!strcmp(PROBE_FEATURES[i].key, "playguard.agent")) {
            CHECK(probe_feature_verdict(&PROBE_FEATURES[i], &from, why, sizeof(why)) == ProbeCan_No);
            CHECK(strstr(why, "refused under kaiHEN"));
        }
    for (int i = 0; i < ProbeFact_Count; i++) CHECK(probe_plugin_read_key((ProbeFactId)i)[0]);

    // A short buffer is cut, not overrun.
    char small[40];
    CHECK(probe_plugin_compare(small, sizeof(small), &app, &s_plugin) == sizeof(small) - 1);
}

static void test_network(void)
{
    CHECK(probe_net_blocked_ip(0) && probe_net_blocked_ip(0x7F000001u) && !probe_net_blocked_ip(0x5DB8D822u));
    char uid[37];
    static const char ok[] = "{\"schema\":1,\"lantern\":\"server\",\"uid\":\"00000000-1111-2222-3333-444444444444\",\"versions\":[2,1],\"base\":\"/x\",\"port\":1}";
    CHECK(probe_lantern_reply(ok, strlen(ok), uid) && !strcmp(uid, "00000000-1111-2222-3333-444444444444"));
    CHECK(!probe_lantern_reply(ok, strlen(ok) - 1, uid) && !probe_lantern_reply(NULL, 0, uid));
    static const char ask[] = "{\"schema\":1,\"lantern\":\"discover\"}";
    CHECK(!probe_lantern_reply(ask, strlen(ask), uid));
    char newer[200];
    snprintf(newer, sizeof(newer), "%s", ok);
    newer[10] = '2';   // a newer schema counts as absent
    CHECK(!probe_lantern_reply(newer, strlen(newer), uid));

    BlLinkConf conf;
    bl_link_conf_defaults(&conf);
    conf.enabled = true;
    CHECK(!probe_broker_usable(&conf));
    snprintf(conf.host, sizeof(conf.host), "broker.example.org");
    conf.port = 1883;
    conf.username[0] = '\0';
    conf.allow_anonymous = false;
    CHECK(!probe_broker_usable(&conf));
    conf.allow_anonymous = true;
    CHECK(probe_broker_usable(&conf));

    ProbeNetResult r = {.system_online = false, .https = ProbeHttps_Ok, .kbps = 12456, .lantern = ProbeLantern_Found, .servers = 1,
                        .mqtt = ProbeMqtt_Ok, .mqtt_tls = true, .mqtt_version = 5};
    char text[160], why[PROBE_WHY_MAX];
    probe_net_verdict(&r, text, sizeof(text));
    CHECK(!strcmp(text, "HTTPS ok, 1 server, MQTT ok") && strlen(text) < PROBE_RESULT_MAX);
    probe_net_line(&r, text, sizeof(text));
    CHECK(!strcmp(text, "HTTPS ok; Lantern: 1 server; broker: ok (MQTT 5.0, TLS); console reports no Internet"));
    CHECK(probe_net_rate(r.kbps, text, sizeof(text)) && !strcmp(text, "12.4 Mbit/s") && !probe_net_rate(0, text, sizeof(text)));

    ProbeFacts f;
    probe_facts_init(&f);
    probe_facts_network(&f, &r);
    CHECK(can("pulka.server", &f, why) == ProbeCan_Yes && strstr(why, "T28 reached it"));
    CHECK(can("pulka.lantern", &f, why) == ProbeCan_Yes);
    CHECK(can("playguard.home-assistant", &f, why) == ProbeCan_Yes);
    static char apps[PROBE_APPS_TEXT_MAX];
    probe_apps_text(apps, sizeof(apps), &f);
    CHECK(strstr(apps, "network=HTTPS ok;") && strstr(apps, "speed=12.4 Mbit/s\n"));

    // A blocker, a silent network and a broker that is off say nothing of the console.
    r = (ProbeNetResult){.https = ProbeHttps_DnsBlocked, .lantern = ProbeLantern_None, .mqtt = ProbeMqtt_Unreachable};
    probe_facts_init(&f);
    probe_facts_network(&f, &r);
    CHECK(can("pulka.server", &f, why) == ProbeCan_NotMeasured && strstr(why, "blocked by DNS"));
    CHECK(can("pulka.lantern", &f, why) == ProbeCan_NotMeasured && strstr(why, "no server answered"));
    CHECK(can("playguard.home-assistant", &f, why) == ProbeCan_NotMeasured && strstr(why, "unreachable"));
    r = (ProbeNetResult){.https = ProbeHttps_Certificate};
    probe_facts_network(&f, &r);
    CHECK(can("pulka.server", &f, why) == ProbeCan_No);

    // The longest verdict fits the result column.
    r = (ProbeNetResult){.https = ProbeHttps_Certificate, .lantern = ProbeLantern_Failed, .mqtt = ProbeMqtt_Unreachable};
    probe_net_verdict(&r, text, sizeof(text));
    CHECK(strlen(text) < PROBE_RESULT_MAX);

    // Never ticked unless confirmed or written in acts=.
    const size_t t28 = probe_test_index("T28");
    CHECK(probe_test_network(t28) && probe_test_acts(t28) && !probe_mask_has(probe_mask_defaults(), t28) && !probe_mask_has(probe_mask_reads(), t28));
}

// The forced reads: the list is closed, and holds no write, no PIN, no account.
static void test_pctl_reads(void)
{
    // Written out on purpose: a new command is a decision, taken here too.
    static const uint32_t READS[] = {1006, 1010, 1012, 1018, 1023, 1031, 1032, 1034, 1035, 1037, 1039, 1044, 1062, 1065,
                                     1206, 1403, 1406, 1426, 1453, 1454, 1455, 1456, 1458, 1459, 1460, 1603, 1903, 1904,
                                     1952, 1954, 1955, 1956, 1957, 1958, 1959, 1960, 9404, 145601};
    bool seen[sizeof(READS) / sizeof(READS[0])] = {false};
    for (size_t i = 0; i < PROBE_PCTL_COUNT; i++) {
        const ProbePctlCmd *c = &PROBE_PCTL_CMDS[i];
        bool known = false;
        for (size_t k = 0; k < sizeof(READS) / sizeof(READS[0]); k++)
            if (READS[k] == c->cmd) known = seen[k] = true;
        CHECK(known);
        CHECK(!strncmp(c->name, "Get", 3) || !strncmp(c->name, "Is", 2));
        CHECK(c->size <= PROBE_PCTL_OUT_MAX);
        CHECK(!c->since || !c->until || c->since < c->until);
        // Only GetSafetyLevelSettings and the watcher's status take something in.
        CHECK((c->kind != ProbePctl_InU32 || c->cmd == 1034) && (c->kind != ProbePctl_InU8 || (c->cmd == 1460 && c->in == 0)));
        CHECK(c->cmd != 1206 || c->kind == ProbePctl_PinLength);
        CHECK(strlen(c->step) + sizeof("pctl:") <= PROBE_PLUGIN_STEP_MAX);
        for (size_t j = i + 1; j < PROBE_PCTL_COUNT; j++) CHECK(strcmp(c->step, PROBE_PCTL_CMDS[j].step) != 0);
    }
    for (size_t k = 0; k < sizeof(READS) / sizeof(READS[0]); k++) CHECK(seen[k]);

    const ProbePctlCmd *old = NULL, *pin = NULL;
    for (size_t i = 0; i < PROBE_PCTL_COUNT; i++) {
        if (PROBE_PCTL_CMDS[i].cmd == 1456) old = &PROBE_PCTL_CMDS[i];
        if (PROBE_PCTL_CMDS[i].cmd == 1206) pin = &PROBE_PCTL_CMDS[i];
    }
    CHECK(!probe_pctl_outside(old, PROBE_HOS(20, 5, 0) | 0x80000000u) && probe_pctl_outside(old, PROBE_HOS(23, 6, 0)));

    ProbePctlReply r = {0};
    for (size_t i = 0; i < PROBE_PCTL_OUT_MAX; i++) r.data[i] = (uint8_t)i;
    char line[200];
    probe_pctl_line(line, sizeof(line), old, &r, PROBE_HOS(23, 0, 1));
    CHECK(!strcmp(line, "1456 GetPlayTimerSettingsOld [1.0.0-20.5.0] rc=0x00000000 52 bytes, outside its versions"));
    CHECK(probe_pctl_hex(line, sizeof(line), old, &r, 0) == 16 && !strncmp(line, "00 01 02", 8));
    CHECK(probe_pctl_hex(line, sizeof(line), old, &r, 48) == 4 && !strcmp(line, "30 31 32 33"));
    CHECK(probe_pctl_hex(line, sizeof(line), old, &r, 52) == 0);
    r.rc = 0xF601;
    probe_pctl_line(line, sizeof(line), old, &r, PROBE_HOS(18, 0, 0));
    CHECK(!strcmp(line, "1456 GetPlayTimerSettingsOld [1.0.0-20.5.0] rc=0x0000F601"));
    CHECK(probe_pctl_hex(line, sizeof(line), old, &r, 0) == 0);
    // Of the PIN, only that there is one.
    r.rc = 0;
    r.count = 1;
    probe_pctl_line(line, sizeof(line), pin, &r, PROBE_HOS(23, 0, 1));
    CHECK(!strcmp(line, "1206 GetPinCodeLength rc=0x00000000 set"));
    CHECK(probe_pctl_hex(line, sizeof(line), pin, &r, 0) == 0);

    // In the plugin's file a forced read is a step like the others.
    parse("schema=1\ntrying=pctl:1012\n");
    CHECK(probe_plugin_skips(&s_plugin, "pctl:1012"));
    parse("schema=1\ntrying=pctl:1012\npctl:1012=1012 GetRestrictedFeatures rc=0x00000000 4 bytes\npctl:1012+00=00 00 00 00\n");
    CHECK(!s_plugin.crashed[0]);
}

// ---- T29: the SD card trial, over a card in memory ----

typedef struct {
    uint64_t free, total, size;      // `size` of the test file
    bool     exists, open, running;
    bool     big_refused;            // FAT32
    uint64_t write_fails_at;         // the card stops taking bytes there (0: never)
    uint64_t corrupt_at;             // one byte reads back wrong there (0: never)
    uint64_t stop_at;                // B once this much was written (0: never)
    bool     no_remove, crashed_file;
    uint64_t now, written, peak;
    unsigned removed, steps_open;
    unsigned char *data;
} Card;

static bool card_space(void *c, uint64_t *f, uint64_t *t) { *f = ((Card *)c)->free; *t = ((Card *)c)->total; return true; }
static bool card_remove(void *c)
{
    Card *k = (Card *)c;
    if (k->no_remove && k->exists) return false;
    if (k->exists) k->removed++;
    k->exists = k->open = false;
    k->size = 0;
    return true;
}
static uint32_t card_create(void *c)
{
    Card *k = (Card *)c;
    if (k->exists) return 0x402;
    k->exists = k->open = true;
    k->size = 0;
    return 0;
}
static uint32_t card_resize(void *c, uint64_t size)
{
    Card *k = (Card *)c;
    if (k->big_refused && size >= PROBE_SD_LIMIT) return 0x2EE202;
    k->size = size;
    return 0;
}
static uint32_t card_write(void *c, uint64_t off, const void *d, size_t len)
{
    Card *k = (Card *)c;
    if (k->write_fails_at && off + len > k->write_fails_at) return 0x21202;
    if (off + len > PROBE_SD_TARGET) return 1;
    memcpy(k->data + off, d, len);
    k->size = off + len;
    if (k->size > k->peak) k->peak = k->size;
    k->written += len;
    k->now += len / 40;   // about 42 MB/s
    return 0;
}
static uint32_t card_flush(void *c) { (void)c; return 0; }
static uint32_t card_read(void *c, uint64_t off, void *d, size_t len, size_t *got)
{
    Card *k = (Card *)c;
    *got = off + len <= k->size ? len : 0;
    memcpy(d, k->data + off, *got);
    if (k->corrupt_at && off <= k->corrupt_at && k->corrupt_at < off + len) ((unsigned char *)d)[k->corrupt_at - off] ^= 1;
    k->now += len / 80;
    return 0;
}
static void card_close(void *c) { ((Card *)c)->open = false; }
static uint64_t card_now(void *c) { return ((Card *)c)->now; }
static bool card_keep(void *c) { Card *k = (Card *)c; return !k->stop_at || k->written < k->stop_at; }
static bool card_may(void *c, const char *step) { return !(((Card *)c)->crashed_file && !strcmp(step, "file")); }
static void card_step(void *c, const char *step) { ((Card *)c)->steps_open = step != NULL; }
static void card_progress(void *c, bool reading, uint64_t done, uint64_t total) { (void)c; (void)reading; CHECK(done <= total); }

static ProbeSdResult sd_case(Card *k)
{
    static unsigned char block[PROBE_SD_BLOCK];
    const ProbeSdOps ops = {k, card_space, card_remove, card_create, card_resize, card_write, card_flush,
                            card_read, card_close, card_now, card_keep, card_may, card_step, card_progress};
    ProbeSdResult r;
    probe_sd_run(&ops, block, &r);
    CHECK(!k->open && !k->steps_open);
    if (!k->no_remove) CHECK(!k->exists);   // erased whatever happened
    return r;
}

static void test_sd(void)
{
    const uint64_t gib = 1ULL << 30;
    CHECK(probe_sd_size(0) == 0 && probe_sd_size(PROBE_SD_MARGIN + PROBE_SD_MIN - 1) == 0);
    CHECK(probe_sd_size(PROBE_SD_MARGIN + PROBE_SD_MIN) == PROBE_SD_MIN);
    CHECK(probe_sd_size(100 * gib) == PROBE_SD_TARGET);
    CHECK(probe_sd_size(PROBE_SD_MARGIN + PROBE_SD_MIN + 12345) % PROBE_SD_BLOCK == 0);

    unsigned char *data = malloc(PROBE_SD_TARGET);
    REQUIRE(data != NULL);
    const Card base = {.free = 20 * gib, .total = 64 * gib, .data = data};

    Card k = base;
    k.exists = true;   // left by a run that did not end
    ProbeSdResult r = sd_case(&k);
    CHECK(r.outcome == ProbeSd_Ok && r.big == ProbeSdBig_Yes && r.size == PROBE_SD_TARGET && r.done == r.size && !r.left);
    CHECK(k.removed == 3 && r.write_rate > 30000000 && r.read_rate > r.write_rate && probe_sd_steady(r.write_rate, r.write_slow));
    char line[160];
    probe_sd_card_line(&r, line, sizeof(line));
    CHECK(!strcmp(line, "64.0 GiB, files over 4 GiB: yes (exFAT)"));
    probe_sd_verdict(&r, line, sizeof(line));
    CHECK(strstr(line, "MB/s, exFAT") && strlen(line) < PROBE_RESULT_MAX);

    // A small card: less than a 4 GiB file free, so that is not asked.
    Card small = base;
    small.free = PROBE_SD_MARGIN + PROBE_SD_MIN;
    r = sd_case(&small);
    CHECK(r.outcome == ProbeSd_Ok && r.size == PROBE_SD_MIN && r.big == ProbeSdBig_NotTried && small.peak == PROBE_SD_MIN);

    // Full: nothing is written.
    Card full = base;
    full.free = PROBE_SD_MARGIN;
    r = sd_case(&full);
    CHECK(r.outcome == ProbeSd_NoRoom && !full.written && !r.write_rate);

    // FAT32, and a write cut half way.
    Card cut = base;
    cut.big_refused = true;
    cut.write_fails_at = 100u << 20;
    r = sd_case(&cut);
    CHECK(r.outcome == ProbeSd_WriteFailed && r.rc == 0x21202 && r.done == 100u << 20 && r.big == ProbeSdBig_No && !r.write_rate);
    ProbeFacts f;
    probe_facts_init(&f);
    probe_facts_sd(&f, &r);
    CHECK(f.reads[ProbeFact_SdFile].state == ProbeRead_Failed && f.reads[ProbeFact_SdFile].rc == 0x21202);
    char why[PROBE_WHY_MAX];
    CHECK(can("pulka.download", &f, why) == ProbeCan_No && strstr(why, "T29") && strstr(why, "0x00021202"));
    CHECK(strstr(f.sd_pulka, "in parts"));

    // A block that reads back wrong.
    Card bad = base;
    bad.corrupt_at = (200u << 20) + 7;
    r = sd_case(&bad);
    CHECK(r.outcome == ProbeSd_Mismatch && r.done == 200u << 20 && r.write_rate && !r.read_rate);
    probe_facts_sd(&f, &r);
    CHECK(can("pulka.download", &f, why) == ProbeCan_No && strstr(why, "read back wrong"));

    // B while writing: erased, and nothing concluded.
    Card stop = base;
    stop.stop_at = 10u << 20;
    r = sd_case(&stop);
    CHECK(r.outcome == ProbeSd_Cancelled && stop.written == 10u << 20);
    probe_facts_sd(&f, &r);
    CHECK(can("pulka.download", &f, why) == ProbeCan_NotMeasured && strstr(why, "stopped"));

    // The file step took the program down last time: not tried again.
    Card fell = base;
    fell.crashed_file = true;
    r = sd_case(&fell);
    CHECK(r.outcome == ProbeSd_NotRun && !fell.written);

    // A file that cannot be erased is said.
    Card stuck = base;
    stuck.no_remove = true;
    r = sd_case(&stuck);
    CHECK(r.left);

    // A working FAT32 card: possible, and the report carries no name of the card.
    Card fat = base;
    fat.big_refused = true;
    r = sd_case(&fat);
    probe_facts_sd(&f, &r);
    CHECK(can("pulka.download", &f, why) == ProbeCan_Yes && strstr(why, "FAT32"));
    char apps[PROBE_APPS_TEXT_MAX];
    CHECK(probe_apps_text(apps, sizeof(apps), &f) < sizeof(apps) - 1);
    CHECK(strstr(apps, "sdcard=64.0 GiB, files over 4 GiB: no (FAT32)\n") && strstr(apps, "sdfree=20480 MiB\n") &&
          strstr(apps, "sdwrite=") && strstr(apps, "sdread=") && strstr(apps, "sdpulka=1 GB takes"));
    CHECK(!strstr(apps, PROBE_SD_NAME));

    // Two reports: the card and a rate apart by half are differences, the free room is not.
    static ProbeParsed a, b;
    static ProbeDiff d;
    ProbeRun run;
    probe_run_init(&run, probe_mask_defaults());
    static char one[PROBE_REPORT_FILE_MAX], two[PROBE_REPORT_FILE_MAX];
    probe_report(one, sizeof(one), "switch", "1", NULL, NULL, apps, &run, 1);
    ProbeSdResult quick = r;
    quick.big = ProbeSdBig_Yes;
    quick.write_rate *= 2;
    quick.free -= 100u << 20;
    probe_facts_sd(&f, &quick);
    probe_apps_text(apps, sizeof(apps), &f);
    probe_report(two, sizeof(two), "switch", "1", NULL, NULL, apps, &run, 1);
    CHECK(probe_report_parse(&a, one, strlen(one)) == ProbeFile_Ok && probe_report_parse(&b, two, strlen(two)) == ProbeFile_Ok);
    CHECK(!strcmp(a.sd_card, "64.0 GiB, files over 4 GiB: no (FAT32)") && strstr(a.sd_write, "MB/s") && b.sd_read[0]);
    probe_compare(&d, &a, &b);
    unsigned cards = 0, writes = 0, reads = 0;
    for (size_t i = 0; i < d.count; i++) {
        cards += !strcmp(d.rows[i].label, "SD card");
        writes += !strcmp(d.rows[i].label, "SD card write");
        reads += !strcmp(d.rows[i].label, "SD card read");
    }
    CHECK(cards == 1 && writes == 1 && reads == 0);
    free(data);
}

// The write trials: never ticked by anything but their own confirmation.
static void test_writes(void)
{
    ProbeMask all = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!PROBE_TESTS[i].writes) continue;
        CHECK(probe_test_acts(i) && !PROBE_TESTS[i].default_on && !PROBE_TESTS[i].locked && !PROBE_TESTS[i].ask_each);
        all |= (ProbeMask)1u << i;
    }
    CHECK(probe_mask_count(all) == 11);
    CHECK(!(probe_mask_defaults() & all) && !(probe_mask_reads() & all) && !probe_mask_unasked(all));
    ProbeConf c;
    const char *conf = "schema=1\ntests=T31,T32\nacts=T31,T34,T37\n";
    probe_conf_parse(&c, conf, strlen(conf));
    CHECK(!(c.mask & all) && !(c.acts & all));
    ProbeMask m = probe_mask_confirmed(0, probe_test_index("T31"));
    m = probe_mask_confirmed(m, probe_test_index("T34"));
    CHECK(probe_mask_count(m) == 2);

    char arm[128];
    const unsigned asked = 1u << ProbeWrite_Level | 1u << ProbeWrite_Timer;
    const size_t n = probe_plugin_arm_text(arm, sizeof(arm), asked);
    CHECK(!strcmp(arm, "1\nwrites=level,timer\n") && probe_plugin_arm_writes(arm, n) == asked);
    CHECK(probe_plugin_arm_writes("1\n", 2) == 0 && probe_plugin_arm_writes(NULL, 0) == 0);

    const char *file = "schema=1\nwrite:level=refused\nwrite:timer=proven\nend=1\n";
    static ProbePlugin plugin;
    probe_plugin_parse(file, strlen(file), &plugin);
    static ProbeFacts facts;
    probe_plugin_facts(&plugin, &facts);
    CHECK(facts.reads[ProbeFact_WLevel].state == ProbeRead_Failed && facts.reads[ProbeFact_WTimer].state == ProbeRead_Ok);
}

int main(void)
{
    test_writes();
    test_network();
    test_lines();
    test_levels();
    test_block();
    test_rc();
    test_services();
    test_verdict();
    test_app_agreement();
    test_svc_list();
    test_status_lines();
    test_led();
    test_home_verdict();
    test_trials_and_mask();
    test_conf();
    test_conf_update();
    test_ui_wanted();
    test_run();
    test_run_state();
    test_view();
    test_report();
    test_report_files();
    test_services_table();
    test_about_text();
    test_journal();
    test_apps();
    test_display();
    test_plugin();
    test_pctl_reads();
    test_compare();
    test_apps_platform();
    test_applicable();
    test_sd();
    return CHECK_DONE("probe");
}
