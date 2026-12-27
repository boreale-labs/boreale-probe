// probe_gpu — the display trial's drawing: the graphics library Aurore draws
// with (deko3d on the Switch, drako3d on the Switch 2), set up as Aurore sets it
// up, a simple moving scene, then everything given back. Console only.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stdbool.h>

#include "probe_display.h"
#include "probe_text.h"

typedef struct {
    ProbeLog *log;
    void (*step)(const char *step);   // written to the SD before each step, NULL between two
    bool (*keep_going)(void);         // false: B was pressed, or the system asked to close
    void (*drawing)(void);            // once, while the display is up: memory is measured here
} ProbeGpuHost;

typedef struct {
    const char *failed;   // NULL, or the step that failed ("device", "shaders"...)
    bool        stuck;    // the GPU stopped answering: nothing was given back, the window is lost
    ProbeFrames frames;
    unsigned    width, height;
} ProbeGpuResult;

// The window must be free: the caller closes its framebuffer first.
void probe_gpu_run(const ProbeGpuHost *host, ProbeGpuResult *out);
