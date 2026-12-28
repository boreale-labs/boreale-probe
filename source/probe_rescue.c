// probe_rescue — see probe_rescue.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "probe_rescue.h"

static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static bool is(const char *text, size_t len, const char *word)
{
    return len == strlen(word) && !memcmp(text, word, len);
}

ProbeRescueAsk probe_rescue_ask(const char *text, size_t len)
{
    // A byte order mark, as some editors write one.
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) { text += 3; len -= 3; }
    while (len && blank(*text)) { text++; len--; }
    while (len && blank(text[len - 1])) len--;
    if (is(text, len, "delete")) return ProbeRescue_Delete;
    return is(text, len, "check") ? ProbeRescue_Check : ProbeRescue_Unlock;
}

static void say(const ProbeRescueOps *ops, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(const ProbeRescueOps *ops, const char *fmt, ...)
{
    char text[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    ops->line(ops->ctx, text);
}

static bool erase(const ProbeRescueOps *ops)
{
    say(ops, "asked: delete the parental controls (1043)");
    // Sent whatever can be read: it is the way out.
    const uint32_t rc = ops->erase(ops->ctx);
    say(ops, "delete: 0x%08X", (unsigned)rc);
    bool set = true;
    const uint32_t read = ops->pin_set(ops->ctx, &set);
    if (read) say(ops, "read back: unreadable (0x%08X)", (unsigned)read);
    else say(ops, "read back: %s", set ? "a PIN is still set" : "no PIN is set");
    return !rc && !read && !set;
}

static bool unlock(const ProbeRescueOps *ops)
{
    say(ops, "asked: unlock until the console sleeps");
    bool set = false, unlocked = false;
    const uint32_t pin = ops->pin_set(ops->ctx, &set);
    if (!pin && !set) {
        say(ops, "no PIN is set: there is nothing to unlock");
        return true;
    }
    if (!ops->unlocked(ops->ctx, &unlocked) && unlocked) {
        say(ops, "already unlocked");
        return true;
    }
    say(ops, "unlocking with the console's PIN");
    const uint32_t rc = ops->unlock(ops->ctx);
    say(ops, "unlock: 0x%08X", (unsigned)rc);
    unlocked = false;
    const uint32_t read = ops->unlocked(ops->ctx, &unlocked);
    if (read) say(ops, "read back: unreadable (0x%08X)", (unsigned)read);
    else say(ops, "read back: %s", unlocked ? "unlocked" : "still locked");
    if (rc || read || !unlocked)
        say(ops, "if you stay locked out, write delete in the RESCUE file and restart kaiHEN");
    return !rc && !read && unlocked;
}

static bool check(const ProbeRescueOps *ops)
{
    bool set = false, unlocked = false;
    const uint32_t pin = ops->pin_set(ops->ctx, &set);
    const uint32_t lock = ops->unlocked(ops->ctx, &unlocked);
    if (pin || lock) say(ops, "check: cannot read the parental controls (0x%08X, 0x%08X)", (unsigned)pin, (unsigned)lock);
    else say(ops, PROBE_RESCUE_READY);
    return !pin && !lock;
}

bool probe_rescue_run(const ProbeRescueOps *ops, ProbeRescueAsk ask)
{
    if (ask == ProbeRescue_Check) return check(ops);
    return ask == ProbeRescue_Delete ? erase(ops) : unlock(ops);
}

// Waits, half a second at a time, for `done`; false once PROBE_RESCUE_WAIT_MS went by.
static bool until(const ProbeRescueTrialOps *ops, bool (*done)(const ProbeRescueTrialOps *ops))
{
    for (unsigned ms = 0; ms < PROBE_RESCUE_WAIT_MS; ms += 500) {
        if (done(ops)) return true;
        ops->wait(ops->ctx, 500);
    }
    return done(ops);
}

static bool was_taken(const ProbeRescueTrialOps *ops) { return !ops->pending(ops->ctx); }

static bool is_unlocked(const ProbeRescueTrialOps *ops)
{
    bool unlocked = false;
    return !ops->unlocked(ops->ctx, &unlocked) && unlocked;
}

// A request nobody takes is withdrawn: it must not be run later.
static bool taken(const ProbeRescueTrialOps *ops)
{
    if (until(ops, was_taken)) return true;
    ops->line(ops->ctx, "nobody took it: the rescue plugin is not running");
    if (!ops->withdraw(ops->ctx)) ops->line(ops->ctx, "the RESCUE file stays on the card: remove it");
    return false;
}

static bool is_ready(const ProbeRescueTrialOps *ops) { return ops->answered(ops->ctx, PROBE_RESCUE_READY); }

static bool is_gone(const ProbeRescueTrialOps *ops)
{
    bool set = true;
    return !ops->pin_set(ops->ctx, &set) && !set;
}

bool probe_rescue_ping(const ProbeRescueTrialOps *ops, bool *old)
{
    const bool took = ops->ask(ops->ctx, "check") && taken(ops);
    const bool ready = took && until(ops, is_ready);
    *old = took && !ready && !ops->answered(ops->ctx, "check:");
    ops->line(ops->ctx, ready ? "the rescue plugin answers" : *old ? PROBE_RESCUE_OLD : "the rescue plugin does not answer");
    return ready;
}

bool probe_rescue_delete_trial(const ProbeRescueTrialOps *ops)
{
    bool set = false;
    if (ops->pin_set(ops->ctx, &set) || !set) return false;
    ops->line(ops->ctx, "asking the rescue plugin to remove the PIN");
    if (!ops->ask(ops->ctx, "delete") || !taken(ops)) return false;
    const bool gone = until(ops, is_gone);
    ops->line(ops->ctx, gone ? "read back: no PIN, removed by the plugin" : "read back: the PIN is still there");
    return gone;
}

ProbeRescued probe_rescue_trial(const ProbeRescueTrialOps *ops)
{
    bool set = false, unlocked = false;
    if (ops->pin_set(ops->ctx, &set) || !set) {
        ops->line(ops->ctx, "blocked: no PIN is set, there is nothing to unlock");
        return ProbeRescued_Blocked;
    }
    if (ops->unlocked(ops->ctx, &unlocked)) {
        ops->line(ops->ctx, "blocked: the lock cannot be read");
        return ProbeRescued_Blocked;
    }
    if (unlocked) {
        ops->line(ops->ctx, "blocked: already unlocked, let the console sleep");
        return ProbeRescued_Open;
    }
    ops->line(ops->ctx, "writing the RESCUE file");
    if (!ops->ask(ops->ctx, "")) return ProbeRescued_Unwritten;
    if (!taken(ops)) return ProbeRescued_NoAnswer;
    ops->line(ops->ctx, "taken by the plugin");
    const bool opened = until(ops, is_unlocked);
    ops->line(ops->ctx, opened ? "read back: unlocked" : "read back: still locked");
    // Locked again whatever was read: the trial leaves the console as it was.
    const uint32_t rc = ops->relock(ops->ctx);
    unlocked = true;
    const bool locked = !rc && !ops->unlocked(ops->ctx, &unlocked) && !unlocked;
    ops->line(ops->ctx, locked ? "locked again" : "not locked again: it locks when the console sleeps");
    if (!locked) return ProbeRescued_NotRelocked;
    return opened ? ProbeRescued_Proven : ProbeRescued_StillLocked;
}

const char *probe_rescued_name(ProbeRescued r)
{
    static const char *const NAMES[] = {"blocked", "already unlocked", "not asked", "no answer", "still locked", "left unlocked", "proven"};
    return (size_t)r < sizeof(NAMES) / sizeof(*NAMES) ? NAMES[r] : "?";
}
