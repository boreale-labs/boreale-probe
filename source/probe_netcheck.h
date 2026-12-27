// probe_netcheck — the console half of the network trial (T28): HTTPS to one of
// our sites, the Lantern question on the local network, a connection to the
// broker of link.conf with nothing published. Each step ends by itself and B
// stops it.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include "probe_nettest.h"
#include "probe_text.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    ProbeLog *log;
    bool (*may_run)(const char *step);    // false: it did not come back last run
    void (*step)(const char *step);       // written to the SD before the step
    bool (*keep_going)(void);             // false: B, or the program is closing
} ProbeNetHost;

// `conf`: link.conf's text, NULL when the card has none.
void probe_netcheck_run(const ProbeNetHost *host, const char *conf, size_t len, ProbeNetResult *out);

#ifdef __cplusplus
}
#endif
