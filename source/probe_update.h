// probe_update — the probe's own update, the way PlayGuard and Pulka do it:
// ask the latest release what it holds, download this build's .nro, check its
// size and SHA-256, put it in place of the running one. This half is pure C
// (host-tested); the requests are probe_net.c's.
//
// The release publishes boreale-probe.json (dist.sh, schema 1):
//   {"schema": 1, "version": "0.1.0", "files": [
//     {"platform": "switch", "name": "boreale-probe.nro", "size": 1, "sha256": "…"}, …]}
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PROBE_MANIFEST_SCHEMA 1
#define PROBE_RELEASES_URL    "https://github.com/boreale-labs/boreale-probe/releases"
// GitHub answers 404 here while no release is published.
#define PROBE_MANIFEST_URL    PROBE_RELEASES_URL "/latest/download/boreale-probe.json"
#define PROBE_NRO_MAX         (32u * 1024u * 1024u)

typedef struct {
    char     version[24];   // "0.1.0"
    char     name[40];      // this build's file in the release
    uint64_t size;
    char     sha256[65];
} ProbeManifest;

// The entry of `platform` ("switch" or "switch2"). False when the text is not a
// manifest, its schema is newer, the version or the digest is malformed, or the
// file is not the one this build is published as.
bool probe_manifest_parse(ProbeManifest *out, const char *json, size_t len, const char *platform);

// <0, 0 or >0, as boreale-kit's compare_versions: "1.2.0-dev" sorts before
// "1.2.0", a text that is not a version before any version.
int probe_version_compare(const char *a, const char *b);

// <releases>/download/v<version>/<name>: the files of that very release.
bool probe_update_url(const ProbeManifest *m, char *out, size_t cap);

typedef struct {
    uint32_t h[8];
    uint8_t  buf[64];
    size_t   used;
    uint64_t total;
} ProbeSha256;

void probe_sha256_init(ProbeSha256 *s);
void probe_sha256_update(ProbeSha256 *s, const void *data, size_t len);
void probe_sha256_hex(ProbeSha256 *s, char out[65]);

// The downloaded file is the manifest's: size, digest, an NRO. NULL when it
// is, else what is wrong.
const char *probe_update_check_file(const char *path, const ProbeManifest *m);

// `fresh` takes the place of `self`. On failure `self` is as it was.
bool probe_update_install(const char *fresh, const char *self);

// Check for updates every day: at most once a day ("YYYY-MM-DD"), and only when
// the person turned it on.
bool probe_update_due(bool daily, const char *checked, const char *today);

// What the last look at the releases found, and the words for it.
typedef enum { ProbeCheck_Unknown, ProbeCheck_Newer, ProbeCheck_Latest, ProbeCheck_None, ProbeCheck_Failed } ProbeCheck;

// From what is remembered alone: Newer, or Unknown.
ProbeCheck probe_update_known(const char *version, const char *latest);
void       probe_update_body(char *out, size_t cap, ProbeCheck check, const char *version, const char *latest, const char *err);

#ifdef __cplusplus
}
#endif
