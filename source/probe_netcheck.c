// probe_netcheck — see probe_netcheck.h.  Console only (libnx sockets, libcurl,
// boreale-link's MQTT client).  No address, host name or credential is logged.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_netcheck.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <sys/socket.h>
#include <unistd.h>

#include "bl_net.h"
#include "bl_tls.h"
#include "mqtt_client.h"
#include "probe_net.h"

#define DNS_MS        8000
#define BROKER_MS     8000    // the connection, then the broker's answer
#define BROKER_ALL_MS 20000
#define STOP_MS       3000    // after the socket was shut
#define DISCOVERY_PORT 47115
#define DISCOVERY_MS  2000
#define SERVERS_MAX   16

// ---- a call that may block, on a thread of its own ----

static bool s_stuck;   // a thread never came back: the sockets are left up

typedef enum { Wait_Done, Wait_Timeout, Wait_Cancelled } Wait;

static Wait run_bounded(const ProbeNetHost *host, Thread *thread, ThreadFunc fn, void *arg, unsigned ms, void (*abort_fn)(void *))
{
    static u8 stack[0x10000] __attribute__((aligned(0x1000)));
    if (R_FAILED(threadCreate(thread, fn, arg, stack, sizeof(stack), 0x2C, -2))) return Wait_Timeout;
    if (R_FAILED(threadStart(thread))) {
        threadClose(thread);
        return Wait_Timeout;
    }
    const uint64_t t0 = bl_now_ms();
    Wait why = Wait_Done;
    while (R_FAILED(waitSingle(waiterForThread(thread), 100000000ULL))) {
        if (!host->keep_going()) why = Wait_Cancelled;
        else if (bl_now_ms() - t0 >= ms) why = Wait_Timeout;
        else continue;
        if (abort_fn) abort_fn(arg);
        if (R_FAILED(waitSingle(waiterForThread(thread), STOP_MS * 1000000ULL))) {
            s_stuck = true;
            return why;
        }
        break;
    }
    threadClose(thread);
    return why;
}

// ---- the name of our site ----

typedef struct {
    bool resolved, blocked;
} Dns;

static void dns_thread(void *arg)
{
    Dns *d = (Dns *)arg;
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *list = NULL;
    if (getaddrinfo(PROBE_NET_HOST, "443", &hints, &list) || !list) return;
    d->resolved = true;
    d->blocked  = probe_net_blocked_ip(ntohl(((const struct sockaddr_in *)(const void *)list->ai_addr)->sin_addr.s_addr));
    freeaddrinfo(list);
}

typedef struct {
    const ProbeNetHost *host;
} Tick;

static bool tick(void *ctx, uint64_t got, uint64_t total)
{
    (void)got;
    (void)total;
    return ((Tick *)ctx)->host->keep_going();
}

static void https_step(const ProbeNetHost *host, ProbeNetResult *r)
{
    static Thread thread;
    static Dns dns;
    memset(&dns, 0, sizeof(dns));
    const Wait w = run_bounded(host, &thread, dns_thread, &dns, DNS_MS, NULL);
    if (w == Wait_Cancelled) r->https = ProbeHttps_Cancelled;
    else if (w == Wait_Timeout || !dns.resolved) r->https = ProbeHttps_NoName;
    else if (dns.blocked) r->https = ProbeHttps_DnsBlocked;
    probe_log(host->log, "T28 name of our site: %s", w != Wait_Done ? "no answer in time" : !dns.resolved ? "not resolved" : dns.blocked ? "blocked" : "resolved");
    if (r->https != ProbeHttps_NotTried) return;

    Tick ctx = {host};
    ProbeNetSpeed s;
    probe_net_measure(PROBE_NET_PAGE, PROBE_NET_ASSET, tick, &ctx, &s);
    r->https = s.outcome;
    r->status = s.status;
    r->kbps = s.kbps;
    probe_log(host->log, "T28 HTTPS %s status=%ld curl=%d handshake_ms=%u", probe_https_name(s.outcome), s.status, s.curl, s.handshake_ms);
    probe_logl(host->log, ProbeLevel_Debug, "T28 rate: %llu bytes in %u ms", (unsigned long long)s.bytes, s.ms);
}

