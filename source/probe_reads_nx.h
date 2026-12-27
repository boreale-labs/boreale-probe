// probe_reads_nx — T30's reads, for the two .nro and the plugin: how many, never
// which. No file, account or save is named or opened.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <switch.h>

// The files of the SD card's album (caps:a).
Result probe_read_album(u64 *files);
// The accounts (acc:u0) and the first saves of the user's storage (fsp-srv), 64 at most.
Result probe_read_saves(s32 *accounts, s64 *saves);
// The clocks, by time:s or time:u: 0 when the user clock and the network clock read.
Result probe_read_clock(bool *automatic);
