// probe_view — see probe_view.h. The colours are the sites' and the kit's
// Horizon ones (boreale-site assets/landscape.css): dark glass over the
// landscape, turquoise for what is chosen, amber and coral for what to mind.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_view.h"

#include <stdio.h>
#include <string.h>

#include "probe_scene.h"

#define C_TEXT    rgba(238, 243, 251, 255)
#define C_MUTED   rgba(169, 184, 208, 255)
#define C_FAINT   rgba(112, 130, 162, 255)
#define C_TEAL    rgba(63, 224, 189, 255)
#define C_BLUE    rgba(111, 208, 255, 255)
#define C_VIOLET  rgba(166, 132, 255, 255)
#define C_AMBER   rgba(255, 196, 104, 255)
#define C_CORAL   rgba(255, 122, 133, 255)
#define C_INK     rgba(8, 16, 32, 255)
#define C_GLASS   rgba(11, 20, 40, 214)
#define C_GLASS_2 rgba(11, 20, 40, 250)
#define C_EDGE    rgba(232, 238, 247, 36)
#define C_FOCUS   rgba(90, 130, 200, 62)
#define C_TRACK   rgba(232, 238, 247, 30)

#define PAGE_W 1280
#define PAGE_H 720
#define TOP    104
#define FOOT_Y 674

static Font *s_display;

void probe_view_display_font(Font *display) { s_display = display; }

static Font *title_font(Font *font) { return s_display && s_display->face_count ? s_display : font; }

static void frame_begin(Canvas *canvas)
{
    float sw = (float)canvas->width / (float)PAGE_W;
    float sh = (float)canvas->height / (float)PAGE_H;
    const float scale = sw < sh ? sw : sh;
    probe_scene_draw(canvas);
    gfx_set_transform(scale, (canvas->width - (int)((float)PAGE_W * scale)) / 2, (canvas->height - (int)((float)PAGE_H * scale)) / 2);
}

static void say(Canvas *canvas, Font *font, int x, int y, const char *text, int size, uint32_t color)
{
    font_draw(font, canvas, x, y, text, size, color, 0, false);
}

// One line, cut with "..." when it is wider than `width`.
static void fit(Canvas *canvas, Font *font, int x, int y, int width, const char *text, int size, uint32_t color)
{
    if (font_width(font, text, size) <= width) {
        say(canvas, font, x, y, text, size, color);
        return;
    }
    char cut[256];
    size_t lo = 0, hi = strlen(text);
    if (hi > sizeof(cut) - 4) hi = sizeof(cut) - 4;
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        snprintf(cut, sizeof(cut), "%.*s...", (int)mid, text);
        if (font_width(font, cut, size) <= width) lo = mid;
        else hi = mid - 1;
    }
    while (lo && ((unsigned char)text[lo] & 0xc0) == 0x80) lo--;   // never inside a character
    snprintf(cut, sizeof(cut), "%.*s...", (int)lo, text);
    say(canvas, font, x, y, cut, size, color);
}

static void right(Canvas *canvas, Font *font, int x, int y, const char *text, int size, uint32_t color)
{
    say(canvas, font, x - font_width(font, text, size), y, text, size, color);
}

