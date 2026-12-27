// probe_nettest — the pure half of the network trial (T28): what each step
// found, the words for it, and the reading of a Lantern server's reply. No
// libnx: the host tests feed it made-up results; probe_netcheck.c does the
// calls. Nothing here holds an address, a name or a credential: what is not
// kept cannot reach the report.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bl_link_conf.h"

#ifdef __cplusplus
extern "C" {
#endif

// The one host the trial contacts on the Internet, and what it fetches there.
#define PROBE_NET_PAGE  "https://boreale.dev/"
#define PROBE_NET_ASSET "https://boreale.dev/assets/social/en-US.jpg"
#define PROBE_NET_HOST  "boreale.dev"

typedef enum {
    ProbeHttps_NotTried = 0,
    ProbeHttps_Ok,            // answered, certificate and name checked
    ProbeHttps_DnsBlocked,    // the name is answered with 0.x or 127.x
    ProbeHttps_NoName,        // the name is not resolved
    ProbeHttps_NoConnect,
    ProbeHttps_Certificate,   // the certificate or the name was refused
    ProbeHttps_Timeout,
    ProbeHttps_Refused,       // a full answer that is not a success
    ProbeHttps_Cancelled,
    ProbeHttps_Failed,
} ProbeHttps;

typedef enum {
    ProbeLantern_NotTried = 0,
    ProbeLantern_Found,
    ProbeLantern_None,        // asked, nobody answered
    ProbeLantern_Failed,      // the question could not be sent
} ProbeLantern;

typedef enum {
    ProbeMqtt_NotTried = 0,
    ProbeMqtt_NotSet,         // no broker the apps would use
    ProbeMqtt_Ok,             // connected, then disconnected: nothing published
    ProbeMqtt_Unreachable,
    ProbeMqtt_Tls,
    ProbeMqtt_Refused,        // the broker did not accept the connection
    ProbeMqtt_Timeout,
    ProbeMqtt_Cancelled,
} ProbeMqtt;

typedef struct {
    bool         no_network;      // the console has no address: nothing was asked
    bool         system_online;   // what the console itself says of the Internet
    ProbeHttps   https;
    long         status;          // the HTTP status of Refused
    unsigned     kbps;            // download rate in kbit/s; 0 not measured
    ProbeLantern lantern;
    unsigned     servers;
    ProbeMqtt    mqtt;
    bool         mqtt_tls;
    unsigned     mqtt_version;    // 5 or 3 (3.1.1) once connected
} ProbeNetResult;

// An IPv4 address (host byte order) a DNS blocker answers with.
bool probe_net_blocked_ip(uint32_t ip);
// The uid of a Lantern server's reply to the discovery question (lantern-sdk,
// SPEC.md 4.1): false for anything else, a newer schema included.
bool probe_lantern_reply(const char *text, size_t len, char uid[37]);
// Whether the apps would connect to the broker of link.conf.
bool probe_broker_usable(const BlLinkConf *conf);

const char *probe_https_name(ProbeHttps https);   // "ok", "blocked by DNS"...
const char *probe_mqtt_name(ProbeMqtt mqtt);
// The result column: "HTTPS ok, 1 server, MQTT ok". No rate: two runs compare.
void probe_net_verdict(const ProbeNetResult *r, char *out, size_t cap);
// The report's "network=" line, without the key.
void probe_net_line(const ProbeNetResult *r, char *out, size_t cap);
// "12.4 Mbit/s"; false (and empty) when not measured.
bool probe_net_rate(unsigned kbps, char *out, size_t cap);
// The console says it has no Internet and our site answered all the same:
// expected where Nintendo's servers are blocked.
bool probe_net_blocked_elsewhere(const ProbeNetResult *r);

#ifdef __cplusplus
}
#endif
