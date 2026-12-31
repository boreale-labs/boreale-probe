// hbicon/pack: a Switch 2 HOME icon for the homebrew menu, built in memory as
// an NSP another tool installs (docs/guide.md, "A HOME icon for the homebrew
// menu"). Plain C, no service: the host tests build one and read it back.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FWD_NACP_SIZE   0x4000
#define FWD_NCA_HEADER  0xC00
#define HBICON_NPDM_MAX 0x4000

// A growing buffer.
typedef struct {
    uint8_t *data;
    size_t size, cap;
} FwdBuf;
void fwd_buf_free(FwdBuf *b);

typedef struct {
    const char *name;   // in the root folder, without its "/"
    const void *data;
    size_t      size;
} FwdFile;
bool fwd_romfs(const FwdFile *files, uint32_t count, FwdBuf *out, uint64_t *data_size);
bool fwd_pfs0(const FwdFile *files, uint32_t count, FwdBuf *out);

// What the NPDM of an installed Switch 2 game says: the icon borrows its
// signed part, so the icon's program ID stays in the range it allows.
typedef struct {
    uint32_t aci;               // where ACI0 starts
    uint64_t own_id;            // the game's
    uint64_t id_min, id_max;    // what its signature allows
} HbiconDonor;
// False when `npdm` is not a Switch 2 game's.
bool hbicon_npdm_read(const uint8_t *npdm, size_t size, HbiconDonor *out);
// The icon's program ID with this donor; 0 when its range holds none.
uint64_t hbicon_id(const HbiconDonor *d);

typedef struct {
    const void *loader;     // kaiHEN's own loader: it starts /hbmenu.nro
    size_t      loader_size;
    const void *npdm;       // the donor's main.npdm
    size_t      npdm_size;
    const void *icon;       // JPEG, 256 x 256
    size_t      icon_size;
    const char *name;       // the HOME menu's
    const char *author;
} HbiconInput;

// SHA-256, provided by the caller (main.c on the console, the host test).
void hbicon_sha256(const void *data, size_t size, uint8_t out[32]);

// The NSP into `out` (freed with fwd_buf_free); *id: its program ID, when set.
bool hbicon_nsp(const HbiconInput *in, FwdBuf *out, uint64_t *id);
