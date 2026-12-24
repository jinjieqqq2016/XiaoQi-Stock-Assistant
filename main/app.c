#include <string.h>
#include <ctype.h>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "app.h"

App app;
SemaphoreHandle_t app_mutex;

bool is_us_symbol(const char *symbol)
{
    return symbol[0] >= 'A' && symbol[0] <= 'Z';
}

bool normalize_symbol(const char *input, char output[SYMBOL_SIZE])
{
    size_t length = strlen(input);
    if (length && length < SYMBOL_SIZE && isalpha((unsigned char)input[0])) {
        bool ticker = true;
        unsigned dots = 0;
        for (size_t i = 0; i < length; ++i) {
            unsigned char c = input[i];
            bool dot = c == '.' && i > 0 && i + 1 < length && dots++ == 0;
            if (!dot && !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) ticker = false;
            output[i] = toupper(c);
        }
        if (ticker) {
            output[length] = '\0';
            return true;
        }
    }
    if (length != 6 && length != 8) return false;
    const char *code = input + length - 6;
    for (size_t i = 0; i < 6; ++i) {
        if (!isdigit((unsigned char)code[i])) return false;
    }
    const char *prefix = NULL;
    if (code[0] == '6') prefix = "sh";
    if (code[0] == '0' || code[0] == '3') prefix = "sz";
    if (!strncmp(code, "920", 3) || code[0] == '8' || code[0] == '4') prefix = "bj";
    if (!prefix) return false;
    if (length == 8 && (tolower((unsigned char)input[0]) != prefix[0] ||
                        tolower((unsigned char)input[1]) != prefix[1])) return false;
    memcpy(output, prefix, 2);
    memcpy(output + 2, code, 7);
    return true;
}

static void settings_load(void)
{
    nvs_handle_t handle;
    Settings saved = {0};
    size_t length = sizeof(saved);
    if (nvs_open("stock", NVS_READONLY, &handle) == ESP_OK) {
        esp_err_t result = nvs_get_blob(handle, "settings_v4", &saved, &length);
        if (result == ESP_ERR_NVS_NOT_FOUND) {
            length = offsetof(Settings, sip);
            result = nvs_get_blob(handle, "settings_v3", &saved, &length);
            if (result == ESP_OK && length == offsetof(Settings, sip)) length = sizeof(saved);
        }
        bool loaded = result == ESP_OK && length == sizeof(saved) && saved.count <= WATCH_LIMIT;
        if (!loaded) {
            enum { LEGACY_LIMIT = 10,
                   LEGACY_WATCH_END = offsetof(Settings, symbols) + LEGACY_LIMIT * SYMBOL_SIZE };
            uint8_t legacy[LEGACY_WATCH_END + 2 * ALPACA_VALUE_SIZE];
            length = sizeof(legacy);
            result = nvs_get_blob(handle, "settings_v2", legacy, &length);
            bool has_alpaca = result == ESP_OK && length == sizeof(legacy);
            if (!has_alpaca) {
                length = LEGACY_WATCH_END;
                result = nvs_get_blob(handle, "settings_v1", legacy, &length);
            }
            memset(&saved, 0, sizeof(saved));
            if (has_alpaca || (result == ESP_OK && length == LEGACY_WATCH_END)) {
                memcpy(&saved, legacy, LEGACY_WATCH_END);
                if (has_alpaca) {
                    memcpy(saved.alpaca_key, legacy + LEGACY_WATCH_END, ALPACA_VALUE_SIZE);
                    memcpy(saved.alpaca_secret, legacy + LEGACY_WATCH_END + ALPACA_VALUE_SIZE, ALPACA_VALUE_SIZE);
                }
                loaded = saved.count <= LEGACY_LIMIT;
            }
        }
        nvs_close(handle);
        if (loaded) {
            if (saved.voice_mode == 0) saved.voice_mode = 1;
            app.settings = saved;
            return;
        }
    }
    app.settings.voice_mode = 1;
    const char *defaults[] = {"sh600519", "sz300750", "sh601318", "AAPL"};
    app.settings.count = sizeof(defaults) / sizeof(defaults[0]);
    for (size_t i = 0; i < app.settings.count; ++i) {
        strcpy(app.settings.symbols[i], defaults[i]);
    }
}

