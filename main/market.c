#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "app.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define QUOTE_INTERVAL_MS 1000
#define NEWS_CACHE_US (5LL * 60 * 1000000)
#define QUOTE_URL "https://qt.gtimg.cn/q="
static const char *TAG = "market";
static TaskHandle_t quote_task;
static TaskHandle_t chart_task;
static TaskHandle_t us_task;
static QueueHandle_t news_queue;
extern const uint8_t gbk_start[] asm("_binary_gbk_table_bin_start");

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
    esp_http_client_handle_t quote_client;
} Response;

typedef struct {
    char symbol[SYMBOL_SIZE];
    uint32_t settings_revision;
} NewsRequest;

enum { CHART_SLOTS = 1 + OVERVIEW_COUNT };

typedef struct {
    char symbol[SYMBOL_SIZE];
    ChartPeriod period;
    uint32_t revision;
} ChartRequest;

typedef struct {
    uint32_t revision;
    int64_t next_fetch;
} ChartSchedule;

static Chart *chart_slot(size_t slot)
{
    return slot == 0 ? app.chart : &app.overview[slot - 1];
}

static esp_err_t http_event(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    Response *response = event->user_data;
    if (response->length + event->data_len >= response->capacity) {
        response->length = response->capacity;
        return ESP_FAIL;
    }
    memcpy(response->data + response->length, event->data, event->data_len);
    response->length += event->data_len;
    response->data[response->length] = '\0';
    return ESP_OK;
}

static int get_url(const char *url, const char *referer, Response *response)
{
    response->length = 0;
    response->data[0] = '\0';
    bool quotes = !strncmp(url, QUOTE_URL, sizeof(QUOTE_URL) - 1);
    const esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = quotes ? 2400 : 4500,
        .event_handler = http_event,
        .user_data = response,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true,
        .user_agent = "Mozilla/5.0",
    };
    // Each worker owns its response. Only the quote worker keeps a connection.
    esp_http_client_handle_t client = response->quote_client;
    if (client && esp_http_client_set_url(client, url) != ESP_OK) {
        esp_http_client_cleanup(client);
        client = response->quote_client = NULL;
    }
    if (!client) client = esp_http_client_init(&config);
    if (!client) return 0;
    if (referer) esp_http_client_set_header(client, "Referer", referer);

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    bool complete = esp_http_client_is_complete_data_received(client);
    bool ok = err == ESP_OK && status == 200 && complete && response->length < response->capacity;
    if (quotes && ok) response->quote_client = client;
    else {
        esp_http_client_cleanup(client);
        response->quote_client = NULL;
    }
    if (!ok) usage_add(REQUEST_ERRORS, 1);
    if (!ok) ESP_LOGW(TAG, "HTTP failed (%s, status %d, length %u)", esp_err_to_name(err), status,
                      (unsigned)response->length);
    return ok ? 200 : status == 200 ? 0 : status;
}

static size_t utf8_encode(unsigned code, char *output)
{
    if (code < 0x80) {
        output[0] = code;
        return 1;
    }
    if (code < 0x800) {
        output[0] = 0xc0 | (code >> 6);
        output[1] = 0x80 | (code & 0x3f);
        return 2;
    }
    output[0] = 0xe0 | (code >> 12);
    output[1] = 0x80 | ((code >> 6) & 0x3f);
    output[2] = 0x80 | (code & 0x3f);
    return 3;
}

static void gbk_name(const char *source, char output[64])
{
    const uint8_t *src = (const uint8_t *)source;
    size_t pos = 0;
    while (*src && pos + 3 < 64) {
        unsigned code = *src++;
        if (code >= 0x80) {
            if (code >= 0x81 && code <= 0xfe && *src >= 0x40 && *src <= 0xfe && *src != 0x7f) {
                unsigned column = *src - 0x40 - (*src >= 0x80);
                size_t offset = 2 * ((code - 0x81) * 190 + column);
                code = gbk_start[offset] | (gbk_start[offset + 1] << 8);
                ++src;
            } else {
                code = 0xfffd;
            }
        }
        pos += utf8_encode(code ? code : 0xfffd, output + pos);
    }
    output[pos] = '\0';
}

static bool number_string(const char *field, char output[PRICE_SIZE], bool sign)
{
    if (!field || !field[0] || strlen(field) >= PRICE_SIZE) return false;
    char *end;
    float value = strtof(field, &end);
    if (end == field || *end || !isfinite(value) || fabsf(value) > 1000000) return false;
    snprintf(output, PRICE_SIZE, sign ? "%+.2f" : "%.2f", value == 0 ? 0.0 : (double)value);
    return true;
}

