#include <stdio.h>
#include <string.h>
#include <time.h>
#include "app.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_https_ota.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "nvs.h"
#include "esp_mac.h"
#include "cJSON.h"

#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE || !CONFIG_SECURE_SIGNED_ON_UPDATE
#error "OTA requires rollback and signed updates"
#endif

static char source[240];
static UpdateInfo info;
static unsigned beats;
static bool managed;
static bool busy(UpdateState state)
{
    return state == FW_CHECK || state == FW_DOWNLOAD || state == FW_RESTART || state == FW_TRIAL;
}

UpdateInfo update_status(void)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    UpdateInfo snapshot = info;
    xSemaphoreGive(app_mutex);
    return snapshot;
}

bool update_busy(void)
{
    return busy(update_status().state);
}

static void publish(UpdateState state, unsigned percent)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    info.state = state;
    info.percent = percent;
    ++app.revision;
    xSemaphoreGive(app_mutex);
}

esp_err_t update_set_url(const char *url)
{
    if (strncmp(url, "https://", 8) || !url[8] || url[8] == '/' || strlen(url) >= sizeof(source) ||
        strpbrk(url, " \t\r\n@#")) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    if (!managed && !busy(info.state)) {
        err = nvs_open("stock", NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_str(handle, "ota_url", url);
            if (err == ESP_OK) err = nvs_commit(handle);
            nvs_close(handle);
        }
        if (err == ESP_OK) {
            strcpy(source, url);
            info = (UpdateInfo){0};
            ++app.revision;
        }
    }
    xSemaphoreGive(app_mutex);
    return err;
}

static int version_number(const char *text)
{
    int value = 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned digits = 0, part = 0;
        while (*text >= '0' && *text <= '9') {
            if (++digits > 3) return -1;
            part = part * 10 + *text++ - '0';
        }
        if (!digits || (i < 2 && *text++ != '.')) return -1;
        value = value * 1000 + part;
    }
    return *text ? -1 : value;
}

typedef struct {
    char host[120];
    char token[49];
} Fleet;

static Fleet fleet;
static int job_id;
static int attempted;
static bool restoring;
static bool reporting;
static char assigned[32];

static esp_err_t fleet_store(const Fleet *value, int job)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("fleet", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    if (value) err = nvs_set_blob(h, "config", value, sizeof(*value));
    if (err == ESP_OK) err = nvs_set_i32(h, "job", job);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t fleet_bind(const char *value)
{
    const char *sep = strchr(value, '|');
    if (!sep || strncmp(value,"https://",8) || sep-value <= 8 || sep-value >= sizeof(fleet.host) ||
        strpbrk(value+8, "/@#? \t\n\r") || strlen(sep+1)!=48 || strspn(sep+1,"0123456789abcdef")!=48) return ESP_ERR_INVALID_ARG;
    Fleet next = {0};
    memcpy(next.host,value,sep-value);
    strcpy(next.token,sep+1);
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    esp_err_t result = fleet.host[0] || busy(info.state) ? ESP_ERR_INVALID_STATE : fleet_store(&next,0);
    if (result == ESP_OK) {
        fleet = next;
        managed = true;
        source[0] = 0;
        info = (UpdateInfo){0};
        ++app.revision;
    }
    xSemaphoreGive(app_mutex);
    return result;
}

static bool report_status(const char *state, int job, bool claim)
{
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return false;
    char url[144], body[1500], reply[384];
    snprintf(url, sizeof(url), "%s/heartbeat", fleet.host);
    int len = snprintf(body, sizeof(body), "{\"serial\":\"%02X%02X%02X%02X%02X%02X\",\"version\":\"%s\",\"state\":\"%s\",\"job\":%d}",
                       mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], esp_app_get_description()->version, state, job);
    if (!claim) len = usage_append(body, len, sizeof(body));
    if (len <= 0) return false;
    esp_http_client_config_t cfg = {.url=url, .method=HTTP_METHOD_POST, .timeout_ms=7000,
        .crt_bundle_attach=esp_crt_bundle_attach, .disable_auto_redirect=true};
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;
    int count = -1;
    if (esp_http_client_set_header(client, "X-Device", fleet.token) == ESP_OK &&
        esp_http_client_set_header(client, "Content-Type", "application/json") == ESP_OK &&
        esp_http_client_open(client, len) == ESP_OK && esp_http_client_write(client, body, len) == len &&
        esp_http_client_fetch_headers(client) >= 0 && esp_http_client_get_status_code(client) == 200) {
        count = esp_http_client_read_response(client, reply, sizeof(reply)-1);
        if (!esp_http_client_is_complete_data_received(client)) count = -1;
    }
    esp_http_client_cleanup(client);
    if (count <= 0) return false;
    reply[count] = 0;
    cJSON *json = cJSON_Parse(reply);
    if (!cJSON_IsObject(json)) { cJSON_Delete(json); return false; }
    if (!claim) usage_ack();
    const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(json,"path"));
    const char *version = cJSON_GetStringValue(cJSON_GetObjectItem(json,"version"));
    cJSON *id = cJSON_GetObjectItem(json,"job");
    bool restore = cJSON_IsTrue(cJSON_GetObjectItem(json,"restore"));
    bool valid = cJSON_IsNumber(id) && id->valueint > 0 && version && version_number(version) >= 0 &&
        path && strlen(path)==75 && !strncmp(path,"/image/",7) && strspn(path+7,"0123456789abcdef")==64 && !strcmp(path+71,".bin");
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (claim) {
        valid = valid && id->valueint == job && !strcmp(version,assigned) && restore == restoring;
    } else if (valid) {
        snprintf(source, sizeof(source), "%s%s", fleet.host, path);
        if (job_id != id->valueint) {
            job_id = id->valueint;
            restoring = restore;
            info.restore = restore;
            strcpy(assigned, version);
            strcpy(info.version, version);
            info.state = FW_AVAILABLE;
            ++app.revision;
        }
    } else if (!id) {
        source[0] = 0;
        job_id = 0;
        restoring = false;
        info.restore = false;
        if (info.state == FW_AVAILABLE) { info.state = FW_CURRENT; ++app.revision; }
    }
    xSemaphoreGive(app_mutex);
    cJSON_Delete(json);
    return !claim || valid;
}

