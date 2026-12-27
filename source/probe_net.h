// probe_net — the one place the probe speaks to the Internet: an HTTPS GET, for
// the update the person asked for or turned on, and for the network trial (T28)
// when it is ticked.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "probe_nettest.h"

// Called while the transfer runs; false stops it.
typedef bool (*ProbeNetTick)(void *ctx, uint64_t got, uint64_t total);

typedef struct {
    const char  *url;
    const char  *file;   // the body goes there, or into buf when NULL
    char        *buf;    // then a C string of at most cap - 1 bytes
    size_t       cap, len;
    uint64_t     max;    // a longer file is refused
    ProbeNetTick tick;
    void        *ctx;
} ProbeGet;

// The HTTP status, or 0 with `err` when there was no full answer.
long probe_net_get(ProbeGet *get, char *err, size_t errcap);

typedef struct {
    ProbeHttps outcome;        // of `page`: certificate and name checked, no redirect
    long       status;
    int        curl;           // libcurl's code, for the log
    unsigned   handshake_ms;
    uint64_t   bytes;          // of `asset`, fetched again and again on the same connection
    unsigned   ms, kbps;
} ProbeNetSpeed;

// Needs the socket service up. `tick` false stops it; it ends by itself.
void probe_net_measure(const char *page, const char *asset, ProbeNetTick tick, void *ctx, ProbeNetSpeed *out);
