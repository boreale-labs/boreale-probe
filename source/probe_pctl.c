// probe_pctl — see probe_pctl.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_pctl.h"

#include <stdio.h>

#define V(major) PROBE_HOS(major, 0, 0)

const ProbePctlCmd PROBE_PCTL_CMDS[] = {
    {"1006",   1006,   "IsRestrictionTemporaryUnlocked",             0,     0,                  ProbePctl_Out,       1,    0},
    {"1010",   1010,   "IsRestrictedSystemSettingsEntered",          0,     0,                  ProbePctl_Out,       1,    0},
    {"1012",   1012,   "GetRestrictedFeatures",                      0,     0,                  ProbePctl_Out,       4,    0},
    {"1018",   1018,   "IsFreeCommunicationAvailable",               V(10), 0,                  ProbePctl_Out,       0,    0},
    {"1023",   1023,   "GetRestrictedFeatureFlagSet",                V(23), 0,                  ProbePctl_Out,       8,    0},
    {"1031",   1031,   "IsRestrictionEnabled",                       0,     0,                  ProbePctl_Out,       1,    0},
    {"1032",   1032,   "GetSafetyLevel",                             0,     0,                  ProbePctl_Out,       4,    0},
    {"1034.2", 1034,   "GetSafetyLevelSettings(young child)",        0,     0,                  ProbePctl_InU32,     3,    2},
    {"1034.3", 1034,   "GetSafetyLevelSettings(child)",              0,     0,                  ProbePctl_InU32,     3,    3},
    {"1034.4", 1034,   "GetSafetyLevelSettings(teen)",               0,     0,                  ProbePctl_InU32,     3,    4},
    {"1035",   1035,   "GetCurrentSettings",                         0,     0,                  ProbePctl_Out,       3,    0},
    {"1037",   1037,   "GetDefaultRatingOrganization",               0,     0,                  ProbePctl_Out,       4,    0},
    {"1039",   1039,   "GetFreeCommunicationApplicationListCount",   0,     0,                  ProbePctl_Out,       4,    0},
    {"1044",   1044,   "GetFreeCommunicationApplicationList",        0,     0,                  ProbePctl_List,      0,    0},
    {"1062",   1062,   "GetStereoVisionRestriction",                 V(4),  0,                  ProbePctl_Out,       1,    0},
    {"1065",   1065,   "IsStereoVisionPermitted",                    V(5),  0,                  ProbePctl_Out,       1,    0},
    {"1206",   1206,   "GetPinCodeLength",                           0,     0,                  ProbePctl_PinLength, 0,    0},
    {"1403",   1403,   "IsPairingActive",                            0,     0,                  ProbePctl_Out,       1,    0},
    {"1406",   1406,   "GetSettingsLastUpdated",                     0,     0,                  ProbePctl_Out,       8,    0},
    {"1426",   1426,   "GetPostEventInterval(old)",                  V(11), PROBE_HOS(19, 0, 1), ProbePctl_Out,      8,    0},
    {"1453",   1453,   "IsPlayTimerEnabled",                         0,     0,                  ProbePctl_Out,       1,    0},
    {"1454",   1454,   "GetPlayTimerRemainingTime",                  0,     0,                  ProbePctl_Out,       8,    0},
    {"1455",   1455,   "IsRestrictedByPlayTimer",                    0,     0,                  ProbePctl_Out,       1,    0},
    {"1456",   1456,   "GetPlayTimerSettingsOld",                    0,     PROBE_HOS(20, 5, 0), ProbePctl_Out,      0x34, 0},
    {"1458",   1458,   "IsPlayTimerAlarmDisabled",                   V(4),  0,                  ProbePctl_Out,       1,    0},
    {"1459",   1459,   "GetPlayTimerRemainingTimeDisplayInfo",       V(20), 0,                  ProbePctl_Out,       0x20, 0},
    {"1460",   1460,   "GetWatcherStatusDisplayInfo",                V(23), 0,                  ProbePctl_InU8,      0x18, 0},
    {"1603",   1603,   "IsAllFeaturesDisabled",                      0,     0,                  ProbePctl_Out,       1,    0},
    {"1903",   1903,   "GetExemptApplicationListCountForDebug",      V(5),  0,                  ProbePctl_Out,       4,    0},
    {"1904",   1904,   "GetExemptApplicationListForDebug",           V(5),  0,                  ProbePctl_List,      0,    0},
    {"1952",   1952,   "GetPlayTimerSpentTimeForTest",               0,     0,                  ProbePctl_Out,       8,    0},
    {"1954",   1954,   "IsBedtimeAlarmEnabled",                      V(18), 0,                  ProbePctl_Out,       1,    0},
    {"1955",   1955,   "GetBedtimeAlarmTime",                        V(18), 0,                  ProbePctl_Out,       8,    0},
    {"1956",   1956,   "GetBedtimeAlarmTimeHour",                    V(18), 0,                  ProbePctl_Out,       1,    0},
    {"1957",   1957,   "GetBedtimeAlarmTimeMinute",                  V(18), 0,                  ProbePctl_Out,       1,    0},
    {"1958",   1958,   "GetBedtimeAlarmResetTimeHour",               V(20), 0,                  ProbePctl_Out,       1,    0},
    {"1959",   1959,   "GetBedtimeAlarmResetTimeMinute",             V(20), 0,                  ProbePctl_Out,       1,    0},
    {"1960",   1960,   "GetExtraPlayingTimeForDebug",                V(20), 0,                  ProbePctl_Out,       8,    0},
    {"9404",   9404,   "GetPostEventInterval",                       V(20), 0,                  ProbePctl_Out,       8,    0},
    {"145601", 145601, "GetPlayTimerSettings",                       V(18), 0,                  ProbePctl_Out,       0x44, 0},
};
const size_t PROBE_PCTL_COUNT = sizeof(PROBE_PCTL_CMDS) / sizeof(PROBE_PCTL_CMDS[0]);

