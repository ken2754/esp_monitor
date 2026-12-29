#include "gfx.h"
#include "config.h"

#include <stdlib.h>
#include <string.h>

static uint16_t *s_fb = NULL;

/* Compact 5x7 ASCII bitmap font (0x20..0x7E, column-major, LSB = top pixel) */
static const uint8_t FONT5X7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* ' ' */
    {0x00, 0x00, 0x5F, 0x00, 0x00}, /* '!' */
    {0x00, 0x07, 0x00, 0x07, 0x00}, /* '"' */
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, /* '#' */
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, /* '$' */
    {0x23, 0x13, 0x08, 0x64, 0x62}, /* '%' */
    {0x36, 0x49, 0x55, 0x22, 0x50}, /* '&' */
    {0x00, 0x05, 0x03, 0x00, 0x00}, /* ''' */
    {0x00, 0x1C, 0x22, 0x41, 0x00}, /* '(' */
    {0x00, 0x41, 0x22, 0x1C, 0x00}, /* ')' */
    {0x14, 0x08, 0x3E, 0x08, 0x14}, /* '*' */
    {0x08, 0x08, 0x3E, 0x08, 0x08}, /* '+' */
    {0x00, 0x50, 0x30, 0x00, 0x00}, /* ',' */
    {0x08, 0x08, 0x08, 0x08, 0x08}, /* '-' */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* '.' */
    {0x20, 0x10, 0x08, 0x04, 0x02}, /* '/' */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* '0' */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* '1' */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* '2' */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* '3' */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* '4' */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* '5' */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* '6' */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* '7' */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* '8' */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* '9' */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* ':' */
    {0x00, 0x56, 0x36, 0x00, 0x00}, /* ';' */
    {0x08, 0x14, 0x22, 0x41, 0x00}, /* '<' */
    {0x14, 0x14, 0x14, 0x14, 0x14}, /* '=' */
    {0x00, 0x41, 0x22, 0x14, 0x08}, /* '>' */
    {0x02, 0x01, 0x51, 0x09, 0x06}, /* '?' */
    {0x32, 0x49, 0x79, 0x41, 0x3E}, /* '@' */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* 'A' */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* 'B' */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* 'C' */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* 'D' */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* 'E' */
    {0x7F, 0x09, 0x09, 0x09, 0x01}, /* 'F' */
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, /* 'G' */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* 'H' */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* 'I' */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* 'J' */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* 'K' */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* 'L' */
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, /* 'M' */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* 'N' */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* 'O' */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* 'P' */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* 'Q' */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* 'R' */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* 'S' */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* 'T' */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* 'U' */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* 'V' */
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, /* 'W' */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* 'X' */
    {0x07, 0x08, 0x70, 0x08, 0x07}, /* 'Y' */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* 'Z' */
    {0x00, 0x7F, 0x41, 0x41, 0x00}, /* '[' */
    {0x02, 0x04, 0x08, 0x10, 0x20}, /* '\' */
    {0x00, 0x41, 0x41, 0x7F, 0x00}, /* ']' */
    {0x04, 0x02, 0x01, 0x02, 0x04}, /* '^' */
    {0x40, 0x40, 0x40, 0x40, 0x40}, /* '_' */
    {0x00, 0x01, 0x02, 0x04, 0x00}, /* '`' */
    {0x20, 0x54, 0x54, 0x54, 0x78}, /* 'a' */
    {0x7F, 0x48, 0x44, 0x44, 0x38}, /* 'b' */
    {0x38, 0x44, 0x44, 0x44, 0x20}, /* 'c' */
    {0x38, 0x44, 0x44, 0x48, 0x7F}, /* 'd' */
    {0x38, 0x54, 0x54, 0x54, 0x18}, /* 'e' */
    {0x08, 0x7E, 0x09, 0x01, 0x02}, /* 'f' */
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, /* 'g' */
    {0x7F, 0x08, 0x04, 0x04, 0x78}, /* 'h' */
    {0x00, 0x44, 0x7D, 0x40, 0x00}, /* 'i' */
    {0x20, 0x40, 0x44, 0x3D, 0x00}, /* 'j' */
    {0x7F, 0x10, 0x28, 0x44, 0x00}, /* 'k' */
    {0x00, 0x41, 0x7F, 0x40, 0x00}, /* 'l' */
    {0x7C, 0x04, 0x18, 0x04, 0x78}, /* 'm' */
    {0x7C, 0x08, 0x04, 0x04, 0x78}, /* 'n' */
    {0x38, 0x44, 0x44, 0x44, 0x38}, /* 'o' */
    {0x7C, 0x14, 0x14, 0x14, 0x08}, /* 'p' */
    {0x08, 0x14, 0x14, 0x18, 0x7C}, /* 'q' */
    {0x7C, 0x08, 0x04, 0x04, 0x08}, /* 'r' */
    {0x48, 0x54, 0x54, 0x54, 0x20}, /* 's' */
    {0x04, 0x3F, 0x44, 0x40, 0x20}, /* 't' */
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, /* 'u' */
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, /* 'v' */
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, /* 'w' */
    {0x44, 0x28, 0x10, 0x28, 0x44}, /* 'x' */
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, /* 'y' */
    {0x44, 0x64, 0x54, 0x4C, 0x44}, /* 'z' */
    {0x00, 0x08, 0x36, 0x41, 0x00}, /* '{' */
    {0x00, 0x00, 0x7F, 0x00, 0x00}, /* '|' */
    {0x00, 0x41, 0x36, 0x08, 0x00}, /* '}' */
    {0x10, 0x08, 0x08, 0x10, 0x08}, /* '~' */
};

