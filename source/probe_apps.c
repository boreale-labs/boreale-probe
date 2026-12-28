// probe_apps — see probe_apps.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_apps.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "probe_nettest.h"

// The services are the ones the apps' code opens (libnx's pctlInitialize tries
// pctl:a, then pctl:s, then pctl:r; nsInitialize takes ns:am2; splCryptoInitialize
// takes spl:mig), and the agent's manifest for the agent. Read on 2026-12-26 in
// PlayGuard's source/core, Pulka's source/core and boreale-link's agent: a
// function added there is added here.
#define PCTL_ANY   "pctl:a,pctl:s,pctl:r,pctl"
#define PCTL_WRITE "pctl:a,pctl:s"
#define BSD        "bsd:u,bsd:s"

#define PG ProbeProduct_PlayGuard
#define PK ProbeProduct_Pulka

const ProbeFeature PROBE_FEATURES[] = {
    {PG, "playguard.screen",         "Show its screen",                  {NULL},       ProbeFact_Display,   false, NULL},
    {PG, "playguard.parental-read",  "Read the parental controls",       {PCTL_ANY},   ProbeFact_PctlRead,  false, NULL},
    {PG, "playguard.rating-write",   "Change the rating body or VR mode", {PCTL_WRITE}, ProbeFact_WRating,  true,  NULL},
    {PG, "playguard.parental-write", "Change the restriction level",     {PCTL_WRITE}, ProbeFact_WLevel,    true,  NULL},
    {PG, "playguard.timer-read",     "Read the play time left",          {PCTL_ANY},   ProbeFact_PlayTimer, false, NULL},
    {PG, "playguard.timer-write",    "Set a limit or a bedtime",         {PCTL_WRITE}, ProbeFact_WTimer,    true,  NULL},
    {PG, "playguard.timer-control",  "Turn the alarm off, stop the count", {PCTL_WRITE}, ProbeFact_WAlarm,  true,  NULL},
    {PG, "playguard.unlock",         "Unlock for a moment with the PIN", {PCTL_WRITE}, ProbeFact_WUnlock,   true,  NULL},
    {PG, "playguard.pin-change",     "Set or change the PIN",            {PCTL_WRITE}, ProbeFact_WPin,      true,  NULL},
    {PG, "playguard.pin-direct",     "Set the PIN from the app itself",  {PCTL_WRITE}, ProbeFact_WPinDirect, true, NULL},
    {PG, "playguard.rescue",         "Unlock from a file on the SD card", {PCTL_WRITE}, ProbeFact_WRescue, true, NULL},
    {PG, "playguard.parental-delete", "Delete the parental controls",    {PCTL_WRITE}, ProbeFact_WDelete,   true,  NULL},
    {PG, "playguard.unpair",         "Unlink the phone app",             {PCTL_WRITE}, ProbeFact_WUnpair,   true,  NULL},
    {PG, "playguard.play-log",       "Show the play time per game",      {"pdm:qry"},  ProbeFact_PlayLog,   false, NULL},
    {PG, "playguard.games",          "List the installed games",         {"ns:am2"},   ProbeFact_AppList,   false, NULL},
    {PG, "playguard.games-check",    "Check the games' files",           {"ns:am2", "ncm"}, ProbeFact_Ncm,  false, NULL},
    {PG, "playguard.games-delete",   "Delete a game",                    {"ns:am2"},   -1,                  true,  "not tried: cannot be undone"},
    {PG, "playguard.forwarder",      "Add a HOME menu icon",             {"ns:am2", "ncm", "spl:mig"}, ProbeFact_Ncm, true, "not tried: it installs content"},
    {PG, "playguard.album",          "Tie screenshots to games",         {"caps:a"},   ProbeFact_Album,     false, NULL},
    {PG, "playguard.clock",          "Set the system clock",             {"time:s"},   ProbeFact_WClock,    true,  NULL},
    {PG, "playguard.home-assistant", "Send to Home Assistant (MQTT)",    {BSD},        ProbeFact_Mqtt,      false, NULL},
    {PG, "playguard.agent",          "Home Assistant in the background", {PCTL_ANY, BSD, "sfdnsres", "ssl", "nifm:u"}, -1, false, NULL},
    {PK, "pulka.screen",             "Show its screen",                  {NULL},       ProbeFact_Display,   false, NULL},
    {PK, "pulka.server",             "Reach a library server (HTTPS)",   {"nifm:u", BSD, "sfdnsres", "ssl"}, ProbeFact_Https, false, NULL},
    {PK, "pulka.lantern",            "Find a server on the network",     {BSD},        ProbeFact_Lantern,   false, NULL},
    {PK, "pulka.download",           "Download a file to the SD card",   {"fsp-srv"},  ProbeFact_SdFile,    false, NULL},
    {PK, "pulka.games",              "List the installed games",         {"ns:am2"},   ProbeFact_AppList,   false, NULL},
    {PK, "pulka.updates",            "See installed updates and add-ons", {"ncm"},     ProbeFact_Ncm,       false, NULL},
    {PK, "pulka.install",            "Install a game",                   {"ns:am2", "ncm", "es", "spl:mig"}, ProbeFact_Ncm, true, "needs a test title of ours: not built yet"},
    {PK, "pulka.delete",             "Delete a game",                    {"ns:am2"},   -1,                  true,  "needs a test title of ours: not built yet"},
    {PK, "pulka.homebrew",           "Install homebrew on the SD card",  {"fsp-srv", BSD, "ssl"}, ProbeFact_WHomebrew, true, NULL},
    {PK, "pulka.saves",              "Back up game saves",               {"acc:u0", "fsp-srv"}, ProbeFact_Saves, false, NULL},
    {PK, "pulka.play-time",          "Show the time spent per game",     {"pdm:qry"},  ProbeFact_PlayLog,   false, NULL},
    {PK, "pulka.comm",               "Follow the communication restriction", {PCTL_ANY}, ProbeFact_PctlRead, false, NULL},
};
const size_t PROBE_FEATURE_COUNT = sizeof(PROBE_FEATURES) / sizeof(PROBE_FEATURES[0]);

