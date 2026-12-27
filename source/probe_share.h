// probe_share — the report as QR codes, to take it off the console with a
// phone's camera: a short plain text made from a saved report (the console and
// its firmware, what the apps could do, the result codes), cut into as many
// codes as it needs. Only fields the probe knows go in: no free text of a
// trial (play time, games), nothing of kaiHEN's system.json, no name and no
// address. No libnx: the host tests draw the codes and read them back.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "probe_compare.h"
#include "third_party/qrcodegen.h"

#ifdef __cplusplus
extern "C" {
#endif

// Version 20 (97 modules) still draws at 5 pixels a module on a 720p screen; at
// medium correction it holds 666 bytes.
#define PROBE_SHARE_QR_VERSION 20
#define PROBE_SHARE_PAGE_MAX   640   // bytes of one code's text
#define PROBE_SHARE_PAGES      8
#define PROBE_SHARE_QR_LEN     qrcodegen_BUFFER_LEN_FOR_VERSION(PROBE_SHARE_QR_VERSION)

typedef struct {
    char   page[PROBE_SHARE_PAGES][PROBE_SHARE_PAGE_MAX + 1];
    size_t count;   // 0: no code to show
    bool   cut;     // more than PROBE_SHARE_PAGES codes' worth: the end is left out
} ProbeShare;

// `report` parsed as Ok; anything else gives no page. With two pages or more,
// each starts with a line saying which it is.
void probe_share_build(ProbeShare *out, const ProbeParsed *report);
// The code of one page into `qr`; false when the text does not fit.
bool probe_share_encode(const char *text, uint8_t qr[PROBE_SHARE_QR_LEN]);

#ifdef __cplusplus
}
#endif