bool probe_pctl_outside(const ProbePctlCmd *cmd, uint32_t hos)
{
    hos &= 0xFFFFFFu;   // bit 31 is libnx's mark of Atmosphère
    return (cmd->since && hos < cmd->since) || (cmd->until && hos > cmd->until);
}

// "[18.0.0+]", "[11.0.0-19.0.1]", "" for every firmware.
static void versions(char *out, size_t cap, const ProbePctlCmd *c)
{
    const uint32_t a = c->since ? c->since : PROBE_HOS(1, 0, 0), b = c->until;
    if (!c->since && !b) out[0] = '\0';
    else if (!b) snprintf(out, cap, " [%u.%u.%u+]", (unsigned)(a >> 16), (unsigned)(a >> 8 & 0xFF), (unsigned)(a & 0xFF));
    else snprintf(out, cap, " [%u.%u.%u-%u.%u.%u]", (unsigned)(a >> 16), (unsigned)(a >> 8 & 0xFF), (unsigned)(a & 0xFF),
                  (unsigned)(b >> 16), (unsigned)(b >> 8 & 0xFF), (unsigned)(b & 0xFF));
}

void probe_pctl_line(char *out, size_t cap, const ProbePctlCmd *cmd, const ProbePctlReply *reply, uint32_t hos)
{
    char when[40], what[32];
    versions(when, sizeof(when), cmd);
    if (reply->rc) what[0] = '\0';
    else if (cmd->kind == ProbePctl_PinLength) snprintf(what, sizeof(what), " %s", reply->count ? "set" : "none");
    else if (cmd->kind == ProbePctl_List) snprintf(what, sizeof(what), " count=%u", (unsigned)reply->count);
    else snprintf(what, sizeof(what), " %u bytes", (unsigned)cmd->size);
    snprintf(out, cap, "%s %s%s rc=0x%08X%s%s", cmd->step, cmd->name, when, (unsigned)reply->rc, what,
             probe_pctl_outside(cmd, hos) ? ", outside its versions" : "");
}

size_t probe_pctl_hex(char *out, size_t cap, const ProbePctlCmd *cmd, const ProbePctlReply *reply, size_t from)
{
    if (cap) out[0] = '\0';
    // The PIN length and the lists hold no bytes to show.
    if (reply->rc || cmd->kind == ProbePctl_PinLength || cmd->kind == ProbePctl_List) return 0;
    size_t n = 0, len = 0;
    for (size_t i = from; i < cmd->size && i < PROBE_PCTL_OUT_MAX && n < 16 && len + 4 <= cap; i++, n++)
        len += (size_t)snprintf(out + len, cap - len, "%s%02X", n ? " " : "", reply->data[i]);
    return n;
}