void probe_facts_init(ProbeFacts *facts)
{
    memset(facts, 0, sizeof(*facts));
    facts->plugins_running = facts->plugins_stopped = -1;
    facts->free_mib = facts->shown_mib = -1;
}

// The one part that runs without the app: an Atmosphère module on Switch 1, a
// kaiHEN plugin on Switch 2.
static bool is_background(const ProbeFeature *feature) { return !strcmp(feature->key, "playguard.agent"); }

static const char *host_name(ProbeHost host)
{
    return host == ProbeHost_KaiHen ? "kaiHEN" : host == ProbeHost_Atmosphere ? "Atmosphère" : NULL;
}

void probe_facts_network(ProbeFacts *facts, const ProbeNetResult *r)
{
    probe_net_line(r, facts->network, sizeof(facts->network));
    facts->net_kbps = r->kbps;
    ProbeRead *https = &facts->reads[ProbeFact_Https], *lantern = &facts->reads[ProbeFact_Lantern], *mqtt = &facts->reads[ProbeFact_Mqtt];
    const char *none = r->no_network ? "no network" : NULL;
    *https = (ProbeRead){ProbeRead_NotTried, 0, none};
    if (r->https == ProbeHttps_Ok) https->state = ProbeRead_Ok;
    else if (r->https == ProbeHttps_Certificate) *https = (ProbeRead){ProbeRead_Failed, 0, "certificate refused (check the clock)"};
    else if (r->https != ProbeHttps_NotTried) https->note = probe_https_name(r->https);
    *lantern = (ProbeRead){r->lantern == ProbeLantern_Found ? ProbeRead_Ok : ProbeRead_NotTried, 0, none};
    if (r->lantern == ProbeLantern_None) lantern->note = "no server answered";
    else if (r->lantern == ProbeLantern_Failed) lantern->note = "the question could not be sent";
    *mqtt = (ProbeRead){r->mqtt == ProbeMqtt_Ok ? ProbeRead_Ok : ProbeRead_NotTried, 0, none};
    if (r->mqtt == ProbeMqtt_NotSet) mqtt->note = "no broker set";
    else if (r->mqtt != ProbeMqtt_Ok && r->mqtt != ProbeMqtt_NotTried) mqtt->note = probe_mqtt_name(r->mqtt);
}

