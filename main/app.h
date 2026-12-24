#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lvgl.h"

#define WATCH_LIMIT 20
#define LOOKUP_SLOT WATCH_LIMIT
#define NEWS_LIMIT 20
#define SYMBOL_SIZE 9
#define PRICE_SIZE 16
#define ALPACA_VALUE_SIZE 96
#define RECENT_CANDLES 28
#define CANDLE_LIMIT 120
#define OVERVIEW_COUNT 3

typedef char OverviewSymbols[OVERVIEW_COUNT][SYMBOL_SIZE];

typedef struct {
    char ssid[33];
    char password[65];
    uint8_t count;
    char symbols[WATCH_LIMIT][SYMBOL_SIZE];
    char alpaca_key[ALPACA_VALUE_SIZE];
    char alpaca_secret[ALPACA_VALUE_SIZE];
    uint8_t sip;
    uint8_t compact;
    uint8_t voice_mode;
    uint8_t start_page;
    uint8_t rotate_seconds;
    struct {
        uint32_t above, below;
    } alerts[WATCH_LIMIT];
} Settings;

typedef struct {
    char name[64];
    char price[PRICE_SIZE];
    char pct[PRICE_SIZE];
    char change[PRICE_SIZE];
    char open[PRICE_SIZE];
    char high[PRICE_SIZE];
    char low[PRICE_SIZE];
    char time[15];
    char exchange[4];
    int64_t fetched_at;
    bool available;
    bool stale;
} Quote;

typedef struct {
    int64_t minute;
    double open, high, low, close;
} Candle;

typedef enum { US_IDLE, US_OK, US_THROTTLED, US_ERROR } UsStatus;
typedef enum { CHART_MINUTE, CHART_DAILY } ChartPeriod;
typedef enum { VOICE_IDLE, VOICE_LISTENING, VOICE_RECOGNIZING, VOICE_UNCLEAR, VOICE_ERROR, VOICE_UNPAIRED } VoiceState;

#define VOICE_AUTH_SIZE 72
#ifdef CONFIG_STOCK_ASSISTANT_REMOTE_VOICE
#define VOICE_URL CONFIG_STOCK_ASSISTANT_VOICE_URL
#endif

typedef struct {
    char symbol[SYMBOL_SIZE];
    Candle candles[CANDLE_LIMIT];
    unsigned count;
    ChartPeriod period;
    ChartPeriod displayed_period;
    uint32_t revision;
    UsStatus status;
} Chart;

typedef struct {
    char title[240];
    char source[72];
    char date[20];
    char summary[720];
} Article;

typedef enum {NEWS_IDLE, NEWS_LOADING, NEWS_READY, NEWS_ERROR} NewsState;

typedef struct {
    Article items[NEWS_LIMIT];
    size_t count;
    int64_t fetched_at;
    NewsState state;
} News;

typedef struct {
    Settings settings;
    Quote quotes[WATCH_LIMIT + 1];
    News *news;
    char lookup_symbol[SYMBOL_SIZE];
    char pending_lookup[SYMBOL_SIZE];
    Chart *chart;
    Chart *overview;
    OverviewSymbols overview_symbols;
    UsStatus us_status;
    VoiceState voice_state;
    char ip[16];
    char ap_name[24];
    char setup_key[9];
    bool ap_active;
    int battery_percent;
    bool charging;
    uint32_t revision;
    uint32_t settings_revision;
    uint32_t voice_revision;
    uint8_t consent;
} App;

typedef enum { QUERIES, VOICE_REQUESTS, VOICE_OK, ARTICLES, ALERTS, OVERVIEWS, CN_VIEWS,
               US_VIEWS, CHART_MS, CHART_LOADS, REQUEST_ERRORS, METRIC_COUNT } Metric;
void usage_init(void);
void usage_add(Metric metric, unsigned amount);
void usage_view(const char *symbol);
bool usage_save(unsigned consent);
int usage_append(char *body, int len, int capacity);
void usage_ack(void);
unsigned speaker_volume(void);
bool opening_enabled(void);
bool opening_preview(void);
bool alert_beep(void);
esp_err_t alert_save(const char *symbol, uint32_t above, uint32_t below);
bool alert_values(const char *symbol, uint32_t *above, uint32_t *below);
void screen_alert(const char *symbol, bool up);
bool audio_preferences(unsigned level, bool enabled);
void market_clear_cache(void);

extern App app;
typedef enum { FW_IDLE, FW_CHECK, FW_AVAILABLE, FW_CURRENT, FW_DOWNLOAD, FW_RESTART,
               FW_ERROR, FW_WRONG, FW_OFFLINE, FW_MISSING, FW_TRIAL, FW_RESTORED } UpdateState;
typedef struct {
    UpdateState state;
    char version[32];
    unsigned percent;
    bool restore;
} UpdateInfo;
void update_boot(void);
void update_heartbeat(void);
void update_request(void);
UpdateInfo update_status(void);
bool update_busy(void);
esp_err_t update_set_url(const char *url);
esp_err_t fleet_bind(const char *value);
extern SemaphoreHandle_t app_mutex;
extern const lv_font_t clock_font;
extern const lv_font_t stock_font;

unsigned board_brightness(void);
bool board_set_brightness(unsigned level, bool save);
void screen_clock(bool show);
void board_start(void);
void screen_start(void);
typedef struct {
    char name[33];
    int signal;
    bool open;
} NearbyWifi;

typedef enum { NET_IDLE, NET_SEARCH, NET_LIST, NET_SCAN_ERROR, NET_JOINING,
               NET_JOINED, NET_FAILED, NET_SAVE_ERROR } NetworkState;
#define NEARBY_LIMIT 40
void network_start(void);
esp_err_t reset_device(void);
bool network_search(void);
bool network_join(const char *name, const char *password);
NetworkState network_snapshot(NearbyWifi *results, unsigned *count);
void market_start(void);
void market_request_quotes(void);
void market_request_news(const char *symbol);
void market_lookup_select(const char *symbol);
void market_chart_select(const char *symbol, ChartPeriod period);
void market_overview_select(bool active);
bool screen_request_cn_lookup(const char *code);
bool voice_authorization(char header[VOICE_AUTH_SIZE]);
void voice_start(i2c_master_bus_handle_t bus);
void voice_listen(void);
esp_err_t settings_save(const Settings *settings);
typedef enum { WATCH_ADD, WATCH_PIN, WATCH_UP, WATCH_DOWN, WATCH_REMOVE } WatchAction;
esp_err_t watchlist_edit(const char *symbol, WatchAction action);
// Caller holds app_mutex.
int overview_watch_index(size_t slot);
esp_err_t overview_save(const OverviewSymbols symbols);
bool normalize_symbol(const char *input, char output[SYMBOL_SIZE]);
bool is_us_symbol(const char *symbol);
