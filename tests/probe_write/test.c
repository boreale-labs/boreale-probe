// The write trials against a console the test plays.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <stdio.h>
#include <string.h>

#include "probe_rescue.h"
#include "probe_write.h"

static int s_failed;
#define CHECK(x) do { if (!(x)) { printf("probe_write: line %d: %s\n", __LINE__, #x); s_failed++; } } while (0)

typedef struct {
    uint8_t     value[ProbeWrite_Count][PROBE_WRITE_SIZE_MAX];
    uint32_t    refuse[ProbeWrite_Count];   // the result code of every write of it
    bool        ignore[ProbeWrite_Count];   // accepted, never kept
    bool        stick[ProbeWrite_Count];    // keeps the first new value it gets
    bool        stuck[ProbeWrite_Count];
    const char *blocked;
    bool counting;
    const char *fell;
    bool        no_save;
    unsigned    writes;
    char        saved[PROBE_BACKUP_MAX];
    size_t      saved_len;
} Fake;

static uint32_t f_read(void *ctx, ProbeWriteId id, uint8_t *value)
{
    memcpy(value, ((Fake *)ctx)->value[id], PROBE_WRITES[id].size);
    return 0;
}

static uint32_t f_write(void *ctx, ProbeWriteId id, const uint8_t *value)
{
    Fake *f = ctx;
    f->writes++;
    // Nothing is written that is not on the card first.
    CHECK(f->saved_len != 0);
    if (f->refuse[id]) return f->refuse[id];
    if (f->ignore[id] || f->stuck[id]) return 0;
    if (f->stick[id] && memcmp(f->value[id], value, PROBE_WRITES[id].size)) f->stuck[id] = true;
    memcpy(f->value[id], value, PROBE_WRITES[id].size);
    return 0;
}

static const char *f_blocked(void *ctx, ProbeWriteId id)
{
    const Fake *f = ctx;
    // The play timer counts: its writes wait for an unlock.
    if (f->counting && id == ProbeWrite_Unlock) return f->value[id][0] ? "already unlocked" : NULL;
    if (f->counting && (id == ProbeWrite_Alarm || id == ProbeWrite_Timer))
        return f->value[ProbeWrite_Unlock][0] ? NULL : "the timer counts";
    return f->blocked;
}

static bool f_save(void *ctx, const ProbeBackup *b)
{
    Fake *f = ctx;
    if (f->no_save) return false;
    f->saved_len = probe_backup_format(b, f->saved, sizeof(f->saved));
    return f->saved_len != 0;
}

static bool f_may(void *ctx, const char *step)
{
    const Fake *f = ctx;
    return !f->fell || strcmp(f->fell, step) != 0;
}

static void f_step(void *ctx, const char *step) { (void)ctx; (void)step; }
static void f_log(void *ctx, bool warning, const char *line) { (void)ctx; (void)warning; (void)line; }

static ProbeWriteOps ops_of(Fake *f)
{
    return (ProbeWriteOps){f, f_read, f_write, f_blocked, f_save, f_may, f_step, f_log};
}

typedef struct {
    bool     there, ignore, unreadable, fell;
    uint32_t refuse;
    int      acts, reads;
} Final;

static uint32_t n_present(void *ctx, ProbeFinal which, bool *there)
{
    (void)which;
    Final *f = ctx;
    f->reads++;
    *there = f->there;
    return f->unreadable ? 0x10 : 0;
}

static uint32_t n_act(void *ctx, ProbeFinal which)
{
    (void)which;
    Final *f = ctx;
    f->acts++;
    if (!f->refuse && !f->ignore) f->there = false;
    return f->refuse;
}

static bool n_may(void *ctx, const char *step) { (void)step; return !((Final *)ctx)->fell; }
static void n_step(void *ctx, const char *step) { (void)ctx; (void)step; }
static void n_log(void *ctx, bool warning, const char *line) { (void)ctx; (void)warning; (void)line; }

// A write the counting timer holds back: unlocked for it, then locked again.
static void opened(void)
{
    Fake f = {.counting = true};
    ProbeBackup b = {0};
    const ProbeWriteOps ops = ops_of(&f);
    CHECK(probe_write_run(&ops, &b, ProbeWrite_Alarm, 0).outcome == ProbeWritten_Blocked);
    CHECK(probe_write_open(&ops, &b, ProbeWrite_Alarm) && f.value[ProbeWrite_Unlock][0]);
    CHECK(b.pending >> ProbeWrite_Unlock & 1u);
    CHECK(probe_write_run(&ops, &b, ProbeWrite_Alarm, 0).outcome == ProbeWritten_Proven);
    CHECK(probe_write_close(&ops, &b) && !f.value[ProbeWrite_Unlock][0] && !b.pending);
    // Nothing held back: left locked.
    f.counting = false;
    CHECK(!probe_write_open(&ops, &b, ProbeWrite_Alarm) && !f.value[ProbeWrite_Unlock][0]);
}