void probe_facts_sd(ProbeFacts *facts, const ProbeSdResult *r)
{
    facts->sd_big = r->big;
    facts->sd_free_mib = (uint32_t)(r->free >> 20);
    probe_sd_card_line(r, facts->sd_card, sizeof(facts->sd_card));
    probe_sd_rate_line(r->write_rate, r->write_slow, facts->sd_write, sizeof(facts->sd_write));
    probe_sd_rate_line(r->read_rate, r->read_slow, facts->sd_read, sizeof(facts->sd_read));
    probe_sd_pulka_line(r, facts->sd_pulka, sizeof(facts->sd_pulka));
    ProbeRead *file = &facts->reads[ProbeFact_SdFile];
    *file = (ProbeRead){ProbeRead_NotTried, 0, NULL};
    switch (r->outcome) {
    case ProbeSd_Ok:           file->state = ProbeRead_Ok; break;
    case ProbeSd_CreateFailed:
    case ProbeSd_WriteFailed:
    case ProbeSd_ReadFailed:
    case ProbeSd_Mismatch:     *file = (ProbeRead){ProbeRead_Failed, r->rc, r->rc ? NULL : probe_sd_outcome_name(r->outcome)}; break;
    case ProbeSd_NotRun:       break;
    default:                   file->note = probe_sd_outcome_name(r->outcome); break;
    }
}

void probe_platform_line(const ProbeFacts *facts, char *out, size_t cap)
{
    if (!out || !cap) return;
    if (facts->host == ProbeHost_Atmosphere) {
        snprintf(out, cap, "Switch 1 under Atmosphère");
    } else if (facts->host != ProbeHost_KaiHen) {
        snprintf(out, cap, "System software not identified");
    } else if (facts->plugins_running < 0) {
        snprintf(out, cap, "Switch 2 under kaiHEN, plugins not read (T19)");
    } else {
        const int n = snprintf(out, cap, "Switch 2 under kaiHEN, %d plugin%s running", facts->plugins_running,
                               facts->plugins_running == 1 ? "" : "s");
        if (facts->plugins_stopped > 0 && n > 0 && (size_t)n < cap)
            snprintf(out + n, cap - (size_t)n, ", %d not started", facts->plugins_stopped);
    }
}

static const char *const FACT_TRIAL[ProbeFact_Count] = {"T2", "T4", "T3", "T14", "T25", "T25", "T26", "T28", "T28", "T28", "T29",
    "T30", "T30", "T30", "T31", "T31", "T32", "T32", "T33", "T33", "T34", "T35", "T36", "T37", "T38", "T39", "T40", "T41", "T42"};

static bool is_write(int fact) { return fact >= ProbeFact_WRating && fact < ProbeFact_Count; }

static void found(ProbeRead *fact, const ProbeWriteResult *r);

void probe_facts_write(ProbeFacts *facts, ProbeWriteId id, const ProbeWriteResult *r)
{
    if ((unsigned)id < ProbeWrite_Count) found(&facts->reads[ProbeFact_WRating + (int)id], r);
}

void probe_facts_final(ProbeFacts *facts, ProbeFinal which, const ProbeWriteResult *r)
{
    if ((unsigned)which < ProbeFinal_Count) found(&facts->reads[ProbeFact_WUnpair + (int)which], r);
}

void probe_facts_pin(ProbeFacts *facts, const ProbeWriteResult *r)
{
    found(&facts->reads[ProbeFact_WPinDirect], r);
}

void probe_facts_rescue(ProbeFacts *facts, ProbeRescued result)
{
    ProbeRead *fact = &facts->reads[ProbeFact_WRescue];
    switch (result) {
    case ProbeRescued_Proven:      *fact = (ProbeRead){ProbeRead_Ok, 0, NULL}; break;
    case ProbeRescued_StillLocked: *fact = (ProbeRead){ProbeRead_Failed, 0, "asked, but not unlocked"}; break;
    case ProbeRescued_NotRelocked: *fact = (ProbeRead){ProbeRead_Failed, 0, "unlocked, and NOT locked again"}; break;
    case ProbeRescued_Open:        *fact = (ProbeRead){ProbeRead_NotTried, 0, "the console was already unlocked"}; break;
    case ProbeRescued_NoAnswer:    *fact = (ProbeRead){ProbeRead_NotTried, 0, "the rescue plugin is not running"}; break;
    default:                       *fact = (ProbeRead){ProbeRead_NotTried, 0, NULL}; break;
    }
}

