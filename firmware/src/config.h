#pragma once

#include <stdint.h>

/* --------------------------------------------------------------------------
 * Hardware Pinout: Spotpear / HaNA17c ESP32-S3-LCD-0.85-SD (ESP32-S3FH4R2)
 * -------------------------------------------------------------------------- */
#define PIN_LCD_MOSI        39
#define PIN_LCD_SCLK        40
#define PIN_LCD_CS          41
#define PIN_LCD_DC          42
#define PIN_LCD_RST         38
#define PIN_LCD_BL          14

#define PIN_BTN_BOOT        0   /* Active-LOW, internal pull-up */
#define PIN_RGB_LED         13  /* Unused WS2812 */

/* --------------------------------------------------------------------------
 * Display Driver Tweak Macros (adjust if hardware batch differs)
 * -------------------------------------------------------------------------- */
#ifndef USE_ST7789_FALLBACK
#define USE_ST7789_FALLBACK 0   /* 0 = GC9107 (primary), 1 = ST7789 (fallback) */
#endif

#ifndef LCD_INVERT
#define LCD_INVERT          0   /* 0 = normal, 1 = inverted (black/white flip) */
#endif

#ifndef LCD_RGB_ORDER
#define LCD_RGB_ORDER       0   /* 0 = BGR (default), 1 = RGB (red/blue flip) */
#endif

#ifndef LCD_OFFSET_X
#define LCD_OFFSET_X        0
#endif

#ifndef LCD_OFFSET_Y
#if USE_ST7789_FALLBACK
#define LCD_OFFSET_Y        0
#else
#define LCD_OFFSET_Y        32  /* GC9107 128x160 GRAM -> 128x128 active window starts at row 32 */
#endif
#endif

#ifndef LCD_BL_INVERT
#define LCD_BL_INVERT       0   /* 0 = active-HIGH PWM, 1 = active-LOW PWM */
#endif

#define LCD_WIDTH           128
#define LCD_HEIGHT          128
#define LCD_SPI_CLOCK_HZ    (40 * 1000 * 1000)

/* --------------------------------------------------------------------------
 * Serial, Button & UI Timing Constants
 * -------------------------------------------------------------------------- */
#define SERIAL_LINE_MAX     512
#define DATA_TIMEOUT_MS     5000
#define RENDER_INTERVAL_MS  100

#define BTN_DEBOUNCE_MS      40
#define BTN_LONG_PRESS_MS    700
#define BTN_ROTATE_PRESS_MS  2000

#define NUM_VIEWS           4
#define HISTORY_SIZE        100
#define MAX_CORES           6

/* --------------------------------------------------------------------------
 * RGB565 Big-Endian Color Helper (ready for direct SPI DMA transfer)
 * -------------------------------------------------------------------------- */
#define RGB565(r, g, b) \
    ((uint16_t)(__builtin_bswap16((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))))

/* Dark slate theme palette */
#define COL_BG              RGB565(0x0B, 0x10, 0x1A)
#define COL_CARD            RGB565(0x14, 0x1C, 0x2B)
#define COL_BORDER          RGB565(0x23, 0x30, 0x47)
#define COL_TRACK           RGB565(0x1B, 0x25, 0x38)
#define COL_TEXT            RGB565(0xF1, 0xF5, 0xF9)
#define COL_MUTED           RGB565(0x7E, 0x8F, 0xA6)

#define COL_CPU             RGB565(0x38, 0xBD, 0xF8) /* Sky cyan */
#define COL_TEMP_COOL       RGB565(0x34, 0xD3, 0x99) /* Emerald */
#define COL_TEMP_WARM       RGB565(0xFB, 0xBF, 0x24) /* Amber */
#define COL_TEMP_HOT        RGB565(0xF8, 0x71, 0x71) /* Coral red */
#define COL_FAN             RGB565(0x2D, 0xD4, 0xBF) /* Teal */
#define COL_MEM             RGB565(0xA7, 0x8B, 0xFA) /* Violet */
#define COL_SWAP            RGB565(0x60, 0xA5, 0xFA) /* Blue */
#define COL_GPU             RGB565(0xFB, 0x92, 0x3C) /* Orange */
#define COL_AMB             RGB565(0x86, 0xEF, 0xAC) /* Soft green */