// Draws `text` word-wrapped in `width`, returns the y after the last line.
static int wrapped(Canvas *canvas, Font *font, int x, int y, int width, const char *text, int size, uint32_t color)
{
    char line[256];
    const char *p = text;
    const int pitch = size + size / 2;
    while (*p) {
        while (*p == ' ') p++;
        size_t n = 0, last_space = 0;
        line[0] = '\0';
        while (n < sizeof(line) - 1 && p[n]) {
            if (p[n] == ' ') last_space = n;
            memcpy(line, p, n + 1);
            line[n + 1] = '\0';
            if (((unsigned char)p[n + 1] & 0xc0) != 0x80 && font_width(font, line, size) > width) {
                n = last_space ? last_space : n;
                break;
            }
            n++;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        say(canvas, font, x, y, line, size, color);
        y += pitch;
        p += n ? n : 1;
    }
    return y;
}

// The probe's mark, as its icon: the aurora's frame round the night, a pulse across.
static void mark(Canvas *canvas, int x, int y)
{
    gfx_round_rect(canvas, x, y, 48, 48, 12, rgba(51, 187, 255, 255));
    gfx_outline(canvas, x, y, 48, 48, 12, rgba(0, 255, 204, 255), 2.0f);
    gfx_round_rect(canvas, x + 5, y + 5, 38, 38, 7, C_INK);
    static const float p[][2] = {{9, 25}, {17, 25}, {21, 15}, {27, 34}, {31, 22}, {33, 25}, {39, 25}};
    for (int i = 0; i + 1 < 7; i++)
        gfx_line(canvas, (float)x + p[i][0], (float)y + p[i][1], (float)x + p[i + 1][0], (float)y + p[i + 1][1], 2.6f, C_TEXT);
}

// A small labelled capsule; returns its width.
static int chip(Canvas *canvas, Font *font, int x, int y, const char *label, uint32_t color)
{
    const int w = font_width(font, label, 13) + 20;
    gfx_round_rect(canvas, x, y, w, 22, 11, (color & 0x00ffffffu) | 0x2c000000u);
    gfx_outline(canvas, x, y, w, 22, 11, (color & 0x00ffffffu) | 0x90000000u, 1.0f);
    say(canvas, font, x + 10, y + 3, label, 13, color);
    return w;
}

static void keycap(Canvas *canvas, Font *font, int x, int y, int w, const char *key)
{
    gfx_round_rect(canvas, x, y, w, 26, 13, rgba(232, 238, 247, 232));
    say(canvas, font, x + (w - font_width(font, key, 13)) / 2, y + 5, key, 13, C_INK);
}

// The title, the tabs (tab -1: none, while it runs or a run just ended) and the state.
static void header(Canvas *canvas, Font *font, const char *flavor, const char *version, const char *status, uint32_t status_color, int tab)
{
    Font *title = title_font(font);
    mark(canvas, 40, 30);
    say(canvas, title, 104, 28, "Boreale probe", 30, C_TEXT);
    char buf[64];
    snprintf(buf, sizeof(buf), "%s  ·  %s", version ? version : "?", flavor ? flavor : "?");
    say(canvas, font, 105, 66, buf, 14, C_MUTED);
    if (tab >= 0) {
        static const char *const TABS[ProbeTab_Count] = {"Trials", "Apps", "Journal", "Report", "Compare", "About"};
        int x = 440;
        keycap(canvas, font, x, 41, 30, "L");
        x += 46;
        for (int i = 0; i < ProbeTab_Count; i++) {
            const int w = font_width(title, TABS[i], 19);
            say(canvas, title, x + 12, 41, TABS[i], 19, i == tab ? C_TEXT : C_MUTED);
            if (i == tab) gfx_brand_pill(canvas, x + 12, 72, w, 4, w);
            x += w + 30;
        }
        keycap(canvas, font, x + 4, 41, 30, "R");
    }
    const int w = font_width(font, status, 15) + 48;
    gfx_glass(canvas, PAGE_W - 40 - w, 38, w, 32, 16, C_GLASS, C_EDGE);
    gfx_round_rect(canvas, PAGE_W - 40 - w + 15, 49, 10, 10, 5, status_color);
    say(canvas, font, PAGE_W - 40 - w + 34, 45, status, 15, C_TEXT);
}

// A key cap and what it does, on the dark foot of the landscape.
static void hint(Canvas *canvas, Font *font, int *x, int y, const char *key, const char *label)
{
    const int kw = font_width(font, key, 13);
    const int w = kw + 14 < 26 ? 26 : kw + 14;
    gfx_round_rect(canvas, *x, y, w, 26, 13, rgba(232, 238, 247, 232));
    say(canvas, font, *x + (w - kw) / 2, y + 5, key, 13, C_INK);
    say(canvas, font, *x + w + 8, y + 4, label, 14, C_TEXT);
    *x += w + 8 + font_width(font, label, 14) + 24;
}

static void foot(Canvas *canvas) { gfx_rect(canvas, 0, FOOT_Y - 12, PAGE_W, PAGE_H - FOOT_Y + 12, rgba(4, 9, 22, 196)); }

static void checkbox(Canvas *canvas, int x, int y, bool on, bool locked)
{
    if (!on) {
        gfx_outline(canvas, x, y, 20, 20, 6, C_FAINT, 1.5f);
        return;
    }
    gfx_round_rect(canvas, x, y, 20, 20, 6, locked ? C_FAINT : C_TEAL);
    gfx_line(canvas, (float)x + 5, (float)y + 10.5f, (float)x + 8.5f, (float)y + 14, 2.4f, C_INK);
    gfx_line(canvas, (float)x + 8.5f, (float)y + 14, (float)x + 15, (float)y + 6.5f, 2.4f, C_INK);
}

// ---- the list ----

#define ROW_H 28
#define LIST_X 40
#define LIST_W 772
#define SIDE_X 828
#define SIDE_W 412
#define LIST_ROWS ((FOOT_Y - TOP - 24) / ROW_H)   // what fits above the hints; more scrolls

void probe_view_menu(Canvas *canvas, Font *font, const char *flavor, const char *version, ProbeHost host, ProbeMask mask, ProbeMask crashed, size_t cursor, float focus, const char *notice)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, "Ready", C_TEAL, ProbeTab_Trials);
    // Rows are the trials this console has a use for: `cursor` and `focus` count
    // trials, so both are brought back to rows.
    int rows = 0;
    float focus_row = 0.0f;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!probe_test_applies(i, host)) {
            if ((float)i < focus) focus_row -= 1.0f;
            continue;
        }
        rows++;
    }
    focus_row += focus;
    // A list too long for the screen keeps the cursor's row in sight.
    int cursor_row = 0;
    for (size_t i = 0; i < cursor && i < PROBE_TEST_COUNT; i++) cursor_row += probe_test_applies(i, host) ? 1 : 0;
    const int shown = rows < LIST_ROWS ? rows : LIST_ROWS;
    const int first = cursor_row >= shown ? cursor_row - shown + 1 : 0;
    focus_row -= (float)first;
    if (focus_row < 0.0f) focus_row = 0.0f;
    if (focus_row > (float)(shown - 1)) focus_row = (float)(shown - 1);
    gfx_glass(canvas, LIST_X, TOP, LIST_W, shown * ROW_H + 24, 20, C_GLASS, C_EDGE);

    const int gy = TOP + 12 + (int)(focus_row * ROW_H + 0.5f);
    gfx_round_rect(canvas, LIST_X + 10, gy, LIST_W - 20, ROW_H, 12, C_FOCUS);
    gfx_outline(canvas, LIST_X + 10, gy, LIST_W - 20, ROW_H, 12, C_TEAL, 2.0f);

    int row = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        if (!probe_test_applies(i, host)) continue;
        const int at = row++ - first;
        if (at < 0 || at >= shown) continue;
        const ProbeTestInfo *t = &PROBE_TESTS[i];
        const bool on = probe_mask_has(mask, i);
        const int y = TOP + 12 + at * ROW_H;
        checkbox(canvas, LIST_X + 28, y + 4, on, t->locked);
        say(canvas, title, LIST_X + 62, y + 4, t->id, 15, on ? C_TEAL : C_FAINT);
        const char *tag = probe_mask_has(crashed, i) ? "fell last run" : probe_test_network(i) ? "network" : t->writes ? "writes" : t->warning ? "acts" : t->person ? "needs you" : NULL;
        const uint32_t tag_color = probe_mask_has(crashed, i) || t->writes ? C_CORAL : t->warning ? C_AMBER : C_BLUE;
        int room = LIST_W - 122 - 28;
        if (tag) {
            const int w = font_width(font, tag, 13) + 20;
            chip(canvas, font, LIST_X + LIST_W - 24 - w, y + 3, tag, tag_color);
            room -= w + 8;
        } else if (t->seconds) {
            char s[16];
            snprintf(s, sizeof(s), "%u s", (unsigned)t->seconds);
            right(canvas, font, LIST_X + LIST_W - 30, y + 6, s, 13, C_FAINT);
            room -= 44;
        }
        fit(canvas, font, LIST_X + 112, y + 4, room, t->title, 16, on ? C_TEXT : C_MUTED);
    }

    if (cursor < PROBE_TEST_COUNT) {
        const ProbeTestInfo *t = &PROBE_TESTS[cursor];
        const int h = 330;
        gfx_glass(canvas, SIDE_X, TOP, SIDE_W, h, 20, C_GLASS, C_EDGE);
        say(canvas, title, SIDE_X + 24, TOP + 16, t->id, 38, t->warning ? C_AMBER : C_TEAL);
        right(canvas, font, SIDE_X + SIDE_W - 24, TOP + 34, probe_mask_has(mask, cursor) ? "ticked" : "not ticked", 14, C_MUTED);
        int y = wrapped(canvas, title, SIDE_X + 24, TOP + 70, SIDE_W - 48, t->title, 17, C_TEXT) + 8;
        int cx = SIDE_X + 24;
        cx += chip(canvas, font, cx, y, probe_test_network(cursor) ? "uses the network" : t->writes ? "writes a setting" : t->warning ? "acts on the console" : "read only", t->writes ? C_CORAL : t->warning ? C_AMBER : C_TEAL) + 8;
        if (t->locked) chip(canvas, font, cx, y, "always runs", C_MUTED);
        else if (t->person) chip(canvas, font, cx, y, "needs you", C_BLUE);
        y += 36;
        if (probe_mask_has(crashed, cursor))
            y = wrapped(canvas, font, SIDE_X + 24, y, SIDE_W - 48, "The last run stopped in this trial. Ticking it tries it again.", 13, C_CORAL);
        if (t->warning) wrapped(canvas, font, SIDE_X + 24, y, SIDE_W - 48, t->warning, 13, C_AMBER);
    }
    if (notice && *notice) {
        gfx_glass(canvas, SIDE_X, TOP + 346, SIDE_W, 96, 20, C_GLASS, C_EDGE);
        gfx_round_rect(canvas, SIDE_X + 18, TOP + 366, 4, 56, 2, C_BLUE);
        wrapped(canvas, font, SIDE_X + 34, TOP + 362, SIDE_W - 56, notice, 14, C_TEXT);
    }

    foot(canvas);
    int x = 40;
    hint(canvas, font, &x, FOOT_Y, "A", "tick");
    hint(canvas, font, &x, FOOT_Y, "X", "defaults");
    hint(canvas, font, &x, FOOT_Y, "Y", "every read");
    hint(canvas, font, &x, FOOT_Y, "ZR", "every trial");
    hint(canvas, font, &x, FOOT_Y, "B", "quit");
    hint(canvas, font, &x, FOOT_Y, "+", "run");
    char sel[96];
    snprintf(sel, sizeof(sel), "%u selected, about %u s", probe_mask_count(mask), probe_mask_seconds(mask));
    right(canvas, title, PAGE_W - 40, FOOT_Y + 2, sel, 17, C_TEXT);
}