// ---- the Lantern question (lantern-sdk, SPEC.md 4.1) ----

static void lantern_step(const ProbeNetHost *host, uint32_t ip, uint32_t mask, ProbeNetResult *r)
{
    static const char ask[] = "{\"schema\":1,\"lantern\":\"discover\"}";
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    const int on = 1;
    if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) < 0) {
        r->lantern = ProbeLantern_Failed;
        if (fd >= 0) close(fd);
        return;
    }
    // Addresses in network order, as nifm gives them: everyone, and this network's own.
    const uint32_t to[2] = {INADDR_BROADCAST, ip | ~mask};
    static char seen[SERVERS_MAX][37];
    unsigned count = 0, sent = 0, asks = 0, others = 0;
    const uint64_t t0 = bl_now_ms();
    while (bl_now_ms() - t0 < DISCOVERY_MS && host->keep_going()) {
        if (asks < 2 && bl_now_ms() - t0 >= asks * (DISCOVERY_MS / 2)) {
            for (int i = 0; i < 2; i++) {
                struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(DISCOVERY_PORT)};
                a.sin_addr.s_addr = to[i];
                if (sendto(fd, ask, sizeof(ask) - 1, 0, (const struct sockaddr *)(const void *)&a, sizeof(a)) > 0) sent++;
            }
            asks++;
        }
        struct pollfd p = {.fd = fd, .events = POLLIN};
        if (poll(&p, 1, 100) <= 0) continue;
        char reply[1201], uid[37];
        const ssize_t n = recv(fd, reply, sizeof(reply), 0);
        if (n <= 0) continue;
        if (n > 1200 || !probe_lantern_reply(reply, (size_t)n, uid)) {
            others++;
            continue;
        }
        unsigned i = 0;
        while (i < count && strcmp(seen[i], uid)) i++;
        if (i == count && count < SERVERS_MAX) strcpy(seen[count++], uid);
    }
    close(fd);
    r->servers = count;
    r->lantern = count ? ProbeLantern_Found : sent ? ProbeLantern_None : ProbeLantern_Failed;
    if (!count && !host->keep_going()) r->lantern = ProbeLantern_NotTried;
    probe_log(host->log, "T28 Lantern question: %u sent, %u server(s) answered, %u other datagram(s)", sent, count, others);
}

// ---- the broker ----

typedef struct {
    BlLinkConf conf;
    BlTcp      tcp;
    BlTls      tls;
    BlIo       io;
    int      (*open)(void *, const char *, uint16_t, int, char *, size_t);
    char       client[20];
    bool       opened, tls_failed, connected;
    unsigned   version;
} Broker;

static Broker s_broker;

static int broker_open(void *ctx, const char *host, uint16_t port, int timeout_ms, char *err, size_t errcap)
{
    const int rc = s_broker.open(ctx, host, port, timeout_ms, err, errcap);
    if (rc < 0) s_broker.tls_failed = strstr(err, "TLS") || strstr(err, "certificate");   // bl_tls's words
    else s_broker.opened = true;
    return rc;
}

static void broker_thread(void *arg)
{
    Broker *b = (Broker *)arg;
    static uint8_t rx[512];
    static MqttClient client;
    uint8_t version = b->conf.mqtt_version == BlLinkMqtt_V311 ? MQTT_V311 : MQTT_V5;
    for (;;) {
        BlIo io = b->conf.tls ? bl_tls_io(&b->tls, b->conf.ca_file) : bl_tcp_io(&b->tcp);
        b->open = io.open;
        io.open = broker_open;
        mqtt_client_init(&client, io, rx, sizeof(rx), bl_now_ms, NULL, NULL);
        const MqttConnect opts = {
            .client_id = b->client,
            .username = b->conf.username[0] ? b->conf.username : NULL,
            .password = b->conf.username[0] && b->conf.password[0] ? b->conf.password : NULL,
            .keepalive_s = 10,
            .clean_session = true,
            .version = version,
        };
        b->connected = mqtt_client_connect(&client, b->conf.host, b->conf.port, &opts, BROKER_MS) == 0;
        b->version = client.version == MQTT_V5 ? 5 : 3;
        const bool older = !b->connected && client.version_refused && version == MQTT_V5 && b->conf.mqtt_version == BlLinkMqtt_Auto;
        mqtt_client_close(&client, b->connected);   // no publish, no subscription, no last will
        if (!older) return;
        version = MQTT_V311;
    }
}