static bool parse_quote(char *body, const char *symbol, Quote *quote)
{
    char marker[20];
    snprintf(marker, sizeof(marker), "v_%s=\"", symbol);
    char *begin = strstr(body, marker);
    if (!begin) return false;
    begin += strlen(marker);
    char *end = strchr(begin, '"');
    if (!end) return false;
    *end = '\0';
    char *fields[35];
    for (size_t i = 0; i < 35; ++i) fields[i] = strsep(&begin, "~");
    if (!fields[34]) return false;
    const char *code = symbol + 2;
    if (!strncmp(symbol, "us", 2)) {
        size_t n = strlen(code);
        if (strncmp(fields[2], code, n) || (fields[2][n] && fields[2][n] != '.')) return false;
        if (strlen(fields[2] + n) < sizeof(quote->exchange)) strcpy(quote->exchange, fields[2] + n);
        struct tm eastern = {0};
        const char *end_time = strptime(fields[30], "%Y-%m-%d %H:%M:%S", &eastern);
        if (!end_time || *end_time || !strftime(quote->time, sizeof(quote->time), "%Y%m%d%H%M%S", &eastern)) return false;
    } else {
        if (strcmp(fields[2], code) || strlen(fields[30]) != 14 || strspn(fields[30], "0123456789") != 14) return false;
        strcpy(quote->time, fields[30]);
    }
    if (number_string(fields[3], quote->price, false) &&
        number_string(fields[32], quote->pct, true) && number_string(fields[31], quote->change, true)) {
        gbk_name(fields[1], quote->name);
        number_string(fields[5], quote->open, false);
        number_string(fields[33], quote->high, false);
        number_string(fields[34], quote->low, false);
        quote->available = true;
        quote->fetched_at = esp_timer_get_time();
    }
    return quote->available;
}

static bool market_connected(void)
{
    return app.ip[0] && time(NULL) >= 1735689600;
}

static Chart *chart_cache;
static unsigned next_cache;

enum { CACHE_SIZE = 2 * (WATCH_LIMIT + 1) };

void market_clear_cache(void)
{
    memset(chart_cache, 0, CACHE_SIZE * sizeof(Chart));
}

static bool trading_window(bool us)
{
    time_t now = time(NULL) + (us ? 0 : 8 * 3600);
    struct tm local;
    gmtime_r(&now, &local);
    if (!local.tm_wday || local.tm_wday == 6) return false;
    int minute = local.tm_hour * 60 + local.tm_min;
    if (us) return minute >= 8 * 60 && minute <= 23 * 60 + 59;
    return (minute >= 555 && minute <= 691) || (minute >= 779 && minute <= 905);
}

static void merge_quote(Quote *current, const Quote *incoming)
{
    if (!incoming->available) {
        current->stale = true;
        return;
    }
    // Both feeds use fixed-width YYYYMMDDhhmmss in the symbol's market time.
    // An older snapshot must not refresh the age or roll back any price fields.
    if (current->available && strcmp(incoming->time, current->time) < 0) return;
    *current = *incoming;
}

