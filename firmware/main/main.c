#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "config.h"
#include "lcd.h"
#include "gfx.h"
#include "telemetry.h"
#include "ui.h"

static const uint8_t BRIGHTNESS_LEVELS[] = {100, 60, 25};
#define NUM_BRIGHTNESS_LEVELS (sizeof(BRIGHTNESS_LEVELS) / sizeof(BRIGHTNESS_LEVELS[0]))

static uint16_t    *s_fb = NULL;
static telemetry_t  s_telemetry;
static history_t    s_history;

#define NVS_NAMESPACE "ui_cfg"
#define NVS_KEY_BL    "bl_idx"
#define NVS_KEY_ROT   "rot"

static uint8_t  s_current_view = 0;
static uint8_t  s_brightness_idx = 0;
static uint8_t  s_rotation = 0;
static bool     s_has_data = false;
static uint32_t s_last_data_ms = 0;
static uint32_t s_last_render_ms = 0;
static bool     s_needs_redraw = true;

/* Non-blocking serial line buffer */
static char   s_line_buf[SERIAL_LINE_MAX];
static size_t s_line_len = 0;
static bool   s_line_overflow = false;

/* BOOT button (GPIO 0, active-LOW) debounce & multi-threshold press state:
 *   < 700 ms (on release)         : cycle view 0->1->2->3->0
 *   700 .. < 2000 ms (on release) : cycle brightness 100/60/25% + save NVS
 *   >= 2000 ms (immediate)        : rotate 90 deg CW + save NVS
 */
static int      s_btn_last_raw = 1;
static int      s_btn_stable = 1;
static uint32_t s_btn_last_change_ms = 0;
static uint32_t s_btn_press_start_ms = 0;
static bool     s_btn_rotate_handled = false;

static void init_nvs_and_load_cfg(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return;

    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        uint8_t val = 0;
        if (nvs_get_u8(h, NVS_KEY_BL, &val) == ESP_OK && val < NUM_BRIGHTNESS_LEVELS) {
            s_brightness_idx = val;
        }
        if (nvs_get_u8(h, NVS_KEY_ROT, &val) == ESP_OK) {
            s_rotation = val & 3u;
        }
        nvs_close(h);
    }
}

static void save_cfg_u8(const char *key, uint8_t value)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, key, value);
        nvs_commit(h);
        nvs_close(h);
    }
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void init_button(void)
{
    gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << PIN_BTN_BOOT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&btn_cfg);
}

static void init_usb_serial(void)
{
    usb_serial_jtag_driver_config_t cfg = {
        .tx_buffer_size = 256,
        .rx_buffer_size = 1024,
    };
    usb_serial_jtag_driver_install(&cfg);
}

static void poll_serial(uint32_t t_ms)
{
    uint8_t rx_chunk[128];
    int n = usb_serial_jtag_read_bytes(rx_chunk, sizeof(rx_chunk), 0);
    if (n <= 0) return;

    for (int i = 0; i < n; i++) {
        uint8_t ch = rx_chunk[i];
        if (ch == '\n') {
            if (!s_line_overflow && s_line_len > 0) {
                s_line_buf[s_line_len] = '\0';
                telemetry_t parsed;
                if (telemetry_parse_line(s_line_buf, &parsed)) {
                    s_telemetry = parsed;
                    history_push(&s_history, &s_telemetry);
                    s_has_data = true;
                    s_last_data_ms = t_ms;
                    s_needs_redraw = true;
                }
            }
            s_line_len = 0;
            s_line_overflow = false;
        } else if (ch == '\r') {
            /* Ignore CR */
        } else if (!s_line_overflow) {
            if (s_line_len < SERIAL_LINE_MAX - 1) {
                s_line_buf[s_line_len++] = (char)ch;
            } else {
                s_line_overflow = true;
            }
        }
    }
}

static void poll_button(uint32_t t_ms)
{
    int raw = gpio_get_level(PIN_BTN_BOOT);
    if (raw != s_btn_last_raw) {
        s_btn_last_raw = raw;
        s_btn_last_change_ms = t_ms;
    }

    if ((uint32_t)(t_ms - s_btn_last_change_ms) >= BTN_DEBOUNCE_MS) {
        if (raw != s_btn_stable) {
            s_btn_stable = raw;
            if (s_btn_stable == 0) {
                /* Pressed */
                s_btn_press_start_ms = t_ms;
                s_btn_rotate_handled = false;
            } else {
                /* Released */
                if (!s_btn_rotate_handled) {
                    uint32_t held_ms = (uint32_t)(t_ms - s_btn_press_start_ms);
                    if (held_ms >= BTN_LONG_PRESS_MS) {
                        /* Medium press (0.7..2.0 s): cycle brightness & save NVS */
                        s_brightness_idx = (s_brightness_idx + 1) % NUM_BRIGHTNESS_LEVELS;
                        lcd_set_brightness(BRIGHTNESS_LEVELS[s_brightness_idx]);
                        save_cfg_u8(NVS_KEY_BL, s_brightness_idx);
                    } else {
                        /* Short press (< 0.7 s): cycle view */
                        s_current_view = (s_current_view + 1) % NUM_VIEWS;
                        s_needs_redraw = true;
                    }
                }
            }
        }
    }

    if (s_btn_stable == 0 && !s_btn_rotate_handled &&
        (uint32_t)(t_ms - s_btn_press_start_ms) >= BTN_ROTATE_PRESS_MS) {
        /* Long press (>= 2.0 s): rotate 90 deg CW immediately & save NVS */
        s_btn_rotate_handled = true;
        s_rotation = (s_rotation + 1) & 3u;
        lcd_set_rotation(s_rotation);
        save_cfg_u8(NVS_KEY_ROT, s_rotation);
        s_needs_redraw = true;
    }
}

void app_main(void)
{
    /* Silence log output so USB Serial/JTAG stays clean for NDJSON */
    esp_log_level_set("*", ESP_LOG_NONE);

    init_nvs_and_load_cfg();
    init_button();
    init_usb_serial();
    history_init(&s_history);
    memset(&s_telemetry, 0, sizeof(s_telemetry));

    /* Allocate 128x128x2 = 32 KB DMA-capable framebuffer in internal SRAM */
    s_fb = (uint16_t *)heap_caps_malloc((size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t),
                                        MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_fb) {
        /* Fallback to default heap if internal DMA block is fragmented */
        s_fb = (uint16_t *)heap_caps_malloc((size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t),
                                            MALLOC_CAP_DEFAULT);
    }
    if (!s_fb) {
        return;
    }

    gfx_init(s_fb);
    lcd_init();
    lcd_set_rotation(s_rotation);

    /* Draw initial waiting screen before enabling backlight */
    uint32_t t0 = now_ms();
    ui_render_waiting(t0, s_current_view);
    lcd_push_frame(s_fb);
    lcd_set_brightness(BRIGHTNESS_LEVELS[s_brightness_idx]);
    s_last_render_ms = t0;

    while (1) {
        uint32_t t_ms = now_ms();

        poll_serial(t_ms);
        poll_button(t_ms);

        bool stale = !s_has_data || ((uint32_t)(t_ms - s_last_data_ms) >= DATA_TIMEOUT_MS);
        if (s_needs_redraw || (uint32_t)(t_ms - s_last_render_ms) >= RENDER_INTERVAL_MS) {
            if (stale) {
                ui_render_waiting(t_ms, s_current_view);
            } else {
                ui_render_view(s_current_view, &s_telemetry, &s_history);
            }
            lcd_push_frame(s_fb);
            s_last_render_ms = t_ms;
            s_needs_redraw = false;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