// The console sets the block's first byte (the timer on) by itself: not a
// difference. Any other byte is.
static void timer_block(void)
{
    uint8_t a[PROBE_WRITE_SIZE_MAX] = {0}, b[PROBE_WRITE_SIZE_MAX] = {0};
    b[0] = 1;
    CHECK(probe_write_same(ProbeWrite_Timer, a, b));
    b[1] = 1;
    CHECK(!probe_write_same(ProbeWrite_Timer, a, b));
}

// The alarm is tried with a limit in place: added when there is none, then
// taken away; one already set is left as it is.
static void limited(void)
{
    Fake f = {0};
    ProbeBackup b = {0};
    const ProbeWriteOps ops = ops_of(&f);
    uint8_t none[PROBE_WRITE_SIZE_MAX] = {0};
    CHECK(probe_write_limit(&ops, &b, 0) && !probe_write_same(ProbeWrite_Timer, f.value[ProbeWrite_Timer], none));
    CHECK(b.pending >> ProbeWrite_Timer & 1u);
    CHECK(probe_write_limit(&ops, &b, 0));   // left pending: put back first, never saved over
    CHECK(probe_write_unlimit(&ops, &b) && !b.pending);
    CHECK(probe_write_same(ProbeWrite_Timer, f.value[ProbeWrite_Timer], none));
    probe_write_change(ProbeWrite_Timer, none, f.value[ProbeWrite_Timer], 3);
    CHECK(!probe_write_limit(&ops, &b, 0) && !b.pending);
}

static void finals(void)
{
    Final f = {.there = true};
    const ProbeFinalOps ops = {.ctx = &f, .present = n_present, .act = n_act, .may_run = n_may, .step = n_step, .log = n_log};
    ProbeBackup b;
    probe_backup_parse(NULL, 0, &b);
    ProbeWriteResult r = probe_final_run(&ops, ProbeFinal_Delete, &b);
    CHECK(r.outcome == ProbeWritten_Proven && f.acts == 1 && f.reads == 2);
    r = probe_final_run(&ops, ProbeFinal_Delete, &b);   // nothing left to delete: nothing sent
    CHECK(r.outcome == ProbeWritten_Blocked && f.acts == 1);
    f = (Final){.there = true, .ignore = true};
    r = probe_final_run(&ops, ProbeFinal_Unpair, &b);
    CHECK(r.outcome == ProbeWritten_Ignored && f.reads == 2);
    f = (Final){.there = true, .refuse = 0xF601};
    r = probe_final_run(&ops, ProbeFinal_Unpair, &b);
    CHECK(r.outcome == ProbeWritten_Refused && r.rc == 0xF601 && f.reads == 2);
    f = (Final){.there = true, .unreadable = true};
    r = probe_final_run(&ops, ProbeFinal_Delete, &b);
    CHECK(r.outcome == ProbeWritten_Unread && !f.acts);
    f = (Final){.there = true, .fell = true};
    r = probe_final_run(&ops, ProbeFinal_Delete, &b);
    CHECK(r.outcome == ProbeWritten_Fell && !f.acts);
    f = (Final){.there = true};
    r = probe_final_run(&ops, ProbeFinal_Delete, NULL);   // no backup, nothing sent
    CHECK(r.outcome == ProbeWritten_NotSaved && !f.acts);
    b.pending = 1u << ProbeWrite_Level;
    r = probe_final_run(&ops, ProbeFinal_Unpair, &b);
    CHECK(r.outcome == ProbeWritten_Blocked && !f.acts);
    r = probe_final_run(&ops, ProbeFinal_Delete, &b);   // the way out stays open
    CHECK(r.outcome == ProbeWritten_Proven && f.acts == 1);
}

typedef struct {
    char     pin[PROBE_PIN_MAX], old[PROBE_PIN_MAX];
    uint32_t refuse;
    bool     lose_old;   // accepts the test PIN, then nothing else
    int      sets;
} Pin;