static void found(ProbeRead *fact, const ProbeWriteResult *r)
{
    switch (r->outcome) {
    case ProbeWritten_Proven:  *fact = (ProbeRead){ProbeRead_Ok, 0, NULL}; break;
    case ProbeWritten_Refused: *fact = (ProbeRead){ProbeRead_Failed, r->rc, r->rc ? NULL : "refused"}; break;
    case ProbeWritten_Ignored: *fact = (ProbeRead){ProbeRead_Failed, 0, "accepted, but not kept"}; break;
    case ProbeWritten_NotBack: *fact = (ProbeRead){ProbeRead_Failed, 0, "changed and NOT put back"}; break;
    case ProbeWritten_Blocked: *fact = (ProbeRead){ProbeRead_NotTried, 0, r->note}; break;
    case ProbeWritten_Unread:  *fact = (ProbeRead){ProbeRead_NotTried, 0, "the value could not be read"}; break;
    case ProbeWritten_NotSaved: *fact = (ProbeRead){ProbeRead_NotTried, 0, "the backup could not be written"}; break;
    case ProbeWritten_Fell:    *fact = (ProbeRead){ProbeRead_NotTried, 0, "it stopped the program once"}; break;
    default:                   *fact = (ProbeRead){ProbeRead_NotTried, 0, NULL}; break;
    }
}

// The second reading a function needs, -1 for none.
static int also_read(const ProbeFeature *feature)
{
    if (!strcmp(feature->key, "playguard.games-check")) return ProbeFact_AppList;
    if (!strcmp(feature->key, "playguard.rating-write")) return ProbeFact_WVr;
    if (!strcmp(feature->key, "playguard.parental-write")) return ProbeFact_WCustom;
    if (!strcmp(feature->key, "playguard.timer-control")) return ProbeFact_WCounter;
    if (!strcmp(feature->key, "playguard.forwarder") || !strcmp(feature->key, "pulka.install")) return ProbeFact_Spl;
    return -1;
}

int probe_feature_needs_mib(const ProbeFeature *feature)
{
    if (!strcmp(feature->key, "pulka.screen")) return 64;
    return strcmp(feature->key, "pulka.install") ? 0 : 192;
}

static void say(char *why, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(char *why, size_t cap, const char *fmt, ...)
{
    if (!why || !cap) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, cap, fmt, ap);
    va_end(ap);
}

typedef enum { Need_Open, Need_Refused, Need_Untried, Need_Unlisted } Need;

static bool listed(const char *name)
{
    for (size_t i = 0; i < PROBE_SERVICE_COUNT; i++)
        if (!strcmp(PROBE_SERVICE_NAMES[i], name)) return true;
    return false;
}

// One entry of `needs`: open when one of its services opened, refused when every
// one was asked and refused. `names` gets those the reason is about.
static Need need_state(const char *any_of, const ProbeFacts *facts, char *names, size_t cap)
{
    bool untried = false, unlisted = false;
    size_t len = 0;
    names[0] = '\0';
    for (const char *p = any_of; *p;) {
        const char *end = strchr(p, ',');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        char name[16];
        snprintf(name, sizeof(name), "%.*s", (int)n, p);
        p += n + (end ? 1 : 0);

        const ProbeService *found = NULL;
        for (size_t i = 0; facts->services && i < facts->count; i++)
            if (facts->services[i].name && !strcmp(facts->services[i].name, name)) found = &facts->services[i];
        if (found && found->tried && found->rc == 0) return Need_Open;
        // "pctl", the old name, is left out of a reason: the three others say it.
        if (strcmp(name, "pctl") != 0 && len + 1 < cap) {
            const int w = snprintf(names + len, cap - len, "%s%s", len ? ", " : "", name);
            if (w > 0) len += (size_t)w < cap - len ? (size_t)w : cap - len - 1;
        }
        if (!found || !found->tried) {
            untried = true;
            if (!listed(name)) unlisted = true;
        }
    }
    return unlisted ? Need_Unlisted : untried ? Need_Untried : Need_Refused;
}

