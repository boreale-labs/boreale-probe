// probe_write_nx — see probe_write_nx.h. The numbers are PlayGuard's
// (boreale-link's core/pctl_ops.c and time_ops.c), sent as they are: the
// write-ups of what they do are there.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <string.h>
#include <time.h>

#include "core/pctl_ops.h"
#include "core/pure.h"
#include "probe_write_nx.h"

static Result pctl_get(u32 cmd, void *out, size_t size)
{
    Result rc = pctl_ops_reinit();
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatchImpl(pctlGetServiceSession_Service(), cmd, NULL, 0, out, size, (SfDispatchParams){0});
    pctl_ops_exit();
    return rc;
}

static Result pctl_put(u32 cmd, const void *in, size_t size)
{
    Result rc = pctl_ops_reinit();
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatchImpl(pctlGetServiceSession_Service(), cmd, in, size, NULL, 0, (SfDispatchParams){0});
    pctl_ops_exit();
    return rc;
}

static bool flag(u32 cmd, Result *rc)
{
    u8 v = 0;
    const Result got = pctl_get(cmd, &v, 1);
    if (rc && R_SUCCEEDED(*rc)) *rc = got;
    return v != 0;
}

// The network clock against the steady clock, which no write moves: the offset
// stays the same while the clock is not set, over a restart too.
static Result clock_session(Service *root, Service *network)
{
    Result rc = smGetService(root, "time:s");
    if (R_SUCCEEDED(rc)) rc = serviceDispatch(root, 1, .out_num_objects = 1, .out_objects = network);
    return rc;
}

static Result clock_rw(uint8_t *value, bool write)
{
    TimeSteadyClockTimePoint steady;
    memset(&steady, 0, sizeof(steady));
    Result rc = timeInitialize();
    if (R_FAILED(rc)) return rc;
    rc = timeGetStandardSteadyClockTimePoint(&steady);
    timeExit();
    if (R_FAILED(rc)) return rc;
    Service root = {0}, network = {0};
    rc = clock_session(&root, &network);
    if (R_SUCCEEDED(rc)) {
        s64 offset = 0;
        u64 now = 0;
        if (write) {
            memcpy(&offset, value, sizeof(offset));
            now = (u64)(offset + (s64)steady.time_point);
            rc = serviceDispatchIn(&network, 1, now);
        } else {
            rc = serviceDispatchOut(&network, 0, now);
            offset = (s64)now - (s64)steady.time_point;
            memcpy(value, &offset, sizeof(offset));
        }
    }
    serviceClose(&network);
    serviceClose(&root);
    return rc;
}

static uint32_t console_read(void *ctx, ProbeWriteId id, uint8_t *value)
{
    (void)ctx;
    switch (id) {
    case ProbeWrite_Rating:  return pctl_get(1037, value, 4);
    case ProbeWrite_Vr:      return pctl_get(1062, value, 1);
    case ProbeWrite_Level:   return pctl_get(1032, value, 4);
    case ProbeWrite_Custom:  return pctl_get(1035, value, 3);
    case ProbeWrite_Alarm:   return pctl_get(1458, value, 1);
    case ProbeWrite_Counter: return pctl_get(1453, value, 1);
    case ProbeWrite_Timer:   return pctl_get(145601, value, 0x44);
    case ProbeWrite_Clock:   return clock_rw(value, false);
    case ProbeWrite_Unlock:  return pctl_get(1006, value, 1);
    default:                 return NXM_RC_INVALID_ARGUMENT;
    }
}

static uint32_t console_write(void *ctx, ProbeWriteId id, const uint8_t *value)
{
    (void)ctx;
    switch (id) {
    case ProbeWrite_Rating:  return pctl_put(1038, value, 4);
    case ProbeWrite_Vr:      return pctl_put(1063, value, 1);
    case ProbeWrite_Level:   return pctl_put(1033, value, 4);
    case ProbeWrite_Custom:  return pctl_put(1036, value, 3);
    case ProbeWrite_Alarm:   return pctl_put(1953, value, 1);
    case ProbeWrite_Counter: return pctl_put(value[0] ? 1451 : 1452, NULL, 0);
    case ProbeWrite_Timer:   return pctl_put(195101, value, 0x44);
    case ProbeWrite_Clock: {
        uint8_t copy[8];
        memcpy(copy, value, sizeof(copy));
        return clock_rw(copy, true);
    }
    case ProbeWrite_Unlock:
        // PlayGuard's own path: the stored PIN is read, handed back and wiped
        // inside it, and never seen here.
        return value[0] ? pctl_unlock_restriction_temporarily() : pctl_relock();
    default:                 return NXM_RC_INVALID_ARGUMENT;
    }
}