static bool refresh_quotes(Response *response)
{
    char symbols[WATCH_LIMIT + 1][SYMBOL_SIZE];
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    size_t count = app.settings.count;
    bool connected = market_connected();
    uint32_t revision = app.settings_revision;
    memcpy(symbols, app.settings.symbols, sizeof(app.settings.symbols));
    size_t lookup = count;
    if (app.lookup_symbol[0]) {
        for (size_t i = 0; i < count; ++i) {
            if (!strcmp(symbols[i], app.lookup_symbol)) lookup = i;
        }
        if (lookup == count) strcpy(symbols[count++], app.lookup_symbol);
    } else {
        lookup = LOOKUP_SLOT + 1;
    }
    size_t watch_count = app.settings.count;
    xSemaphoreGive(app_mutex);
    if (!count || !connected) return false;
    char url[sizeof(QUOTE_URL) + (WATCH_LIMIT + 1) * (SYMBOL_SIZE + 2)] = QUOTE_URL;
    char codes[WATCH_LIMIT + 1][SYMBOL_SIZE + 2];
    bool has_us = false;
    for (size_t i = 0; i < count; ++i) {
        bool us = is_us_symbol(symbols[i]);
        has_us |= us;
        strcpy(codes[i], us ? "us" : "");
        strcat(codes[i], symbols[i]);
        if (i) strcat(url, ",");
        strcat(url, codes[i]);
    }
    int status = get_url(url, "https://gu.qq.com/", response);
    bool http_ok = status == 200;
    Quote latest[WATCH_LIMIT + 1] = {0};
    if (http_ok) {
        // Parse each line independently so the field separators can be replaced in place.
        char *line = response->data;
        while (line && *line) {
            char *next = strchr(line, '\n');
            if (next) *next++ = '\0';
            for (size_t i = 0; i < count; ++i) {
                if (parse_quote(line, codes[i], &latest[i])) {
                    break;
                }
            }
            line = next;
        }
    }
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    char fired[4][SYMBOL_SIZE];
    bool fired_up[4];
    unsigned fired_count = 0;
    if (revision == app.settings_revision) {
        for (size_t i = 0; i < watch_count; ++i) {
            merge_quote(&app.quotes[i], &latest[i]);
            if (fired_count == sizeof(fired) / sizeof(fired[0])) continue;
            uint32_t above = app.settings.alerts[i].above, below = app.settings.alerts[i].below;
            if (!above && !below) continue;
            double price = strtod(latest[i].price, NULL);
            if (!(price > 0)) continue;
            uint32_t cents = (uint32_t)(price * 100.0 + 0.5);
            bool up = above && cents >= above;
            bool down = below && cents <= below;
            if (!up && !down) continue;
            strcpy(fired[fired_count], app.settings.symbols[i]);
            fired_up[fired_count++] = up;
            app.settings.alerts[i].above = app.settings.alerts[i].below = 0;
            settings_save(&app.settings);
            ++app.settings_revision;
        }
        if (has_us) app.us_status = http_ok ? US_OK : status == 429 ? US_THROTTLED : US_ERROR;
        if (lookup < count && strcmp(symbols[lookup], app.lookup_symbol) == 0) {
            merge_quote(&app.quotes[LOOKUP_SLOT], &latest[lookup]);
        }
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
    // 提示音与屏幕提示回到 LVGL 线程处理，避免和界面线程的锁顺序打结
    for (unsigned i = 0; i < fired_count; ++i) screen_alert(fired[i], fired_up[i]);
    return has_us;
}

static bool chart_due(Chart *chart, bool us, const ChartSchedule *schedule, int64_t now, ChartRequest *request)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool due = market_connected() && chart->symbol[0] && is_us_symbol(chart->symbol) == us &&
               (schedule->revision != chart->revision || now >= schedule->next_fetch);
    if (due) {
        strcpy(request->symbol, chart->symbol);
        request->period = chart->period;
        request->revision = chart->revision;
    }
    xSemaphoreGive(app_mutex);
    return due;
}

static void refresh_cn_chart(Chart *chart, const ChartRequest *request, Response *response, Chart *history);

static void quote_worker(void *arg)
{
    Response response = {.capacity = 32768};
    response.data = heap_caps_malloc(response.capacity, MALLOC_CAP_SPIRAM);
    assert(response.data);
    for (;;) {
        int64_t started = esp_timer_get_time();
        bool has_us = refresh_quotes(&response);
        int interval = trading_window(false) || (has_us && trading_window(true)) ? QUOTE_INTERVAL_MS : 15000;
        if (!market_connected()) interval = 2000;
        if (interval != QUOTE_INTERVAL_MS && response.quote_client) {
            esp_http_client_cleanup(response.quote_client);
            response.quote_client = NULL;
        }
        int64_t remaining = interval - (esp_timer_get_time() - started) / 1000;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(remaining > 250 ? remaining : 250));
    }
}

static void cn_chart_worker(void *arg)
{
    Response response = {.capacity = 32768};
    response.data = heap_caps_malloc(response.capacity, MALLOC_CAP_SPIRAM);
    Chart *history = heap_caps_malloc(sizeof(*history), MALLOC_CAP_SPIRAM);
    assert(response.data && history);
    ChartSchedule schedule[CHART_SLOTS] = {0};
    for (;;) {
        int64_t started = esp_timer_get_time();
        for (size_t i = 0; i < CHART_SLOTS; ++i) {
            Chart *chart = chart_slot(i);
            ChartRequest request;
            if (chart_due(chart, false, &schedule[i], started, &request)) {
                refresh_cn_chart(chart, &request, &response, history);
                schedule[i].revision = request.revision;
                schedule[i].next_fetch = started + (request.period == CHART_MINUTE ? 30 : 60) * 1000000LL;
            }
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1500));
    }
}

static const char *json_text(const cJSON *item, const char *name)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, name));
    return value ? value : "";
}

static void record_candle(Chart *chart, Candle candle, unsigned limit)
{
    if (!candle.minute) return;
    unsigned index = 0;
    while (index < chart->count && chart->candles[index].minute < candle.minute) ++index;
    if (index < chart->count && chart->candles[index].minute == candle.minute) {
        chart->candles[index] = candle;
        return;
    }
    if (chart->count == limit) {
        if (index == 0) return;
        memmove(chart->candles, chart->candles + 1, (--chart->count) * sizeof(Candle));
        --index;
    }
    memmove(chart->candles + index + 1, chart->candles + index, (chart->count - index) * sizeof(Candle));
    chart->candles[index] = candle;
    ++chart->count;
}