// A dialog in the middle, the screen behind it dimmed.
static void dialog(Canvas *canvas, int x, int y, int w, int h, uint32_t edge)
{
    gfx_rect(canvas, 0, 0, PAGE_W, PAGE_H, rgba(3, 7, 18, 160));
    gfx_glass(canvas, x, y, w, h, 24, C_GLASS_2, edge);
}

void probe_view_confirm(Canvas *canvas, Font *font, size_t index)
{
    if (!probe_test_acts(index)) return;
    Font *title = title_font(font);
    const int w = 780, h = 340, x = (PAGE_W - w) / 2, y = (PAGE_H - h) / 2;
    dialog(canvas, x, y, w, h, C_AMBER);
    const bool net = probe_test_network(index);
    const bool writes = PROBE_TESTS[index].writes;
    const bool keeps = !strcmp(PROBE_TESTS[index].id, "T37");   // the one that nothing can undo for you
    const bool final = !strcmp(PROBE_TESTS[index].id, "T38") || !strcmp(PROBE_TESTS[index].id, "T39");
    say(canvas, title, x + 32, y + 24, net ? "This one uses the Internet" : final ? "This one CANNOT be undone" : writes ? "This one WRITES on the console" : "This one is not a read", 24, writes ? C_CORAL : C_AMBER);
    char what[160];
    snprintf(what, sizeof(what), "%s  %s", PROBE_TESTS[index].id, PROBE_TESTS[index].title);
    fit(canvas, font, x + 32, y + 64, w - 64, what, 15, C_MUTED);
    const int ty = wrapped(canvas, font, x + 32, y + 102, w - 64, PROBE_TESTS[index].warning, 16, C_TEXT);
    wrapped(canvas, font, x + 32, ty + 10, w - 64, net ? "The report holds no address, no network or server name and no password. Leave it unticked to stay offline." : final ? "Never run on a Switch 2. It is sent once, then read back. Leave it unticked unless you are ready to set this up again." : keeps ? "It was never run on a Switch 2. If you are not sure of the PIN you would type, leave it unticked." : writes ? "Never run on a Switch 2. The log says each call before it is made. If it stops, do not switch it on again blindly: read the log." : "It undoes itself in the function that does it, and it has not been run on every firmware. If you worry about this console, leave it unticked.", 14, C_MUTED);
    int hx = x + 32;
    hint(canvas, font, &hx, y + h - 48, "A", "tick it for this run");
    hint(canvas, font, &hx, y + h - 48, "B", "leave it unticked");
}

