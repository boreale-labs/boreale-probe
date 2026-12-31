// hbgate — see hbgate.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "hbgate.h"

#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHUNK 0x4000

static const char *const MARK = HBGATE_MARK;

static void join(char *out, size_t size, const char *root, const char *path)
{
    snprintf(out, size, "%s%s", root, path);
}

// Whether the file holds the mark, a chunk at a time, with the end of the one
// before kept so a mark across two is seen.
static bool holds_mark(FILE *f)
{
    static unsigned char buf[CHUNK + 64];
    const size_t n = strlen(MARK);
    size_t kept = 0, got;
    rewind(f);
    while ((got = fread(buf + kept, 1, CHUNK, f)) > 0) {
        const size_t len = kept + got;
        for (size_t i = 0; i + n <= len; i++)
            if (buf[i] == (unsigned char)MARK[0] && !memcmp(buf + i, MARK, n)) return true;
        kept = len < n - 1 ? len : n - 1;
        memmove(buf, buf + len - kept, kept);
    }
    return false;
}

FILE *hbgate_create(const char *path, int append) {
    const int fd = open(path, O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC), 0644);
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, append ? "ab" : "wb");
    if (!f) close(fd);
    return f;
}

HbgateFile hbgate_kind(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return HbgateFile_Absent;
    unsigned char head[0x14];
    HbgateFile kind = HbgateFile_Other;
    if (fread(head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head + 0x10, "NRO0", 4))
        kind = holds_mark(f) ? HbgateFile_Gate : HbgateFile_Nro;
    fclose(f);
    return kind;
}

static bool same_bytes(const char *a, const char *b)
{
    static unsigned char x[CHUNK], y[CHUNK];
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    bool same = f && g;
    while (same) {
        const size_t n = fread(x, 1, sizeof(x), f), m = fread(y, 1, sizeof(y), g);
        same = n == m && !memcmp(x, y, n) && !ferror(f) && !ferror(g);
        if (n < sizeof(x)) break;
    }
    if (f) fclose(f);
    if (g) fclose(g);
    return same;
}

// `from` written at `to` through "<to>.new", which is read back before it
// takes the name. The card's rename does not replace a file: `to` goes first.
static bool copy_checked(const char *from, const char *to)
{
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.new", to);
    static unsigned char buf[CHUNK];
    FILE *in = fopen(from, "rb");
    if (!in) return false;
    remove(tmp);
    FILE *out = hbgate_create(tmp, 0);
    bool ok = out != NULL;
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0) ok = fwrite(buf, 1, n, out) == n;
    ok = ok && !ferror(in);
    fclose(in);
    if (out && fclose(out) != 0) ok = false;
    if (!ok || !same_bytes(from, tmp)) {
        remove(tmp);
        return false;
    }
    remove(to);
    return rename(tmp, to) == 0;
}

static void make_dirs(const char *root)
{
    static const char *const DIRS[] = { "/config", "/config/boreale", HBGATE_DIR };
    char path[512];
    for (size_t i = 0; i < sizeof(DIRS) / sizeof(DIRS[0]); i++) {
        join(path, sizeof(path), root, DIRS[i]);
        mkdir(path, 0777);
    }
}

HbgateResult hbgate_install(const char *root, const char *self)
{
    char menu[512], kept[512];
    join(menu, sizeof(menu), root, HBGATE_MENU);
    join(kept, sizeof(kept), root, HBGATE_KEPT);
    if (hbgate_kind(self) != HbgateFile_Gate) return Hbgate_NotAGate;
    const HbgateFile now = hbgate_kind(menu);
    make_dirs(root);
    if (now == HbgateFile_Nro) {
        if (!copy_checked(menu, kept)) return Hbgate_CopyFailed;
    } else if (hbgate_kind(kept) != HbgateFile_Nro) {
        // Nothing to hand over to: the gate would lock the menu out.
        return Hbgate_NoMenu;
    } else if (now == HbgateFile_Other) {
        return Hbgate_Untouched;
    }
    if (copy_checked(self, menu)) return Hbgate_Ok;
    // The menu back in its place, rather than none at all.
    if (hbgate_kind(menu) == HbgateFile_Absent) copy_checked(kept, menu);
    return Hbgate_CopyFailed;
}

HbgateResult hbgate_remove(const char *root)
{
    char menu[512], kept[512];
    join(menu, sizeof(menu), root, HBGATE_MENU);
    join(kept, sizeof(kept), root, HBGATE_KEPT);
    const HbgateFile now = hbgate_kind(menu);
    if (now == HbgateFile_Nro || now == HbgateFile_Other) return Hbgate_Untouched;
    if (hbgate_kind(kept) != HbgateFile_Nro) return Hbgate_NoMenu;
    return copy_checked(kept, menu) ? Hbgate_Ok : Hbgate_Failed;
}

HbgatePass hbgate_session_check(const char *root, const uint64_t token[2], uint64_t tick_ms)
{
    char path[512];
    join(path, sizeof(path), root, HBGATE_SESSION);
    FILE *f = fopen(path, "rb");
    if (!f) return HbgatePass_Ask;
    uint64_t a = 0, b = 0, then = 0;
    const int n = fscanf(f, "%" SCNx64 " %" SCNx64 " %" SCNu64, &a, &b, &then);
    fclose(f);
    if (n != 3 || a != token[0] || b != token[1] || tick_ms < then) return HbgatePass_Ask;
    return tick_ms - then < HBGATE_BOUNCE_MS ? HbgatePass_Stop : HbgatePass_Menu;
}

bool hbgate_session_keep(const char *root, const uint64_t token[2], uint64_t tick_ms)
{
    char path[512];
    make_dirs(root);
    join(path, sizeof(path), root, HBGATE_SESSION);
    FILE *f = hbgate_create(path, 0);
    if (!f) return false;
    const bool ok = fprintf(f, "%" PRIx64 " %" PRIx64 " %" PRIu64 "\n", token[0], token[1], tick_ms) > 0;
    return fclose(f) == 0 && ok;
}
