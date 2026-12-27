// probe_update — see probe_update.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_update.h"

#include <stdio.h>
#include <string.h>

// ---- just enough JSON for the manifest ----

typedef struct {
    const char *p, *end;
    bool        ok;
} Json;

static void space(Json *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t')) j->p++;
}

static bool eat(Json *j, char c)
{
    space(j);
    if (!j->ok || j->p >= j->end || *j->p != c) return false;
    j->p++;
    return true;
}

// A string into `out`; one with an escape or too long for it reads as "".
static bool string(Json *j, char *out, size_t cap)
{
    if (!eat(j, '"')) return j->ok = false;
    size_t n = 0;
    bool fits = true;
    while (j->p < j->end && *j->p != '"') {
        if (*j->p == '\\') {
            fits = false;
            j->p++;
            if (j->p >= j->end) break;
        } else if (cap && n + 1 < cap) {
            out[n++] = *j->p;
        } else {
            fits = false;
        }
        j->p++;
    }
    if (j->p >= j->end) return j->ok = false;
    j->p++;
    if (cap) out[fits ? n : 0] = '\0';
    return true;
}

static uint64_t number(Json *j)
{
    space(j);
    uint64_t v = 0;
    bool any = false;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9' && v < (uint64_t)1 << 50) {
        v = v * 10 + (uint64_t)(*j->p++ - '0');
        any = true;
    }
    if (!any) j->ok = false;
    return v;
}

static void skip(Json *j, int depth)
{
    space(j);
    if (!j->ok || j->p >= j->end || depth > 8) {
        j->ok = false;
        return;
    }
    const char c = *j->p;
    if (c == '"') {
        string(j, NULL, 0);
    } else if (c == '{' || c == '[') {
        const char close = c == '{' ? '}' : ']';
        j->p++;
        if (eat(j, close)) return;
        do {
            if (c == '{') {
                string(j, NULL, 0);
                if (!eat(j, ':')) j->ok = false;
            }
            skip(j, depth + 1);
        } while (j->ok && eat(j, ','));
        if (!eat(j, close)) j->ok = false;
    } else {
        while (j->p < j->end && !strchr(",}] \n\r\t", *j->p)) j->p++;
    }
}

// The next "key": of the object being walked; false at its end.
static bool member(Json *j, bool *first, char *key, size_t cap)
{
    if (eat(j, '}')) return false;
    if (!*first && !eat(j, ',')) return j->ok = false;
    *first = false;
    if (!string(j, key, cap)) return false;
    if (!eat(j, ':')) return j->ok = false;
    return true;
}

static const char *file_of(const char *platform)
{
    if (platform && !strcmp(platform, "switch")) return "boreale-probe.nro";
    if (platform && !strcmp(platform, "switch2")) return "boreale-probe-switch2.nro";
    return NULL;
}

// The files array: the entry of `platform` into `out`.
static void files(Json *j, ProbeManifest *out, const char *platform, bool *found)
{
    if (!eat(j, '[')) {
        j->ok = false;
        return;
    }
    if (eat(j, ']')) return;
    do {
        ProbeManifest e = {0};
        char os[16] = "", key[16];
        bool first = true;
        if (!eat(j, '{')) {
            j->ok = false;
            return;
        }
        while (j->ok && member(j, &first, key, sizeof(key))) {
            if (!strcmp(key, "platform")) string(j, os, sizeof(os));
            else if (!strcmp(key, "name")) string(j, e.name, sizeof(e.name));
            else if (!strcmp(key, "sha256")) string(j, e.sha256, sizeof(e.sha256));
            else if (!strcmp(key, "size")) e.size = number(j);
            else skip(j, 0);
        }
        if (j->ok && !strcmp(os, platform)) {
            memcpy(out->name, e.name, sizeof(out->name));
            memcpy(out->sha256, e.sha256, sizeof(out->sha256));
            out->size = e.size;
            *found = true;
        }
    } while (j->ok && eat(j, ','));
    if (!eat(j, ']')) j->ok = false;
}

static bool version_parts(const char *text, unsigned v[3], bool *suffixed)
{
    const char *p = text ? text : "";
    if (*p == 'v' || *p == 'V') p++;
    for (int i = 0; i < 3; i++) {
        if (i && *p++ != '.') return false;
        if (*p < '0' || *p > '9') return false;
        unsigned long n = 0;
        while (*p >= '0' && *p <= '9') {
            n = n * 10 + (unsigned long)(*p++ - '0');
            if (n > 0xFFFF) return false;
        }
        v[i] = (unsigned)n;
    }
    if (*p && *p != '-' && *p != '+') return false;
    *suffixed = *p != '\0';
    return true;
}

bool probe_manifest_parse(ProbeManifest *out, const char *json, size_t len, const char *platform)
{
    memset(out, 0, sizeof(*out));
    const char *want = file_of(platform);
    if (!json || !want) return false;
    Json j = {json, json + len, true};
    if (!eat(&j, '{')) return false;
    uint64_t schema = PROBE_MANIFEST_SCHEMA;   // a missing one is 1
    bool found = false, first = true;
    char key[16];
    while (j.ok && member(&j, &first, key, sizeof(key))) {
        if (!strcmp(key, "schema")) schema = number(&j);
        else if (!strcmp(key, "version")) string(&j, out->version, sizeof(out->version));
        else if (!strcmp(key, "files")) files(&j, out, platform, &found);
        else skip(&j, 0);
    }
    unsigned v[3];
    bool suffixed = false;
    // The version goes into an address: digits and dots only.
    return j.ok && found && schema <= PROBE_MANIFEST_SCHEMA && version_parts(out->version, v, &suffixed) && !suffixed &&
           out->version[0] != 'v' && out->version[0] != 'V' && !strcmp(out->name, want) && out->size > 0 &&
           out->size <= PROBE_NRO_MAX && strlen(out->sha256) == 64 && strspn(out->sha256, "0123456789abcdef") == 64;
}

