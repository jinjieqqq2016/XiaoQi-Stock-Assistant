#define STOCK_POWER_DIAG 1
#include "app.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_cst9217.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "nvs.h"

enum { SIDE = 466, TRANSFER_LINES = 8 };
static const gpio_num_t voice_button_pin = GPIO_NUM_0;
static esp_lcd_panel_handle_t panel;
static lv_indev_t *touch_input;
static lv_indev_read_cb_t read_touch;
static bool display_on = true, ignore_touch, showing_clock;
static uint32_t clock_started;
static uint8_t brightness = 63;

unsigned board_brightness(void) { return brightness; }

bool board_set_brightness(unsigned level, bool save)
{
    if (level < 5 || level > 100) return false;
    if (esp_lcd_panel_co5300_set_brightness(panel, level) != ESP_OK) return false;
    brightness = level;
    if (!save) return true;
    nvs_handle_t h;
    if (nvs_open("stock", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_u8(h, "brightness", brightness) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

static void set_display(bool on)
{
    if (esp_lcd_panel_disp_on_off(panel, on) != ESP_OK) return;
    display_on = on;
    if (on) {
        esp_lcd_panel_co5300_set_brightness(panel, brightness);
        lv_obj_invalidate(lv_screen_active());
    }
}

static void return_to_app(void)
{
    showing_clock = false;
    screen_clock(false);
    if (!display_on) set_display(true);
}

static void clock_timeout(lv_timer_t *timer)
{
    if (showing_clock && display_on && lv_tick_elaps(clock_started) >= 60000) set_display(false);
}

static void read_touch_with_wake(lv_indev_t *input, lv_indev_data_t *data)
{
    read_touch(input, data);
    if (data->state == LV_INDEV_STATE_RELEASED) {
        ignore_touch = false;
        return;
    }
    if ((!display_on || showing_clock) && !ignore_touch) {
        return_to_app();
        ignore_touch = true;
    }
    // Consume the entire wake gesture, including any drag before release.
    if (ignore_touch) data->state = LV_INDEV_STATE_RELEASED;
}

// Panel sequence adapted from Waveshare's Apache-2.0 BSP for this board.
// Upstream command 0x51 uses 0xFF; this firmware selects a lower startup brightness.
static const co5300_lcd_init_cmd_t panel_commands[] = {
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xA0}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x06, 0x01, 0xD7}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xD1}, 4, 600},
    {0x11, NULL, 0, 600},
    {0x29, NULL, 0, 0},
};

static void align_panel_area(lv_event_t *event)
{
    lv_area_t *area = lv_event_get_param(event);
    // The panel accepts even-aligned origins and odd-aligned inclusive endpoints.
    if (area->x1 % 2 != 0) --area->x1;
    if (area->y1 % 2 != 0) --area->y1;
    if (area->x2 % 2 == 0) ++area->x2;
    if (area->y2 % 2 == 0) ++area->y2;
}

static void poll_voice_button(lv_timer_t *timer)
{
    static unsigned pressed_samples;
    static unsigned released_samples;
    static bool armed;
    if (gpio_get_level(voice_button_pin)) {
        pressed_samples = 0;
        if (released_samples < 3 && ++released_samples == 3) armed = true;
        return;
    }
    released_samples = 0;
    if (armed && ++pressed_samples == 3) {
        armed = false;
        ESP_LOGI("stock-board", "BOOT pressed for voice");
        voice_listen();
    }
}

static void poll_power_key(i2c_master_dev_handle_t pmic)
{
    // AXP2101 INTSTS2 latches short presses. Clear only the short-press bit.
    enum { ENABLE = 0x41, STATUS = 0x49, SHORT_PRESS = 1 << 3 };
    static bool armed;
    const uint8_t clear[] = {STATUS, SHORT_PRESS};
    uint8_t value;
    if (!armed) {
        const uint8_t reg = ENABLE;
        if (i2c_master_transmit_receive(pmic, &reg, 1, &value, 1, 80) != ESP_OK) return;
        const uint8_t enable[] = {ENABLE, value | SHORT_PRESS};
        if (i2c_master_transmit(pmic, enable, sizeof(enable), 80) == ESP_OK)
            armed = i2c_master_transmit(pmic, clear, sizeof(clear), 80) == ESP_OK;
        return;
    }
    const uint8_t reg = STATUS;
    if (i2c_master_transmit_receive(pmic, &reg, 1, &value, 1, 80) != ESP_OK || !(value & SHORT_PRESS)) return;
    if (i2c_master_transmit(pmic, clear, sizeof(clear), 80) != ESP_OK) return;
    lvgl_port_lock(0);
    if (lv_indev_get_state(touch_input) == LV_INDEV_STATE_PRESSED) {
        ignore_touch = true;
        lv_indev_reset(touch_input, NULL);
    }
    if (!display_on) {
        return_to_app();
    } else if (showing_clock) {
        set_display(false);
    } else {
        clock_started = lv_tick_get();
        showing_clock = true;
        screen_clock(true);
    }
    lvgl_port_unlock();
}


