// Native PS5 performance overlay: FPS and frame time (FPS mode), plus the console's CPU/SoC clocks, temperatures,
// fan and power rails, and the last two seconds of frame times (Full mode). The desktop's ImGui overlay is not linked
// into the PS5 title, so this draws its own compact dark panel with runtime/nvn/glyphs.c's Fira Sans line rasterizer.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "perf_overlay.h"
#include "perfmon_ps5.h"
#include "../perfmon.h"
#include "../rt.h"
#include "../settings.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "../nvn/glyphs.h"
}

namespace {

struct Color {
    uint8_t r, g, b;
};

const Color kBg = {10, 16, 15};
const Color kBorder = {46, 78, 67};
const Color kAccent = {78, 203, 142};
const Color kText = {239, 244, 240};
const Color kMuted = {143, 165, 155};
const Color kGreen = {95, 211, 141};
const Color kCyan = {76, 194, 224};
const Color kOrange = {242, 166, 90};
const Color kRed = {242, 100, 92};
const Color kGraphBg = {6, 10, 9};
const Color kGrid = {31, 50, 43};

struct Canvas {
    uint8_t *px;
    int w, h;
    bool bgra;
};

Canvas g_canvas;
uint32_t g_canvas_cap;
int g_canvas_w, g_canvas_h;
int g_margin;
bool g_font_warned;
int g_last_logged_mode = -1;

inline void store_pixel(const Canvas &c, uint8_t *d, Color col, uint8_t a = 255) {
    if (a == 255) {
        d[0] = c.bgra ? col.b : col.r;
        d[1] = col.g;
        d[2] = c.bgra ? col.r : col.b;
        d[3] = 255;
        return;
    }
    uint8_t dr = c.bgra ? d[2] : d[0], dg = d[1], db = c.bgra ? d[0] : d[2];
    unsigned inv = 255 - a;
    d[0] = c.bgra ? (uint8_t)((col.b * a + db * inv + 127) / 255) : (uint8_t)((col.r * a + dr * inv + 127) / 255);
    d[1] = (uint8_t)((col.g * a + dg * inv + 127) / 255);
    d[2] = c.bgra ? (uint8_t)((col.r * a + dr * inv + 127) / 255) : (uint8_t)((col.b * a + db * inv + 127) / 255);
    d[3] = 255;
}

inline void blend_pixel(const Canvas &c, int x, int y, Color col, uint8_t a = 255) {
    if (x < 0 || y < 0 || x >= c.w || y >= c.h) return;
    store_pixel(c, c.px + ((size_t)y * (size_t)c.w + (size_t)x) * 4, col, a);
}

void fill_rect(const Canvas &c, int x, int y, int w, int h, Color col) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > c.w) w = c.w - x;
    if (y + h > c.h) h = c.h - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = 0; yy < h; yy++) {
        uint8_t *d = c.px + ((size_t)(y + yy) * (size_t)c.w + (size_t)x) * 4;
        if (c.bgra)
            for (int xx = 0; xx < w; xx++, d += 4) { d[0] = col.b; d[1] = col.g; d[2] = col.r; d[3] = 255; }
        else
            for (int xx = 0; xx < w; xx++, d += 4) { d[0] = col.r; d[1] = col.g; d[2] = col.b; d[3] = 255; }
    }
}

void stroke_rect(const Canvas &c, int x, int y, int w, int h, Color col, int t = 1) {
    fill_rect(c, x, y, w, t, col);
    fill_rect(c, x, y + h - t, w, t, col);
    fill_rect(c, x, y, t, h, col);
    fill_rect(c, x + w - t, y, t, h, col);
}

// Draws one text line with its top-left at (x, y); returns its rasterized size (0 when the font is unavailable).
void draw_text(const Canvas &c, const char *s, int x, int y, float cap, float max_w, Color col, int *out_w = nullptr,
               int *out_h = nullptr, bool center_vertical = false, int center_y = 0, int center_h = 0) {
    int w = 0, h = 0;
    uint8_t *cov = glyphs_text_line(s, cap, max_w, &w, &h);
    if (!cov) {
        if (!g_font_warned) {
            g_font_warned = true;
            LOG("[perf] overlay: Fira Sans is unavailable, drawing the panel without text\n");
        }
        if (out_w) *out_w = 0;
        if (out_h) *out_h = 0;
        return;
    }
    if (center_vertical) y = center_y + (center_h - h) / 2;
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint8_t a = cov[(size_t)yy * (size_t)w + (size_t)xx];
            if (a) blend_pixel(c, x + xx, y + yy, col, a);
        }
    free(cov);
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