static void broker_abort(void *arg)
{
    Broker *b = (Broker *)arg;
    const int fd = b->conf.tls ? b->tls.tcp.fd : b->tcp.fd;
    if (fd >= 0) shutdown(fd, SHUT_RDWR);
}

static void broker_step(const ProbeNetHost *host, const char *text, size_t len, ProbeNetResult *r)
{
    Broker *b = &s_broker;
    memset(b, 0, sizeof(*b));
    b->tcp.fd = b->tls.tcp.fd = -1;
    bl_link_conf_defaults(&b->conf);
    if (text) bl_link_conf_parse(&b->conf, text, len);
    if (!probe_broker_usable(&b->conf)) {
        r->mqtt = ProbeMqtt_NotSet;
        probe_log(host->log, "T28 broker: none set in link.conf, nothing tried");
        return;
    }
    uint32_t id = 0;
    randomGet(&id, sizeof(id));   // not the console's id: it must not take the agent's place
    snprintf(b->client, sizeof(b->client), "bprobe%08x", (unsigned)id);
    r->mqtt_tls = b->conf.tls;
    probe_log(host->log, "T28 broker: connecting (TLS %s, user %s)", b->conf.tls ? "on" : "off", b->conf.username[0] ? "set" : "none");
    static Thread thread;
    const Wait w = run_bounded(host, &thread, broker_thread, b, BROKER_ALL_MS, broker_abort);
    if (w == Wait_Cancelled) r->mqtt = ProbeMqtt_Cancelled;
    else if (w == Wait_Timeout) r->mqtt = ProbeMqtt_Timeout;
    else r->mqtt = b->connected ? ProbeMqtt_Ok : b->tls_failed ? ProbeMqtt_Tls : b->opened ? ProbeMqtt_Refused : ProbeMqtt_Unreachable;
    r->mqtt_version = b->version;
    if (!s_stuck) memset(&b->conf, 0, sizeof(b->conf));   // the password with it
    probe_log(host->log, "T28 broker: %s", probe_mqtt_name(r->mqtt));
}

// ---- the trial ----

static bool start_step(const ProbeNetHost *host, const char *name)
{
    if (s_stuck || !host->keep_going() || !host->may_run(name)) return false;
    host->step(name);
    return true;
}

void probe_netcheck_run(const ProbeNetHost *host, const char *conf, size_t len, ProbeNetResult *out)
{
    memset(out, 0, sizeof(*out));
    u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
    const bool nifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    if (nifm) {
        NifmInternetConnectionType type;
        u32 strength = 0;
        NifmInternetConnectionStatus status;
        const Result rc = nifmGetInternetConnectionStatus(&type, &strength, &status);
        out->system_online = R_SUCCEEDED(rc) && status == NifmInternetConnectionStatus_Connected;
        if (R_FAILED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2))) ip = 0;
        nifmExit();
    }
    probe_log(host->log, "T28 console: network %s, says Internet %s", ip ? "up" : "none", out->system_online ? "reachable" : "not reachable");
    if (!ip) {
        out->no_network = true;
        return;
    }
    if (s_stuck || R_FAILED(socketInitializeDefault())) {
        probe_logl(host->log, ProbeLevel_Warning, "T28 no socket service");
        return;
    }
    if (start_step(host, "https")) https_step(host, out);
    if (start_step(host, "lantern")) lantern_step(host, ip, mask, out);
    if (start_step(host, "broker")) broker_step(host, conf, len, out);
    if (!s_stuck) socketExit();
}