static double candle_field(const cJSON *item)
{
    const char *text = cJSON_GetStringValue(item);
    if (!text || !text[0]) return 0;
    char *end;
    double value = strtod(text, &end);
    return !*end && isfinite(value) && value > 0 && value <= 1000000 ? value : 0;
}

static Candle cn_candle(const cJSON *row, ChartPeriod period, bool sina)
{
    const char *date = sina ? json_text(row, "day") : cJSON_GetStringValue(cJSON_GetArrayItem(row, 0));
    if (!date) return (Candle){0};
    char separated_date[17];
    if (!sina && period == CHART_MINUTE) {
        if (strlen(date) != 12 || strspn(date, "0123456789") != 12) return (Candle){0};
        snprintf(separated_date, sizeof(separated_date), "%.4s-%.2s-%.2s %.2s:%.2s",
                 date, date + 4, date + 6, date + 8, date + 10);
        date = separated_date;
    }
    struct tm local = {0};
    const char *format = period == CHART_DAILY ? "%Y-%m-%d" : sina ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H:%M";
    const char *end = strptime(date, format, &local);
    if (!end || *end) return (Candle){0};
    Candle bar = {.minute = (int64_t)timegm(&local) / 60};
    if (sina) {
        bar.open = candle_field(cJSON_GetObjectItemCaseSensitive(row, "open"));
        bar.close = candle_field(cJSON_GetObjectItemCaseSensitive(row, "close"));
        bar.high = candle_field(cJSON_GetObjectItemCaseSensitive(row, "high"));
        bar.low = candle_field(cJSON_GetObjectItemCaseSensitive(row, "low"));
    } else {
        bar.open = candle_field(cJSON_GetArrayItem(row, 1));
        bar.close = candle_field(cJSON_GetArrayItem(row, 2));
        bar.high = candle_field(cJSON_GetArrayItem(row, 3));
        bar.low = candle_field(cJSON_GetArrayItem(row, 4));
    }
    if (bar.low <= 0 || bar.open < bar.low || bar.open > bar.high || bar.close < bar.low || bar.close > bar.high) bar.minute = 0;
    return bar;
}

static bool fetch_cn_chart(const char *symbol, ChartPeriod period, Response *response, Chart *history)
{
    char url[146];
    bool sina = strncmp(symbol, "bj", 2) == 0;
    unsigned limit = period == CHART_MINUTE ? CANDLE_LIMIT : RECENT_CANDLES;
    if (sina) {
        snprintf(url, sizeof(url), "https://quotes.sina.cn/cn/api/jsonp_v2.php/var%%20data=/CN_MarketDataService.getKLineData"
                 "?symbol=%s&scale=%u&ma=no&datalen=%u", symbol, period == CHART_MINUTE ? 1 : 240, limit);
    } else if (period == CHART_MINUTE) {
        snprintf(url, sizeof(url), "https://ifzq.gtimg.cn/appstock/app/kline/mkline?param=%s,m1,,%u",
                 symbol, limit);
    } else {
        snprintf(url, sizeof(url), "https://ifzq.gtimg.cn/appstock/app/fqkline/get?param=%s,day,,,%u,qfq", symbol, limit);
    }
    if (get_url(url, sina ? "https://finance.sina.com.cn/" : "https://gu.qq.com/", response) != 200) return false;
    const char *start = sina ? strstr(response->data, "var data=(") : response->data;
    if (!start) return false;
    cJSON *payload = cJSON_Parse(sina ? start + strlen("var data=(") : start);
    const cJSON *code = cJSON_GetObjectItemCaseSensitive(payload, "code");
    bool ok = sina ? (cJSON_IsArray(payload) || cJSON_IsNull(payload)) : cJSON_IsNumber(code) && code->valueint == 0;
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(payload, "data");
    const cJSON *stock = cJSON_GetObjectItemCaseSensitive(data, symbol);
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(stock, period == CHART_MINUTE ? "m1" : "qfqday");
    if (!rows && period == CHART_DAILY) rows = cJSON_GetObjectItemCaseSensitive(stock, "day");
    if (sina) rows = payload;
    const cJSON *row;
    cJSON_ArrayForEach(row, rows) record_candle(history, cn_candle(row, period, sina), limit);
    cJSON_Delete(payload);
    return ok;
}

