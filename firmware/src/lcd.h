#pragma once

#include <stdint.h>
#include "esp_err.h"

/**
 * @brief Initialize SPI bus, GC9107 (or ST7789 fallback) LCD controller,
 *        and LEDC PWM backlight on GPIO 14.
 */
esp_err_t lcd_init(void);

/**
 * @brief Set backlight brightness (0..100%).
 */
void lcd_set_brightness(uint8_t percent);

/**
 * @brief Set screen rotation (0..3 -> 0, 90, 180, 270 degrees CW).
 */
void lcd_set_rotation(uint8_t rot);

/**
 * @brief Push a full 128x128 big-endian RGB565 framebuffer via SPI DMA.
 */
esp_err_t lcd_push_frame(const uint16_t *fb);