// PlayGuard's gate (pt_write_gate): no write of the play timer while it counts.
static const char *console_blocked(void *ctx, ProbeWriteId id)
{
    (void)ctx;
    // The rating body and the clock restrict nothing.
    if (id == ProbeWrite_Rating || id == ProbeWrite_Clock) return NULL;
    Result rc = 0;
    u32 pin = 0;
    // Nothing that restricts is written without a PIN to lift it with.
    if (R_FAILED(pctl_get(1206, &pin, sizeof(pin))) || !pin) return "no PIN is set";
    const bool timer = id == ProbeWrite_Alarm || id == ProbeWrite_Counter || id == ProbeWrite_Timer;
    if (!timer && id != ProbeWrite_Unlock) return NULL;
    if (id == ProbeWrite_Unlock) {
        if (flag(1006, &rc) || R_FAILED(rc)) return "already unlocked, or unreadable";
        return NULL;
    }
    if (id == ProbeWrite_Timer && !hosversionAtLeast(21, 0, 0)) return "firmware older than 21.0.0";
    const bool enabled = flag(1453, &rc), restricted = flag(1455, &rc), unlocked = flag(1006, &rc);
    if (R_FAILED(rc)) return "the timer's state cannot be read";
    if (id == ProbeWrite_Counter && (enabled || unlocked)) return "the timer counts or is unlocked: left alone";
    if ((enabled || restricted) && !unlocked) return "the timer counts: unlock it first";
    if (id == ProbeWrite_Timer) {
        u16 block[PT_U16_COUNT] = {0};
        if (R_SUCCEEDED(pctl_get(145601, block, sizeof(block))) && !pt_plausible(block))
            return "a block this version does not know";
    }
    return NULL;
}

// 1403 IsPairingActive; 1206, the length of the PIN (parental controls have one).
static uint32_t console_present(void *ctx, ProbeFinal which, bool *there)
{
    (void)ctx;
    if (which == ProbeFinal_Unpair) {
        u8 active = 0;
        const Result rc = pctl_get(1403, &active, sizeof(active));
        *there = active != 0;
        return rc;
    }
    return probe_write_pin_set(there);
}

static uint32_t console_act(void *ctx, ProbeFinal which)
{
    (void)ctx;
    // 1941 DeletePairing, 1043 DeleteSettings: neither takes nor returns anything.
    return pctl_put(which == ProbeFinal_Unpair ? 1941 : 1043, NULL, 0);
}

void probe_final_console(ProbeFinalOps *ops)
{
    ops->present = console_present;
    ops->act = console_act;
}

uint32_t probe_write_pin_set(bool *set)
{
    u32 length = 0;
    const Result rc = pctl_get(1206, &length, sizeof(length));
    *set = length != 0;
    return rc;
}

// GetPinCode (1208) and SetPinCode (1203). 1203's input is not documented: it is
// sent as 1201 takes the PIN, NUL-terminated in a pointer buffer.
static uint32_t console_pin_get(void *ctx, char *pin)
{
    (void)ctx;
    memset(pin, 0, PROBE_PIN_MAX);
    bool set = false;
    Result rc = probe_write_pin_set(&set);
    if (R_FAILED(rc) || !set) return rc;
    u32 len = 0;
    rc = pctl_ops_reinit();
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatchOut(pctlGetServiceSession_Service(), 1208, len,
        .buffer_attrs = { SfBufferAttr_HipcPointer | SfBufferAttr_Out },
        .buffers      = { { pin, PROBE_PIN_MAX } });
    pctl_ops_exit();
    pin[PROBE_PIN_MAX - 1] = '\0';
    return rc;
}

static uint32_t console_pin_set(void *ctx, const char *pin)
{
    (void)ctx;
    Result rc = pctl_ops_reinit();
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatch(pctlGetServiceSession_Service(), 1203,
        .buffer_attrs = { SfBufferAttr_HipcPointer | SfBufferAttr_In },
        .buffers      = { { pin, strlen(pin) + 1 } });
    pctl_ops_exit();
    return rc;
}

void probe_pin_console(ProbePinOps *ops)
{
    ops->get = console_pin_get;
    ops->set = console_pin_set;
}

void probe_write_console(ProbeWriteOps *ops)
{
    ops->read = console_read;
    ops->write = console_write;
    ops->blocked = console_blocked;
}

unsigned probe_write_weekday(void)
{
    const time_t now = time(NULL);
    struct tm day;
    return localtime_r(&now, &day) ? (unsigned)day.tm_wday : 0;
}

bool probe_write_snapshot(const ProbeWriteOps *ops, ProbeBackup *backup)
{
    if (backup->newer) return false;
    for (int i = 0; i < ProbeWrite_Count; i++) {
        if (backup->pending >> i & 1u) continue;
        uint8_t value[PROBE_WRITE_SIZE_MAX] = {0};
        if (ops->read(ops->ctx, (ProbeWriteId)i, value) == 0) {
            memcpy(backup->value[i], value, sizeof(value));
            backup->saved |= (uint16_t)(1u << i);
        } else {
            backup->saved &= (uint16_t)~(1u << i);
        }
    }
    return ops->save(ops->ctx, backup);
}