void probe_view_update(Canvas *canvas, Font *font, const ProbeUpdateView *view)
{
    Font *title = title_font(font);
    const int w = 780, h = 300, x = (PAGE_W - w) / 2, y = (PAGE_H - h) / 2;
    dialog(canvas, x, y, w, h, C_EDGE);
    say(canvas, title, x + 32, y + 24, view->title, 24, C_TEXT);
    wrapped(canvas, font, x + 32, y + 76, w - 64, view->body, 16, C_TEXT);
    if (view->progress >= 0.0f) {
        const float p = view->progress > 1.0f ? 1.0f : view->progress;
        gfx_round_rect(canvas, x + 32, y + 200, w - 64, 12, 6, C_EDGE);
        if (p > 0.02f) gfx_round_rect(canvas, x + 32, y + 200, (int)((float)(w - 64) * p), 12, 6, C_TEAL);
    }
    int hx = x + 32;
    if (view->a) hint(canvas, font, &hx, y + h - 48, "A", view->a);
    if (view->y) hint(canvas, font, &hx, y + h - 48, "Y", view->y);
    if (view->b) hint(canvas, font, &hx, y + h - 48, "B", view->b);
}

// ---- journal lines, shared by the run and the journal ----

static uint32_t level_color(char level)
{
    switch (level) {
    case 'E': return C_CORAL;
    case 'W': return C_AMBER;
    case 'D': return C_BLUE;
    case 'V': return C_VIOLET;
    default:  return C_TEAL;
    }
}

// The time, the level's letter in its colour, the module, then the text: red for
// an error, amber for a warning, quieter for Debug and Verbose.
static void record(Canvas *canvas, Font *font, int x, int y, int width, const char *time, char level, const char *module, const char *text)
{
    say(canvas, font, x, y, time, 13, C_FAINT);
    const char letter[2] = {level, '\0'};
    say(canvas, font, x + 100, y, letter, 13, level_color(level));
    fit(canvas, font, x + 120, y, 56, module, 13, C_MUTED);
    const uint32_t color = level == 'E' ? C_CORAL : level == 'W' ? C_AMBER : level == 'D' ? C_MUTED : level == 'V' ? C_FAINT : C_TEXT;
    fit(canvas, font, x + 184, y, width - 184, text, 14, color);
}

// ---- a run ----

unsigned probe_view_percent(const ProbeRun *run)
{
    unsigned total = 0, done = 0;
    for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
        const ProbeRunStatus s = run->status[i];
        if (s == ProbeRun_Off) continue;
        total++;
        if (s == ProbeRun_Ok || s == ProbeRun_Warn || s == ProbeRun_Fail || s == ProbeRun_Skipped) done++;
    }
    return total ? done * 100u / total : 0;
}

void probe_view_run(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeRun *run, bool finished)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    const ProbeRunStatus worst = probe_run_worst(run);
    const uint32_t tone = !finished ? C_BLUE : worst == ProbeRun_Fail ? C_CORAL : worst == ProbeRun_Warn ? C_AMBER : C_TEAL;
    header(canvas, font, flavor, version, finished ? "Finished" : "Running", tone, -1);
    gfx_glass(canvas, 40, TOP, PAGE_W - 80, 446, 20, C_GLASS, C_EDGE);

    const int pitch = 18, lines = PROBE_TAIL_LINES;
    const unsigned shown = run->tail_total < (unsigned)lines ? run->tail_total : (unsigned)lines;
    int y = TOP + 8;
    for (unsigned k = 0; k < shown; k++) {
        const unsigned at = (run->tail_total - shown + k) % PROBE_TAIL_LINES;
        record(canvas, font, 62, y, PAGE_W - 124, run->tail_time[at], run->tail_level[at], run->tail_module[at], run->tail[at]);
        y += pitch;
    }

    const int cy = 562;
    gfx_glass(canvas, 40, cy, PAGE_W - 80, 86, 20, C_GLASS, C_EDGE);
    char msg[200];
    if (finished) {
        unsigned e = 0, w = 0;
        for (size_t i = 0; i < PROBE_TEST_COUNT; i++) {
            e += run->errors[i];
            w += run->warnings[i];
        }
        say(canvas, title, 64, cy + 14, worst == ProbeRun_Fail ? "Finished, with errors" : worst == ProbeRun_Warn ? "Finished, with refusals" : "Finished, all good", 24, tone);
        snprintf(msg, sizeof(msg), "%u errors, %u warnings. The report and the log are on the SD card.", e, w);
        say(canvas, font, 64, cy + 52, msg, 14, C_MUTED);
    } else {
        if (run->current < PROBE_TEST_COUNT) snprintf(msg, sizeof(msg), "%s  %s", PROBE_TESTS[run->current].id, PROBE_TESTS[run->current].title);
        else snprintf(msg, sizeof(msg), "Starting...");
        fit(canvas, title, 64, cy + 16, PAGE_W - 280, msg, 19, C_TEXT);
        const unsigned pct = probe_view_percent(run);
        char p[16];
        snprintf(p, sizeof(p), "%u%%", pct);
        right(canvas, title, PAGE_W - 64, cy + 12, p, 24, C_TEXT);
        const int bw = PAGE_W - 128;
        gfx_round_rect(canvas, 64, cy + 56, bw, 10, 5, C_TRACK);
        if (pct) gfx_brand_pill(canvas, 64, cy + 56, bw * (int)pct / 100 < 10 ? 10 : bw * (int)pct / 100, 10, bw);
    }
    foot(canvas);
    int hx = 40;
    if (finished) {
        hint(canvas, font, &hx, FOOT_Y, "A", "back to the list");
        hint(canvas, font, &hx, FOOT_Y, "X", "what the apps could do");
        hint(canvas, font, &hx, FOOT_Y, "R", "journal");
        hint(canvas, font, &hx, FOOT_Y, "+", "quit");
    } else if (run->current < PROBE_TEST_COUNT && PROBE_TESTS[run->current].person) {
        hint(canvas, font, &hx, FOOT_Y, "B", "skip this trial");
    }
}

// ---- what the apps could do ----

#define APP_W 592
#define APP_ROW 35
#define APP_ROWS 14

size_t probe_view_apps_scroll_max(void)
{
    size_t most = 0;
    for (int app = 0; app < ProbeProduct_Count; app++) {
        size_t rows = 0;
        for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) rows += PROBE_FEATURES[i].app == (ProbeProduct)app;
        if (rows > most) most = rows;
    }
    return most > APP_ROWS ? most - APP_ROWS : 0;
}

