#include "lcd.h"
#include "config.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"

#define LCD_LEDC_MODE       LEDC_LOW_SPEED_MODE
#define LCD_LEDC_TIMER      LEDC_TIMER_0
#define LCD_LEDC_CHANNEL    LEDC_CHANNEL_0
#define LCD_LEDC_DUTY_RES   LEDC_TIMER_10_BIT
#define LCD_LEDC_MAX_DUTY   ((1 << 10) - 1)
#define LCD_LEDC_FREQ_HZ    12000

static spi_device_handle_t s_spi = NULL;
static uint16_t s_offset_x = LCD_OFFSET_X;
static uint16_t s_offset_y = LCD_OFFSET_Y;

static void lcd_spi_pre_cb(spi_transaction_t *t)
{
    int dc = (int)(uintptr_t)t->user;
    gpio_set_level(PIN_LCD_DC, dc);
}

static esp_err_t lcd_cmd(uint8_t cmd)
{
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = 8;
    t.tx_buffer = &cmd;
    t.user = (void *)(uintptr_t)0; /* DC = 0 (command) */
    return spi_device_polling_transmit(s_spi, &t);
}

static esp_err_t lcd_data(const uint8_t *data, size_t len)
{
    if (len == 0) return ESP_OK;
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = len * 8;
    t.tx_buffer = data;
    t.user = (void *)(uintptr_t)1; /* DC = 1 (data) */
    return spi_device_polling_transmit(s_spi, &t);
}

static esp_err_t lcd_data_byte(uint8_t val)
{
    return lcd_data(&val, 1);
}

static void lcd_init_backlight(void)
{
    ledc_timer_config_t timer_cfg = {
        .speed_mode = LCD_LEDC_MODE,
        .duty_resolution = LCD_LEDC_DUTY_RES,
        .timer_num = LCD_LEDC_TIMER,
        .freq_hz = LCD_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer_cfg);

    ledc_channel_config_t ch_cfg = {
        .gpio_num = PIN_LCD_BL,
        .speed_mode = LCD_LEDC_MODE,
        .channel = LCD_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LCD_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ledc_channel_config(&ch_cfg);
}

void lcd_set_brightness(uint8_t percent)
{
    if (percent > 100) percent = 100;
    uint32_t duty = (LCD_LEDC_MAX_DUTY * percent) / 100;
#if LCD_BL_INVERT
    duty = LCD_LEDC_MAX_DUTY - duty;
#endif
    ledc_set_duty(LCD_LEDC_MODE, LCD_LEDC_CHANNEL, duty);
    ledc_update_duty(LCD_LEDC_MODE, LCD_LEDC_CHANNEL);
}

static void lcd_panel_init_sequence(void)
{
    const uint8_t madctl = (LCD_RGB_ORDER != 0) ? 0x00 : 0x08; /* bit 3 = BGR */

#if USE_ST7789_FALLBACK
    /* ST7789 128x128 fallback init sequence */
    lcd_cmd(0x11); /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(120));

    lcd_cmd(0x36); /* MADCTL */
    lcd_data_byte(madctl);

    lcd_cmd(0x3A); /* COLMOD: 16-bit RGB565 */
    lcd_data_byte(0x05);

    lcd_cmd(0xB2); /* PORCTRL */
    const uint8_t porctrl[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
    lcd_data(porctrl, sizeof(porctrl));

    lcd_cmd(0xB7); /* GCTRL */
    lcd_data_byte(0x35);

    lcd_cmd(0xBB); /* VCOMS */
    lcd_data_byte(0x19);

    lcd_cmd(0xC0); /* LCMCTRL */
    lcd_data_byte(0x2C);

    lcd_cmd(0xC2); /* VDVVRHEN */
    lcd_data_byte(0x01);

    lcd_cmd(0xC3); /* VRHS */
    lcd_data_byte(0x12);

    lcd_cmd(0xC4); /* VDVS */
    lcd_data_byte(0x20);

    lcd_cmd(0xC6); /* FRCTRL2 */
    lcd_data_byte(0x0F);

    lcd_cmd(0xD0); /* PWCTRL1 */
    const uint8_t pwctrl1[] = {0xA4, 0xA1};
    lcd_data(pwctrl1, sizeof(pwctrl1));

    lcd_cmd(LCD_INVERT ? 0x21 : 0x20); /* INVON / INVOFF */

    lcd_cmd(0x13); /* NORON */
    vTaskDelay(pdMS_TO_TICKS(10));

    lcd_cmd(0x29); /* DISPON */
    vTaskDelay(pdMS_TO_TICKS(20));
#else
    /* GC9107 128x128 primary init sequence */
    lcd_cmd(0xFE); /* Inter register enable 1 */
    lcd_cmd(0xEF); /* Inter register enable 2 */

    lcd_cmd(0xB0);
    lcd_data_byte(0xC0);
    lcd_cmd(0xB2);
    lcd_data_byte(0x2F);
    lcd_cmd(0xB3);
    lcd_data_byte(0x03);
    lcd_cmd(0xB6);
    lcd_data_byte(0x19);
    lcd_cmd(0xB7);
    lcd_data_byte(0x01);
    lcd_cmd(0xAC);
    lcd_data_byte(0xCB);
    lcd_cmd(0xAB);
    lcd_data_byte(0x0E);

    lcd_cmd(0xB4);
    lcd_data_byte(0x04);
    lcd_cmd(0xA8);
    lcd_data_byte(0x19);

    lcd_cmd(0x3A); /* COLMOD: 16-bit RGB565 */
    lcd_data_byte(0x05);

    lcd_cmd(0xB8);
    lcd_data_byte(0x08);

    lcd_cmd(0xE8);
    lcd_data_byte(0x24);
    lcd_cmd(0xE9);
    lcd_data_byte(0x48);
    lcd_cmd(0xEA);
    lcd_data_byte(0x22);

    lcd_cmd(0xC6);
    lcd_data_byte(0x30);
    lcd_cmd(0xC7);
    lcd_data_byte(0x18);

    /* Gamma */
    lcd_cmd(0xF0);
    const uint8_t gamma_p[] = {0x01, 0x2B, 0x23, 0x3C, 0xB7, 0x12, 0x17, 0x60, 0x00, 0x06, 0x0C, 0x17, 0x12, 0x1F};
    lcd_data(gamma_p, sizeof(gamma_p));

    lcd_cmd(0xF1);
    const uint8_t gamma_n[] = {0x05, 0x2E, 0x2D, 0x44, 0xD6, 0x15, 0x17, 0xA0, 0x02, 0x0D, 0x0D, 0x1A, 0x18, 0x1F};
    lcd_data(gamma_n, sizeof(gamma_n));

    lcd_cmd(0x36); /* MADCTL */
    lcd_data_byte(madctl);

    lcd_cmd(LCD_INVERT ? 0x21 : 0x20); /* INVON / INVOFF */

    lcd_cmd(0x11); /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(120));

    lcd_cmd(0x29); /* DISPON */
    vTaskDelay(pdMS_TO_TICKS(20));
#endif
}