esp_err_t settings_save(const Settings *settings)
{
    nvs_handle_t handle;
    esp_err_t result = nvs_open("stock", NVS_READWRITE, &handle);
    if (result != ESP_OK) return result;
    result = nvs_set_blob(handle, "settings_v4", settings, sizeof(*settings));
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return result;
}

// 涨跌提醒：价格单位统一为“分”，0 表示未设置
static int watch_index(const char *symbol)
{
    for (size_t i = 0; i < app.settings.count; ++i) {
        if (!strcmp(app.settings.symbols[i], symbol)) return (int)i;
    }
    return -1;
}

esp_err_t alert_save(const char *symbol, uint32_t above, uint32_t below)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    int index = watch_index(symbol);
    esp_err_t result = ESP_ERR_NOT_FOUND;
    if (index >= 0) {
        Settings next = app.settings;
        next.alerts[index].above = above;
        next.alerts[index].below = below;
        result = settings_save(&next);
        if (result == ESP_OK) {
            app.settings = next;
            ++app.settings_revision;
            ++app.revision;
        }
    }
    xSemaphoreGive(app_mutex);
    return result;
}

bool alert_values(const char *symbol, uint32_t *above, uint32_t *below)
{
    bool found = false;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    int index = watch_index(symbol);
    if (index >= 0) {
        if (above) *above = app.settings.alerts[index].above;
        if (below) *below = app.settings.alerts[index].below;
        found = true;
    }
    xSemaphoreGive(app_mutex);
    return found;
}

static void overview_load(void)
{
    nvs_handle_t handle;
    if (nvs_open("stock", NVS_READONLY, &handle) != ESP_OK) return;
    OverviewSymbols saved = {0};
    size_t length = sizeof(saved);
    esp_err_t result = nvs_get_blob(handle, "overview", saved, &length);
    nvs_close(handle);
    if (result != ESP_OK || length != sizeof(saved)) return;
    for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
        if (!memchr(saved[i], '\0', sizeof(saved[i]))) return;
    }
    memcpy(app.overview_symbols, saved, sizeof(saved));
}

int overview_watch_index(size_t slot)
{
    if (!app.overview_symbols[0][0]) return slot < app.settings.count ? (int)slot : -1;
    const char *symbol = app.overview_symbols[slot];
    for (size_t i = 0; i < app.settings.count; ++i) {
        if (!strcmp(symbol, app.settings.symbols[i])) return (int)i;
    }
    return -1;
}

