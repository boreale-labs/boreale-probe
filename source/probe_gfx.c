// Adapted from Civ-Autoloader (packages/installer/switch2/source/ui.c) by Sean,
// MIT License, Copyright (c) 2026 Sean. The licence text is in
// probe/THIRD_PARTY_NOTICES.md. Changes: renamed, the drawing primitives only
// (canvas, blend, rounded rectangles, cards), a transform set from outside.
#include "probe_gfx.h"
#include "probe_font.h"

#include <math.h>

static float g_scale = 1.0f;
static int g_off_x = 0;
static int g_off_y = 0;

static int sx(int value) { return g_off_x + (int)lroundf((float)value * g_scale); }
static int sy(int value) { return g_off_y + (int)lroundf((float)value * g_scale); }

static uint32_t lerp_color(uint32_t a, uint32_t b, int t) {
    const int inv = 255 - t;
    const int r = ((int)(a & 255) * inv + (int)(b & 255) * t) / 255;
    const int g = ((int)((a >> 8) & 255) * inv + (int)((b >> 8) & 255) * t) / 255;
    const int bl = ((int)((a >> 16) & 255) * inv + (int)((b >> 16) & 255) * t) / 255;
    return rgba(r, g, bl, 255);
}

void gfx_fill_gradient(Canvas *canvas, uint32_t top, uint32_t bottom) {
    for (int y = 0; y < canvas->height; ++y) {
        const int t = canvas->height > 1 ? y * 255 / (canvas->height - 1) : 0;
        const uint32_t color = lerp_color(top, bottom, t);
        for (int x = 0; x < canvas->width; ++x)
            canvas->pixels[y * canvas->stride + x] = color;
    }
}

static uint32_t blend_color(uint32_t dst, uint32_t color, unsigned alpha) {
    const unsigned inv = 255 - alpha;
    const unsigned r = (((color >> 0) & 255) * alpha + ((dst >> 0) & 255) * inv) / 255;
    const unsigned g = (((color >> 8) & 255) * alpha + ((dst >> 8) & 255) * inv) / 255;
    const unsigned b = (((color >> 16) & 255) * alpha + ((dst >> 16) & 255) * inv) / 255;
    return 0xff000000U | (b << 16) | (g << 8) | r;
}

static void blend_px(Canvas *canvas, int x, int y, uint32_t color, unsigned alpha) {
    if (x < 0 || x >= canvas->width || y < 0 || y >= canvas->height || !alpha) return;
    uint32_t *dst = &canvas->pixels[y * canvas->stride + x];
    *dst = blend_color(*dst, color, alpha);
}

static void rect_px(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    const int left = x < 0 ? 0 : x;
    const int right = x + w > canvas->width ? canvas->width : x + w;
    const int top = y < 0 ? 0 : y;
    const int bottom = y + h > canvas->height ? canvas->height : y + h;
    if (right <= left) return;
    const unsigned alpha = color >> 24;
    for (int row = top; row < bottom; ++row) {
        uint32_t *line = &canvas->pixels[row * canvas->stride];
        for (int col = left; col < right; ++col)
            line[col] = alpha == 255 ? color : blend_color(line[col], color, alpha);
    }
}

static void round_rect_px(Canvas *canvas, int x, int y, int w, int h,
                          int radius, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    if (radius <= 0) {
        rect_px(canvas, x, y, w, h, color);
        return;
    }

    const int left = x < 0 ? 0 : x;
    const int right = x + w > canvas->width ? canvas->width : x + w;
    const int top = y < 0 ? 0 : y;
    const int bottom = y + h > canvas->height ? canvas->height : y + h;
    const float hw = (float)w * 0.5f;
    const float hh = (float)h * 0.5f;
    const float r = (float)radius;
    const float cx = (float)x + hw;
    const float cy = (float)y + hh;
    const bool has_middle = h > radius * 2;
    if (has_middle)
        rect_px(canvas, x, y + radius, w, h - radius * 2, color);

    for (int py = top; py < bottom; ++py) {
        if (has_middle && py >= y + radius && py < y + h - radius) continue;
        const float qy = fabsf(((float)py + 0.5f) - cy) - (hh - r);
        for (int px = left; px < right; ++px) {
            const float qx = fabsf(((float)px + 0.5f) - cx) - (hw - r);
            float sd;
            if (qx <= 0.0f && qy <= 0.0f) {
                sd = (qx > qy ? qx : qy) - r;
            } else {
                const float ax = qx > 0.0f ? qx : 0.0f;
                const float ay = qy > 0.0f ? qy : 0.0f;
                const float outside = sqrtf(ax * ax + ay * ay);
                const float inside = fminf(qx > qy ? qx : qy, 0.0f);
                sd = outside + inside - r;
            }
            const float coverage = 0.5f - sd;
            if (coverage <= 0.0f) continue;
            if (coverage >= 1.0f && (color >> 24) == 255)
                canvas->pixels[py * canvas->stride + px] = color;
            else
                blend_px(canvas, px, py, color, (unsigned)((coverage >= 1.0f ? 1.0f : coverage) * (float)(color >> 24)));
        }
    }
}

void gfx_rect(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    const int px = sx(x);
    const int py = sy(y);
    rect_px(canvas, px, py, sx(x + w) - px, sy(y + h) - py, color);
}

void gfx_round_rect(Canvas *canvas, int x, int y, int w, int h,
                       int radius, uint32_t color) {
    const int px = sx(x);
    const int py = sy(y);
    const int pr = (int)lroundf((float)radius * g_scale);
    round_rect_px(canvas, px, py, sx(x + w) - px, sy(y + h) - py, pr, color);
}

