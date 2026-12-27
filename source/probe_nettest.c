// probe_nettest — see probe_nettest.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_nettest.h"

#include <stdio.h>
#include <string.h>

#include "bl_jread.h"

bool probe_net_blocked_ip(uint32_t ip) { return ip >> 24 == 0 || ip >> 24 == 127; }

bool probe_lantern_reply(const char *text, size_t len, char uid[37])
{
    BlJTok t[64];
    uid[0] = '\0';
    const int n = text && len ? bl_jread_parse(text, len, t, 64) : -1;
    if (n < 1 || t[0].type != BlJ_Obj) return false;
    bool server = false, version = false;
    int64_t schema = 0;
    for (int i = 1, k = 0; k < t[0].size && i + 1 < n; k++) {
        const BlJTok *val = &t[i + 1];
        if (bl_jread_eq(text, &t[i], "schema")) {
            if (!bl_jread_int(text, val, &schema)) return false;
        } else if (bl_jread_eq(text, &t[i], "lantern")) {
            server = val->type == BlJ_Str && bl_jread_eq(text, val, "server");
        } else if (bl_jread_eq(text, &t[i], "uid")) {
            if (val->type == BlJ_Str && val->end - val->start == 36) bl_jread_str(text, val, uid, 37);
        } else if (bl_jread_eq(text, &t[i], "versions") && val->type == BlJ_Arr) {
            for (int j = i + 2, v = 0; v < val->size && j < n; v++, j = bl_jread_skip(t, n, j)) {
                int64_t one = 0;
                if (bl_jread_int(text, &t[j], &one) && one == 1) version = true;
            }
        }
        i = bl_jread_skip(t, n, i + 1);
    }
    return schema == 1 && server && version && uid[0];
}

bool probe_broker_usable(const BlLinkConf *conf)
{
    return conf && conf->enabled && conf->host[0] && conf->port && (conf->username[0] || conf->allow_anonymous);
}

const char *probe_https_name(ProbeHttps https)
{
    switch (https) {
    case ProbeHttps_Ok:          return "ok";
    case ProbeHttps_DnsBlocked:  return "blocked by DNS";
    case ProbeHttps_NoName:      return "name not resolved";
    case ProbeHttps_NoConnect:   return "no connection";
    case ProbeHttps_Certificate: return "certificate refused";
    case ProbeHttps_Timeout:     return "timed out";
    case ProbeHttps_Refused:     return "server refused";
    case ProbeHttps_Cancelled:   return "cancelled";
    case ProbeHttps_Failed:      return "failed";
    default:                     return "not tried";
    }
}

const char *probe_mqtt_name(ProbeMqtt mqtt)
{
    switch (mqtt) {
    case ProbeMqtt_NotSet:      return "none set";
    case ProbeMqtt_Ok:          return "ok";
    case ProbeMqtt_Unreachable: return "unreachable";
    case ProbeMqtt_Tls:         return "TLS failed";
    case ProbeMqtt_Refused:     return "refused";
    case ProbeMqtt_Timeout:     return "timed out";
    case ProbeMqtt_Cancelled:   return "cancelled";
    default:                    return "not tried";
    }
}

static void servers_text(const ProbeNetResult *r, char *out, size_t cap)
{
    if (r->lantern == ProbeLantern_Found) snprintf(out, cap, "%u server%s", r->servers, r->servers == 1 ? "" : "s");
    else snprintf(out, cap, "%s", r->lantern == ProbeLantern_None ? "no server" : r->lantern == ProbeLantern_Failed ? "search failed" : "not searched");
}

void probe_net_verdict(const ProbeNetResult *r, char *out, size_t cap)
{
    if (r->no_network) {
        snprintf(out, cap, "no network");
        return;
    }
    char servers[24];
    servers_text(r, servers, sizeof(servers));
    // The result column is short: the words that matter first.
    static const char *const HTTPS[] = {"-", "ok", "DNS", "DNS?", "down", "cert", "late", "refused", "-", "failed"};
    static const char *const MQTT[] = {"-", "none", "ok", "down", "TLS", "refused", "late", "-"};
    snprintf(out, cap, "HTTPS %s, %s, MQTT %s", HTTPS[r->https], servers, MQTT[r->mqtt]);
}

void probe_net_line(const ProbeNetResult *r, char *out, size_t cap)
{
    if (r->no_network) {
        snprintf(out, cap, "the console had no network");
        return;
    }
    char servers[24], broker[48];
    servers_text(r, servers, sizeof(servers));
    if (r->mqtt == ProbeMqtt_Ok)
        snprintf(broker, sizeof(broker), "ok (MQTT %s%s)", r->mqtt_version == 5 ? "5.0" : "3.1.1", r->mqtt_tls ? ", TLS" : "");
    else snprintf(broker, sizeof(broker), "%s", probe_mqtt_name(r->mqtt));
    snprintf(out, cap, "HTTPS %s; Lantern: %s; broker: %s%s", probe_https_name(r->https), servers, broker,
             probe_net_blocked_elsewhere(r) ? "; console reports no Internet" : "");
}

bool probe_net_rate(unsigned kbps, char *out, size_t cap)
{
    if (!out || !cap) return false;
    out[0] = '\0';
    if (!kbps) return false;
    snprintf(out, cap, "%u.%u Mbit/s", kbps / 1000, kbps % 1000 / 100);
    return true;
}

bool probe_net_blocked_elsewhere(const ProbeNetResult *r) { return !r->system_online && r->https == ProbeHttps_Ok; }