static void fleet_worker(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(3000));
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        reporting = fleet.host[0] && app.ip[0] && time(NULL) >= 1735689600 && !busy(info.state);
        bool send = reporting;
        int previous = attempted;
        UpdateState state = info.state;
        xSemaphoreGive(app_mutex);
        if (!send) continue;
        const char *status = previous && state == FW_ERROR ? "failed" : "ready";
        if (previous && state == FW_RESTORED) status = "restored";
        if (report_status(status, previous, false) && previous && fleet_store(NULL,0)==ESP_OK) attempted=0;
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        reporting = false;
        xSemaphoreGive(app_mutex);
        vTaskDelay(pdMS_TO_TICKS(57000));
    }
}

static UpdateState transfer(bool install)
{
    const esp_http_client_config_t http = {
        .url = source, .timeout_ms = 12000, .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true, .buffer_size = 4096,
    };
    const esp_https_ota_config_t config = {.http_config = &http};
    esp_https_ota_handle_t ota = NULL;
    if (esp_https_ota_begin(&config, &ota) != ESP_OK) return FW_ERROR;
    UpdateState result = FW_ERROR;
    esp_app_desc_t candidate;
    const esp_app_desc_t *current = esp_app_get_description();
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    int size = esp_https_ota_get_image_size(ota);
    if (!slot || size <= 0 || (unsigned)size > slot->size || esp_https_ota_get_img_desc(ota, &candidate) != ESP_OK) goto cancel;
    result = FW_WRONG;
    if (memcmp(candidate.project_name, current->project_name, sizeof(candidate.project_name)) ||
        !memchr(candidate.version, 0, sizeof(candidate.version))) goto cancel;
    int next = version_number(candidate.version);
    int running = version_number(current->version);
    if (next < 0 || running < 0 || (next < running && !restoring)) goto cancel;
    if (fleet.host[0] && strcmp(assigned, candidate.version)) goto cancel;
    if (next == running) {
        result = FW_CURRENT;
        goto cancel;
    }
    if (!install) {
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        strcpy(info.version, candidate.version);
        xSemaphoreGive(app_mutex);
        result = FW_AVAILABLE;
        goto cancel;
    }
    if (strcmp(candidate.version, info.version)) goto cancel;
    result = FW_ERROR;
    esp_err_t err;
    unsigned last = 0;
    int64_t deadline = esp_timer_get_time() + 600000000LL;
    do {
        if (esp_timer_get_time() > deadline) goto cancel;
        err = esp_https_ota_perform(ota);
        int received = esp_https_ota_get_image_len_read(ota);
        if (received < 0 || received > size) goto cancel;
        unsigned percent = (unsigned)received * 100 / size;
        if (percent != last) {
            publish(FW_DOWNLOAD, percent);
            vTaskDelay(1);
        }
        last = percent;
    } while (err == ESP_ERR_HTTPS_OTA_IN_PROGRESS);
    if (err != ESP_OK || esp_https_ota_get_image_len_read(ota) != size ||
        !esp_https_ota_is_complete_data_received(ota)) goto cancel;
    // IDF verifies the signed image before selecting the next boot slot.
    return esp_https_ota_finish(ota) == ESP_OK ? FW_RESTART : FW_ERROR;
cancel:
    esp_https_ota_abort(ota);
    return result;
}

