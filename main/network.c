#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "app.h"
#include "cJSON.h"
#include "esp_event.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/task.h"
#include "nvs.h"

extern const char setup_start[] asm("_binary_setup_html_start");
extern const char setup_end[] asm("_binary_setup_html_end");
static esp_timer_handle_t restart_timer;
static bool have_wifi_credentials;
static char voice_token[65];

bool voice_authorization(char header[VOICE_AUTH_SIZE])
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool enabled = app.ip[0] && voice_token[0] && time(NULL) >= 1735689600;
    if (enabled) snprintf(header, VOICE_AUTH_SIZE, "Bearer %s", voice_token);
    xSemaphoreGive(app_mutex);
    return enabled;
}

static esp_err_t save_voice_token(const char *token)
{
    nvs_handle_t handle;
    esp_err_t result = nvs_open("stock", NVS_READWRITE, &handle);
    if (result != ESP_OK) return result;
    result = nvs_set_str(handle, "voice_token", token);
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    if (result == ESP_OK) {
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        strcpy(voice_token, token);
        xSemaphoreGive(app_mutex);
    }
    return result;
}

static void restart(void *arg)
{
    esp_restart();
}

static esp_err_t serve_page(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, setup_start, setup_end - setup_start);
}

static bool authorized(httpd_req_t *request)
{
    char key[12];
    return httpd_req_get_hdr_value_str(request, "X-Setup-Key", key, sizeof(key)) == ESP_OK &&
           strcmp(key, app.setup_key) == 0;
}

static esp_err_t json_response(httpd_req_t *request, cJSON *payload)
{
    char *encoded = cJSON_PrintUnformatted(payload);
    cJSON_Delete(payload);
    if (!encoded) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON encoding failed");
    httpd_resp_set_type(request, "application/json; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    esp_err_t result = httpd_resp_sendstr(request, encoded);
    free(encoded);
    return result;
}

static bool scanning, restarting;
static TaskHandle_t wifi_task;
static NetworkState network_state;
static char candidate_name[33], candidate_password[65];
static NearbyWifi networks[NEARBY_LIMIT];
static unsigned network_count;

static bool queue_network(NetworkState state, const char *name, const char *password)
{
    if (state == NET_JOINING && update_busy()) return false;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool ready = !restarting && network_state != NET_JOINING;
    if (ready) {
        if (state == NET_JOINING) {
            strcpy(candidate_name, name);
            strcpy(candidate_password, password);
        }
        network_state = state;
        xTaskNotifyGive(wifi_task);
    }
    xSemaphoreGive(app_mutex);
    return ready;
}

bool network_search(void)
{
    return queue_network(NET_SEARCH, NULL, NULL);
}

bool network_join(const char *name, const char *password)
{
    if (!*name || strlen(name) > 32 || strlen(password) > 64) return false;
    return queue_network(NET_JOINING, name, password);
}

NetworkState network_snapshot(NearbyWifi *results, unsigned *count)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    NetworkState state = network_state;
    if (results && count && state == NET_LIST) {
        *count = network_count;
        memcpy(results, networks, network_count * sizeof(*results));
    }
    xSemaphoreGive(app_mutex);
    return state;
}
static cJSON *nearby;
static int64_t scanned_at;