#ifdef STOCK_POWER_DIAG
static bool diag_read(i2c_master_dev_handle_t pmic, uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(pmic, &reg, 1, data, len, 80) == ESP_OK;
}

static void log_power(i2c_master_dev_handle_t pmic)
{
    static const int input_ma[] = {100, 500, 900, 1000, 1500, 2000, -1, -1};
    static const char *const phases[] = {"trickle", "precharge", "CC", "CV", "done", "idle", "unknown", "unknown"};
    uint8_t state[2], input, current, adc, data[10], soc, id;
    if (!diag_read(pmic, 3, &id, 1) || (id & 0xcf) != 0x4a ||
        !diag_read(pmic, 0x30, &adc, 1)) {
        ESP_LOGW("PWRDIAG", "PMIC unavailable");
        return;
    }
    // Enable only the battery, VBUS and internal temperature ADC channels.
    if ((adc & 0x15) != 0x15) {
        const uint8_t enable[] = {0x30, adc | 0x15};
        if (i2c_master_transmit(pmic, enable, sizeof(enable), 80) != ESP_OK)
            ESP_LOGW("PWRDIAG", "ADC enable failed");
        return;
    }
    if (!diag_read(pmic, 0, state, 2) || !diag_read(pmic, 0x16, &input, 1) ||
        !diag_read(pmic, 0x62, &current, 1) || !diag_read(pmic, 0x34, data, sizeof(data)) ||
        !diag_read(pmic, 0xa4, &soc, 1)) {
        ESP_LOGW("PWRDIAG", "sample failed");
        return;
    }
    int code = current & 31;
    int cc = code < 4 || code > 16 ? -1 : code <= 8 ? code * 25 : (code - 6) * 100;
    int bat = ((data[0] & 31) << 8) | data[1];
    int usb = ((data[4] & 63) << 8) | data[5];
    int die = ((data[8] & 63) << 8) | data[9];
    ESP_LOGI("PWRDIAG", "soc=%d bat_mV=%d usb_mV=%d input_limit_mA=%d cc_set_mA=%d die_C=%.1f phase=%s status=%02x%02x regs=%02x/%02x adc=%02x rawT=%d",
             soc <= 100 ? soc : -1, bat, usb, input_ma[input & 7], cc,
             22.0 + (7274 - die) / 20.0, phases[state[1] & 7], state[0], state[1], input, current, adc, die);
}
#endif

static void battery_worker(void *arg)
{
    i2c_master_dev_handle_t pmic = arg;
    const uint8_t status_reg = 0x00, percent_reg = 0xa4;
#ifdef STOCK_POWER_DIAG
    TickType_t diag_tick = xTaskGetTickCount();
#endif
    TickType_t last_sample = xTaskGetTickCount() - pdMS_TO_TICKS(10000);
    for (;;) {
        poll_power_key(pmic);
        vTaskDelay(pdMS_TO_TICKS(80));
        TickType_t now = xTaskGetTickCount();
#ifdef STOCK_POWER_DIAG
        if (app.charging && now - diag_tick >= pdMS_TO_TICKS(30000)) {
            diag_tick = now;
            log_power(pmic);
        }
#endif
        if (now - last_sample < pdMS_TO_TICKS(10000)) continue;
        last_sample = now;
        uint8_t state[2], level;
        int percent = -1;
        bool charging = false;
        if (i2c_master_transmit_receive(pmic, &status_reg, 1, state, 2, 80) == ESP_OK &&
            (state[0] & 0x08) &&
            i2c_master_transmit_receive(pmic, &percent_reg, 1, &level, 1, 80) == ESP_OK && level <= 100) {
            percent = level;
            charging = (state[1] >> 5) == 1;
        }
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        if (percent != app.battery_percent || charging != app.charging) {
            app.battery_percent = percent;
            app.charging = charging;
            ++app.revision;
        }
        xSemaphoreGive(app_mutex);
    }
}