static uint32_t p_get(void *ctx, char *pin)
{
    strcpy(pin, ((Pin *)ctx)->pin);
    return 0;
}

static uint32_t p_set(void *ctx, const char *pin)
{
    Pin *p = ctx;
    p->sets++;
    if (p->refuse) return p->refuse;
    if (p->lose_old && !strcmp(p->pin, PROBE_TEST_PIN)) return 0;
    strcpy(p->pin, pin);
    return 0;
}

static bool p_may(void *ctx, const char *step) { (void)ctx; (void)step; return true; }
static void p_step(void *ctx, const char *step) { (void)ctx; (void)step; }
static void p_log(void *ctx, bool warning, const char *line)
{
    (void)warning;
    CHECK(!strstr(line, ((Pin *)ctx)->old) || !((Pin *)ctx)->old[0]);   // the PIN read is never logged
}

static void pins(void)
{
    Pin p = {.pin = "4721", .old = "4721"};
    const ProbePinOps ops = {.ctx = &p, .get = p_get, .set = p_set, .may_run = p_may, .step = p_step, .log = p_log};
    ProbeWriteResult r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_Proven && p.sets == 3 && !strcmp(p.pin, "4721"));
    p = (Pin){.pin = "4721", .old = "4721", .refuse = 0xF601};   // refused at the first write: unchanged
    r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_Refused && p.sets == 1 && !strcmp(p.pin, "4721"));
    p = (Pin){.pin = "4721", .old = "4721", .lose_old = true};
    r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_NotBack && !strcmp(p.pin, PROBE_TEST_PIN));
    p = (Pin){0};   // none before: the known one is set and stays
    r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_Proven && p.sets == 1 && !strcmp(p.pin, PROBE_TEST_PIN));
    p = (Pin){.refuse = 0xF601};
    r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_Refused && !p.pin[0]);
    p = (Pin){.pin = "ab", .old = "ab"};   // not a PIN as known: not written over
    r = probe_pin_run(&ops);
    CHECK(r.outcome == ProbeWritten_Unread && !p.sets);
}

// ---- the rescue plugin and T41 ----

typedef struct {
    bool     pin, unlocked, flag;
    bool     running;       // the plugin takes the flag while the trial waits
    bool     deaf;          // it takes it and unlocks nothing
    bool     stuck;         // the console does not lock again
    uint32_t pin_rc, unlock_rc;
    unsigned erased, unlocks, waited;
    const char *word;
    char     said[1024];
} Card;

static uint32_t c_pin_set(void *ctx, bool *set) { Card *c = ctx; *set = c->pin; return c->pin_rc; }
static uint32_t c_unlocked(void *ctx, bool *u) { *u = ((Card *)ctx)->unlocked; return 0; }
static uint32_t c_unlock(void *ctx) { Card *c = ctx; c->unlocks++; if (!c->unlock_rc && !c->deaf) c->unlocked = true; return c->unlock_rc; }
static uint32_t c_erase(void *ctx) { Card *c = ctx; c->erased++; c->pin = false; return 0; }
static uint32_t c_relock(void *ctx) { Card *c = ctx; if (!c->stuck) c->unlocked = false; return 0; }
static bool c_ask(void *ctx, const char *word) { Card *c = ctx; c->flag = true; c->word = word; c->said[0] = '\0'; return true; }
static bool c_answered(void *ctx, const char *line) { return strstr(((Card *)ctx)->said, line) != NULL; }
static bool c_pending(void *ctx) { return ((Card *)ctx)->flag; }
static bool c_withdraw(void *ctx) { ((Card *)ctx)->flag = false; return true; }
static void c_line(void *ctx, const char *text)
{
    Card *c = ctx;
    const size_t at = strlen(c->said);
    snprintf(c->said + at, sizeof(c->said) - at, "%s\n", text);
}
static void c_wait(void *ctx, unsigned ms)
{
    Card *c = ctx;
    c->waited += ms;
    if (c->running && c->flag && c->waited % 2000 == 0) {
        c->flag = false;
        if (c->deaf) return;
        if (!strcmp(c->word, "check")) c_line(c, c->pin_rc ? "check: cannot read the parental controls" : PROBE_RESCUE_READY);
        else if (!strcmp(c->word, "delete")) c->pin = false;
        else c->unlocked = true;
    }
}

