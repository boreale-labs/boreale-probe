// probe_pctl_nx — the sending half of probe_pctl.h: serviceDispatch and nothing
// else, so no version gate of libnx's is in the way. Only for the two .nro and
// the plugin.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include <string.h>

#include <switch.h>

#include "core/pctl_ops.h"
#include "probe_pctl.h"

void probe_pctl_send(const ProbePctlCmd *c, ProbePctlReply *r)
{
    memset(r, 0, sizeof(*r));
    Service *srv = pctlGetServiceSession_Service();
    switch (c->kind) {
    case ProbePctl_Out:
        r->rc = c->size ? serviceDispatchImpl(srv, c->cmd, NULL, 0, r->data, c->size, (SfDispatchParams){0})
                        : serviceDispatch(srv, c->cmd);
        break;
    case ProbePctl_InU32: {
        const u32 in = c->in;
        r->rc = serviceDispatchImpl(srv, c->cmd, &in, sizeof(in), r->data, c->size, (SfDispatchParams){0});
        break;
    }
    case ProbePctl_InU8: {
        const u8 in = c->in;
        r->rc = serviceDispatchImpl(srv, c->cmd, &in, sizeof(in), r->data, c->size, (SfDispatchParams){0});
        break;
    }
    case ProbePctl_PinLength: {
        u32 len = 0;
        r->rc = serviceDispatchOut(srv, c->cmd, len);
        r->count = len ? 1 : 0;   // the length narrows the guessing: not kept
        break;
    }
    case ProbePctl_List: {
        // Entries of 16 bytes at most; only their number is kept.
        u8 list[0x400];
        const u32 offset = 0;
        u32 count = 0;
        r->rc = serviceDispatchInOut(srv, c->cmd, offset, count,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
            .buffers      = { { list, sizeof(list) } });
        r->count = count;
        memset(list, 0, sizeof(list));
        break;
    }
    }
}