static void worker(void *arg)
{
    bool install = update_status().state == FW_DOWNLOAD;
    UpdateState result = FW_ERROR;
    if (!fleet.host[0]) result = transfer(install);
    else if (!install) {
        if (report_status("ready",0,false)) result = job_id ? FW_AVAILABLE : FW_CURRENT;
    } else if (job_id && fleet_store(NULL,job_id)==ESP_OK) {
        attempted = job_id;
        if (report_status("installing",job_id,true)) result = transfer(true);
        if (result != FW_RESTART) result = FW_ERROR;
    }
    publish(result, 0);
    if (result == FW_RESTART) {
        vTaskDelay(pdMS_TO_TICKS(1200));
        esp_restart();
    }
    vTaskDelete(NULL);
}

void update_request(void)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (busy(info.state) || reporting) {
        xSemaphoreGive(app_mutex);
        return;
    }
    if (!source[0] && !fleet.host[0]) info.state = FW_MISSING;
    else if (!app.ip[0] || time(NULL) < 1735689600) info.state = FW_OFFLINE;
    else info.state = info.state == FW_AVAILABLE ? FW_DOWNLOAD : FW_CHECK;
    info.percent = 0;
    ++app.revision;
    bool start = busy(info.state);
    xSemaphoreGive(app_mutex);
    if (start && xTaskCreate(worker, "stock-update", 9216, NULL, 4, NULL) != pdPASS) publish(FW_ERROR, 0);
}

void update_heartbeat(void)
{
    __atomic_add_fetch(&beats, 1, __ATOMIC_RELAXED);
}

static void trial_guard(void *arg)
{
    unsigned previous = 0, healthy = 0;
    for (unsigned second = 0; second < 60; ++second) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        unsigned now = __atomic_load_n(&beats, __ATOMIC_RELAXED);
        healthy = now != previous ? healthy + 1 : 0;
        previous = now;
        if (healthy >= 30) {
            if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
                publish(FW_IDLE, 0);
                vTaskDelete(NULL);
                return;
            }
            break;
        }
    }
    esp_ota_mark_app_invalid_rollback_and_reboot();
    esp_restart();
}

void update_boot(void)
{
    nvs_handle_t handle;
    if (nvs_open("stock", NVS_READONLY, &handle) == ESP_OK) {
        size_t length = sizeof(source);
        if (nvs_get_str(handle, "ota_url", source, &length) != ESP_OK) source[0] = 0;
        nvs_close(handle);
    }
    if (nvs_open("fleet", NVS_READONLY, &handle) == ESP_OK) {
        size_t size = sizeof(fleet);
        if (nvs_get_blob(handle,"config",&fleet,&size)==ESP_OK && size==sizeof(fleet)) {
            managed = true;
            source[0] = 0;
            int32_t saved = 0;
            if (nvs_get_i32(handle,"job",&saved)==ESP_OK) attempted = saved;
        }
        nvs_close(handle);
    }
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        info.state = FW_TRIAL;
        if (xTaskCreate(trial_guard, "stock-trial", 4096, NULL, 6, NULL) != pdPASS) esp_restart();
    } else if (attempted && esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
               state == ESP_OTA_IMG_VALID && !esp_ota_get_last_invalid_partition()) info.state = FW_IDLE;
    else if (attempted) info.state = esp_ota_get_last_invalid_partition() ? FW_RESTORED : FW_ERROR;
    else if (esp_ota_get_last_invalid_partition()) info.state = FW_RESTORED;
    ESP_ERROR_CHECK(xTaskCreate(fleet_worker,"stock-fleet",10240,NULL,3,NULL)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