void gfx_card(Canvas *canvas, int x, int y, int w, int h,
                 int radius, uint32_t fill, uint32_t border) {
    gfx_round_rect(canvas, x, y, w, h, radius, border);
    gfx_round_rect(canvas, x + 1, y + 1, w - 2, h - 2, radius - 1, fill);
}

void gfx_pill(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    gfx_round_rect(canvas, x, y, w, h, h / 2, color);
}

void gfx_dot(Canvas *canvas, int x, int y, int size, uint32_t color) {
    gfx_round_rect(canvas, x, y, size, size, size / 2, color);
}

void gfx_set_transform(float scale, int off_x, int off_y)
{
    g_scale = scale > 0.0f ? scale : 1.0f;
    g_off_x = off_x;
    g_off_y = off_y;
    font_set_transform(g_scale, off_x, off_y);
}

int gfx_scaled(int value)
{
    return (int)lroundf((float)value * g_scale);
}

// Signed distance to a rounded rectangle, negative inside.
static float round_sd(float px, float py, float x, float y, float w, float h, float r)
{
    const float qx = fabsf(px - (x + w * 0.5f)) - (w * 0.5f - r);
    const float qy = fabsf(py - (y + h * 0.5f)) - (h * 0.5f - r);
    if (qx <= 0.0f && qy <= 0.0f) return (qx > qy ? qx : qy) - r;
    const float ax = qx > 0.0f ? qx : 0.0f, ay = qy > 0.0f ? qy : 0.0f;
    return sqrtf(ax * ax + ay * ay) - r;
}

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

void gfx_outline(Canvas *canvas, int x, int y, int w, int h, int radius, uint32_t color, float thick)
{
    const int px = sx(x), py = sy(y), pw = sx(x + w) - px, ph = sy(y + h) - py;
    float r = (float)radius * g_scale;
    if (r > (float)ph * 0.5f) r = (float)ph * 0.5f;
    if (r > (float)pw * 0.5f) r = (float)pw * 0.5f;
    const float t = thick * g_scale;
    const int band = (int)(r > t ? r : t) + 2;
    for (int row = py; row < py + ph; row++) {
        const bool edge = row < py + band || row >= py + ph - band;
        for (int col = px; col < px + pw; col++) {
            if (!edge && col == px + band && pw > 2 * band) col = px + pw - band;   // the empty middle
            const float sd = round_sd((float)col + 0.5f, (float)row + 0.5f, (float)px, (float)py, (float)pw, (float)ph, r);
            const float cover = clamp01(0.5f - sd) - clamp01(0.5f - (sd + t));
            if (cover > 0.0f) blend_px(canvas, col, row, color, (unsigned)(cover * (float)(color >> 24)));
        }
    }
}

void gfx_glass(Canvas *canvas, int x, int y, int w, int h, int radius, uint32_t fill, uint32_t border)
{
    gfx_round_rect(canvas, x, y, w, h, radius, fill);
    gfx_outline(canvas, x, y, w, h, radius, border, 1.0f);
}

void gfx_line(Canvas *canvas, float x0, float y0, float x1, float y1, float thick, uint32_t color)
{
    const float ax = (float)g_off_x + x0 * g_scale, ay = (float)g_off_y + y0 * g_scale;
    const float bx = (float)g_off_x + x1 * g_scale, by = (float)g_off_y + y1 * g_scale;
    const float half = thick * g_scale * 0.5f, dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    const int left = (int)floorf(fminf(ax, bx) - half - 1.0f), right = (int)ceilf(fmaxf(ax, bx) + half + 1.0f);
    const int top = (int)floorf(fminf(ay, by) - half - 1.0f), bottom = (int)ceilf(fmaxf(ay, by) + half + 1.0f);
    for (int row = top; row < bottom; row++)
        for (int col = left; col < right; col++) {
            const float px = (float)col + 0.5f - ax, py = (float)row + 0.5f - ay;
            const float t = len2 > 0.0f ? clamp01((px * dx + py * dy) / len2) : 0.0f;
            const float cover = clamp01(half + 0.5f - hypotf(px - t * dx, py - t * dy));
            if (cover > 0.0f) blend_px(canvas, col, row, color, (unsigned)(cover * (float)(color >> 24)));
        }
}

// The brand's gradient, turquoise to sky blue to violet, along a pill.
void gfx_brand_pill(Canvas *canvas, int x, int y, int w, int h, int span)
{
    const int px = sx(x), py = sy(y), pw = sx(x + w) - px, ph = sy(y + h) - py, full = sx(x + span) - px;
    const float r = (float)ph * 0.5f;
    for (int col = 0; col < pw; col++) {
        const int t = full > 1 ? col * 255 / (full - 1) : 0;
        const uint32_t c = t < 153 ? lerp_color(rgba(0, 255, 204, 255), rgba(51, 187, 255, 255), t * 255 / 153)
                                   : lerp_color(rgba(51, 187, 255, 255), rgba(166, 132, 255, 255), (t > 255 ? 102 : t - 153) * 255 / 102);
        for (int row = 0; row < ph; row++) {
            const float cover = clamp01(0.5f - round_sd((float)(px + col) + 0.5f, (float)(py + row) + 0.5f, (float)px, (float)py, (float)pw, (float)ph, r));
            if (cover > 0.0f) blend_px(canvas, px + col, py + row, c, (unsigned)(cover * 255.0f));
        }
    }
}