static unsigned recent_candle_start(const Chart *history)
{
    if (history->count <= RECENT_CANDLES) return 0;
    unsigned start = history->count - RECENT_CANDLES;
    double last_close = history->candles[history->count - 1].close;
    for (unsigned i = start; i < history->count; ++i) {
        const Candle *bar = &history->candles[i];
        if (bar->low != last_close || bar->high != last_close) return start;
    }
    // Show the longer window when the recent candles all have the same price.
    return 0;
}

static void refresh_cn_chart(Chart *chart, const ChartRequest *request, Response *response, Chart *history)
{
    history->count = 0;
    history->displayed_period = request->period;
    int64_t fetch_start = esp_timer_get_time();
    bool ok = fetch_cn_chart(request->symbol, request->period, response, history);
    if (chart == app.chart && ok && !history->count && request->period == CHART_MINUTE) {
        history->displayed_period = CHART_DAILY;
        ok = fetch_cn_chart(request->symbol, CHART_DAILY, response, history);
    }
    if (ok && history->count) {
        usage_add(CHART_MS, (esp_timer_get_time() - fetch_start) / 1000);
        usage_add(CHART_LOADS, 1);
    }
    unsigned start = recent_candle_start(history);
    unsigned count = history->count - start;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (request->revision == chart->revision) {
        if (ok && count) {
            if (!chart->count) {
                ESP_LOGI(TAG, "Loaded %u %s K-line bars for %s", count,
                         history->displayed_period == CHART_MINUTE ? "1-minute" : "daily", request->symbol);
            }
            chart->count = count;
            chart->displayed_period = history->displayed_period;
            memcpy(chart->candles, history->candles + start, count * sizeof(Candle));
        }
        chart->status = ok ? US_OK : US_ERROR;
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
}

static int find_symbol(const char *symbol);

static Candle us_minute_bar(const char *row)
{
    struct tm local = {0};
    const char *cursor = row ? strptime(row, "%Y-%m-%d %H:%M", &local) : NULL;
    if (!cursor || *cursor != ',') return (Candle){0};
    Candle bar = {.minute = timegm(&local) / 60};
    double *values[] = {&bar.open, &bar.close, &bar.high, &bar.low};
    for (unsigned i = 0; i < 4; ++i) {
        char *end;
        double v = strtod(cursor + 1, &end);
        if (!(v > 0 && v <= 1000000) || *end != ',') return (Candle){0};
        *values[i] = v;
        cursor = end;
    }
    if (bar.low > bar.open || bar.low > bar.close || bar.high < bar.open || bar.high < bar.close) return (Candle){0};
    return bar;
}

static int fetch_us_minutes(const char *symbol, const char *exchange, Response *response, Chart *history)
{
    unsigned market = !strcmp(exchange, ".OQ") ? 105 : !strcmp(exchange, ".N") ? 106 : !strcmp(exchange, ".AM") ? 107 : 0;
    if (!market) return 0;
    char code[SYMBOL_SIZE], url[224];
    strcpy(code, symbol);
    char *dot = strchr(code, '.');
    if (dot) *dot = '_';
    snprintf(url, sizeof(url), "https://push2his.eastmoney.com/api/qt/stock/kline/get?secid=%u.%s&klt=1&fqt=0"
             "&lmt=60&end=20500101&fields1=f1,f2,f3&fields2=f51,f52,f53,f54,f55,f56", market, code);
    int status = get_url(url, "https://quote.eastmoney.com/", response);
    if (status != 200) return status;
    cJSON *payload = cJSON_Parse(response->data);
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(payload, "data");
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(data, "klines");
    if (!strcmp(json_text(data, "code"), code) && cJSON_IsArray(rows)) {
        const cJSON *row;
        cJSON_ArrayForEach(row, rows) record_candle(history, us_minute_bar(cJSON_GetStringValue(row)), RECENT_CANDLES);
    }
    cJSON_Delete(payload);
    return status;
}

// push2his 的 1 分钟 K 线在部分网络会被直接断连，用 push2 的分时点兜底：
// 每个分钟点退化为一根同价 K 柱，图形呈折线，但至少能看走势
static int fetch_us_trends(const char *symbol, const char *exchange, Response *response, Chart *history)
{
    unsigned market = !strcmp(exchange, ".OQ") ? 105 : !strcmp(exchange, ".N") ? 106 : !strcmp(exchange, ".AM") ? 107 : 0;
    if (!market) return 0;
    char code[SYMBOL_SIZE], url[208];
    strcpy(code, symbol);
    char *dot = strchr(code, '.');
    if (dot) *dot = '_';
    snprintf(url, sizeof(url), "https://push2.eastmoney.com/api/qt/stock/trends2/get?secid=%u.%s"
             "&fields1=f1,f2,f3&fields2=f51,f53&ndays=1&iscr=0", market, code);
    int status = get_url(url, "https://quote.eastmoney.com/", response);
    if (status != 200) return status;
    cJSON *payload = cJSON_Parse(response->data);
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(payload, "data");
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(data, "trends");
    if (!strcmp(json_text(data, "code"), code) && cJSON_IsArray(rows)) {
        const cJSON *row;
        cJSON_ArrayForEach(row, rows) {
            const char *text = cJSON_GetStringValue(row);
            struct tm local = {0};
            const char *cursor = text ? strptime(text, "%Y-%m-%d %H:%M", &local) : NULL;
            if (!cursor || *cursor != ',') continue;
            char *end;
            double price = strtod(cursor + 1, &end);
            if (!(price > 0 && price <= 1000000)) continue;
            record_candle(history, (Candle){.minute = timegm(&local) / 60, .open = price,
                                            .high = price, .low = price, .close = price}, RECENT_CANDLES);
        }
    }
    cJSON_Delete(payload);
    return status;
}

static void refresh_us_chart(Chart *chart, const ChartRequest *request, Response *response, Chart *history){
    int64_t started = esp_timer_get_time();
    char exchange[4] = {0};
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    int index = find_symbol(request->symbol);
    if (index >= 0) strcpy(exchange, app.quotes[index].exchange);
    xSemaphoreGive(app_mutex);
    history->count = 0;
    if (!exchange[0]) {
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        if (chart->revision == request->revision && app.us_status != US_IDLE) {
            chart->status = US_ERROR;
            ++app.revision;
        }
        xSemaphoreGive(app_mutex);
        return;
    }
    history->displayed_period = CHART_MINUTE;
    int status = fetch_us_minutes(request->symbol, exchange, response, history);
    if (!history->count) {
        status = fetch_us_trends(request->symbol, exchange, response, history);
    }
    if (!history->count) {
        char code[SYMBOL_SIZE + 5];
        snprintf(code, sizeof(code), "us%s%s", request->symbol, exchange);
        history->displayed_period = CHART_DAILY;
        if (!fetch_cn_chart(code, CHART_DAILY, response, history)) history->count = 0;
    }
    UsStatus state = history->count ? US_OK : status == 429 ? US_THROTTLED : US_ERROR;
    if (history->count) {
        usage_add(CHART_MS, (esp_timer_get_time() - started) / 1000);
        usage_add(CHART_LOADS, 1);
    }
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (chart->revision == request->revision && !strcmp(chart->symbol, request->symbol)) {
        if (history->count) {
            chart->displayed_period = history->displayed_period;
            chart->count = history->count;
            memcpy(chart->candles, history->candles, history->count * sizeof(Candle));
        }
        chart->status = state;
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
}

static void us_worker(void *arg)
{
    Response response = {.capacity = 65536};
    response.data = heap_caps_malloc(response.capacity, MALLOC_CAP_SPIRAM);
    Chart *history = heap_caps_malloc(sizeof(*history), MALLOC_CAP_SPIRAM);
    assert(response.data && history);
    ChartSchedule schedule[CHART_SLOTS] = {0};
    for (;;) {
        for (size_t i = 0; i < CHART_SLOTS; ++i) {
            Chart *chart = chart_slot(i);
            ChartRequest request;
            int64_t now = esp_timer_get_time();
            if (chart_due(chart, true, &schedule[i], now, &request)) {
                refresh_us_chart(chart, &request, &response, history);
                schedule[i].revision = request.revision;
                schedule[i].next_fetch = now + (history->count ? 30 : 3) * 1000000LL;
            }
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2000));
    }
}

static void clean_text(char *output, size_t capacity, const char *input)
{
    static const struct { const char *entity; const char replacement; } entities[] = {
        {"&nbsp;", ' '}, {"&amp;", '&'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&lt;", '<'}, {"&gt;", '>'},
    };
    size_t written = 0;
    while (*input && written + 1 < capacity) {
        const char *close = *input == '<' ? strchr(input, '>') : NULL;
        if (close && close - input < 80) {
            input = close + 1;
            continue;
        }
        bool replaced = false;
        if (*input == '&') {
            for (size_t i = 0; i < sizeof(entities) / sizeof(entities[0]); ++i) {
                size_t length = strlen(entities[i].entity);
                if (strncmp(input, entities[i].entity, length) == 0) {
                    output[written++] = entities[i].replacement;
                    input += length;
                    replaced = true;
                    break;
                }
            }
        }
        if (replaced) continue;
        unsigned char byte = *input;
        size_t length = byte < 0x80 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
        size_t valid = 1;
        while (valid < length && ((unsigned char)input[valid] & 0xC0) == 0x80) ++valid;
        if (valid != length || written + length >= capacity) break;
        if (byte < 0x20) output[written++] = ' ';
        else {
            memcpy(output + written, input, length);
            written += length;
        }
        input += length;
    }
    output[written] = '\0';
}

static void encode_keyword(const char *input, char *output)
{
    static const char hex[] = "0123456789ABCDEF";
    while (*input) {
        unsigned char byte = *input++;
        *output++ = '%';
        *output++ = hex[byte >> 4];
        *output++ = hex[byte & 15];
    }
    *output = '\0';
}

static bool fetch_news(const char *keyword, Response *response, News *news)
{
    char encoded[64 * 3];
    encode_keyword(keyword, encoded);
    char url[660];
    snprintf(url, sizeof(url), "https://search-api-web.eastmoney.com/search/jsonp?cb=news&param="
             "%%7B%%22uid%%22%%3A%%22%%22%%2C%%22keyword%%22%%3A%%22%s%%22%%2C%%22type%%22%%3A%%5B"
             "%%22cmsArticleWebOld%%22%%5D%%2C%%22client%%22%%3A%%22web%%22%%2C%%22clientVersion%%22%%3A"
             "%%22curr%%22%%2C%%22param%%22%%3A%%7B%%22cmsArticleWebOld%%22%%3A%%7B%%22searchScope%%22%%3A"
             "%%22default%%22%%2C%%22sort%%22%%3A%%22time%%22%%2C%%22pageIndex%%22%%3A1%%2C%%22pageSize%%22"
             "%%3A%u%%7D%%7D%%7D", encoded, (unsigned)NEWS_LIMIT);
    if (get_url(url, "https://so.eastmoney.com/", response) != 200) return false;
    char *start = strchr(response->data, '{');
    if (!start) return false;
    cJSON *root = cJSON_Parse(start);
    const cJSON *result = cJSON_GetObjectItemCaseSensitive(root, "result");
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(result, "cmsArticleWebOld");
    const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "code");
    bool ok = cJSON_IsNumber(code) && code->valueint == 0 &&
              (cJSON_IsArray(items) || cJSON_IsNull(items));
    if (ok) {
        const cJSON *item;
        cJSON_ArrayForEach(item, items) {
            const char *title = json_text(item, "title");
            if (!title[0]) continue;
            Article *article = &news->items[news->count];
            clean_text(article->title, sizeof(article->title), title);
            bool duplicate = false;
            for (size_t i = 0; i < news->count; ++i) {
                if (!strcmp(news->items[i].title, article->title)) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate || !article->title[0]) continue;
            clean_text(article->source, sizeof(article->source), json_text(item, "mediaName"));
            clean_text(article->summary, sizeof(article->summary), json_text(item, "content"));
            snprintf(article->date, sizeof(article->date), "%s", json_text(item, "date"));
            if (++news->count == NEWS_LIMIT) break;
        }
    }
    cJSON_Delete(root);
    return ok;
}

static int find_symbol(const char *symbol)
{
    for (size_t i = 0; i < app.settings.count; ++i) {
        if (!strcmp(symbol, app.settings.symbols[i])) return (int)i;
    }
    if (symbol[0] && strcmp(symbol, app.lookup_symbol) == 0) return LOOKUP_SLOT;
    return -1;
}

static void news_worker(void *arg)
{
    Response response = {.capacity = 160 * 1024};
    response.data = heap_caps_malloc(response.capacity, MALLOC_CAP_SPIRAM);
    News *news = heap_caps_malloc(sizeof(*news), MALLOC_CAP_SPIRAM);
    assert(response.data && news);
    NewsRequest request;
    for (;;) {
        if (xQueueReceive(news_queue, &request, portMAX_DELAY) != pdTRUE) continue;
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        int index = find_symbol(request.symbol);
        bool current = index >= 0 && request.settings_revision == app.settings_revision;
        bool connected = market_connected();
        char keyword[64];
        const char *code = is_us_symbol(request.symbol) ? request.symbol : request.symbol + 2;
        strcpy(keyword, current && app.quotes[index].name[0] ? app.quotes[index].name : code);
        xSemaphoreGive(app_mutex);
        if (!current) continue;
        memset(news, 0, sizeof(*news));
        bool ok = connected && fetch_news(keyword, &response, news);
        if (ok && !news->count && strcmp(keyword, code)) {
            ok = fetch_news(code, &response, news);
        }
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        if (request.settings_revision == app.settings_revision && find_symbol(request.symbol) == index) {
            if (ok) {
                news->state = NEWS_READY;
                news->fetched_at = esp_timer_get_time();
                app.news[index] = *news;
            } else {
                app.news[index].state = NEWS_ERROR;
            }
            ++app.revision;
        }
        xSemaphoreGive(app_mutex);
    }
}

void market_request_news(const char *symbol)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    int index = find_symbol(symbol);
    bool needed = index >= 0 && (app.news[index].state != NEWS_READY ||
                  esp_timer_get_time() - app.news[index].fetched_at >= NEWS_CACHE_US);
    NewsRequest request = {.settings_revision = app.settings_revision};
    if (needed) {
        strcpy(request.symbol, symbol);
        app.news[index].state = NEWS_LOADING;
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
    if (needed) xQueueOverwrite(news_queue, &request);
}

void market_request_quotes(void)
{
    if (quote_task) xTaskNotifyGive(quote_task);
    if (us_task) xTaskNotifyGive(us_task);
}

void market_lookup_select(const char *symbol)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool changed = strcmp(app.lookup_symbol, symbol) != 0;
    if (changed) {
        strcpy(app.lookup_symbol, symbol);
        memset(&app.quotes[LOOKUP_SLOT], 0, sizeof(Quote));
        memset(&app.news[LOOKUP_SLOT], 0, sizeof(News));
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
    if (changed && quote_task) xTaskNotifyGive(quote_task);
}

static bool select_chart(Chart *chart, const char *symbol, ChartPeriod period)
{
    if (!strcmp(chart->symbol, symbol) && chart->period == period) return false;
    if (chart->count && chart->symbol[0]) {
        unsigned slot = 0;
        while (slot < CACHE_SIZE && (chart_cache[slot].period != chart->period ||
               strcmp(chart_cache[slot].symbol, chart->symbol))) ++slot;
        if (slot == CACHE_SIZE) slot = next_cache++ % CACHE_SIZE;
        chart_cache[slot] = *chart;
    }
    uint32_t revision = chart->revision + 1;
    memset(chart, 0, sizeof(*chart));
    strcpy(chart->symbol, symbol);
    chart->period = period;
    chart->displayed_period = period;
    for (unsigned i = 0; symbol[0] && i < CACHE_SIZE; ++i) {
        if (chart_cache[i].period == period && !strcmp(chart_cache[i].symbol, symbol)) {
            *chart = chart_cache[i];
            chart->status = US_IDLE;
            break;
        }
    }
    // When drilling into the overview, its live chart may be newer than the cache.
    if (chart == app.chart && symbol[0] && period == CHART_MINUTE) {
        for (unsigned i = 0; i < OVERVIEW_COUNT; ++i) {
            if (app.overview[i].count && !strcmp(app.overview[i].symbol, symbol)) {
                *chart = app.overview[i];
                break;
            }
        }
    }
    chart->revision = revision;
    return true;
}

void market_chart_select(const char *symbol, ChartPeriod period)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool changed = select_chart(app.chart, symbol, period);
    if (changed) ++app.revision;
    xSemaphoreGive(app_mutex);
    if (changed && is_us_symbol(symbol) && us_task) xTaskNotifyGive(us_task);
    if (changed && symbol[0] && !is_us_symbol(symbol) && chart_task) xTaskNotifyGive(chart_task);
}

