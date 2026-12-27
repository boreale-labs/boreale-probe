// probe_net — the one place the probe speaks to the Internet: an HTTPS GET, only
// for the update the person asked for or turned on.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
