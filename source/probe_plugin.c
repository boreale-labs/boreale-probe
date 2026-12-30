// probe_plugin — see probe_plugin.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_plugin.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const READ_KEYS[ProbeFact_Count] = {"parental", "timer", "play-log", "apps", "ncm", "spl", "display", "https", "lantern", "mqtt", "sdfile",
    "album", "saves", "clock", "w-rating", "w-vr", "w-level", "w-custom", "w-alarm", "w-counter", "w-timer", "w-clock",
    "w-unlock", "w-pin", "w-unpair", "w-delete", "w-pin-direct", "w-rescue",
    "w-homebrew"};

const char *probe_plugin_read_key(ProbeFactId id)
{
    return (unsigned)id < ProbeFact_Count ? READ_KEYS[id] : "";
}

static bool is_skipped(const ProbePlugin *p, const char *step)
{
    for (size_t i = 0; i < p->skip_count; i++)
        if (!strcmp(p->skipped[i], step)) return true;
    return false;
}

static ProbeRead read_value(const char *value)
{
    if (!strcmp(value, "ok")) return (ProbeRead){ProbeRead_Ok, 0, NULL};
    if (!strcmp(value, "nocmd")) return (ProbeRead){ProbeRead_Failed, 0, "no command answered"};
    if (!strcmp(value, "oldfw")) return (ProbeRead){ProbeRead_Failed, 0, "firmware older than 21.0.0"};
    return (ProbeRead){ProbeRead_Failed, (uint32_t)strtoul(value, NULL, 16), NULL};
}

static void take(ProbePlugin *out, const char *key, const char *value)
{
    if (!strcmp(key, "probe")) snprintf(out->version, sizeof(out->version), "%s", value);
    else if (!strcmp(key, "hos")) snprintf(out->hos, sizeof(out->hos), "%s", value);
    else if (!strcmp(key, "end")) out->finished = !strcmp(value, "1");
    else if (!strcmp(key, "trying")) snprintf(out->crashed, sizeof(out->crashed), "%s", value);
    else if (!strcmp(key, "skip")) {
        if (out->skip_count < PROBE_PLUGIN_SKIPS && !is_skipped(out, value))
            snprintf(out->skipped[out->skip_count++], PROBE_PLUGIN_STEP_MAX, "%s", value);
    } else if (!strncmp(key, "svc:", 4)) {
        for (size_t i = 0; i < out->service_count; i++) {
            if (strcmp(out->services[i].name, key + 4)) continue;
            out->services[i].tried = true;
            out->services[i].rc = (uint32_t)strtoul(value, NULL, 16);
        }
    } else if (!strncmp(key, "read:", 5)) {
        for (int i = 0; i < ProbeFact_Count; i++)
            if (!strcmp(key + 5, READ_KEYS[i])) out->reads[i] = read_value(value);
    } else if (!strncmp(key, "write:", 6)) {
        for (int i = 0; i < ProbeWrite_Count; i++) {
            if (strcmp(key + 6, PROBE_WRITES[i].key)) continue;
            out->written[i] = probe_written_from(value);
        }
    }
    // The answer of the step being tried: it came back.
    if (!strcmp(key, out->crashed)) out->crashed[0] = '\0';
}

void probe_plugin_parse(const char *text, size_t len, ProbePlugin *out)
{
    memset(out, 0, sizeof(*out));
    out->service_count = PROBE_SERVICE_COUNT < PROBE_PLUGIN_SERVICES ? PROBE_SERVICE_COUNT : PROBE_PLUGIN_SERVICES;
    for (size_t i = 0; i < out->service_count; i++) out->services[i].name = PROBE_SERVICE_NAMES[i];

    bool first = true;
    for (size_t at = 0; text && at < len;) {
        const char *end = memchr(text + at, '\n', len - at);
        // A line cut short by a crash has no newline: it says nothing.
        if (!end) break;
        const size_t n = (size_t)(end - (text + at));
        char line[128];
        snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) - 1 ? n : sizeof(line) - 1), text + at);
        at += n + 1;

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        if (first) {
            if (strcmp(line, "schema")) return;
            const long schema = strtol(eq + 1, NULL, 10);
            out->newer = schema > PROBE_PLUGIN_SCHEMA;
            out->present = schema == PROBE_PLUGIN_SCHEMA;
            if (!out->present) return;
            first = false;
            continue;
        }
        take(out, line, eq + 1);
    }
}

bool probe_plugin_skips(const ProbePlugin *previous, const char *step)
{
    if (!previous || !previous->present) return false;
    return is_skipped(previous, step) || (!previous->finished && !strcmp(previous->crashed, step));
}

void probe_plugin_facts(const ProbePlugin *plugin, ProbeFacts *out)
{
    probe_facts_init(out);
    if (!plugin || !plugin->present) return;
    out->host = ProbeHost_KaiHen;
    out->from_plugin = true;
    out->services = plugin->services;
    out->count = plugin->service_count;
    memcpy(out->reads, plugin->reads, sizeof(out->reads));
    for (int i = 0; i < ProbeWrite_Count; i++) {
        if (plugin->written[i] == ProbeWritten_NotRun) continue;
        const ProbeWriteResult r = {plugin->written[i], 0,
                                    plugin->written[i] == ProbeWritten_Blocked ? "blocked, see the plugin's file" : NULL};
        probe_facts_write(out, (ProbeWriteId)i, &r);
    }
}