static cJSON *scan_networks(void)
{
    wifi_scan_config_t config = {.scan_time.active = {.min = 40, .max = 110}};
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (scanning || network_state == NET_JOINING) {
        xSemaphoreGive(app_mutex);
        return NULL;
    }
    scanning = true;
    xSemaphoreGive(app_mutex);
    esp_err_t result = esp_wifi_scan_start(&config, true);
    uint16_t count = NEARBY_LIMIT;
    wifi_ap_record_t *records = calloc(count, sizeof(*records));
    if (result == ESP_OK && records) result = esp_wifi_scan_get_ap_records(&count, records);
    else esp_wifi_clear_ap_list();
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    scanning = false;
    xSemaphoreGive(app_mutex);
    if (result != ESP_OK || !records) {
        free(records);
        return NULL;
    }
    cJSON *list = cJSON_CreateArray();
    for (unsigned i = 0; i < count; ++i) {
        const char *name = (char *)records[i].ssid;
        if (!*name) continue;
        unsigned j = 0;
        while (j < i && strcmp(name, (char *)records[j].ssid)) ++j;
        if (j < i) continue;
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", name);
        cJSON_AddNumberToObject(item, "signal", records[i].rssi);
        cJSON_AddBoolToObject(item, "open", records[i].authmode == WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(list, item);
    }
    free(records);
    ESP_LOGI("stock-wifi", "Found %d nearby networks", cJSON_GetArraySize(list));
    return list;
}

static esp_err_t scan_wifi(httpd_req_t *request)
{
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    cJSON *list = nearby;
    nearby = NULL;
    int64_t age = esp_timer_get_time() - scanned_at;
    xSemaphoreGive(app_mutex);
    if (age > 30000000) {
        cJSON_Delete(list);
        list = NULL;
    }
    if (!list) list = scan_networks();
    if (!list) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Scan busy");
    return json_response(request, list);
}

static esp_err_t reset_and_restart(httpd_req_t *request)
{
    if (update_busy()) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (restarting || network_state == NET_JOINING) {
        xSemaphoreGive(app_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    nvs_handle_t handle;
    esp_err_t result = nvs_open("stock", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_erase_all(handle);
        if (result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
    }
    if (result == ESP_OK) {
        if (request) json_response(request, cJSON_CreateObject());
        esp_restart();
    }
    xSemaphoreGive(app_mutex);
    return result;
}

esp_err_t reset_device(void)
{
    return reset_and_restart(NULL);
}

static esp_err_t clear_device(httpd_req_t *request)
{
    if (update_busy()) return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Update busy");
    if (!authorized(request) || request->content_len != 5) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Confirm reset");
    char text[5];
    if (httpd_req_recv(request, text, 5) != 5 || memcmp(text, "RESET", 5))
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Confirm reset");
    reset_and_restart(request);
    return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Reset failed");
}

static esp_err_t read_settings(httpd_req_t *request)
{
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    cJSON *payload = cJSON_CreateObject();
    cJSON *stocks = cJSON_AddArrayToObject(payload, "stocks");
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    cJSON_AddNumberToObject(payload, "consent", app.consent);
    cJSON_AddNumberToObject(payload, "compact", app.settings.compact);
    cJSON_AddNumberToObject(payload, "voice_mode", app.settings.voice_mode);
    cJSON_AddNumberToObject(payload, "start_page", app.settings.start_page);
    cJSON_AddNumberToObject(payload, "rotate_seconds", app.settings.rotate_seconds);
    cJSON_AddStringToObject(payload, "ssid", app.settings.ssid);
    cJSON_AddBoolToObject(payload, "voicePaired", voice_token[0] != '\0');
    for (size_t i = 0; i < app.settings.count; ++i) {
        cJSON_AddItemToArray(stocks, cJSON_CreateString(app.settings.symbols[i]));
    }
    xSemaphoreGive(app_mutex);
    return json_response(request, payload);
}

static bool parse_settings(const cJSON *json, Settings *next)
{
    const char *ssid = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "ssid"));
    const char *password = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "password"));
    const cJSON *stocks = cJSON_GetObjectItemCaseSensitive(json, "stocks");
    if (!ssid || !ssid[0] || strlen(ssid) >= sizeof(next->ssid) || !cJSON_IsArray(stocks) ||
        cJSON_GetArraySize(stocks) > WATCH_LIMIT) return false;
    if (password && (strlen(password) > 63 || (password[0] && strlen(password) < 8))) return false;
    if (!password && strcmp(ssid, next->ssid) != 0) return false;
    const char *names[] = {"compact", "voice_mode", "start_page", "rotate_seconds"};
    uint8_t *options[] = {&next->compact, &next->voice_mode, &next->start_page, &next->rotate_seconds};
    const unsigned limits[] = {1, 2, 2, 120};
    for (unsigned i = 0; i < sizeof(limits) / sizeof(limits[0]); ++i) {
        const cJSON *value = cJSON_GetObjectItemCaseSensitive(json, names[i]);
        if (!value) continue;
        if (!cJSON_IsNumber(value) || value->valuedouble != value->valueint || (unsigned)value->valueint > limits[i]) return false;
        *options[i] = value->valueint;
    }
    if (next->voice_mode == 0) next->voice_mode = 1;
    memset(next->alerts, 0, sizeof(next->alerts));
    strcpy(next->ssid, ssid);
    if (password) strcpy(next->password, password);
    memset(next->symbols, 0, sizeof(next->symbols));
    next->count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, stocks) {
        const char *input = cJSON_GetStringValue(item);
        char *symbol = next->symbols[next->count];
        if (!input || !normalize_symbol(input, symbol)) return false;
        for (size_t i = 0; i < next->count; ++i) {
            if (!strcmp(next->symbols[i], symbol)) return false;
        }
        // Keep dormant thresholds attached to their original symbols for older firmware.
        for (unsigned j = 0; j < app.settings.count; ++j) {
            if (!strcmp(app.settings.symbols[j], symbol)) next->alerts[next->count] = app.settings.alerts[j];
        }
        ++next->count;
    }
    return true;
}