static void rescues(void)
{
    CHECK(probe_rescue_ask("", 0) == ProbeRescue_Unlock);
    CHECK(probe_rescue_ask("delete", 6) == ProbeRescue_Delete);
    CHECK(probe_rescue_ask("\xEF\xBB\xBF delete\r\n", 12) == ProbeRescue_Delete);
    CHECK(probe_rescue_ask("do not delete", 13) == ProbeRescue_Unlock);
    CHECK(probe_rescue_ask("DELETE", 6) == ProbeRescue_Unlock);

    Card c = {.pin = true};
    const ProbeRescueOps ops = {c_pin_set, c_unlocked, c_unlock, c_erase, c_line, &c};
    CHECK(probe_rescue_run(&ops, ProbeRescue_Unlock) && c.unlocked && !c.erased);
    CHECK(probe_rescue_run(&ops, ProbeRescue_Unlock) && c.unlocks == 1);   // already unlocked
    c = (Card){.pin = false};
    CHECK(probe_rescue_run(&ops, ProbeRescue_Unlock) && !c.unlocks && !c.erased);
    c = (Card){.pin = true, .unlock_rc = 0xC8};
    CHECK(!probe_rescue_run(&ops, ProbeRescue_Unlock) && strstr(c.said, "write delete"));
    c = (Card){.pin = true, .pin_rc = 1};   // unreadable: still tried
    CHECK(probe_rescue_run(&ops, ProbeRescue_Unlock) && c.unlocks == 1);
    c = (Card){.pin = true};
    CHECK(probe_rescue_run(&ops, ProbeRescue_Delete) && c.erased == 1 && strstr(c.said, "no PIN is set"));
    c = (Card){.pin = true, .pin_rc = 1};   // the way out is sent whatever can be read
    CHECK(!probe_rescue_run(&ops, ProbeRescue_Delete) && c.erased == 1);

    const ProbeRescueTrialOps t = {c_pin_set, c_unlocked, c_relock, c_ask, c_answered, c_pending, c_withdraw, c_wait, c_line, &c};
    c = (Card){.pin = true, .running = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_Proven && !c.unlocked && !c.flag);
    c = (Card){.pin = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_NoAnswer && !c.flag && c.waited == PROBE_RESCUE_WAIT_MS);
    c = (Card){.pin = true, .running = true, .deaf = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_StillLocked);
    c = (Card){.pin = true, .running = true, .stuck = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_NotRelocked);
    c = (Card){.pin = false, .running = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_Blocked && !c.flag && !c.waited);
    c = (Card){.pin = true, .unlocked = true};
    CHECK(probe_rescue_trial(&t) == ProbeRescued_Open && c.unlocked && !c.flag);
    CHECK(!strcmp(probe_rescued_name(ProbeRescued_Open), "already unlocked"));
    CHECK(!strcmp(probe_rescued_name(ProbeRescued_Proven), "proven"));

    // Before any write: it runs and reads, and nothing changes.
    bool old = true;
    c = (Card){.pin = false, .running = true};
    CHECK(probe_rescue_ping(&t, &old) && !old && !c.unlocked && !c.erased && !c.flag);
    c = (Card){.pin = false};
    CHECK(!probe_rescue_ping(&t, &old) && !old && !c.flag);
    c = (Card){.running = true, .deaf = true};   // takes it, never answers: an older plugin
    CHECK(!probe_rescue_ping(&t, &old) && old && strstr(c.said, PROBE_RESCUE_OLD));
    c = (Card){.pin_rc = 1, .running = true};   // answers it cannot read: not an older one
    CHECK(!probe_rescue_ping(&t, &old) && !old);
    c = (Card){.pin = true, .running = true};
    CHECK(probe_rescue_delete_trial(&t) && !c.pin);
    c = (Card){.pin = true};
    CHECK(!probe_rescue_delete_trial(&t) && c.pin && !c.flag);   // withdrawn: never run later
    c = (Card){.pin = false, .running = true};
    CHECK(!probe_rescue_delete_trial(&t) && !c.flag && !c.waited);

    CHECK(probe_rescue_ask("check\n", 6) == ProbeRescue_Check);
    c = (Card){.pin = false};
    CHECK(probe_rescue_run(&ops, ProbeRescue_Check) && strstr(c.said, PROBE_RESCUE_READY) && !c.unlocks && !c.erased);
    c = (Card){.pin_rc = 1};
    CHECK(!probe_rescue_run(&ops, ProbeRescue_Check) && !strstr(c.said, PROBE_RESCUE_READY));
}