void gfx_init(uint16_t *fb)
{
    s_fb = fb;
}

void gfx_clear(uint16_t color)
{
    if (!s_fb) return;
    size_t total = (size_t)LCD_WIDTH * LCD_HEIGHT;
    for (size_t i = 0; i < total; i++) {
        s_fb[i] = color;
    }
}

void gfx_pixel(int x, int y, uint16_t color)
{
    if (!s_fb || x < 0 || x >= LCD_WIDTH || y < 0 || y >= LCD_HEIGHT) return;
    s_fb[y * LCD_WIDTH + x] = color;
}

void gfx_hline(int x, int y, int w, uint16_t color)
{
    if (!s_fb || y < 0 || y >= LCD_HEIGHT || w <= 0) return;
    int x0 = (x < 0) ? 0 : x;
    int x1 = x + w;
    if (x1 > LCD_WIDTH) x1 = LCD_WIDTH;
    uint16_t *row = &s_fb[y * LCD_WIDTH];
    for (int i = x0; i < x1; i++) {
        row[i] = color;
    }
}

void gfx_vline(int x, int y, int h, uint16_t color)
{
    if (!s_fb || x < 0 || x >= LCD_WIDTH || h <= 0) return;
    int y0 = (y < 0) ? 0 : y;
    int y1 = y + h;
    if (y1 > LCD_HEIGHT) y1 = LCD_HEIGHT;
    for (int j = y0; j < y1; j++) {
        s_fb[j * LCD_WIDTH + x] = color;
    }
}

void gfx_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_rect(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, y, w, color);
    gfx_hline(x, y + h - 1, w, color);
    gfx_vline(x, y, h, color);
    gfx_vline(x + w - 1, y, h, color);
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (!s_fb || w <= 0 || h <= 0) return;
    int x0 = (x < 0) ? 0 : x;
    int y0 = (y < 0) ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > LCD_WIDTH) x1 = LCD_WIDTH;
    if (y1 > LCD_HEIGHT) y1 = LCD_HEIGHT;
    for (int j = y0; j < y1; j++) {
        uint16_t *row = &s_fb[j * LCD_WIDTH];
        for (int i = x0; i < x1; i++) {
            row[i] = color;
        }
    }
}

void gfx_fill_round_rect(int x, int y, int w, int h, int r, uint16_t color)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0) {
        gfx_fill_rect(x, y, w, h, color);
        return;
    }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    gfx_fill_rect(x + r, y, w - 2 * r, h, color);
    gfx_fill_rect(x, y + r, r, h - 2 * r, color);
    gfx_fill_rect(x + w - r, y + r, r, h - 2 * r, color);

    int f = 1 - r;
    int ddF_x = 1;
    int ddF_y = -2 * r;
    int px = 0;
    int py = r;

    while (px <= py) {
        gfx_hline(x + r - px, y + r - py, 1 + 2 * px, color);
        gfx_hline(x + w - r - 1 - px, y + r - py, 1 + 2 * px, color);
        gfx_hline(x + r - py, y + r - px, 1 + 2 * py, color);
        gfx_hline(x + w - r - 1 - py, y + r - px, 1 + 2 * py, color);

        gfx_hline(x + r - px, y + h - r - 1 + py, 1 + 2 * px, color);
        gfx_hline(x + w - r - 1 - px, y + h - r - 1 + py, 1 + 2 * px, color);
        gfx_hline(x + r - py, y + h - r - 1 + px, 1 + 2 * py, color);
        gfx_hline(x + w - r - 1 - py, y + h - r - 1 + px, 1 + 2 * py, color);

        px++;
        if (f >= 0) {
            py--;
            ddF_y += 2;
            f += ddF_y;
        }
        ddF_x += 2;
        f += ddF_x;
    }
}