void probe_view_apps(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeFacts *facts, const ProbeFacts *plugin,
                     size_t scroll)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, facts ? "Last run" : "Ready", facts ? C_BLUE : C_TEAL, ProbeTab_Apps);

    static const ProbeFacts NONE;
    for (int app = 0; app < ProbeProduct_Count; app++) {
        const int x = 40 + app * (APP_W + 16);
        gfx_glass(canvas, x, TOP, APP_W, 544, 20, C_GLASS, C_EDGE);
        say(canvas, title, x + 20, TOP + 12, probe_product_name((ProbeProduct)app), 22, C_TEXT);
        unsigned counts[3];
        probe_apps_count(facts ? facts : &NONE, (ProbeProduct)app, counts);
        char sum[96];
        if (facts) snprintf(sum, sizeof(sum), "%u possible  ·  %u impossible  ·  %u not measured", counts[ProbeCan_Yes],
                            counts[ProbeCan_No], counts[ProbeCan_NotMeasured]);
        else snprintf(sum, sizeof(sum), "no run yet");
        right(canvas, font, x + APP_W - 20, TOP + 19, sum, 13, C_MUTED);

        size_t total = 0;
        for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) total += PROBE_FEATURES[i].app == (ProbeProduct)app;
        const size_t skip = total <= APP_ROWS ? 0 : scroll < total - APP_ROWS ? scroll : total - APP_ROWS;
        int y = TOP + 46;
        size_t row = 0;
        for (size_t i = 0; i < PROBE_FEATURE_COUNT; i++) {
            const ProbeFeature *f = &PROBE_FEATURES[i];
            if (f->app != (ProbeProduct)app) continue;
            const size_t at = row++;
            if (at < skip || at >= skip + APP_ROWS) continue;
            char why[PROBE_WHY_MAX];
            const ProbeCan can = probe_feature_verdict(f, facts ? facts : &NONE, why, sizeof(why));
            const uint32_t color = can == ProbeCan_Yes ? C_TEAL : can == ProbeCan_No ? C_CORAL : C_MUTED;
            chip(canvas, font, x + 16, y + 7, probe_can_name(can), color);
            int room = APP_W - 146;
            if (plugin) {   // what the same function gets from the plugin, at the end of its line
                char other[PROBE_WHY_MAX], tag[32];
                const ProbeCan p = probe_feature_verdict(f, plugin, other, sizeof(other));
                snprintf(tag, sizeof(tag), "plugin: %s", probe_can_name(p));
                const int w = font_width(font, tag, 13) + 20;
                chip(canvas, font, x + APP_W - 14 - w, y, tag, p == ProbeCan_Yes ? C_TEAL : p == ProbeCan_No ? C_CORAL : C_MUTED);
                room -= w + 6;
            }
            fit(canvas, font, x + 130, y + 1, room, f->name, 15, C_TEXT);
            fit(canvas, font, x + 130, y + 19, APP_W - 146, facts ? why : "run the probe to see it", 12, can == ProbeCan_No ? C_CORAL : C_FAINT);
            y += APP_ROW;
        }
    }
    foot(canvas);
    int hx = 40;
    hint(canvas, font, &hx, FOOT_Y, "L R", "tabs");
    if (probe_view_apps_scroll_max()) hint(canvas, font, &hx, FOOT_Y, "▲▼", "scroll");
    hint(canvas, font, &hx, FOOT_Y, "B", "back");
    char note[PROBE_WHY_MAX + 80] = "What the console lets a program do, not what each app supports.";
    if (facts) {
        char where[PROBE_WHY_MAX];
        probe_platform_line(facts, where, sizeof(where));
        snprintf(note, sizeof(note), "%s  ·  What a program may do, not what each app supports.", where);
    }
    right(canvas, font, PAGE_W - 40, FOOT_Y + 4, note, 14, C_MUTED);
}

// ---- two reports ----

#define REPORT_ROW 44

void probe_view_reports(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeList *list, size_t cursor, int picked)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, "Ready", C_TEAL, ProbeTab_Compare);
    gfx_glass(canvas, 40, TOP, PAGE_W - 80, 544, 20, C_GLASS, C_EDGE);
    say(canvas, title, 64, TOP + 14, picked < 0 ? "Choose a first report" : "Now the one to compare it with", 22, C_TEXT);
    right(canvas, font, PAGE_W - 64, TOP + 20, "Reads the files only: no trial runs.", 13, C_MUTED);

    const size_t first = cursor >= PROBE_VIEW_REPORT_ROWS ? cursor + 1 - PROBE_VIEW_REPORT_ROWS : 0;
    for (size_t row = 0; row < PROBE_VIEW_REPORT_ROWS && first + row < list->count; row++) {
        const size_t i = first + row;
        const ProbeListed *r = &list->items[i];
        const int y = TOP + 52 + (int)row * REPORT_ROW;
        const bool ok = r->kind == ProbeFile_Ok;
        if ((int)i == picked) gfx_round_rect(canvas, 52, y + 2, PAGE_W - 104, REPORT_ROW - 4, 12, rgba(63, 224, 189, 40));
        if (i == cursor) {
            gfx_round_rect(canvas, 52, y + 2, PAGE_W - 104, REPORT_ROW - 4, 12, C_FOCUS);
            gfx_outline(canvas, 52, y + 2, PAGE_W - 104, REPORT_ROW - 4, 12, C_TEAL, 2.0f);
        }
        checkbox(canvas, 68, y + 12, (int)i == picked, false);
        if (ok) {
            char date[32], about[96];
            probe_utc_text(r->utc, date, sizeof(date));
            say(canvas, title, 104, y + 11, r->console, 18, C_TEXT);
            snprintf(about, sizeof(about), "firmware %s", r->firmware[0] ? r->firmware : "unknown");
            fit(canvas, font, 220, y + 13, 190, about, 15, C_TEXT);
            say(canvas, font, 424, y + 13, date, 15, C_MUTED);
            fit(canvas, font, 650, y + 13, 170, r->version, 13, C_FAINT);
            fit(canvas, font, 836, y + 14, PAGE_W - 836 - 68, r->name, 13, C_FAINT);
        } else {
            chip(canvas, font, 104, y + 11, probe_file_kind_why(r->kind), C_AMBER);
            fit(canvas, font, 300, y + 13, PAGE_W - 368, r->name, 15, C_FAINT);
        }
    }

    size_t usable = 0;
    for (size_t i = 0; i < list->count; i++) usable += list->items[i].kind == ProbeFile_Ok;
    if (usable < 2) {
        const int y = TOP + 80 + (int)(list->count < 6 ? list->count : 6) * REPORT_ROW;
        say(canvas, title, 64, y, "Two reports are needed.", 20, C_AMBER);
        wrapped(canvas, font, 64, y + 36, PAGE_W - 128,
                "Run the probe again, or copy the report of another console into /config/boreale/probe/ on this SD card. "
                "Give the copy its own name, ending in .report.txt.", 15, C_MUTED);
    } else if (list->more) {
        char more[64];
        snprintf(more, sizeof(more), "%u more files are not listed.", (unsigned)list->more);
        say(canvas, font, 64, TOP + 544 - 28, more, 13, C_MUTED);
    }
    foot(canvas);
    int x = 40;
    hint(canvas, font, &x, FOOT_Y, "A", "choose");
    hint(canvas, font, &x, FOOT_Y, "X", "read again");
    hint(canvas, font, &x, FOOT_Y, "L R", "tabs");
    hint(canvas, font, &x, FOOT_Y, "B", picked < 0 ? "back" : "choose again");
}

