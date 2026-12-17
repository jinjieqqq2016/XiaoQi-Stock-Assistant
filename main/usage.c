#include "app.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_system.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    unsigned counters[METRIC_COUNT];
    struct { char symbol[SYMBOL_SIZE]; unsigned count; } stocks[32];
    unsigned count, sequence;
} Usage;

static Usage current, pending;
static uint32_t boot_id, sequence;
static SemaphoreHandle_t lock;
static uint32_t generation;

void usage_init(void)
{
    lock = xSemaphoreCreateMutex();
    assert(lock);
    boot_id = esp_random();
    nvs_handle_t h;
    if (nvs_open("stock", NVS_READONLY, &h) != ESP_OK) return;
    nvs_get_u8(h, "consent", &app.consent);
    nvs_get_u32(h, "generation", &generation);
    nvs_close(h);
}

bool usage_save(unsigned consent)
{
    if (consent > 2) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool changed = consent != app.consent;
    nvs_handle_t h;
    esp_err_t rc = nvs_open("stock", NVS_READWRITE, &h);
    if (rc == ESP_OK) {
        rc = nvs_set_u8(h, "consent", consent);
        if (rc == ESP_OK && changed) rc = nvs_set_u32(h, "generation", generation + 1);
        if (rc == ESP_OK) rc = nvs_commit(h);
        nvs_close(h);
    }
    if (rc == ESP_OK) {
        if (changed) {
            ++generation;
            memset(&current, 0, sizeof(current));
            memset(&pending, 0, sizeof(pending));
        }
        app.consent = consent;
    }
    xSemaphoreGive(lock);
    return rc == ESP_OK;
}

void usage_add(Metric metric, unsigned amount)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (app.consent) current.counters[metric] += amount;
    xSemaphoreGive(lock);
}

void usage_view(const char *symbol)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (app.consent) {
        ++current.counters[QUERIES];
        ++current.counters[is_us_symbol(symbol) ? US_VIEWS : CN_VIEWS];
    }
    if (app.consent == 2) {
        unsigned i = 0;
        while (i < current.count && strcmp(current.stocks[i].symbol, symbol)) ++i;
        if (i < 32) {
            if (i == current.count) strcpy(current.stocks[current.count++].symbol, symbol);
            ++current.stocks[i].count;
        }
    }
    xSemaphoreGive(lock);
}

// Retry an identical batch until the server acknowledges it. New events accumulate separately.
int usage_append(char *body, int len, int capacity)
{
    wifi_ap_record_t ap;
    int signal = esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    int battery = app.battery_percent, charging = app.charging, watches = app.settings.count;
    xSemaphoreGive(app_mutex);
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!pending.sequence) {
        pending = current;
        pending.sequence = ++sequence;
        memset(&current, 0, sizeof(current));
    }
    --len;
    len += snprintf(body + len, capacity - len,
        ",\"health\":{\"battery\":%d,\"charging\":%d,\"signal\":%d,\"uptime\":%u,\"reset\":%d},"
        "\"consent\":%u,\"generation\":%lu,\"batch\":\"%08lx-%u\"",
        battery, charging, signal, (unsigned)(esp_timer_get_time() / 1000000), esp_reset_reason(),
        app.consent, (unsigned long)generation, (unsigned long)boot_id, pending.sequence);
    if (app.consent && len < capacity) {
        len += snprintf(body + len, capacity - len, ",\"watches\":%d,\"counts\":[", watches);
        for (unsigned i = 0; i < METRIC_COUNT && len < capacity; ++i)
            len += snprintf(body + len, capacity - len, "%s%u", i ? "," : "", pending.counters[i]);
        if (len < capacity) len += snprintf(body + len, capacity - len, "],\"stocks\":{");
        for (unsigned i = 0; i < pending.count && len < capacity; ++i)
            len += snprintf(body + len, capacity - len, "%s\"%s\":%u", i ? "," : "", pending.stocks[i].symbol, pending.stocks[i].count);
        if (len < capacity) body[len++] = '}';
    }
    xSemaphoreGive(lock);
    if (len >= capacity - 1) return -1;
    body[len++] = '}';
    body[len] = 0;
    return len;
}

void usage_ack(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    pending.sequence = 0;
    xSemaphoreGive(lock);
}