void draw_graph(const Canvas &c, int x, int y, int w, int h, const PerfStats &s, float sc) {
    fill_rect(c, x, y, w, h, kGraphBg);
    stroke_rect(c, x, y, w, h, kGrid);
    float top = 50.0f;
    if (s.frame_ms_max > top) top = ceilf(s.frame_ms_max / 10.0f) * 10.0f;
    float mark = 16.667f;
    for (int k = 1; k <= 2; k++) {
        float ms = mark * (float)k;
        if (ms >= top) break;
        int gy = y + h - (int)lroundf(ms / top * (float)(h - 2)) - 1;
        if (gy > y && gy < y + h - 1)
            for (int gx = x + 2; gx < x + w - 2; gx += (sc >= 1.25f ? 4 : 3)) fill_rect(c, gx, gy, 2, 1, kGrid);
    }
    fill_rect(c, x + 1, y + h - 1, w - 2, 1, kAccent);
    int bar_w = (w - 4) / PERF_HISTORY;
    if (bar_w < 1) bar_w = 1;
    int bars = (w - 4) / bar_w;
    if (bars > PERF_HISTORY) bars = PERF_HISTORY;
    for (int i = 0; i < bars; i++) {
        float ms = s.frame_ms[PERF_HISTORY - bars + i];
        if (!(ms > 0)) continue;
        float frac = ms / top;
        if (frac > 1.0f) frac = 1.0f;
        int bh = (int)lroundf(frac * (float)(h - 4));
        if (bh < 1) bh = 1;
        Color col = ms <= 18.0f ? kGreen : ms <= 25.0f ? kOrange : kRed;
        if (ms > 18.0f && ms <= 25.0f) col = (Color){232, 205, 92};
        fill_rect(c, x + 2 + i * bar_w, y + h - 2 - bh, bar_w > 2 ? bar_w - 1 : bar_w, bh, col);
    }
}

void fmt_val(char *buf, size_t cap, const char *fmt, float v) {
    if (v >= 0) snprintf(buf, cap, fmt, (double)v);
    else snprintf(buf, cap, "--");
}

bool build_fps_panel(const PerfStats &s, float sc, bool bgra) {
    float cap = 21.0f * sc;
    int panel_w = (int)lroundf(300.0f * sc);
    int panel_h = (int)lroundf(cap * 2.0f + 16.0f * sc);
    if (panel_h < 28) panel_h = 28;
    if (panel_w < 140) panel_w = 140;
    size_t bytes = (size_t)panel_w * (size_t)panel_h * 4;
    if (bytes > g_canvas_cap) {
        uint8_t *p = (uint8_t *)realloc(g_canvas.px, bytes);
        if (!p) return false;
        g_canvas.px = p;
        g_canvas_cap = (uint32_t)bytes;
    }
    g_canvas.w = panel_w;
    g_canvas.h = panel_h;
    g_canvas.bgra = bgra;
    Canvas &c = g_canvas;
    fill_rect(c, 0, 0, panel_w, panel_h, kBg);
    stroke_rect(c, 0, 0, panel_w, panel_h, kBorder);
    fill_rect(c, 0, 0, (int)lroundf(4.0f * sc), panel_h, kAccent);
    int pad = (int)lroundf(12.0f * sc);
    char line[96];
    snprintf(line, sizeof line, "%.1f FPS   %.1f ms", (double)(s.fps + s.fps_generated), (double)s.frame_ms_avg);
    draw_text(c, line, pad, 0, cap, (float)(panel_w - pad * 2), kText, nullptr, nullptr, true, 0, panel_h);
    g_canvas_w = panel_w;
    g_canvas_h = panel_h;
    return true;
}