int main(void)
{
    rescues();
    for (int i = 0; i < ProbeWrite_Count; i++) {   // every change is a change, and every one can be tried and undone
        Fake f;
        memset(&f, 0, sizeof(f));
        ProbeBackup b;
        probe_backup_parse(NULL, 0, &b);
        uint8_t before[PROBE_WRITE_SIZE_MAX] = {0}, after[PROBE_WRITE_SIZE_MAX];
        probe_write_change((ProbeWriteId)i, before, after, 0);
        CHECK(!probe_write_same((ProbeWriteId)i, before, after));
        const ProbeWriteOps ops = ops_of(&f);
        const ProbeWriteResult r = probe_write_run(&ops, &b, (ProbeWriteId)i, 3);
        CHECK(r.outcome == ProbeWritten_Proven);
        CHECK(!memcmp(f.value[i], before, PROBE_WRITES[i].size));
        CHECK(!memcmp(f.value[ProbeWrite_Level], before, 4));
        CHECK(!b.pending);
    }

    Fake f;
    ProbeBackup b;
    ProbeWriteOps ops = ops_of(&f);
#define FRESH() do { memset(&f, 0, sizeof(f)); probe_backup_parse(NULL, 0, &b); } while (0)

    FRESH();   // refused on the value in place: nothing else is written
    f.refuse[ProbeWrite_Level] = 0xF601;
    ProbeWriteResult r = probe_write_run(&ops, &b, ProbeWrite_Level, 0);
    CHECK(r.outcome == ProbeWritten_Refused && r.rc == 0xF601 && f.writes == 1 && !b.pending);

    FRESH();
    f.ignore[ProbeWrite_Vr] = true;
    r = probe_write_run(&ops, &b, ProbeWrite_Vr, 0);
    CHECK(r.outcome == ProbeWritten_Ignored && !b.pending);

    FRESH();   // the console keeps the new value: said, and kept pending
    f.stick[ProbeWrite_Level] = true;
    r = probe_write_run(&ops, &b, ProbeWrite_Level, 0);
    CHECK(r.outcome == ProbeWritten_NotBack && (b.pending >> ProbeWrite_Level & 1u));

    // The next run puts the saved value back before anything, and never replaces it.
    ProbeBackup again;
    probe_backup_parse(f.saved, f.saved_len, &again);
    CHECK(again.pending == b.pending && again.value[ProbeWrite_Level][0] == 0);
    f.stuck[ProbeWrite_Level] = f.stick[ProbeWrite_Level] = false;
    r = probe_write_run(&ops, &again, ProbeWrite_Level, 0);
    CHECK(r.outcome == ProbeWritten_Proven && f.value[ProbeWrite_Level][0] == 0 && !again.pending);

    FRESH();
    f.blocked = "no PIN is set";
    r = probe_write_run(&ops, &b, ProbeWrite_Timer, 0);
    CHECK(r.outcome == ProbeWritten_Blocked && !f.writes);

    FRESH();
    f.no_save = true;
    r = probe_write_run(&ops, &b, ProbeWrite_Rating, 0);
    CHECK(r.outcome == ProbeWritten_NotSaved && !f.writes);

    FRESH();   // a step that took the program down is not run again
    f.fell = "rating.change";
    r = probe_write_run(&ops, &b, ProbeWrite_Rating, 0);
    CHECK(r.outcome == ProbeWritten_Fell && !f.writes);

    FRESH();   // the custom settings at another level: held at Custom, then put back
    f.value[ProbeWrite_Level][0] = 4;
    r = probe_write_run(&ops, &b, ProbeWrite_Custom, 0);
    CHECK(r.outcome == ProbeWritten_Proven && f.value[ProbeWrite_Level][0] == 4 && !b.pending);

    FRESH();
    probe_backup_parse("schema=2\n", 9, &b);
    r = probe_write_run(&ops, &b, ProbeWrite_Rating, 0);
    CHECK(b.newer && r.outcome == ProbeWritten_NotSaved && !f.writes);

    for (int i = ProbeWritten_NotRun; i <= ProbeWritten_NotBack; i++)
        CHECK(probe_written_from(probe_written_name((ProbeWritten)i)) == (ProbeWritten)i);
    char line[96];
    r = (ProbeWriteResult){ProbeWritten_Refused, 0xF601, NULL};
    probe_write_line(line, sizeof(line), ProbeWrite_Level, &r);
    CHECK(!strcmp(line, "level: refused (0x0000F601)"));

    opened();
    timer_block();
    limited();
    finals();
    pins();

    if (!s_failed) printf("probe_write\n");
    return s_failed ? 1 : 0;
}