static esp_err_t write_settings(httpd_req_t *request)
{
    if (update_busy()) return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Update busy");
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    char body[2800];
    if (!request->content_len || request->content_len >= sizeof(body)) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid body size");
    }
    size_t copied = 0;
    while (copied < request->content_len) {
        int received = httpd_req_recv(request, body + copied, request->content_len - copied);
        if (received <= 0) return ESP_FAIL;
        copied += received;
    }
    body[copied] = '\0';
    cJSON *payload = cJSON_ParseWithOpts(body, NULL, true);
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    Settings next = app.settings;
    bool valid = !restarting && network_state != NET_JOINING && parse_settings(payload, &next);
    cJSON_Delete(payload);
    if (!valid) {
        xSemaphoreGive(app_mutex);
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid Wi-Fi or watchlist");
    }
    const bool network_changed = next.voice_mode != app.settings.voice_mode || next.compact != app.settings.compact ||
                                 next.start_page != app.settings.start_page || strcmp(next.ssid, app.settings.ssid) || strcmp(next.password, app.settings.password);
    const bool watch_changed = next.count != app.settings.count ||
                               memcmp(next.symbols, app.settings.symbols, sizeof(next.symbols));
    esp_err_t saved = settings_save(&next);
    if (saved == ESP_OK) {
        restarting = network_changed;
        app.settings = next;
        if (watch_changed) {
            memset(app.quotes, 0, sizeof(app.quotes));
            memset(app.news, 0, (WATCH_LIMIT + 1) * sizeof(*app.news));
            market_clear_cache();
            for (unsigned i = 0; i <= OVERVIEW_COUNT; ++i) {
                uint32_t revision = app.chart[i].revision + 1;
                memset(&app.chart[i], 0, sizeof(Chart));
                app.chart[i].revision = revision;
            }
            app.us_status = US_IDLE;
            ++app.settings_revision;
            ++app.revision;
        }
    }
    xSemaphoreGive(app_mutex);
    if (saved != ESP_OK) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Save failed");
    cJSON *response = cJSON_CreateObject();
    cJSON_AddBoolToObject(response, "restart", network_changed);
    esp_err_t result = json_response(request, response);
    if (network_changed) esp_timer_start_once(restart_timer, 1200000);
    else if (watch_changed) market_request_quotes();
    return result;
}

static esp_err_t write_voice_pair(httpd_req_t *request)
{
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    char token[sizeof(voice_token)] = {0};
    const size_t length = request->content_len;
    if (length != 0 && length != 64) return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid pairing code");
    size_t used = 0;
    while (used < length) {
        int received = httpd_req_recv(request, token + used, length - used);
        if (received <= 0) return ESP_FAIL;
        used += received;
    }
    if (strspn(token, "0123456789abcdef") != length) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid pairing code");
    }
    if (save_voice_token(token) != ESP_OK) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Save failed");
    }
    return json_response(request, cJSON_CreateObject());
}