ProbeCan probe_feature_verdict(const ProbeFeature *feature, const ProbeFacts *facts, char *why, size_t cap)
{
    char names[64];
    const ProbeRead *read = feature->read >= 0 ? &facts->reads[feature->read] : NULL;
    const char *trial = feature->read >= 0 ? FACT_TRIAL[feature->read] : "";
    const char *host = host_name(facts->host);

    // Under kaiHEN the background part would be a plugin: this program's
    // services are not a plugin's, so nothing seen here decides it.
    if (is_background(feature) && !facts->from_plugin && facts->host == ProbeHost_KaiHen) {
        if (facts->plugins_running > 0)
            say(why, cap, "needs a kaiHEN plugin, not built (%d plugin%s run here)", facts->plugins_running,
                facts->plugins_running == 1 ? "" : "s");
        else say(why, cap, "needs a kaiHEN plugin, not built yet");
        return ProbeCan_NotMeasured;
    }

    for (size_t i = 0; i < PROBE_NEEDS_MAX && feature->needs[i]; i++) {
        if (need_state(feature->needs[i], facts, names, sizeof(names)) == Need_Refused) {
            if (host) say(why, cap, "%s refused under %s", names, host);
            else say(why, cap, "%s refused", names);
            return ProbeCan_No;
        }
    }
    const int second = also_read(feature);
    const ProbeRead *also = second >= 0 ? &facts->reads[second] : NULL;
    const ProbeRead *failed = read && read->state == ProbeRead_Failed ? read : also && also->state == ProbeRead_Failed ? also : NULL;
    if (failed) {
        const char *by = failed == read ? trial : FACT_TRIAL[second];
        if (is_write(feature->read)) {
            if (failed->note) say(why, cap, "%s: %s", by, failed->note);
            else say(why, cap, "%s: the write was refused (0x%08X)", by, (unsigned)failed->rc);
        } else if (failed->note) say(why, cap, "%s could not read it: %s", by, failed->note);
        else say(why, cap, "%s could not read it (0x%08X)", by, (unsigned)failed->rc);
        return ProbeCan_No;
    }
    const int needs = probe_feature_needs_mib(feature);
    if (needs && facts->shown_mib > 0 && facts->shown_mib < needs) {
        say(why, cap, "needs %d MiB free, %d left with a screen up (%s)", needs, facts->shown_mib, probe_launch_name(facts->launch));
        return ProbeCan_No;
    }
    const bool proven = read && read->state == ProbeRead_Ok && (!also || also->state == ProbeRead_Ok);
    if (proven && feature->writes && is_write(feature->read)) {
        if (feature->read == ProbeFact_WHomebrew) say(why, cap, "%s added it, read it back and removed it", trial);
        else if (feature->read == ProbeFact_WUnpair || feature->read == ProbeFact_WDelete) say(why, cap, "%s did it, and read it back gone", trial);
        else say(why, cap, "%s changed it and put it back", trial);
        return ProbeCan_Yes;
    }
    if (proven && !feature->writes) {
        if (feature->read == ProbeFact_SdFile)
            say(why, cap, "%s wrote it and read it back%s", trial,
                facts->sd_big == ProbeSdBig_No ? "; FAT32: 4 GiB and more in parts" : "");
        else
            say(why, cap, feature->read == ProbeFact_Display ? "%s drew it" : feature->read >= ProbeFact_Https ? "%s reached it" : "%s read it", trial);
        return ProbeCan_Yes;
    }
    // The network trial says why it could not tell; that is worth more than a service T1 did not ask.
    if (read && read->state == ProbeRead_NotTried && read->note) {
        say(why, cap, "%s: %s", trial, read->note);
        return ProbeCan_NotMeasured;
    }
    // A reading that was made proves its services open, whether T1 ran or not.
    if (!proven) {
        for (size_t i = 0; i < PROBE_NEEDS_MAX && feature->needs[i]; i++) {
            const Need need = need_state(feature->needs[i], facts, names, sizeof(names));
            if (need == Need_Unlisted) {
                say(why, cap, "T1 does not try %s", names);
                return ProbeCan_NotMeasured;
            }
            if (need == Need_Untried) {
                say(why, cap, "%s not tried (T1)", names);
                return ProbeCan_NotMeasured;
            }
        }
    }
    // A write that was not tried says why, or that its trial is off.
    if (is_write(feature->read)) {
        const ProbeRead *left = read->state != ProbeRead_Ok ? read : also;
        const char *by = left == read ? trial : FACT_TRIAL[second];
        if (left && left->note) say(why, cap, "%s: %s", by, left->note);
        else say(why, cap, "%s did not run (writes are off until ticked)", by);
        return ProbeCan_NotMeasured;
    }
    if (read && read->state == ProbeRead_NotTried) say(why, cap, "%s did not run", trial);
    else if (also && also->state == ProbeRead_NotTried) say(why, cap, "%s did not run", FACT_TRIAL[second]);
    else if (feature->writes) say(why, cap, "%s", feature->untried ? feature->untried : "the probe does not try this write");
    else if (is_background(feature)) say(why, cap, "the agent, an Atmosphère module, is not started");
    else say(why, cap, "%s", feature->untried ? feature->untried : "no trial tries it");
    return ProbeCan_NotMeasured;
}