void board_start(void)
{
    spi_bus_config_t bus = {
        .sclk_io_num = GPIO_NUM_38,
        .data0_io_num = GPIO_NUM_4,
        .data1_io_num = GPIO_NUM_5,
        .data2_io_num = GPIO_NUM_6,
        .data3_io_num = GPIO_NUM_7,
        .data4_io_num = GPIO_NUM_NC,
        .data5_io_num = GPIO_NUM_NC,
        .data6_io_num = GPIO_NUM_NC,
        .data7_io_num = GPIO_NUM_NC,
        .max_transfer_sz = SIDE * TRANSFER_LINES * 2,
        .flags = SPICOMMON_BUSFLAG_QUAD,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    esp_lcd_panel_io_spi_config_t spi_io = {
        .cs_gpio_num = GPIO_NUM_12,
        .dc_gpio_num = GPIO_NUM_NC,
        .spi_mode = 0,
        .pclk_hz = 40000000,
        .trans_queue_depth = 2,
        .lcd_cmd_bits = 32,
        .lcd_param_bits = 8,
        .flags.quad_mode = 1,
    };
    esp_lcd_panel_io_handle_t panel_io;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &spi_io, &panel_io));
    const co5300_vendor_config_t vendor = {
        .init_cmds = panel_commands,
        .init_cmds_size = sizeof(panel_commands) / sizeof(panel_commands[0]),
        .flags.use_qspi_interface = 1,
    };
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = GPIO_NUM_1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *)&vendor,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(panel_io, &panel_config, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 6, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    nvs_handle_t h;
    if (nvs_open("stock", NVS_READONLY, &h) == ESP_OK) {
        uint8_t saved;
        if (nvs_get_u8(h, "brightness", &saved) == ESP_OK) board_set_brightness(saved, false);
        nvs_close(h);
    }

    lvgl_port_cfg_t lv_config = ESP_LVGL_PORT_INIT_CONFIG();
    lv_config.task_priority = 6;
    lv_config.task_affinity = 1;
    ESP_ERROR_CHECK(lvgl_port_init(&lv_config));
    const lvgl_port_display_cfg_t display_config = {
        .io_handle = panel_io,
        .panel_handle = panel,
        // Render each invalidated area once. The SPI driver splits large transfers.
        .buffer_size = SIDE * SIDE,
        .hres = SIDE,
        .vres = SIDE,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {.buff_spiram = 1, .swap_bytes = 1},
    };
    lv_display_t *display = lvgl_port_add_disp(&display_config);
    assert(display);
    lvgl_port_lock(0);
    lv_display_add_event_cb(display, align_panel_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lvgl_port_unlock();

    i2c_master_bus_config_t i2c = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = GPIO_NUM_15,
        .scl_io_num = GPIO_NUM_14,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    i2c_master_bus_handle_t i2c_bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &i2c_bus));
    esp_lcd_panel_io_i2c_config_t touch_io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    touch_io_config.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t touch_io;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus, &touch_io_config, &touch_io));
    const esp_lcd_touch_config_t touch_config = {
        .x_max = SIDE,
        .y_max = SIDE,
        .rst_gpio_num = GPIO_NUM_2,
        .int_gpio_num = GPIO_NUM_11,
        .flags = {.mirror_x = 1, .mirror_y = 1},
    };
    esp_lcd_touch_handle_t touch;
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst9217(touch_io, &touch_config, &touch));
    const lvgl_port_touch_cfg_t input = {.disp = display, .handle = touch};
    touch_input = lvgl_port_add_touch(&input);
    ESP_ERROR_CHECK(touch_input ? ESP_OK : ESP_ERR_NO_MEM);
    lvgl_port_lock(0);
    read_touch = lv_indev_get_read_cb(touch_input);
    lv_indev_set_read_cb(touch_input, read_touch_with_wake);
    lvgl_port_unlock();
    voice_start(i2c_bus);
    app.battery_percent = -1;
    i2c_master_dev_handle_t pmic;
    const i2c_device_config_t power = {.device_address = 0x34, .scl_speed_hz = 100000};
    if (i2c_master_bus_add_device(i2c_bus, &power, &pmic) == ESP_OK &&
        xTaskCreate(battery_worker, "stock-battery", 5120, pmic, 2, NULL) != pdPASS) {
        i2c_master_bus_rm_device(pmic);
    }
    const gpio_config_t button = {
        .pin_bit_mask = 1ULL << voice_button_pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&button));
    lvgl_port_lock(0);
    lv_timer_set_period(lv_display_get_refr_timer(display), 16);
    lv_timer_t *touch_timer = lv_indev_get_read_timer(touch_input);
    if (touch_timer) lv_timer_set_period(touch_timer, 12);
    ESP_ERROR_CHECK(lv_timer_create(clock_timeout, 200, NULL) ? ESP_OK : ESP_ERR_NO_MEM);
    lv_indev_set_gesture_min_distance(touch_input, 32);
    lv_indev_set_gesture_min_velocity(touch_input, 1);
    ESP_ERROR_CHECK(lv_timer_create(poll_voice_button, 15, NULL) ? ESP_OK : ESP_ERR_NO_MEM);
    lvgl_port_unlock();
}
