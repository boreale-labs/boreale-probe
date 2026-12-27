// probe_display — see probe_display.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_display.h"

#include <stdio.h>

void probe_frames_add(ProbeFrames *f, uint64_t ns)
{
    f->count++;
    f->total_ns += ns;
    if (ns > f->worst_ns) f->worst_ns = ns;
    if (ns > PROBE_FRAME_SLOW_NS) f->slow++;
}

unsigned probe_frames_fps(const ProbeFrames *f)
{
    return f->total_ns ? (unsigned)(((uint64_t)f->count * 1000000000ULL + f->total_ns / 2) / f->total_ns) : 0;
}

bool probe_frames_smooth(const ProbeFrames *f)
{
    return probe_frames_fps(f) >= 55 && f->slow * 20 <= f->count;
}

ProbeLaunch probe_launch_from_applet(int applet_type)
{
    if (applet_type == 0 || applet_type == 1) return ProbeLaunch_Game;
    return applet_type == 2 ? ProbeLaunch_Album : ProbeLaunch_Unknown;
}

const char *probe_launch_name(ProbeLaunch launch)
{
    return launch == ProbeLaunch_Album ? "album (applet mode)" : launch == ProbeLaunch_Game ? "over a game (application)" : "unknown launch";
}

bool probe_memory_line(ProbeLaunch launch, int free_mib, int shown_mib, char *out, size_t cap)
{
    if (!out || !cap) return false;
    out[0] = '\0';
    if (free_mib >= 0 && shown_mib >= 0)
        snprintf(out, cap, "%s, %d MiB free, %d MiB with a screen up", probe_launch_name(launch), free_mib, shown_mib);
    else if (free_mib >= 0)
        snprintf(out, cap, "%s, %d MiB free", probe_launch_name(launch), free_mib);
    else if (shown_mib >= 0)
        snprintf(out, cap, "%s, %d MiB with a screen up", probe_launch_name(launch), shown_mib);
    return out[0] != '\0';
}

void probe_display_verdict(const ProbeFrames *f, const char *failed, bool stuck, int shown_mib, char *out, size_t cap)
{
    if (!out || !cap) return;
    if (stuck) snprintf(out, cap, "GPU stopped answering");
    else if (failed) snprintf(out, cap, "stopped at %s", failed);
    else if (f->count < PROBE_FRAMES_ENOUGH) snprintf(out, cap, "stopped early");
    else if (!probe_frames_smooth(f)) snprintf(out, cap, "slow: %u fps (%u late)", probe_frames_fps(f), f->slow);
    else if (shown_mib >= 0) snprintf(out, cap, "%u fps, %d MiB free", probe_frames_fps(f), shown_mib);
    else snprintf(out, cap, "%u fps", probe_frames_fps(f));
}