int probe_version_compare(const char *a, const char *b)
{
    unsigned va[3], vb[3];
    bool sa = false, sb = false;
    const bool oka = version_parts(a, va, &sa), okb = version_parts(b, vb, &sb);
    if (!oka || !okb) return (int)oka - (int)okb;
    for (int i = 0; i < 3; i++)
        if (va[i] != vb[i]) return va[i] < vb[i] ? -1 : 1;
    return (int)sb - (int)sa;
}

bool probe_update_url(const ProbeManifest *m, char *out, size_t cap)
{
    const int n = snprintf(out, cap, PROBE_RELEASES_URL "/download/v%s/%s", m->version, m->name);
    return n > 0 && (size_t)n < cap;
}

// ---- SHA-256 (FIPS 180-4) ----

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }

static void block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] +
               (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, h, sizeof(v));
    for (int i = 0; i < 64; i++) {
        const uint32_t t1 = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        const uint32_t t2 = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
}

void probe_sha256_init(ProbeSha256 *s)
{
    static const uint32_t H0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memset(s, 0, sizeof(*s));
    memcpy(s->h, H0, sizeof(H0));
}

void probe_sha256_update(ProbeSha256 *s, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    s->total += len;
    while (len) {
        size_t n = sizeof(s->buf) - s->used;
        if (n > len) n = len;
        memcpy(s->buf + s->used, p, n);
        s->used += n;
        p += n;
        len -= n;
        if (s->used == sizeof(s->buf)) {
            block(s->h, s->buf);
            s->used = 0;
        }
    }
}

void probe_sha256_hex(ProbeSha256 *s, char out[65])
{
    const uint64_t bits = s->total * 8;
    const uint8_t one = 0x80, zero = 0;
    probe_sha256_update(s, &one, 1);
    while (s->used != 56) probe_sha256_update(s, &zero, 1);
    uint8_t length[8];
    for (int i = 0; i < 8; i++) length[i] = (uint8_t)(bits >> (56 - 8 * i));
    probe_sha256_update(s, length, sizeof(length));
    for (int i = 0; i < 8; i++) snprintf(out + 8 * i, 9, "%08x", (unsigned)s->h[i]);
}

// ---- the files ----

const char *probe_update_check_file(const char *path, const ProbeManifest *m)
{
    FILE *f = fopen(path, "rb");
    if (!f) return "the download could not be read back";
    ProbeSha256 s;
    probe_sha256_init(&s);
    static uint8_t chunk[16 * 1024];
    uint8_t magic[20] = {0};
    uint64_t size = 0;
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        if (size == 0 && n >= sizeof(magic)) memcpy(magic, chunk, sizeof(magic));
        probe_sha256_update(&s, chunk, n);
        size += n;
    }
    const bool failed = ferror(f) != 0;
    fclose(f);
    char hex[65];
    probe_sha256_hex(&s, hex);
    if (failed) return "the download could not be read back";
    if (size != m->size) return "the download does not have the release's size";
    if (strcmp(hex, m->sha256) != 0) return "the download does not match its checksum";
    if (memcmp(magic + 16, "NRO0", 4) != 0) return "the download is not an NRO";
    return NULL;
}

bool probe_update_install(const char *fresh, const char *self)
{
    char old[300];
    if ((size_t)snprintf(old, sizeof(old), "%s.old", self) >= sizeof(old)) return false;
    FILE *f = fopen(fresh, "rb");
    if (!f) return false;
    fclose(f);
    // The SD card's rename does not overwrite: the running file steps aside first.
    remove(old);
    if (rename(self, old) != 0) return false;
    if (rename(fresh, self) != 0) {
        rename(old, self);
        return false;
    }
    remove(old);
    return true;
}

bool probe_update_due(bool daily, const char *checked, const char *today)
{
    return daily && today && (!checked || strcmp(checked, today) != 0);
}

// ---- the words ----

ProbeCheck probe_update_known(const char *version, const char *latest)
{
    return latest && latest[0] && probe_version_compare(latest, version) > 0 ? ProbeCheck_Newer : ProbeCheck_Unknown;
}

void probe_update_body(char *out, size_t cap, ProbeCheck check, const char *version, const char *latest, const char *err)
{
    switch (check) {
    case ProbeCheck_Newer:  snprintf(out, cap, "Boreale probe %s is available. You have Boreale probe %s.", latest, version); break;
    case ProbeCheck_Latest: snprintf(out, cap, "Boreale probe %s is the latest version.", version); break;
    case ProbeCheck_None:   snprintf(out, cap, "No Boreale probe release is published yet: %s is a development build.", version); break;
    case ProbeCheck_Failed: snprintf(out, cap, "Could not check for updates (%s).", err ? err : "unknown error"); break;
    default:                snprintf(out, cap, "You have Boreale probe %s.", version); break;
    }
}
