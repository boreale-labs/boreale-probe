// probe_reads_nx — see probe_reads_nx.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <string.h>

#include "core/time_ops.h"
#include "probe_reads_nx.h"

Result probe_read_album(u64 *files)
{
    *files = 0;
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) return rc;
    rc = capsaGetAlbumFileCount(CapsAlbumStorage_Sd, files);
    capsaExit();
    return rc;
}

Result probe_read_saves(s32 *accounts, s64 *saves)
{
    *accounts = 0;
    *saves = 0;
    Result rc = accountInitialize(AccountServiceType_Application);
    if (R_FAILED(rc)) return rc;
    rc = accountGetUserCount(accounts);
    accountExit();
    if (R_FAILED(rc)) return rc;
    FsSaveDataInfoReader reader;
    rc = fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User);
    if (R_FAILED(rc)) return rc;
    static FsSaveDataInfo info[64];
    rc = fsSaveDataInfoReaderRead(&reader, info, 64, saves);
    memset(info, 0, sizeof(info));
    fsSaveDataInfoReaderClose(&reader);
    return rc;
}

Result probe_read_clock(bool *automatic)
{
    static TimeSnapshot s;
    time_clock_snapshot(&s);
    *automatic = s.automatic;
    return s.user_rc ? s.user_rc : s.network_rc;
}
