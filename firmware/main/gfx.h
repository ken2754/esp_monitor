#pragma once

#include <stdint.h>
#include <stddef.h>

typedef enum {
    GFX_ALIGN_LEFT = 0,
    GFX_ALIGN_CENTER,
    GFX_ALIGN_RIGHT,
} gfx_align_t;

void gfx_init(uint16_t *fb);
void gfx_clear(uint16_t color);

void gfx_pixel(int x, int y, uint16_t color);
void gfx_hline(int x, int y, int w, uint16_t color);
void gfx_vline(int x, int y, int h, uint16_t color);
void gfx_line(int x0, int y0, int x1, int y1, uint16_t color);

void gfx_rect(int x, int y, int w, int h, uint16_t color);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t color);
void gfx_fill_round_rect(int x, int y, int w, int h, int r, uint16_t color);
void gfx_draw_round_rect(int x, int y, int w, int h, int r, uint16_t color);

void gfx_circle(int cx, int cy, int r, uint16_t color);
void gfx_fill_circle(int cx, int cy, int r, uint16_t color);

void gfx_progress_bar(int x, int y, int w, int h, float pct, uint16_t fg, uint16_t bg);

int  gfx_text_width(const char *str, int scale);
void gfx_text(int x, int y, const char *str, uint16_t fg, int scale, gfx_align_t align);
