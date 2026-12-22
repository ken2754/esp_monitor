#include "ui.h"
#include "config.h"
#include "gfx.h"

#include <math.h>
#include <stdio.h>

static uint16_t temp_color(float c)
{
    if (c >= 75.0f) return COL_TEMP_HOT;
    if (c >= 55.0f) return COL_TEMP_WARM;
    return COL_TEMP_COOL;
}

static void draw_page_dots(uint8_t active_view)
{
    const int y = 123;
    const int start_x = 52;
    const int spacing = 8;
    for (uint8_t i = 0; i < NUM_VIEWS; i++) {
        int x = start_x + i * spacing;
        if (i == active_view) {
            gfx_fill_circle(x, y, 2, COL_TEXT);
        } else {
            gfx_fill_circle(x, y, 1, COL_BORDER);
        }
    }
}

static void draw_degree_ring(int x, int y, uint16_t color)
{
    gfx_circle(x, y, 1, color);
}

static void draw_history_line(int x0, int y0, int w, int h,
                              const history_t *hist, int series,
                              float min_val, float max_val, uint16_t color)
{
    if (!hist || hist->count < 2 || max_val <= min_val) return;

    size_t n = hist->count;
    int prev_x = 0;
    int prev_y = 0;
    bool has_prev = false;

    for (size_t i = 0; i < n; i++) {
        float v = NAN;
        if (series == 0) v = history_get_cpu(hist, i);
        else if (series == 1) v = history_get_temp(hist, i);
        else v = history_get_fan(hist, i);

        if (!isfinite(v)) {
            has_prev = false;
            continue;
        }

        int px = x0 + (w - 1) - (int)(((n - 1 - i) * (size_t)(w - 1)) / (HISTORY_SIZE - 1));
        float norm = (v - min_val) / (max_val - min_val);
        if (norm < 0.0f) norm = 0.0f;
        if (norm > 1.0f) norm = 1.0f;
        int py = y0 + (h - 1) - (int)(norm * (h - 1) + 0.5f);

        if (has_prev) {
            gfx_line(prev_x, prev_y, px, py, color);
        }
        prev_x = px;
        prev_y = py;
        has_prev = true;
    }
}

/* --------------------------------------------------------------------------
 * Waiting Screen
 * -------------------------------------------------------------------------- */
void ui_render_waiting(uint32_t now_ms, uint8_t active_view)
{
    gfx_clear(COL_BG);

    gfx_fill_round_rect(10, 18, 108, 92, 8, COL_CARD);
    gfx_draw_round_rect(10, 18, 108, 92, 8, COL_BORDER);

    uint32_t phase = now_ms % 1600;
    const int cx = 64;
    const int cy = 42;
    if (phase < 400) {
        gfx_circle(cx, cy, 5 + (int)(phase / 50), COL_BORDER);
    } else if (phase < 800) {
        gfx_circle(cx, cy, 5 + (int)((phase - 400) / 50), COL_CPU);
    }
    gfx_fill_circle(cx, cy, 4, (phase < 800) ? COL_CPU : COL_MUTED);

    gfx_text(64, 60, "WAITING", COL_TEXT, 2, GFX_ALIGN_CENTER);
    gfx_text(64, 80, "USB SERIAL", COL_CPU, 1, GFX_ALIGN_CENTER);

    int active_dot = (int)((now_ms / 350) % 3);
    for (int i = 0; i < 3; i++) {
        gfx_fill_circle(56 + i * 8, 96, 2, (i == active_dot) ? COL_TEXT : COL_BORDER);
    }

    draw_page_dots(active_view);
}

/* --------------------------------------------------------------------------
 * View 0: Overview
 * -------------------------------------------------------------------------- */