static esp_err_t save_update_url(httpd_req_t *request)
{
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    char url[240];
    if (!request->content_len || request->content_len >= sizeof(url))
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid URL");
    size_t used = 0;
    while (used < request->content_len) {
        int n = httpd_req_recv(request, url + used, request->content_len - used);
        if (n <= 0) return ESP_FAIL;
        used += n;
    }
    url[used] = 0;
    if (strlen(url) != used || (strchr(url,'|') ? fleet_bind(url) : update_set_url(url)) != ESP_OK)
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Check update URL or retry later");
    return json_response(request, cJSON_CreateObject());
}

static esp_err_t set_preferences(httpd_req_t *request)
{
    if (!authorized(request)) return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid setup key");
    char options[2];
    if ((request->content_len != 1 && request->content_len != 2) ||
        httpd_req_recv(request, options, request->content_len) != (int)request->content_len ||
        !usage_save(options[0] - '0'))
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid preferences");
    return json_response(request, cJSON_CreateObject());
}

static void web_start(void)
{
    httpd_handle_t server;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.stack_size = 9216;
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    const httpd_uri_t routes[] = {
        {.uri = "/preferences", .method = HTTP_POST, .handler = set_preferences},
        {.uri = "/update-url", .method = HTTP_POST, .handler = save_update_url},
        {.uri = "/wifi", .method = HTTP_GET, .handler = scan_wifi},
        {.uri = "/reset", .method = HTTP_POST, .handler = clear_device},
        {.uri = "/", .method = HTTP_GET, .handler = serve_page},
        {.uri = "/config", .method = HTTP_GET, .handler = read_settings},
        {.uri = "/config", .method = HTTP_POST, .handler = write_settings},
        {.uri = "/voice-pair", .method = HTTP_POST, .handler = write_voice_pair},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
    }
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = data;
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        snprintf(app.ip, sizeof(app.ip), IPSTR, IP2STR(&event->ip_info.ip));
        ++app.revision;
        xSemaphoreGive(app_mutex);
        esp_netif_sntp_start();
        market_request_quotes();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        app.ip[0] = '\0';
        ++app.revision;
        xSemaphoreGive(app_mutex);
    }
}

static void refresh_networks(void)
{
    cJSON *list = scan_networks();
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    cJSON_Delete(nearby);
    nearby = list;
    scanned_at = esp_timer_get_time();
    if (network_state == NET_SEARCH) {
        network_count = 0;
        cJSON *item;
        cJSON_ArrayForEach(item, list) {
            const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(item, "name"));
            if (!name || network_count >= NEARBY_LIMIT) continue;
            NearbyWifi *ap = &networks[network_count++];
            strcpy(ap->name, name);
            ap->signal = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(item, "signal"));
            ap->open = cJSON_IsTrue(cJSON_GetObjectItem(item, "open"));
        }
        network_state = list ? NET_LIST : NET_SCAN_ERROR;
    }
    xSemaphoreGive(app_mutex);
}

static bool switch_station(const char *name, const char *password)
{
    esp_wifi_disconnect();
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    app.ip[0] = 0;
    ++app.revision;
    xSemaphoreGive(app_mutex);
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, name, strlen(name));
    memcpy(config.sta.password, password, strlen(password));
    esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &config);
    explicit_bzero(&config, sizeof(config));
    return result == ESP_OK && *name && esp_wifi_connect() == ESP_OK;
}