void market_overview_select(bool active)
{
    bool changed = false;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
        int index = active ? overview_watch_index(i) : -1;
        const char *symbol = index >= 0 ? app.settings.symbols[index] : "";
        changed |= select_chart(&app.overview[i], symbol, CHART_MINUTE);
    }
    if (changed) ++app.revision;
    xSemaphoreGive(app_mutex);
    if (changed && active) {
        if (chart_task) xTaskNotifyGive(chart_task);
        market_request_quotes();
    }
}

void market_start(void)
{
    chart_cache = heap_caps_calloc(CACHE_SIZE, sizeof(Chart), MALLOC_CAP_SPIRAM);
    assert(chart_cache);
    news_queue = xQueueCreate(1, sizeof(NewsRequest));
    assert(news_queue);
    BaseType_t started = xTaskCreate(quote_worker, "stock-quotes", 14336, NULL, 4, &quote_task);
    assert(started == pdPASS);
    started = xTaskCreate(cn_chart_worker, "stock-charts", 9216, NULL, 4, &chart_task);
    assert(started == pdPASS);
    started = xTaskCreate(news_worker, "stock-news", 12288, NULL, 4, NULL);
    assert(started == pdPASS);
    started = xTaskCreate(us_worker, "stock-us", 12288, NULL, 4, &us_task);
    assert(started == pdPASS);
}