static void put(char *out, size_t cap, size_t *len, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void put(char *out, size_t cap, size_t *len, const char *fmt, ...)
{
    if (*len + 1 >= cap) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(out + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (n > 0) *len += (size_t)n < cap - *len ? (size_t)n : cap - *len - 1;
}

static const char *answer(const ProbeService *s, char *buf, size_t cap)
{
    if (!s || !s->tried) return "not tried";
    if (!s->rc) return "opened";
    snprintf(buf, cap, "0x%08X", (unsigned)s->rc);
    return buf;
}

size_t probe_plugin_compare(char *out, size_t cap, const ProbeFacts *app, const ProbePlugin *plugin)
{
    if (!out || !cap) return 0;
    out[0] = '\0';
    size_t len = 0;
    if (!plugin || !plugin->present) {
        put(out, cap, &len, "From a plugin: %s\n",
            plugin && plugin->newer ? "the result is from a newer probe" : "no result on the card");
        return len;
    }
    put(out, cap, &len, "From a plugin (%s, firmware %s): %s\n", plugin->version, plugin->hos,
        plugin->finished ? "the run finished" : "the run did not finish");
    if (!plugin->finished && plugin->crashed[0]) put(out, cap, &len, "  stopped while trying %s\n", plugin->crashed);
    for (size_t i = 0; i < plugin->skip_count; i++)
        put(out, cap, &len, "  not tried again: %s\n", plugin->skipped[i]);

    ProbeFacts from;
    probe_plugin_facts(plugin, &from);

    put(out, cap, &len, "Services that answer differently (app | plugin)\n");
    unsigned differ = 0;
    for (size_t i = 0; i < from.count; i++) {
        const ProbeService *mine = NULL;
        for (size_t k = 0; app && app->services && k < app->count; k++)
            if (app->services[k].name && !strcmp(app->services[k].name, from.services[i].name)) mine = &app->services[k];
        const ProbeService *theirs = &from.services[i];
        const bool a = mine && mine->tried, p = theirs->tried;
        if (a == p && (!a || (mine->rc == 0) == (theirs->rc == 0))) continue;
        char x[12], y[12];
        put(out, cap, &len, "  %-9s %-10s | %s\n", theirs->name, answer(mine, x, sizeof(x)), answer(theirs, y, sizeof(y)));
        differ++;
    }
    if (!differ) put(out, cap, &len, "  none\n");

    put(out, cap, &len, "App functions (from the app | from a plugin)\n");
    ProbeFacts none;
    probe_facts_init(&none);
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) {
        const ProbeFeature *f = &PROBE_FEATURES[i];
        char why_app[PROBE_WHY_MAX], why_plugin[PROBE_WHY_MAX];
        const ProbeCan a = probe_feature_verdict(f, app ? app : &none, why_app, sizeof(why_app));
        const ProbeCan p = probe_feature_verdict(f, &from, why_plugin, sizeof(why_plugin));
        put(out, cap, &len, "  %-24s %-12s | %-12s %s\n", f->key, probe_can_name(a), probe_can_name(p), why_plugin);
    }
    return len;
}

size_t probe_plugin_arm_text(char *out, size_t cap, unsigned mask)
{
    size_t len = 0;
    put(out, cap, &len, "1\n");
    const char *sep = "writes=";
    for (int i = 0; i < ProbeWrite_Count; i++) {
        if (!(mask >> i & 1u)) continue;
        put(out, cap, &len, "%s%s", sep, PROBE_WRITES[i].key);
        sep = ",";
    }
    if (mask) put(out, cap, &len, "\n");
    return len;
}

unsigned probe_plugin_arm_writes(const char *text, size_t len)
{
    unsigned mask = 0;
    for (size_t at = 0; text && at < len;) {
        const char *end = memchr(text + at, '\n', len - at);
        const size_t n = end ? (size_t)(end - (text + at)) : len - at;
        if (n > 7 && !strncmp(text + at, "writes=", 7)) {
            for (size_t k = 7; k < n;) {
                size_t j = k;
                while (j < n && text[at + j] != ',') j++;
                for (int i = 0; i < ProbeWrite_Count; i++)
                    if (strlen(PROBE_WRITES[i].key) == j - k && !memcmp(PROBE_WRITES[i].key, text + at + k, j - k)) mask |= 1u << i;
                k = j + 1;
            }
        }
        at += n + 1;
    }
    return mask;
}

const char *probe_hen_why(ConsoleKaihen support)
{
    if (support == ConsoleKaihen_Old) return "held: update to kaiHEN " CONSOLE_KAIHEN_MIN;
    if (support == ConsoleKaihen_Restart) return "held: restart the console";
    return NULL;
}