static uint32_t tone_color(ProbeTone tone)
{
    switch (tone) {
    case ProbeTone_Good:  return C_TEAL;
    case ProbeTone_Bad:   return C_CORAL;
    case ProbeTone_Warn:  return C_AMBER;
    case ProbeTone_Faint: return C_FAINT;
    default:              return C_TEXT;
    }
}

static void report_card(Canvas *canvas, Font *font, Font *title, int x, const char *letter, const ProbeListed *r, uint32_t edge)
{
    gfx_glass(canvas, x, TOP, 346, 92, 20, C_GLASS, C_EDGE);
    gfx_round_rect(canvas, x + 16, TOP + 16, 30, 30, 9, edge);
    say(canvas, title, x + 24, TOP + 20, letter, 18, C_INK);
    char head[64], date[32];
    snprintf(head, sizeof(head), "%s  ·  %s", r->console, r->firmware[0] ? r->firmware : "?");
    fit(canvas, title, x + 58, TOP + 20, 272, head, 18, C_TEXT);
    probe_utc_text(r->utc, date, sizeof(date));
    say(canvas, font, x + 16, TOP + 52, date, 13, C_MUTED);
    fit(canvas, font, x + 16, TOP + 70, 314, r->name, 12, C_FAINT);
}

#define CMP_ROW 30

size_t probe_view_compare(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeDiff *diff, const ProbeListed *a,
                          const ProbeListed *b, size_t first)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, "Compared", C_BLUE, ProbeTab_Compare);

    gfx_glass(canvas, 40, TOP, 484, 92, 20, C_GLASS, C_EDGE);
    char big[64], sub[96];
    if (diff->differences) snprintf(big, sizeof(big), "%u difference%s", (unsigned)diff->differences, diff->differences == 1 ? "" : "s");
    else snprintf(big, sizeof(big), "No difference");
    say(canvas, title, 64, TOP + 14, big, 28, diff->differences ? C_TEXT : C_TEAL);
    const size_t apps = diff->in_section[ProbeSection_Apps];
    if (apps) snprintf(sub, sizeof(sub), "%u change%s for PlayGuard and Pulka", (unsigned)apps, apps == 1 ? "" : "s");
    else snprintf(sub, sizeof(sub), "Nothing measured on both changes for the apps");
    fit(canvas, font, 64, TOP + 60, 440, sub, 15, apps ? C_AMBER : C_MUTED);
    report_card(canvas, font, title, 540, "A", a, C_BLUE);
    report_card(canvas, font, title, 894, "B", b, C_VIOLET);

    gfx_glass(canvas, 40, TOP + 102, PAGE_W - 80, 446, 20, C_GLASS, C_EDGE);
    size_t line = 0;
    ProbeSection section = ProbeSection_Count;
    int y = TOP + 112;
    for (size_t i = 0; i < diff->count; i++) {
        const ProbeDiffRow *r = &diff->rows[i];
        if (r->section != section) {
            section = r->section;
            if (line >= first && line < first + PROBE_VIEW_COMPARE_ROWS) {
                say(canvas, title, 64, y + 7, probe_section_name(section), 15, section == ProbeSection_Unmeasured ? C_MUTED : C_TEAL);
                gfx_rect(canvas, 64, y + CMP_ROW - 3, PAGE_W - 128, 1, C_EDGE);
                y += CMP_ROW;
            }
            line++;
        }
        if (line >= first && line < first + PROBE_VIEW_COMPARE_ROWS) {
            const bool faint = r->section == ProbeSection_Unmeasured;
            fit(canvas, font, 64, y + 7, 462, r->label, 14, faint ? C_MUTED : C_TEXT);
            fit(canvas, font, 540, y + 7, 340, r->a, 14, faint ? C_FAINT : tone_color(r->tone_a));
            fit(canvas, font, 894, y + 7, 320, r->b, 14, faint ? C_FAINT : tone_color(r->tone_b));
            y += CMP_ROW;
        }
        line++;
    }
    if (!diff->count) {
        say(canvas, title, 64, TOP + 140, "These two reports say the same thing.", 22, C_TEXT);
        say(canvas, font, 64, TOP + 180, "Times and durations are not compared.", 15, C_MUTED);
    }
    foot(canvas);
    int x = 40;
    hint(canvas, font, &x, FOOT_Y, "Up Down", "scroll");
    hint(canvas, font, &x, FOOT_Y, "L R", "tabs");
    hint(canvas, font, &x, FOOT_Y, "B", "other reports");
    if (line) {
        char pos[64];
        const size_t last = first + PROBE_VIEW_COMPARE_ROWS < line ? first + PROBE_VIEW_COMPARE_ROWS : line;
        snprintf(pos, sizeof(pos), "lines %u-%u of %u", (unsigned)first + 1, (unsigned)last, (unsigned)line);
        right(canvas, font, PAGE_W - 40, FOOT_Y + 4, pos, 14, C_TEXT);
    }
    return line;
}

