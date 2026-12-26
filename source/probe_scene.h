// probe_scene — the backdrop of the probe's screen: the apps' Horizon landscape
// at night (boreale-kit looks/horizon: sky, aurora, mountains, lake, pines).
// Composed once for the canvas's size, then copied under every frame.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#pragma once

#include <stddef.h>

#include "probe_gfx.h"

// The display face (Sora SemiBold), linked in from assets/.
const void *probe_scene_font(size_t *size);
// Paints the backdrop over the whole canvas; a plain night gradient when the
// pictures cannot be decoded or there is no memory for them.
void probe_scene_draw(Canvas *canvas);
// Frees the composed backdrop.
void probe_scene_close(void);