static void draw_view_overview(const telemetry_t *t)
{
    char buf[32];

    /* Header */
    gfx_text(6, 4, "CPU", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_mhz) {
        snprintf(buf, sizeof(buf), "%.2fGHz", t->cpu_mhz / 1000.0f);
    } else {
        snprintf(buf, sizeof(buf), "--GHz");
    }
    gfx_text(122, 4, buf, COL_CPU, 1, GFX_ALIGN_RIGHT);

    /* Large CPU % */
    if (t->has_cpu) {
        if (t->cpu_pct >= 99.95f) snprintf(buf, sizeof(buf), "100");
        else snprintf(buf, sizeof(buf), "%.0f", t->cpu_pct);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    gfx_text(6, 17, buf, COL_TEXT, 3, GFX_ALIGN_LEFT);
    int pct_x = 8 + gfx_text_width(buf, 3);
    gfx_text(pct_x, 20, "%", COL_MUTED, 1, GFX_ALIGN_LEFT);

    /* Temp readout on right */
    uint16_t tcol = t->has_temp ? temp_color(t->temp_c) : COL_MUTED;
    if (t->has_temp) {
        snprintf(buf, sizeof(buf), "%.0f C", t->temp_c);
        gfx_text(122, 22, buf, tcol, 2, GFX_ALIGN_RIGHT);
        /* Degree ring positioned in the space between digits and 'C' */
        draw_degree_ring(122 - 14, 23, tcol);
    } else {
        gfx_text(122, 22, "--C", COL_MUTED, 2, GFX_ALIGN_RIGHT);
    }

    /* CPU bar */
    gfx_progress_bar(6, 44, 116, 7, t->has_cpu ? t->cpu_pct : 0.0f, COL_CPU, COL_TRACK);

    /* Divider */
    gfx_hline(6, 57, 116, COL_BORDER);

    /* Fan */
    gfx_text(6, 63, "FAN", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_fan) snprintf(buf, sizeof(buf), "%.0f RPM", t->fan_rpm);
    else snprintf(buf, sizeof(buf), "-- RPM");
    gfx_text(122, 63, buf, COL_FAN, 1, GFX_ALIGN_RIGHT);
    gfx_progress_bar(6, 75, 116, 6, telemetry_fan_pct(t), COL_FAN, COL_TRACK);

    /* Memory */
    gfx_text(6, 89, "MEM", COL_MUTED, 1, GFX_ALIGN_LEFT);
    float mp = telemetry_mem_pct(t);
    if (t->has_mem_used && t->has_mem_total) {
        snprintf(buf, sizeof(buf), "%.1f/%.0fG %.0f%%", t->mem_used_gb, t->mem_total_gb, mp);
    } else if (t->has_mem_pct) {
        snprintf(buf, sizeof(buf), "%.0f%%", mp);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    gfx_text(122, 89, buf, COL_MEM, 1, GFX_ALIGN_RIGHT);
    gfx_progress_bar(6, 101, 116, 6, mp, COL_MEM, COL_TRACK);

    /* Subtle GPU / Ambient summary */
    if (t->has_gpu_temp) {
        snprintf(buf, sizeof(buf), "G:%.0fC", t->gpu_temp_c);
        gfx_text(6, 111, buf, COL_MUTED, 1, GFX_ALIGN_LEFT);
    }
    if (t->has_amb_temp) {
        snprintf(buf, sizeof(buf), "A:%.0fC", t->amb_temp_c);
        gfx_text(122, 111, buf, COL_MUTED, 1, GFX_ALIGN_RIGHT);
    }
}

/* --------------------------------------------------------------------------
 * View 1: CPU & Temp Chart
 * -------------------------------------------------------------------------- */
static void draw_view_cpu_temp_chart(const telemetry_t *t, const history_t *hist)
{
    char buf[32];

    gfx_fill_circle(8, 7, 3, COL_CPU);
    gfx_text(15, 4, "CPU", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_cpu) snprintf(buf, sizeof(buf), "%.1f%%", t->cpu_pct);
    else snprintf(buf, sizeof(buf), "--");
    gfx_text(122, 4, buf, COL_CPU, 1, GFX_ALIGN_RIGHT);

    uint16_t tcol = t->has_temp ? temp_color(t->temp_c) : COL_TEMP_WARM;
    gfx_fill_circle(8, 18, 3, tcol);
    gfx_text(15, 15, "TEMP", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_temp) snprintf(buf, sizeof(buf), "%.1fC", t->temp_c);
    else snprintf(buf, sizeof(buf), "--");
    gfx_text(122, 15, buf, tcol, 1, GFX_ALIGN_RIGHT);

    const int cx = 20, cy = 28, cw = 104, ch = 82;
    gfx_fill_rect(cx, cy, cw, ch, COL_CARD);
    gfx_rect(cx, cy, cw, ch, COL_BORDER);

    for (int g = 1; g <= 3; g++) {
        int gy = cy + (ch * g) / 4;
        for (int gx = cx + 2; gx < cx + cw - 2; gx += 4) {
            gfx_pixel(gx, gy, COL_BORDER);
        }
    }

    gfx_text(cx - 2, cy + 1, "100", COL_MUTED, 1, GFX_ALIGN_RIGHT);
    gfx_text(cx - 2, cy + ch / 2 - 3, "50", COL_MUTED, 1, GFX_ALIGN_RIGHT);
    gfx_text(cx - 2, cy + ch - 7, "0", COL_MUTED, 1, GFX_ALIGN_RIGHT);

    draw_history_line(cx + 2, cy + 2, cw - 4, ch - 4, hist, 1, 0.0f, 100.0f, tcol);
    draw_history_line(cx + 2, cy + 2, cw - 4, ch - 4, hist, 0, 0.0f, 100.0f, COL_CPU);

    snprintf(buf, sizeof(buf), "-%us", (unsigned)HISTORY_SIZE);
    gfx_text(cx, 112, buf, COL_MUTED, 1, GFX_ALIGN_LEFT);
    gfx_text(cx + cw, 112, "NOW", COL_MUTED, 1, GFX_ALIGN_RIGHT);
}

/* --------------------------------------------------------------------------
 * View 2: Fan & Thermal Chart
 * -------------------------------------------------------------------------- */
static void draw_view_fan_temp_chart(const telemetry_t *t, const history_t *hist)
{
    char buf[32];

    gfx_fill_circle(8, 7, 3, COL_FAN);
    gfx_text(15, 4, "FAN", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_fan) snprintf(buf, sizeof(buf), "%.0f RPM", t->fan_rpm);
    else snprintf(buf, sizeof(buf), "--");
    gfx_text(122, 4, buf, COL_FAN, 1, GFX_ALIGN_RIGHT);

    uint16_t tcol = t->has_temp ? temp_color(t->temp_c) : COL_TEMP_WARM;
    gfx_fill_circle(8, 18, 3, tcol);
    gfx_text(15, 15, "TEMP", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_temp) snprintf(buf, sizeof(buf), "%.1fC", t->temp_c);
    else snprintf(buf, sizeof(buf), "--");
    gfx_text(122, 15, buf, tcol, 1, GFX_ALIGN_RIGHT);

    const int cx = 20, cy = 28, cw = 104, ch = 66;
    gfx_fill_rect(cx, cy, cw, ch, COL_CARD);
    gfx_rect(cx, cy, cw, ch, COL_BORDER);

    for (int g = 1; g <= 3; g++) {
        int gy = cy + (ch * g) / 4;
        for (int gx = cx + 2; gx < cx + cw - 2; gx += 4) {
            gfx_pixel(gx, gy, COL_BORDER);
        }
    }

    gfx_text(cx - 2, cy + 1, "100", COL_MUTED, 1, GFX_ALIGN_RIGHT);
    gfx_text(cx - 2, cy + ch / 2 - 3, "50", COL_MUTED, 1, GFX_ALIGN_RIGHT);
    gfx_text(cx - 2, cy + ch - 7, "0", COL_MUTED, 1, GFX_ALIGN_RIGHT);

    draw_history_line(cx + 2, cy + 2, cw - 4, ch - 4, hist, 1, 0.0f, 100.0f, tcol);
    draw_history_line(cx + 2, cy + 2, cw - 4, ch - 4, hist, 2, 0.0f, 100.0f, COL_FAN);

    /* GPU & Ambient pills */
    gfx_fill_round_rect(6, 99, 56, 17, 4, COL_CARD);
    gfx_draw_round_rect(6, 99, 56, 17, 4, COL_BORDER);
    if (t->has_gpu_temp) {
        snprintf(buf, sizeof(buf), "GPU %.0fC", t->gpu_temp_c);
        gfx_text(34, 104, buf, COL_GPU, 1, GFX_ALIGN_CENTER);
    } else {
        gfx_text(34, 104, "GPU --", COL_MUTED, 1, GFX_ALIGN_CENTER);
    }

    gfx_fill_round_rect(66, 99, 56, 17, 4, COL_CARD);
    gfx_draw_round_rect(66, 99, 56, 17, 4, COL_BORDER);
    if (t->has_amb_temp) {
        snprintf(buf, sizeof(buf), "AMB %.0fC", t->amb_temp_c);
        gfx_text(94, 104, buf, COL_AMB, 1, GFX_ALIGN_CENTER);
    } else {
        gfx_text(94, 104, "AMB --", COL_MUTED, 1, GFX_ALIGN_CENTER);
    }
}

/* --------------------------------------------------------------------------
 * View 3: Memory & Cores
 * -------------------------------------------------------------------------- */
static void draw_view_mem_cores(const telemetry_t *t)
{
    char buf[32];

    gfx_text(6, 4, "MEM & CORES", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_uptime) {
        uint32_t d = t->uptime_sec / 86400;
        uint32_t h = (t->uptime_sec % 86400) / 3600;
        uint32_t m = (t->uptime_sec % 3600) / 60;
        if (d > 0) snprintf(buf, sizeof(buf), "%lud%luh", (unsigned long)d, (unsigned long)h);
        else snprintf(buf, sizeof(buf), "%luh%lum", (unsigned long)h, (unsigned long)m);
        gfx_text(122, 4, buf, COL_TEXT, 1, GFX_ALIGN_RIGHT);
    }

    /* RAM */
    gfx_text(6, 16, "RAM", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_mem_used && t->has_mem_total) {
        snprintf(buf, sizeof(buf), "%.1f/%.1fG", t->mem_used_gb, t->mem_total_gb);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    gfx_text(122, 16, buf, COL_MEM, 1, GFX_ALIGN_RIGHT);
    gfx_progress_bar(6, 26, 116, 6, telemetry_mem_pct(t), COL_MEM, COL_TRACK);

    /* Swap */
    gfx_text(6, 36, "SWP", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_swap_used && t->has_swap_total) {
        snprintf(buf, sizeof(buf), "%.1f/%.1fG", t->swap_used_gb, t->swap_total_gb);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    gfx_text(122, 36, buf, COL_SWAP, 1, GFX_ALIGN_RIGHT);
    gfx_progress_bar(6, 46, 116, 5, telemetry_swap_pct(t), COL_SWAP, COL_TRACK);

    /* Per-core temperature bars */
    gfx_text(6, 56, "CORES", COL_MUTED, 1, GFX_ALIGN_LEFT);
    float max_core = -999.0f;
    for (uint8_t i = 0; i < t->core_count; i++) {
        if (isfinite(t->core_temps[i]) && t->core_temps[i] > max_core) {
            max_core = t->core_temps[i];
        }
    }
    if (max_core > -900.0f) {
        snprintf(buf, sizeof(buf), "MAX %.0fC", max_core);
        gfx_text(122, 56, buf, temp_color(max_core), 1, GFX_ALIGN_RIGHT);
    }

    const int bar_y = 67, bar_h = 20, col_w = 15, col_gap = 4, start_x = 9;
    for (uint8_t i = 0; i < MAX_CORES; i++) {
        int x = start_x + i * (col_w + col_gap);
        gfx_fill_round_rect(x, bar_y, col_w, bar_h, 2, COL_TRACK);

        if (i < t->core_count && isfinite(t->core_temps[i])) {
            float c = t->core_temps[i];
            float norm = (c - 25.0f) / 70.0f;
            if (norm < 0.08f) norm = 0.08f;
            if (norm > 1.0f) norm = 1.0f;
            int fh = (int)(bar_h * norm + 0.5f);
            gfx_fill_round_rect(x, bar_y + (bar_h - fh), col_w, fh, 2, temp_color(c));

            snprintf(buf, sizeof(buf), "%.0f", c);
            gfx_text(x + col_w / 2, bar_y + bar_h + 2, buf, COL_TEXT, 1, GFX_ALIGN_CENTER);
        } else {
            gfx_text(x + col_w / 2, bar_y + bar_h + 2, "-", COL_MUTED, 1, GFX_ALIGN_CENTER);
        }
    }

    /* Clock min/max gauge */
    gfx_text(6, 100, "CLK", COL_MUTED, 1, GFX_ALIGN_LEFT);
    if (t->has_mhz) {
        snprintf(buf, sizeof(buf), "%.2fG (%.1f-%.1f)",
                 t->cpu_mhz / 1000.0f, t->cpu_mhz_min / 1000.0f, t->cpu_mhz_max / 1000.0f);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    gfx_text(122, 100, buf, COL_CPU, 1, GFX_ALIGN_RIGHT);
    gfx_progress_bar(6, 110, 116, 6, telemetry_mhz_pct(t), COL_CPU, COL_TRACK);
}

void ui_render_view(uint8_t view, const telemetry_t *t, const history_t *hist)
{
    gfx_clear(COL_BG);
    switch (view) {
        case 0: draw_view_overview(t); break;
        case 1: draw_view_cpu_temp_chart(t, hist); break;
        case 2: draw_view_fan_temp_chart(t, hist); break;
        case 3: draw_view_mem_cores(t); break;
        default: draw_view_overview(t); break;
    }
    draw_page_dots(view);
}