// ---- the journal ----

static const char *const LEVEL_NAMES[] = {"Error", "Warning", "Info", "Debug", "Verbose"};

static void column_row(Canvas *canvas, Font *font, Font *title, int y, int h, const char *key, const char *label, const char *value, bool held)
{
    if (held) {
        gfx_round_rect(canvas, 966, y, 264, h, 12, C_FOCUS);
        gfx_outline(canvas, 966, y, 264, h, 12, C_TEAL, 2.0f);
    }
    if (value) {
        say(canvas, font, 980, y + 7, label, 13, C_MUTED);
        fit(canvas, title, 980, y + 25, 200, value, 18, C_TEXT);
    } else {
        say(canvas, font, 980, y + (h - 20) / 2, label, 16, C_TEXT);
    }
    if (key) keycap(canvas, font, 1186, y + (h - 26) / 2, 32, key);
}

void probe_view_journal(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeJournal *journal, const char *source, size_t first, size_t cursor, int column)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, "Ready", C_TEAL, ProbeTab_Journal);
    gfx_glass(canvas, 40, TOP, 900, 544, 20, C_GLASS, C_EDGE);
    for (size_t row = 0; row < PROBE_VIEW_JOURNAL_ROWS && first + row < journal->shown_count; row++) {
        const ProbeJournalLine *l = &journal->lines[journal->shown[first + row]];
        const int y = TOP + 8 + (int)row * 24;
        if (first + row == cursor) {
            gfx_round_rect(canvas, 48, y, 884, 24, 8, C_FOCUS);
            if (column < 0) gfx_outline(canvas, 48, y, 884, 24, 8, C_TEAL, 1.5f);
        }
        record(canvas, font, 62, y + 3, 862, l->time, bl_log_level_char(l->level), l->module, l->text);
    }
    if (!journal->shown_count)
        say(canvas, font, 62, TOP + 24, journal->count ? "No line of this kind." : "Nothing is logged yet: run the probe once.", 16, C_MUTED);

    gfx_glass(canvas, 956, TOP, 284, 544, 20, C_GLASS, C_EDGE);
    column_row(canvas, font, title, TOP + 12, 54, NULL, "Run", source, column == ProbeColumn_Run);
    column_row(canvas, font, title, TOP + 72, 54, "ZL", "Level shown", LEVEL_NAMES[journal->max_level], column == ProbeColumn_Level);
    column_row(canvas, font, title, TOP + 132, 54, "ZR", "Module", *journal->module ? journal->module : "All", column == ProbeColumn_Module);
    column_row(canvas, font, title, TOP + 196, 40, NULL, "Next error", NULL, column == ProbeColumn_NextError);
    column_row(canvas, font, title, TOP + 240, 40, NULL, "Go to the last line", NULL, column == ProbeColumn_LastLine);
    char buf[64];
    snprintf(buf, sizeof(buf), "%u of %u lines", (unsigned)journal->shown_count, (unsigned)journal->count);
    say(canvas, font, 980, TOP + 440, buf, 14, C_MUTED);
    snprintf(buf, sizeof(buf), "%u error%s", (unsigned)journal->errors, journal->errors == 1 ? "" : "s");
    say(canvas, title, 980, TOP + 468, buf, 18, journal->errors ? C_CORAL : C_TEXT);
    snprintf(buf, sizeof(buf), "%u warning%s", (unsigned)journal->warnings, journal->warnings == 1 ? "" : "s");
    say(canvas, title, 980, TOP + 496, buf, 18, journal->warnings ? C_AMBER : C_TEXT);
    foot(canvas);
    int x = 40;
    hint(canvas, font, &x, FOOT_Y, "A", column < 0 ? "open the line" : "choose");
    hint(canvas, font, &x, FOOT_Y, "X", "read again");
    hint(canvas, font, &x, FOOT_Y, "Left Right", "lines or column");
    hint(canvas, font, &x, FOOT_Y, "B", "back");
}

void probe_view_picker(Canvas *canvas, Font *font, const char *title_text, const char *const *options, size_t count, size_t cursor)
{
    Font *title = title_font(font);
    const size_t rows = count < 12 ? count : 12;
    const size_t first = cursor >= rows ? cursor - rows + 1 : 0;
    const int w = 440, h = 118 + (int)rows * 36, x = (PAGE_W - w) / 2, y = (PAGE_H - h) / 2;
    dialog(canvas, x, y, w, h, C_EDGE);
    say(canvas, title, x + 28, y + 18, title_text, 22, C_TEXT);
    for (size_t i = 0; i < rows; i++) {
        const int ry = y + 56 + (int)i * 36;
        if (first + i == cursor) {
            gfx_round_rect(canvas, x + 16, ry, w - 32, 34, 12, C_FOCUS);
            gfx_outline(canvas, x + 16, ry, w - 32, 34, 12, C_TEAL, 2.0f);
        }
        say(canvas, font, x + 34, ry + 7, options[first + i], 16, C_TEXT);
    }
    int hx = x + 28;
    hint(canvas, font, &hx, y + h - 46, "A", "choose");
    hint(canvas, font, &hx, y + h - 46, "B", "cancel");
}

