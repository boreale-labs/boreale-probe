// boreale-hbicon, a console trial (docs/guide.md, "A HOME icon for the
// homebrew menu"). It builds one Switch 2 HOME icon that opens the homebrew
// menu, and writes it as a file of the SD card for SeedSwap to install and
// remove. It changes nothing on the console and downloads nothing: the loader
// is kaiHEN's, the signed part is a game's the user already has in SeedSwap.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <switch.h>

#include "pack.h"

#define ROOT     "sdmc:"
#define LOADER   ROOT "/kaihen/bin/game/main"
#define SEEDSWAP ROOT "/switch/seedswap"
#define OUT_NSP  SEEDSWAP "/nsp/boreale-hbicon.nsp"
#define LOG      ROOT "/config/boreale/hbicon.log"

extern const uint8_t hbicon_jpg[], hbicon_jpg_end[];

void hbicon_sha256(const void *data, size_t size, uint8_t out[32])
{
    sha256CalculateHash(out, data, size);
}

// fopen for writing, without world-writable permissions.
static FILE *fwd_create(const char *path, const char *mode)
{
    const int fd = open(path, O_WRONLY | O_CREAT | (*mode == 'a' ? O_APPEND : O_TRUNC), 0644);
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, mode);
    if (!f) close(fd);
    return f;
}

// A whole file of at most `max` bytes, to free; NULL otherwise.
static void *read_whole(const char *path, size_t max, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    void *data = NULL;
    if (!fseek(f, 0, SEEK_END)) {
        const long len = ftell(f);
        if (len > 0 && (size_t)len <= max && !fseek(f, 0, SEEK_SET) && (data = malloc(len))) {
            if (fread(data, 1, len, f) == (size_t)len) *size = len;
            else { free(data); data = NULL; }
        }
    }
    fclose(f);
    return data;
}

// The first Switch 2 game SeedSwap holds that the icon can borrow from.
static void *find_donor(size_t *size, char name[64])
{
    DIR *dir = opendir(SEEDSWAP "/hosts");
    if (!dir) return NULL;
    void *found = NULL;
    for (struct dirent *e; !found && (e = readdir(dir));) {
        char path[512];
        snprintf(path, sizeof(path), SEEDSWAP "/hosts/%s/main.npdm", e->d_name);
        void *npdm = read_whole(path, HBICON_NPDM_MAX, size);
        HbiconDonor donor;
        if (npdm && hbicon_npdm_read(npdm, *size, &donor) && hbicon_id(&donor)) {
            snprintf(name, 64, "%.63s", e->d_name);
            found = npdm;
        } else {
            free(npdm);
        }
    }
    closedir(dir);
    return found;
}

// Writes the file and reads it back.
static bool write_whole(const char *path, const uint8_t *data, size_t size)
{
    mkdir(SEEDSWAP "/nsp", 0777);
    FILE *f = fwd_create(path, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = !fclose(f) && ok;
    size_t back_size = 0;
    void *back = ok ? read_whole(path, size, &back_size) : NULL;
    ok = back && back_size == size && !memcmp(back, data, size);
    free(back);
    return ok;
}

static const char *build(void)
{
    static char said[256];
    HbiconInput in = { .name = "Homebrew (essai)", .author = "JigSawFr",
                       .icon = hbicon_jpg, .icon_size = (size_t)(hbicon_jpg_end - hbicon_jpg) };
    void *loader = read_whole(LOADER, 8 * 1024 * 1024, &in.loader_size);
    char host[64] = "";
    void *npdm = find_donor(&in.npdm_size, host);
    in.loader = loader;
    in.npdm = npdm;
    FwdBuf nsp = { 0 };
    uint64_t id = 0;
    if (!loader) snprintf(said, sizeof(said), "kaiHEN's loader is missing: %s", LOADER);
    else if (!npdm) snprintf(said, sizeof(said), "No Switch 2 game in SeedSwap (%s/hosts).", SEEDSWAP);
    else if (!hbicon_nsp(&in, &nsp, &id)) snprintf(said, sizeof(said), "The icon could not be built.");
    else if (!write_whole(OUT_NSP, nsp.data, nsp.size)) snprintf(said, sizeof(said), "The file did not read back.");
    else snprintf(said, sizeof(said), "Written (%016llx, game %s):\n %s", (unsigned long long)id, host, OUT_NSP);
    fwd_buf_free(&nsp);
    free(loader);
    free(npdm);
    FILE *log = fwd_create(LOG, "a");
    if (log) {
        fprintf(log, "%s\n", said);
        fclose(log);
    }
    return said;
}

int main(void)
{
    mkdir(ROOT "/config", 0777);
    mkdir(ROOT "/config/boreale", 0777);
    consoleInit(NULL);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    printf("\n Boreale: a HOME icon for the homebrew menu (console trial)\n\n"
           " A  write the icon's file for SeedSwap\n +  leave\n");
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        if (down & HidNpadButton_Plus) break;
        if (down & HidNpadButton_A) {
            const char *result = build();
            printf("\n %s\n", result);
        }
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
    return 0;
}