esp_err_t overview_save(const OverviewSymbols symbols)
{
    if (!symbols[0][0]) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
        if (!symbols[i][0]) continue;
        size_t index = 0;
        while (index < app.settings.count && strcmp(symbols[i], app.settings.symbols[index])) ++index;
        if (index == app.settings.count) {
            xSemaphoreGive(app_mutex);
            return ESP_ERR_NOT_FOUND;
        }
        for (size_t prev = 0; prev < i; ++prev) {
            if (!strcmp(symbols[i], symbols[prev])) {
                xSemaphoreGive(app_mutex);
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    nvs_handle_t handle;
    esp_err_t result = nvs_open("stock", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_blob(handle, "overview", symbols, sizeof(OverviewSymbols));
        if (result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
    }
    if (result == ESP_OK) {
        memcpy(app.overview_symbols, symbols, sizeof(app.overview_symbols));
        ++app.revision;
        ESP_LOGI("stock-watchlist", "Saved three-stock selection: %s %s %s",
                 symbols[0], symbols[1], symbols[2]);
    }
    xSemaphoreGive(app_mutex);
    return result;
}

esp_err_t watchlist_edit(const char *symbol, WatchAction action)
{
    char code[SYMBOL_SIZE];
    if (!normalize_symbol(symbol, code)) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    Settings next = app.settings;
    size_t from = 0;
    while (from < next.count && strcmp(code, next.symbols[from])) ++from;
    bool found = from < next.count;
    esp_err_t result = ESP_OK;
    if (action == WATCH_ADD) {
        if (found) result = ESP_ERR_INVALID_STATE;
        else if (next.count == WATCH_LIMIT) result = ESP_ERR_INVALID_SIZE;
        else if (strcmp(code, app.lookup_symbol) || !app.quotes[LOOKUP_SLOT].available) result = ESP_ERR_NOT_FOUND;
    } else if (!found) result = ESP_ERR_NOT_FOUND;
    if (result != ESP_OK) {
        xSemaphoreGive(app_mutex);
        return result;
    }

    size_t to = from;
    switch (action) {
        case WATCH_ADD: ++next.count; break;
        case WATCH_REMOVE: to = --next.count; break;
        case WATCH_PIN: to = 0; break;
        case WATCH_UP: if (from) --to; break;
        case WATCH_DOWN: if (from + 1 < next.count) ++to; break;
    }
    if (found && action != WATCH_REMOVE && to == from) {
        xSemaphoreGive(app_mutex);
        return ESP_OK;
    }
    typeof(next.alerts[0]) saved_alert = {0};
    if (found) saved_alert = next.alerts[from];
    size_t src = from < to ? from + 1 : to;
    size_t dst = from < to ? from : to + 1;
    size_t moved = from < to ? to - from : from - to;
    if (moved) {
        memmove(next.symbols + dst, next.symbols + src, moved * sizeof(next.symbols[0]));
        memmove(next.alerts + dst, next.alerts + src, moved * sizeof(next.alerts[0]));
    }
    if (action == WATCH_REMOVE) {
        memset(next.symbols[to], 0, SYMBOL_SIZE);
        memset(&next.alerts[to], 0, sizeof(next.alerts[to]));
    } else {
        strcpy(next.symbols[to], code);
        next.alerts[to] = saved_alert;
    }
    result = settings_save(&next);
    if (result == ESP_OK) {
        Quote quote = app.quotes[found ? from : LOOKUP_SLOT];
        if (moved) memmove(app.quotes + dst, app.quotes + src, moved * sizeof(Quote));
        app.quotes[to] = action == WATCH_REMOVE ? (Quote){0} : quote;
        memset(app.news, 0, (WATCH_LIMIT + 1) * sizeof(*app.news));
        app.settings = next;
        ++app.settings_revision;
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
    if (result == ESP_OK) market_request_quotes();
    return result;
}

// 开机自检日志：便于无屏幕时通过串口确认固件版本、自选股与内存状态
static void boot_report(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI("stock-boot", "firmware %s built %s %s", desc->version, desc->date, desc->time);
    ESP_LOGI("stock-boot", "heap %u KB, psram %u KB", (unsigned)(esp_get_free_heap_size() / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    char list[WATCH_LIMIT * (SYMBOL_SIZE + 1) + 1] = {0};
    for (size_t i = 0; i < app.settings.count; ++i) {
        if (i) strcat(list, ",");
        strcat(list, app.settings.symbols[i]);
    }
    ESP_LOGI("stock-boot", "watchlist %u: %s", (unsigned)app.settings.count, list);
    ESP_LOGI("stock-boot", "overview: %s | %s | %s", app.overview_symbols[0],
             app.overview_symbols[1], app.overview_symbols[2]);
}

void app_main(void)
{    esp_err_t error = nvs_flash_init();
    if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        esp_ota_img_states_t state;
        if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
            state == ESP_OTA_IMG_PENDING_VERIFY) {
            esp_ota_mark_app_invalid_rollback_and_reboot();
            esp_restart();
        }
        ESP_ERROR_CHECK(nvs_flash_erase());
        error = nvs_flash_init();
    }
    ESP_ERROR_CHECK(error);
    app_mutex = xSemaphoreCreateMutex();
    assert(app_mutex);
    usage_init();
    update_boot();
    app.news = heap_caps_calloc(WATCH_LIMIT + 1, sizeof(*app.news), MALLOC_CAP_SPIRAM);
    app.chart = heap_caps_calloc(1 + OVERVIEW_COUNT, sizeof(*app.chart), MALLOC_CAP_SPIRAM);
    assert(app.news && app.chart);
    app.overview = app.chart + 1;
    settings_load();
    overview_load();
    boot_report();
    market_start();
    network_start();
    board_start();
    screen_start();
}