void probe_view_line(Canvas *canvas, Font *font, const ProbeJournalLine *line)
{
    Font *title = title_font(font);
    const int w = 900, h = 400, x = (PAGE_W - w) / 2, y = (PAGE_H - h) / 2;
    dialog(canvas, x, y, w, h, C_EDGE);
    char head[80];
    snprintf(head, sizeof(head), "%s  ·  %s  ·  %s", line->time[0] ? line->time : "--:--:--", LEVEL_NAMES[line->level], line->module[0] ? line->module : "-");
    say(canvas, title, x + 32, y + 24, head, 18, level_color(bl_log_level_char(line->level)));
    wrapped(canvas, font, x + 32, y + 68, w - 64, line->text, 17, C_TEXT);
    int hx = x + 32;
    hint(canvas, font, &hx, y + h - 46, "B", "close");
}

// ---- a text file ----

size_t probe_view_text(Canvas *canvas, Font *font, const char *flavor, const char *version, ProbeTab tab, const char *text, size_t first)
{
    frame_begin(canvas);
    header(canvas, font, flavor, version, tab == ProbeTab_About ? "About" : "Last run", C_BLUE, tab);
    gfx_glass(canvas, 40, TOP, PAGE_W - 80, 544, 20, C_GLASS_2, C_EDGE);
    size_t total = 0, row = 0;
    const int x0 = 66, pitch = 20;
    int y = TOP + 12;
    for (const char *p = text ? text : ""; *p; total++) {
        const char *end = strchr(p, '\n');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (total >= first && row < PROBE_VIEW_TEXT_ROWS) {
            char line[200];
            const size_t k = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
            memcpy(line, p, k);
            line[k] = '\0';
            if (k) fit(canvas, font, x0, y, PAGE_W - 132, line, 14, strncmp(line, "Overall", 7) == 0 ? C_AMBER : C_TEXT);
            y += pitch;
            row++;
        }
        p += n + (end ? 1 : 0);
    }
    if (!total) say(canvas, font, x0, TOP + 24, "There is no report on the SD card yet: run the probe once.", 16, C_MUTED);
    foot(canvas);
    int x = 40;
    hint(canvas, font, &x, FOOT_Y, "Up Down", "scroll");
    hint(canvas, font, &x, FOOT_Y, "B", "back");
    if (tab == ProbeTab_About) hint(canvas, font, &x, FOOT_Y, "A", "updates");
    if (tab == ProbeTab_Report && total) hint(canvas, font, &x, FOOT_Y, "Y", "QR code");
    char pos[64];
    snprintf(pos, sizeof(pos), "lines %u-%u of %u", (unsigned)(total ? first + 1 : 0), (unsigned)(first + row), (unsigned)total);
    right(canvas, font, PAGE_W - 40, FOOT_Y + 4, pos, 14, C_TEXT);
    return total;
}

// ---- the report as a QR code ----

#define QR_SIDE  540   // the white square, quiet zone included
#define QR_QUIET 4

void probe_view_share(Canvas *canvas, Font *font, const char *flavor, const char *version, const ProbeShare *share, size_t page)
{
    Font *title = title_font(font);
    frame_begin(canvas);
    header(canvas, font, flavor, version, "Last run", C_BLUE, ProbeTab_Report);

    uint8_t qr[PROBE_SHARE_QR_LEN];
    const bool drawn = share && page < share->count && probe_share_encode(share->page[page], qr);
    const int gx = 40, gy = TOP;
    if (drawn) {
        const int size = qrcodegen_getSize(qr);
        const int module = QR_SIDE / (size + 2 * QR_QUIET);
        const int white = module * (size + 2 * QR_QUIET);
        const int x0 = gx + (QR_SIDE - white) / 2, y0 = gy + (QR_SIDE - white) / 2;
        gfx_round_rect(canvas, gx, gy, QR_SIDE, QR_SIDE, 20, rgba(255, 255, 255, 255));
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                if (qrcodegen_getModule(qr, x, y))
                    gfx_rect(canvas, x0 + (x + QR_QUIET) * module, y0 + (y + QR_QUIET) * module, module, module, rgba(0, 0, 0, 255));
    } else {
        gfx_glass(canvas, gx, gy, QR_SIDE, QR_SIDE, 20, C_GLASS, C_EDGE);
    }

    const int px = gx + QR_SIDE + 16, pw = PAGE_W - 40 - px;
    gfx_glass(canvas, px, gy, pw, QR_SIDE, 20, C_GLASS, C_EDGE);
    const int tx = px + 28, tw = pw - 56;
    if (drawn) {
        say(canvas, title, tx, gy + 24, "Scan it with your phone", 26, C_TEXT);
        int y = wrapped(canvas, font, tx, gy + 70, tw,
                        "Any camera app reads it: it is plain text. Nothing is sent anywhere, the console stays offline.", 16, C_MUTED);
        y += 14;
        say(canvas, title, tx, y, "In the code", 17, C_TEAL);
        y = wrapped(canvas, font, tx, y + 30, tw,
                    "The console and its firmware, what PlayGuard and Pulka could do, each trial's state, the result codes and the measures.",
                    15, C_TEXT);
        y += 14;
        say(canvas, title, tx, y, "Not in it", 17, C_AMBER);
        wrapped(canvas, font, tx, y + 30, tw,
                "No play time, game, name or address. For the whole report and its log, copy the files from the SD card.", 15, C_TEXT);
        if (share->count > 1) {
            char pos[32];
            snprintf(pos, sizeof(pos), "Code %u of %u", (unsigned)page + 1, (unsigned)share->count);
            say(canvas, title, tx, gy + QR_SIDE - 88, pos, 30, C_TEXT);
            say(canvas, font, tx, gy + QR_SIDE - 44, share->cut ? "Too long: the end is left out." : "Scan them all, in any order.", 14,
                share->cut ? C_AMBER : C_MUTED);
        }
    } else {
        say(canvas, title, tx, gy + 24, "No code to show", 26, C_AMBER);
        wrapped(canvas, font, tx, gy + 70, tw, "The report on the SD card is missing or not whole. Run the probe again.", 16, C_TEXT);
    }
    foot(canvas);
    int x = 40;
    if (share && share->count > 1) hint(canvas, font, &x, FOOT_Y, "Left Right", "other code");
    hint(canvas, font, &x, FOOT_Y, "B", "back to the report");
}