void gfx_draw_round_rect(int x, int y, int w, int h, int r, uint16_t color)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0) {
        gfx_rect(x, y, w, h, color);
        return;
    }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    gfx_hline(x + r, y, w - 2 * r, color);
    gfx_hline(x + r, y + h - 1, w - 2 * r, color);
    gfx_vline(x, y + r, h - 2 * r, color);
    gfx_vline(x + w - 1, y + r, h - 2 * r, color);

    int f = 1 - r;
    int ddF_x = 1;
    int ddF_y = -2 * r;
    int px = 0;
    int py = r;

    while (px <= py) {
        gfx_pixel(x + r - px, y + r - py, color);
        gfx_pixel(x + r - py, y + r - px, color);

        gfx_pixel(x + w - r - 1 + px, y + r - py, color);
        gfx_pixel(x + w - r - 1 + py, y + r - px, color);

        gfx_pixel(x + r - px, y + h - r - 1 + py, color);
        gfx_pixel(x + r - py, y + h - r - 1 + px, color);

        gfx_pixel(x + w - r - 1 + px, y + h - r - 1 + py, color);
        gfx_pixel(x + w - r - 1 + py, y + h - r - 1 + px, color);

        px++;
        if (f >= 0) {
            py--;
            ddF_y += 2;
            f += ddF_y;
        }
        ddF_x += 2;
        f += ddF_x;
    }
}

void gfx_circle(int cx, int cy, int r, uint16_t color)
{
    if (r < 0) return;
    int f = 1 - r;
    int ddF_x = 1;
    int ddF_y = -2 * r;
    int x = 0;
    int y = r;

    gfx_pixel(cx, cy + r, color);
    gfx_pixel(cx, cy - r, color);
    gfx_pixel(cx + r, cy, color);
    gfx_pixel(cx - r, cy, color);

    while (x < y) {
        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;

        gfx_pixel(cx + x, cy + y, color);
        gfx_pixel(cx - x, cy + y, color);
        gfx_pixel(cx + x, cy - y, color);
        gfx_pixel(cx - x, cy - y, color);
        gfx_pixel(cx + y, cy + x, color);
        gfx_pixel(cx - y, cy + x, color);
        gfx_pixel(cx + y, cy - x, color);
        gfx_pixel(cx - y, cy - x, color);
    }
}

void gfx_fill_circle(int cx, int cy, int r, uint16_t color)
{
    if (r < 0) return;
    if (r == 0) {
        gfx_pixel(cx, cy, color);
        return;
    }
    gfx_vline(cx, cy - r, 2 * r + 1, color);

    int f = 1 - r;
    int ddF_x = 1;
    int ddF_y = -2 * r;
    int x = 0;
    int y = r;

    while (x < y) {
        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;

        gfx_vline(cx + x, cy - y, 2 * y + 1, color);
        gfx_vline(cx - x, cy - y, 2 * y + 1, color);
        gfx_vline(cx + y, cy - x, 2 * x + 1, color);
        gfx_vline(cx - y, cy - x, 2 * x + 1, color);
    }
}

void gfx_progress_bar(int x, int y, int w, int h, float pct, uint16_t fg, uint16_t bg)
{
    if (w <= 0 || h <= 0) return;
    int r = h / 2;
    gfx_fill_round_rect(x, y, w, h, r, bg);

    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    int fw = (int)((w * pct) / 100.0f + 0.5f);
    if (fw > 0) {
        if (fw < 2) fw = 2;
        gfx_fill_round_rect(x, y, fw, h, r, fg);
    }
}

int gfx_text_width(const char *str, int scale)
{
    if (!str || !*str || scale <= 0) return 0;
    size_t len = strlen(str);
    return (int)(len * 6 * scale - scale);
}

void gfx_text(int x, int y, const char *str, uint16_t fg, int scale, gfx_align_t align)
{
    if (!str || scale <= 0) return;

    int total_w = gfx_text_width(str, scale);
    int cur_x = x;
    if (align == GFX_ALIGN_CENTER) {
        cur_x = x - total_w / 2;
    } else if (align == GFX_ALIGN_RIGHT) {
        cur_x = x - total_w;
    }

    for (const char *p = str; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
        const uint8_t *glyph = FONT5X7[c - 0x20];
        for (int col = 0; col < 5; col++) {
            uint8_t bits = glyph[col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1u << row)) {
                    if (scale == 1) {
                        gfx_pixel(cur_x + col, y + row, fg);
                    } else {
                        gfx_fill_rect(cur_x + col * scale, y + row * scale, scale, scale, fg);
                    }
                }
            }
        }
        cur_x += 6 * scale;
    }
}