bool build_full_panel(const PerfStats &s, const Ps5PerfExtra &x, float sc, bool bgra) {
    int panel_w = (int)lroundf(620.0f * sc);
    if (panel_w > 1016) panel_w = 1016;
    if (panel_w < 260) panel_w = 260;
    int pad = (int)lroundf(14.0f * sc);
    int gap = (int)lroundf(7.0f * sc);
    int header_cap = (int)lroundf(29.0f * sc);
    int body_cap = (int)lroundf(16.0f * sc);
    int header_h = (int)lroundf((float)header_cap * 1.95f);
    int line_h = (int)lroundf((float)body_cap * 2.1f) + 1;
    int graph_h = (int)lroundf(70.0f * sc);
    int panel_h = pad * 2 + header_h + gap + graph_h + gap + line_h * 3;
    if (panel_h > 590) panel_h = 590;
    if (panel_h < 140) panel_h = 140;
    size_t bytes = (size_t)panel_w * (size_t)panel_h * 4;
    if (bytes > g_canvas_cap) {
        uint8_t *p = (uint8_t *)realloc(g_canvas.px, bytes);
        if (!p) return false;
        g_canvas.px = p;
        g_canvas_cap = (uint32_t)bytes;
    }
    g_canvas.w = panel_w;
    g_canvas.h = panel_h;
    g_canvas.bgra = bgra;
    Canvas &c = g_canvas;
    fill_rect(c, 0, 0, panel_w, panel_h, kBg);
    stroke_rect(c, 0, 0, panel_w, panel_h, kBorder);
    fill_rect(c, 0, 0, (int)lroundf(4.0f * sc), panel_h, kAccent);
    int inner_w = panel_w - pad * 2;
    int y = pad;
    char header[128];
    snprintf(header, sizeof header, "%.1f FPS   %.1f ms avg   max %.1f ms", (double)(s.fps + s.fps_generated),
             (double)s.frame_ms_avg, (double)s.frame_ms_max);
    int hh = 0;
    draw_text(c, header, pad, y, (float)header_cap, (float)inner_w, kText, nullptr, &hh);
    y += hh > 0 ? hh : header_cap + 4;
    y += gap;
    int gh = graph_h;
    if (y + gh > panel_h - pad - line_h * 3) gh = panel_h - pad - line_h * 3 - y;
    if (gh < 16) gh = 16;
    draw_graph(c, pad, y, inner_w, gh, s, sc);
    y += gh + gap;
    char a[48], b[48], cc[48], d[48], e[48], f[48];
    fmt_val(a, sizeof a, "%.0f%%", s.cpu_total_pct);
    fmt_val(b, sizeof b, "%.0f%%", s.cpu_game_pct);
    fmt_val(cc, sizeof cc, "%.0f C", s.cpu_temp_c);
    fmt_val(d, sizeof d, "%.0f MHz", x.cpu_clock_mhz);
    fmt_val(e, sizeof e, "%.0f MHz", s.gpu_clock_mhz);
    fmt_val(f, sizeof f, "%.1f W", s.gpu_power_w);
    char line[192];
    snprintf(line, sizeof line, "CPU %s  game %s  %s  %s", a, b, cc, d);
    draw_text(c, line, pad, y, (float)body_cap, (float)inner_w, kCyan);
    y += line_h;
    char soc[48], fan[48], total[48];
    fmt_val(soc, sizeof soc, "%.0f C", x.soc_temp_c);
    fmt_val(fan, sizeof fan, "%.0f%%", x.fan_pct);
    fmt_val(total, sizeof total, "%.1f W", x.total_power_w);
    snprintf(line, sizeof line, "GPU %s  %s   SoC %s", e, f, soc);
    draw_text(c, line, pad, y, (float)body_cap, (float)inner_w, kGreen);
    y += line_h;
    snprintf(line, sizeof line, "Power %s   fan %s   %d cores", total, fan, x.cpu_cores);
    draw_text(c, line, pad, y, (float)body_cap, (float)inner_w, kMuted);
    g_canvas_w = panel_w;
    g_canvas_h = panel_h;
    return true;
}

}  // namespace

extern "C" void ps5_perf_overlay_reset(void) {
    free(g_canvas.px);
    g_canvas.px = nullptr;
    g_canvas_cap = 0;
    g_canvas_w = g_canvas_h = 0;
    g_margin = 0;
    g_last_logged_mode = -1;
    g_font_warned = false;
    ps5_perfmon_set_sensors(0);
}

extern "C" bool ps5_perf_overlay_get(int target_w, int target_h, bool bgra, const uint8_t **pixels, int *w, int *h,
                                     int *margin, uint32_t *generation) {
    static uint32_t gen;
    static int built_mode = -1, built_bgra = -1, built_tw, built_th;
    static uint64_t built_ns;
    if (!pixels || !w || !h || !margin || !generation) return false;
    int mode = g_settings.perf_overlay;
    if (mode != PERF_FPS && mode != PERF_FULL) mode = PERF_OFF;
    if (mode != g_last_logged_mode) {
        g_last_logged_mode = mode;
        LOG("[perf] overlay %s (%dx%d)\n", mode == PERF_FPS ? "FPS" : mode == PERF_FULL ? "Full" : "Off", target_w,
            target_h);
    }
    if (mode == PERF_OFF) {
        ps5_perfmon_set_sensors(0);
        return false;
    }
    ps5_perfmon_set_sensors(mode == PERF_FULL);
    uint64_t now = plat_now_ns();
    if (mode != built_mode || (int)bgra != built_bgra || target_w != built_tw || target_h != built_th ||
        !g_canvas_w || now - built_ns >= 150000000ull) {
        float sc = (float)target_h / 1440.0f;
        if (sc < 0.65f) sc = 0.65f;
        if (sc > 1.6f) sc = 1.6f;
        int m = (int)lroundf(30.0f * sc);
        PerfStats s;
        perfmon_snapshot(&s);
        bool ok;
        if (mode == PERF_FPS) {
            ok = build_fps_panel(s, sc, bgra);
        } else {
            Ps5PerfExtra x;
            ps5_perfmon_extra(&x);
            ok = build_full_panel(s, x, sc, bgra);
        }
        if (!ok) return false;
        g_margin = m;
        built_mode = mode, built_bgra = (int)bgra, built_tw = target_w, built_th = target_h;
        built_ns = now;
        gen++;
    }
    *pixels = g_canvas.px;
    *w = g_canvas_w;
    *h = g_canvas_h;
    *margin = g_margin;
    *generation = gen;
    return g_canvas.px && g_canvas_w > 0 && g_canvas_h > 0;
}