const char *probe_can_name(ProbeCan can)
{
    return can == ProbeCan_Yes ? "possible" : can == ProbeCan_No ? "impossible" : "not measured";
}

const char *probe_product_name(ProbeProduct app)
{
    return app == ProbeProduct_Pulka ? "Pulka" : "PlayGuard";
}

void probe_apps_count(const ProbeFacts *facts, ProbeProduct app, unsigned counts[3])
{
    counts[0] = counts[1] = counts[2] = 0;
    char why[PROBE_WHY_MAX];
    for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++)
        if (PROBE_FEATURES[i].app == app) counts[probe_feature_verdict(&PROBE_FEATURES[i], facts, why, sizeof(why))]++;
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

size_t probe_apps_text(char *out, size_t cap, const ProbeFacts *facts)
{
    if (!out || !cap) return 0;
    out[0] = '\0';
    size_t len = 0;
    char where[PROBE_WHY_MAX];
    probe_platform_line(facts, where, sizeof(where));
    put(out, cap, &len, "platform=%s: %s\n",
        facts->host == ProbeHost_KaiHen ? "kaihen" : facts->host == ProbeHost_Atmosphere ? "atmosphere" : "unknown", where);
    char memory[PROBE_WHY_MAX];
    if (probe_memory_line(facts->launch, facts->free_mib, facts->shown_mib, memory, sizeof(memory))) put(out, cap, &len, "memory=%s\n", memory);
    if (facts->network[0]) put(out, cap, &len, "network=%s\n", facts->network);
    char rate[24];
    if (probe_net_rate(facts->net_kbps, rate, sizeof(rate))) put(out, cap, &len, "speed=%s\n", rate);
    if (facts->sd_card[0]) {
        // The free room on its own line: it moves between two runs, and is not compared.
        put(out, cap, &len, "sdcard=%s\n", facts->sd_card);
        put(out, cap, &len, "sdfree=%u MiB\n", (unsigned)facts->sd_free_mib);
    }
    if (facts->sd_write[0]) put(out, cap, &len, "sdwrite=%s\n", facts->sd_write);
    if (facts->sd_read[0]) put(out, cap, &len, "sdread=%s\n", facts->sd_read);
    if (facts->sd_pulka[0]) put(out, cap, &len, "sdpulka=%s\n", facts->sd_pulka);
    for (int app = 0; app < ProbeProduct_Count; app++) {
        unsigned counts[3];
        probe_apps_count(facts, (ProbeProduct)app, counts);
        put(out, cap, &len, "%s: %u possible, %u impossible, %u not measured\n", probe_product_name((ProbeProduct)app),
            counts[ProbeCan_Yes], counts[ProbeCan_No], counts[ProbeCan_NotMeasured]);
        for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) {
            const ProbeFeature *f = &PROBE_FEATURES[i];
            if (f->app != (ProbeProduct)app) continue;
            char why[PROBE_WHY_MAX];
            const ProbeCan can = probe_feature_verdict(f, facts, why, sizeof(why));
            put(out, cap, &len, "  %-24s %-12s  %s: %s\n", f->key, probe_can_name(can), f->name, why);
        }
    }
    return len;
}