esp_err_t lcd_init(void)
{
    /* Configure DC and RST pins */
    gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << PIN_LCD_DC) | (1ULL << PIN_LCD_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io_cfg);
    if (err != ESP_OK) return err;

    /* Initialize backlight PWM (start off until first frame is ready) */
    lcd_init_backlight();
    lcd_set_brightness(0);

    /* Configure SPI2 (FSPI) bus */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * LCD_HEIGHT * 2 + 16,
    };
    err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) return err;

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = LCD_SPI_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = PIN_LCD_CS,
        .queue_size = 4,
        .pre_cb = lcd_spi_pre_cb,
        .flags = SPI_DEVICE_HALFDUPLEX,
    };
    err = spi_bus_add_device(SPI2_HOST, &dev_cfg, &s_spi);
    if (err != ESP_OK) return err;

    /* Hardware reset */
    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    lcd_panel_init_sequence();
    return ESP_OK;
}

void lcd_set_rotation(uint8_t rot)
{
    const uint8_t bgr = (LCD_RGB_ORDER != 0) ? 0x00 : 0x08; /* bit 3 = BGR */
    uint8_t madctl = bgr;

    switch (rot & 3u) {
        case 0: /* 0 deg */
            madctl = bgr;
            s_offset_x = LCD_OFFSET_X;
            s_offset_y = LCD_OFFSET_Y;
            break;
        case 1: /* 90 deg CW: MV=1, MX=1, MY=0 */
            madctl = 0x60 | bgr;
            s_offset_x = LCD_OFFSET_Y;
            s_offset_y = LCD_OFFSET_X;
            break;
        case 2: /* 180 deg CW: MV=0, MX=1, MY=1 */
            madctl = 0xC0 | bgr;
            s_offset_x = 0;
            s_offset_y = 0;
            break;
        case 3: /* 270 deg CW: MV=1, MX=0, MY=1 */
            madctl = 0xA0 | bgr;
            s_offset_x = 0;
            s_offset_y = 0;
            break;
    }

    if (s_spi) {
        lcd_cmd(0x36); /* MADCTL */
        lcd_data_byte(madctl);
    }
}

esp_err_t lcd_push_frame(const uint16_t *fb)
{
    if (!s_spi || !fb) return ESP_ERR_INVALID_STATE;

    uint16_t x0 = s_offset_x;
    uint16_t x1 = s_offset_x + LCD_WIDTH - 1;
    uint16_t y0 = s_offset_y;
    uint16_t y1 = s_offset_y + LCD_HEIGHT - 1;

    uint8_t caset[4] = { (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFF), (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF) };
    uint8_t raset[4] = { (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF), (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF) };

    esp_err_t err = lcd_cmd(0x2A); /* CASET */
    if (err != ESP_OK) return err;
    err = lcd_data(caset, 4);
    if (err != ESP_OK) return err;

    err = lcd_cmd(0x2B); /* RASET */
    if (err != ESP_OK) return err;
    err = lcd_data(raset, 4);
    if (err != ESP_OK) return err;

    err = lcd_cmd(0x2C); /* RAMWR */
    if (err != ESP_OK) return err;

    /* Single DMA transaction for the full 128x128 RGB565 frame (32 KB) */
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = (size_t)LCD_WIDTH * LCD_HEIGHT * 16;
    t.tx_buffer = fb;
    t.user = (void *)(uintptr_t)1; /* DC = 1 (data) */
    return spi_device_transmit(s_spi, &t);
}