static void try_network(void)
{
    NetworkState result = NET_FAILED;
    if (switch_station(candidate_name, candidate_password)) {
        for (int i = 0; i < 150; ++i) {
            vTaskDelay(pdMS_TO_TICKS(100));
            wifi_ap_record_t current;
            if (esp_wifi_sta_get_ap_info(&current) != ESP_OK ||
                strcmp((char *)current.ssid, candidate_name)) continue;
            xSemaphoreTake(app_mutex, portMAX_DELAY);
            if (app.ip[0]) {
                Settings next = app.settings;
                strcpy(next.ssid, candidate_name);
                memset(next.password, 0, sizeof(next.password));
                strcpy(next.password, candidate_password);
                if (settings_save(&next) == ESP_OK) {
                    app.settings = next;
                    have_wifi_credentials = true;
                    result = NET_JOINED;
                } else result = NET_SAVE_ERROR;
                explicit_bzero(&next, sizeof(next));
            }
            xSemaphoreGive(app_mutex);
            if (result != NET_FAILED) break;
        }
    }
    if (result != NET_JOINED) {
        // Phone edits are blocked until the previous station is restored.
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        strcpy(candidate_name, app.settings.ssid);
        strcpy(candidate_password, app.settings.password);
        xSemaphoreGive(app_mutex);
        switch_station(candidate_name, candidate_password);
    }
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    explicit_bzero(candidate_password, sizeof(candidate_password));
    network_state = result;
    xSemaphoreGive(app_mutex);
}

static void maintain_wifi(void *arg)
{
    int64_t offline_since = esp_timer_get_time();
    int64_t reconnect_at = 0;
    bool ap_active = !have_wifi_credentials;
    for (;;) {
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        bool busy = scanning;
        bool connected = app.ip[0] != 0;
        NetworkState state = network_state;
        xSemaphoreGive(app_mutex);
        int64_t now = esp_timer_get_time();
        if (busy) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
            continue;
        }
        if (state == NET_JOINING) {
            try_network();
            reconnect_at = esp_timer_get_time() + 5000000;
            continue;
        }
        if (state == NET_SEARCH) {
            if (!connected) esp_wifi_disconnect();
            refresh_networks();
            reconnect_at = 0;
            continue;
        }
        if (connected) offline_since = now;
        bool want_ap = !connected && (!have_wifi_credentials || now - offline_since >= 15000000);
        if (want_ap != ap_active && esp_wifi_set_mode(want_ap ? WIFI_MODE_APSTA : WIFI_MODE_STA) == ESP_OK) {
            ap_active = want_ap;
            xSemaphoreTake(app_mutex, portMAX_DELAY);
            app.ap_active = ap_active;
            ++app.revision;
            xSemaphoreGive(app_mutex);
        }
        if (!connected && have_wifi_credentials && now >= reconnect_at) {
            esp_wifi_connect();
            reconnect_at = now + (ap_active ? 15000000 : 5000000);
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    }
}

void network_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_netif_create_default_wifi_sta() ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_create_default_wifi_ap() ? ESP_OK : ESP_ERR_NO_MEM);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        2, ESP_SNTP_SERVER_LIST("ntp.aliyun.com", "cn.pool.ntp.org"));
    sntp.start = false;
    ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    snprintf(app.ap_name, sizeof(app.ap_name), "DotWatch-175C-%02X%02X", mac[4], mac[5]);
    snprintf(app.setup_key, sizeof(app.setup_key), "%08lu", (unsigned long)(esp_random() % 100000000));
    wifi_config_t ap = {.ap = {.channel = 1, .max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK}};
    strcpy((char *)ap.ap.ssid, app.ap_name);
    strcpy((char *)ap.ap.password, app.setup_key);
    wifi_config_t sta = {0};
    memcpy(sta.sta.ssid, app.settings.ssid, strlen(app.settings.ssid));
    memcpy(sta.sta.password, app.settings.password, strlen(app.settings.password));
    have_wifi_credentials = app.settings.ssid[0] != '\0';
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    if (have_wifi_credentials) ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    app.ap_active = !have_wifi_credentials;
    ESP_ERROR_CHECK(esp_wifi_start());
    const esp_timer_create_args_t timer = {.callback = restart, .name = "apply_wifi"};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &restart_timer));
    nvs_handle_t handle;
    if (nvs_open("stock", NVS_READONLY, &handle) == ESP_OK) {
        size_t size = sizeof(voice_token);
        nvs_get_str(handle, "voice_token", voice_token, &size);
        nvs_close(handle);
    }
    web_start();
    BaseType_t task = xTaskCreate(maintain_wifi, "stock-wifi", 7168, NULL, 4, &wifi_task);
    assert(task == pdPASS);
}
