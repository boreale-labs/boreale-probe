// probe_scene — see probe_scene.h.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_scene.h"

#include <stdlib.h>
#include <string.h>

// The vendored stb header is not ours to make warning-free.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wunknown-warning-option"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wcast-qual"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_THREAD_LOCALS
#include "third_party/stb_image.h"
#pragma GCC diagnostic pop

extern const unsigned char probe_asset_sky[], probe_asset_sky_end[];
extern const unsigned char probe_asset_trees[], probe_asset_trees_end[];
extern const unsigned char probe_asset_display_font[], probe_asset_display_font_end[];

#define NIGHT_R 8
#define NIGHT_G 16
#define NIGHT_B 32

static uint32_t *s_cache;
static int s_width, s_height;

const void *probe_scene_font(size_t *size)
{
    *size = (size_t)(probe_asset_display_font_end - probe_asset_display_font);
    return probe_asset_display_font;
}

typedef struct {
    unsigned char *px;   // RGBA
    int w, h;
} Picture;

static Picture load(const unsigned char *from, const unsigned char *to)
{
    Picture p = {0};
    int channels = 0;
    p.px = stbi_load_from_memory(from, (int)(to - from), &p.w, &p.h, &channels, 4);
    return p;
}

// Bilinear, at (x, y) in the picture's pixels (16.16 fixed).
static void sample(const Picture *p, long x, long y, int out[4])
{
    int x0 = (int)(x >> 16), y0 = (int)(y >> 16);
    const int fx = (int)(x >> 8) & 255, fy = (int)(y >> 8) & 255;
    const int x1 = x0 + 1 < p->w ? x0 + 1 : p->w - 1, y1 = y0 + 1 < p->h ? y0 + 1 : p->h - 1;
    if (x0 >= p->w) x0 = p->w - 1;
    if (y0 >= p->h) y0 = p->h - 1;
    const unsigned char *a = p->px + 4 * ((size_t)y0 * p->w + x0), *b = p->px + 4 * ((size_t)y0 * p->w + x1);
    const unsigned char *c = p->px + 4 * ((size_t)y1 * p->w + x0), *d = p->px + 4 * ((size_t)y1 * p->w + x1);
    for (int i = 0; i < 4; i++) {
        const int top = a[i] * (256 - fx) + b[i] * fx, bottom = c[i] * (256 - fx) + d[i] * fx;
        out[i] = (top * (256 - fy) + bottom * fy) >> 16;
    }
}

static void gradient(Canvas *canvas)
{
    gfx_fill_gradient(canvas, rgba(NIGHT_R, NIGHT_G, NIGHT_B, 255), rgba(18, 36, 66, 255));
}

// The sky stands on the bottom edge, as wide as the screen; above it its first
// row is carried up (the aurora's curtains are vertical) into the night. The
// pines are laid over the foot.
static void compose(uint32_t *out, int width, int height)
{
    Picture sky = load(probe_asset_sky, probe_asset_sky_end);
    Picture trees = load(probe_asset_trees, probe_asset_trees_end);
    Canvas canvas = {out, width, height, width};
    if (sky.px) {
        // A star in the first row would be carried up as a streak: each column takes
        // the median of its neighbours.
        for (int x = 0; x < sky.w; x++)
            for (int ch = 0; ch < 3; ch++) {
                unsigned char v[13];
                int n = 0;
                for (int k = x - 6; k <= x + 6; k++) {
                    const unsigned char c = sky.px[4 * (k < 0 ? 0 : k >= sky.w ? sky.w - 1 : k) + 4 * sky.w + ch];
                    int at = n++;
                    for (; at && v[at - 1] > c; at--) v[at] = v[at - 1];
                    v[at] = c;
                }
                sky.px[4 * x + ch] = v[6];
            }
    }
    if (!sky.px) {
        gradient(&canvas);
    } else {
        const long step = ((long)sky.w << 16) / width;
        const int sky_h = (int)((long)sky.h * width / sky.w);
        const int top = height - sky_h;
        for (int y = 0; y < height; y++) {
            const long sy = y > top ? (long)(y - top) * step : 0;
            const int keep = y >= top || top <= 0 ? 256 : y * 256 / top;
            for (int x = 0; x < width; x++) {
                int c[4];
                sample(&sky, (long)x * step, sy, c);
                out[(size_t)y * width + x] = rgba((c[0] * keep + NIGHT_R * (256 - keep)) >> 8, (c[1] * keep + NIGHT_G * (256 - keep)) >> 8,
                                                  (c[2] * keep + NIGHT_B * (256 - keep)) >> 8, 255);
            }
        }
    }
    if (trees.px) {
        const long step = ((long)trees.w << 16) / width;
        const int th = (int)((long)trees.h * width / trees.w);
        for (int y = 0; y < th && y < height; y++) {
            uint32_t *row = out + (size_t)(height - th + y) * width;
            for (int x = 0; x < width; x++) {
                int c[4];
                sample(&trees, (long)x * step, (long)y * step, c);
                if (!c[3]) continue;
                const uint32_t d = row[x];
                row[x] = rgba((c[0] * c[3] + (int)(d & 255) * (255 - c[3])) / 255, (c[1] * c[3] + (int)(d >> 8 & 255) * (255 - c[3])) / 255,
                              (c[2] * c[3] + (int)(d >> 16 & 255) * (255 - c[3])) / 255, 255);
            }
        }
    }
    stbi_image_free(sky.px);
    stbi_image_free(trees.px);
}

void probe_scene_draw(Canvas *canvas)
{
    if (!s_cache || s_width != canvas->width || s_height != canvas->height) {
        probe_scene_close();
        s_cache = malloc((size_t)canvas->width * (size_t)canvas->height * sizeof(*s_cache));
        if (!s_cache) {
            gradient(canvas);
            return;
        }
        s_width = canvas->width;
        s_height = canvas->height;
        compose(s_cache, s_width, s_height);
    }
    for (int y = 0; y < canvas->height; y++)
        memcpy(canvas->pixels + (size_t)y * canvas->stride, s_cache + (size_t)y * s_width, (size_t)s_width * sizeof(*s_cache));
}

void probe_scene_close(void)
{
    free(s_cache);
    s_cache = NULL;
    s_width = s_height = 0;
}
