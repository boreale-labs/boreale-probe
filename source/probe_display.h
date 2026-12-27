// probe_display — the pure half of the display trial (T26) and of the memory
// figures: frame timing, the words of the verdict and of the launch mode. No
// libnx: the host tests feed it made-up times; probe_gpu.c draws.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PROBE_FRAME_SLOW_NS 20000000ULL   // a frame past this missed a 60 Hz refresh
#define PROBE_FRAMES_ENOUGH 60            // fewer frames say nothing of the rate

typedef struct {
    unsigned count, slow;
    uint64_t total_ns, worst_ns;
} ProbeFrames;

void     probe_frames_add(ProbeFrames *frames, uint64_t ns);
unsigned probe_frames_fps(const ProbeFrames *frames);      // rounded; 0 with no frame
// At least 55 frames a second and no more than one slow frame in twenty.
bool     probe_frames_smooth(const ProbeFrames *frames);

// How the program was started, which decides how much memory it gets.
typedef enum { ProbeLaunch_Unknown = 0, ProbeLaunch_Album, ProbeLaunch_Game } ProbeLaunch;

// From libnx's AppletType: an application (0, 1) was started over a game, a
// library applet (2) from the album.
ProbeLaunch probe_launch_from_applet(int applet_type);
// "album (applet mode)", "over a game (application)", "unknown launch".
const char *probe_launch_name(ProbeLaunch launch);

// "album (applet mode), 400 MiB free, 330 MiB with a screen up"; a figure below
// 0 was not measured. Returns false (and an empty `out`) with nothing to say.
bool probe_memory_line(ProbeLaunch launch, int free_mib, int shown_mib, char *out, size_t cap);

// T26's verdict, at most PROBE_DISPLAY_VERDICT - 1 characters: "60 fps, 330
// MiB free", "slow: 31 fps (12 late)", "stopped at shaders", "GPU stopped
// answering", or "stopped early" with too few frames to say.
#define PROBE_DISPLAY_VERDICT 44
void probe_display_verdict(const ProbeFrames *frames, const char *failed, bool stuck, int shown_mib, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
