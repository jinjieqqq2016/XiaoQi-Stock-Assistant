#include <sys/param.h>
#include <time.h>
#include "nvs.h"
#include "app.h"
#include "cJSON.h"
#include "driver/i2s_tdm.h"
#include "driver/i2s_std.h"
#include "es8311_codec.h"
#include <string.h>
#include <strings.h>
#include <math.h>
#include "es7210_adc.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/task.h"

enum { SAMPLE_RATE = 16000, FRAME_SAMPLES = 320, FRAME_LIMIT = 225 };
static const char *TAG = "stock-mic";
static TaskHandle_t voice_task;
static i2s_chan_handle_t rx, tx;
static esp_codec_dev_handle_t speaker;
static SemaphoreHandle_t audio_lock;
static esp_codec_dev_handle_t microphone;

static void show_voice(VoiceState state)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    app.voice_state = state;
    ++app.voice_revision;
    ++app.revision;
    xSemaphoreGive(app_mutex);
}

static void power_microphone(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t config = {.device_address = 0x34, .scl_speed_hz = 100000};
    i2c_master_dev_handle_t pmic;
    if (i2c_master_bus_add_device(bus, &config, &pmic) != ESP_OK) return;
    uint8_t enable_register = 0x90, enabled = 0;
    const uint8_t voltage[] = {0x92, 28};
    if (i2c_master_transmit_receive(pmic, &enable_register, 1, &enabled, 1, 80) == ESP_OK &&
        i2c_master_transmit(pmic, voltage, sizeof(voltage), 80) == ESP_OK) {
        const uint8_t enable[] = {enable_register, enabled | 1};
        i2c_master_transmit(pmic, enable, sizeof(enable), 80);
    }
    i2c_master_bus_rm_device(pmic);
}

extern const uint8_t morning_start[] asm("_binary_morning_pcm_start");
extern const uint8_t morning_end[] asm("_binary_morning_pcm_end");
extern const uint8_t noon_start[] asm("_binary_noon_pcm_start");
extern const uint8_t noon_end[] asm("_binary_noon_pcm_end");
static uint8_t volume = 56, wake_enabled = 1;
static TaskHandle_t opening_task;

unsigned speaker_volume(void) { return __atomic_load_n(&volume, __ATOMIC_RELAXED); }
bool opening_enabled(void) { return __atomic_load_n(&wake_enabled, __ATOMIC_RELAXED); }

static bool save_audio_value(const char *key, uint32_t value)
{
    nvs_handle_t h;
    if (nvs_open("stock", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_u32(h, key, value) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

bool audio_preferences(unsigned level, bool enabled)
{
    if (level > 100 || !save_audio_value("opening_audio", level | (enabled << 8))) return false;
    __atomic_store_n(&volume, level, __ATOMIC_RELAXED);
    __atomic_store_n(&wake_enabled, enabled, __ATOMIC_RELAXED);
    if (opening_task) esp_codec_dev_set_out_vol(speaker, level);
    return true;
}

bool opening_preview(void)
{
    return opening_task && speaker_volume() && xTaskNotifyGive(opening_task) == pdPASS;
}

static uint8_t alert_pending;

// 涨跌提醒提示音：两声短促的“叮”，音量跟随扬声器设置
bool alert_beep(void)
{
    if (!opening_task || !speaker_volume()) return false;
    __atomic_store_n(&alert_pending, 1, __ATOMIC_RELAXED);
    return xTaskNotifyGive(opening_task) == pdPASS;
}

static void play_alert_tone(void)
{
    static const unsigned freq[] = {1046, 1319};
    int16_t chunk[FRAME_SAMPLES];
    const unsigned total = SAMPLE_RATE * 11 / 100;
    const unsigned fade = SAMPLE_RATE / 100;
    for (unsigned beep = 0; beep < 2 && speaker_volume(); ++beep) {
        for (unsigned done = 0; done < total; done += FRAME_SAMPLES) {
            unsigned n = MIN((unsigned)FRAME_SAMPLES, total - done);
            for (unsigned i = 0; i < n; ++i) {
                unsigned k = done + i;
                int32_t value = (int32_t)(6000.0f * sinf(2.0f * (float)M_PI * freq[beep] * k / SAMPLE_RATE));
                if (k < fade) value = value * (int32_t)k / (int32_t)fade;
                else if (total - k < fade) value = value * (int32_t)(total - k) / (int32_t)fade;
                chunk[i] = (int16_t)value;
            }
            if (esp_codec_dev_write(speaker, chunk, n * sizeof(int16_t)) != ESP_CODEC_DEV_OK) return;
        }
        vTaskDelay(pdMS_TO_TICKS(70));
    }
}

static int opening_session(const struct tm *local)
{
    if (local->tm_wday == 0 || local->tm_wday == 6) return 0;
    int date = (local->tm_mon + 1) * 100 + local->tm_mday;
    if (date == 101 || (local->tm_year == 126 && (date <= 103 || (date >= 215 && date <= 223) ||
        (date >= 404 && date <= 406) || (date >= 501 && date <= 505) || (date >= 619 && date <= 621) ||
        (date >= 925 && date <= 927) || (date >= 1001 && date <= 1007)))) return 0;
    if (local->tm_hour == 9 && local->tm_min == 25) return 1;
    if (local->tm_hour == 12 && local->tm_min == 55) return 2;
    return 0;
}

static void opening_worker(void *arg)
{
    uint32_t last = 0;
    nvs_handle_t h;
    if (nvs_open("stock", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "opening_last", &last);
        nvs_close(h);
    }
    bool preview_noon = false;
    for (;;) {
        bool preview = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) != 0;
        if (__atomic_exchange_n(&alert_pending, 0, __ATOMIC_RELAXED)) {
            xSemaphoreTake(audio_lock, portMAX_DELAY);
            play_alert_tone();
            xSemaphoreGive(audio_lock);
            if (!preview) continue;
        }
        time_t now = time(NULL) + 8 * 3600;
        struct tm local;
        gmtime_r(&now, &local);
        int session = opening_session(&local);
        uint32_t slot = (uint32_t)(now / 86400) * 2 + session;
        bool due = now >= 1735689600 && opening_enabled() && session && slot > last;
        if ((!due && !preview) || !speaker_volume()) continue;
        bool noon = due ? session == 2 : preview_noon;
        if (due) {
            last = slot;
            if (!save_audio_value("opening_last", last)) ESP_LOGW(TAG, "Opening time save failed");
        } else preview_noon = !preview_noon;
        const uint8_t *pcm = noon ? noon_start : morning_start;
        const uint8_t *end = noon ? noon_end : morning_end;
        xSemaphoreTake(audio_lock, portMAX_DELAY);
        int16_t chunk[640];
        while (pcm < end && speaker_volume() && (!due || opening_enabled())) {
            size_t bytes = MIN((size_t)(end - pcm), sizeof(chunk));
            memcpy(chunk, pcm, bytes);
            if (esp_codec_dev_write(speaker, chunk, bytes) != ESP_CODEC_DEV_OK) break;
            pcm += bytes;
        }
        xSemaphoreGive(audio_lock);
    }
}


static void open_speaker(i2c_master_bus_handle_t bus, const audio_codec_data_if_t *data)
{
    audio_codec_i2c_cfg_t control = {.addr=ES8311_CODEC_DEFAULT_ADDR, .bus_handle=bus};
    es8311_codec_cfg_t dac = {.ctrl_if=audio_codec_new_i2c_ctrl(&control), .gpio_if=audio_codec_new_gpio(),
        .pa_cfg={.pa_pin=GPIO_NUM_46, .hw_gain={.pa_voltage=5.0, .codec_dac_voltage=3.3}}};
    if (!dac.ctrl_if || !dac.gpio_if || !data) return;
    esp_codec_dev_cfg_t config = {.dev_type=ESP_CODEC_DEV_TYPE_OUT, .codec_if=es8311_codec_new(&dac), .data_if=data};
    if (!config.codec_if) return;
    speaker = esp_codec_dev_new(&config);
    esp_codec_dev_sample_info_t fmt = {.sample_rate=SAMPLE_RATE, .bits_per_sample=16, .channel=1};
    if (!speaker || esp_codec_dev_open(speaker,&fmt) != ESP_CODEC_DEV_OK) return;
    esp_codec_dev_set_out_vol(speaker, speaker_volume());
    if (xTaskCreate(opening_worker, "opening", 5120, NULL, 5, &opening_task) != pdPASS)
        ESP_LOGE(TAG, "Opening scheduler unavailable");
}

static bool init_audio(i2c_master_bus_handle_t bus)
{
    power_microphone(bus);
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear_after_cb = true;
    if (i2s_new_channel(&channel, &tx, &rx) != ESP_OK) return false;
    i2s_std_config_t out = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk=GPIO_NUM_16, .bclk=GPIO_NUM_9, .ws=GPIO_NUM_45, .dout=GPIO_NUM_8, .din=I2S_GPIO_UNUSED},
    };
    if (i2s_channel_init_std_mode(tx, &out) != ESP_OK) return false;
    i2s_tdm_config_t tdm = {
        .clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO,
            I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3),
        .gpio_cfg = {.mclk = GPIO_NUM_16, .bclk = GPIO_NUM_9, .ws = GPIO_NUM_45,
                     .dout = I2S_GPIO_UNUSED, .din = GPIO_NUM_10},
    };
    if (i2s_channel_init_tdm_mode(rx, &tdm) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) return false;
    audio_codec_i2s_cfg_t data = {.port = I2S_NUM_0, .rx_handle = rx, .tx_handle = tx};
    const audio_codec_data_if_t *shared = audio_codec_new_i2s_data(&data);
    open_speaker(bus, shared);
    if (app.settings.voice_mode == 2) return false;
    audio_codec_i2c_cfg_t control = {.addr = ES7210_CODEC_DEFAULT_ADDR, .bus_handle = bus};
    es7210_codec_cfg_t adc = {.ctrl_if = audio_codec_new_i2c_ctrl(&control)};
    esp_codec_dev_cfg_t device = {.dev_type = ESP_CODEC_DEV_TYPE_IN,
        .codec_if = adc.ctrl_if ? es7210_codec_new(&adc) : NULL, .data_if = shared};
    if (!device.codec_if || !device.data_if) return false;
    microphone = esp_codec_dev_new(&device);
    return microphone != NULL;
}

static bool start_capture(void)
{
    esp_codec_dev_sample_info_t format = {.sample_rate = SAMPLE_RATE, .bits_per_sample = 16,
        .channel = 4, .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0)};
    if (esp_codec_dev_open(microphone, &format) != ESP_CODEC_DEV_OK) {
        esp_codec_dev_close(microphone);
        return false;
    }
    esp_codec_dev_set_in_channel_gain(microphone, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), 30.0);
    return true;
}

#if defined(CONFIG_STOCK_ASSISTANT_REMOTE_VOICE) && CONFIG_STOCK_ASSISTANT_REMOTE_VOICE
static VoiceState recognize(const int16_t *voice, size_t samples, const char *authorization)
{
    esp_http_client_config_t config = {.url = VOICE_URL, .method = HTTP_METHOD_POST,
        .timeout_ms = 16000, .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    VoiceState result = VOICE_ERROR;
    if (!client) {
        ESP_LOGE(TAG, "Could not initialize recognition request");
        return result;
    }
    if (esp_http_client_set_header(client, "Authorization", authorization) != ESP_OK ||
        esp_http_client_set_header(client, "Content-Type", "application/octet-stream") != ESP_OK) {
        ESP_LOGE(TAG, "Could not prepare recognition headers");
        goto cleanup;
    }
    int length = samples * sizeof(*voice);
    ESP_LOGI(TAG, "Uploading %d bytes for recognition", length);
    esp_err_t error = esp_http_client_open(client, length);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Recognition connection failed: %s", esp_err_to_name(error));
        goto cleanup;
    }
    int written = esp_http_client_write(client, (const char *)voice, length);
    if (written != length) {
        ESP_LOGW(TAG, "Recognition upload failed: wrote %d of %d bytes", written, length);
        goto cleanup;
    }
    int64_t received = esp_http_client_fetch_headers(client);
    if (received < 0) {
        ESP_LOGW(TAG, "Recognition response headers failed: %lld", (long long)received);
        goto cleanup;
    }
    int status = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "Recognition returned HTTP %d", status);
    if (status == 204) result = VOICE_UNCLEAR;
    if (status == 401) result = VOICE_UNPAIRED;
    if (status == 200) {
        char reply[512];
        int size = esp_http_client_read_response(client, reply, sizeof(reply) - 1);
        if (size > 0 && esp_http_client_is_complete_data_received(client)) {
            reply[size] = '\0';
            cJSON *json = cJSON_ParseWithOpts(reply, NULL, true);
            const char *code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "code"));
            if (code && screen_request_cn_lookup(code)) {
                ESP_LOGI(TAG, "Opening A-share lookup %s", code);
                result = VOICE_IDLE;
            }
            cJSON_Delete(json);
        }
        if (result == VOICE_ERROR) ESP_LOGW(TAG, "Recognition returned no valid code (read %d bytes)", size);
    }
cleanup:
    esp_http_client_cleanup(client);
    return result;
}

#else
static VoiceState recognize(const int16_t *voice, size_t samples, const char *authorization)
{
    (void)voice;
    (void)samples;
    (void)authorization;
    return VOICE_UNPAIRED;
}
#endif

static void voice_worker(void *argument)
{
    audio_lock = xSemaphoreCreateMutex();
    bool microphone_ready = audio_lock && init_audio(argument);
    if (app.settings.voice_mode == 2) { voice_task = NULL; vTaskDelete(NULL); return; }
    int16_t *recording = heap_caps_malloc(FRAME_LIMIT * FRAME_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "1.75C onboard microphone %s", microphone_ready ? "ready" : "unavailable");
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!microphone_ready || !recording) {
            show_voice(VOICE_ERROR);
            continue;
        }
        char authorization[VOICE_AUTH_SIZE];
        if (!voice_authorization(authorization)) {
            show_voice(VOICE_UNPAIRED);
            continue;
        }
        if (!xSemaphoreTake(audio_lock, 0)) {
            show_voice(VOICE_ERROR);
            continue;
        }
        if (!start_capture()) {
            xSemaphoreGive(audio_lock);
            show_voice(VOICE_ERROR);
            continue;
        }
        show_voice(VOICE_LISTENING);
        unsigned frame_count = 0, loudest = 0;
        while (frame_count < FRAME_LIMIT) {
            int16_t *frame = recording + frame_count * FRAME_SAMPLES;
            int read_error = esp_codec_dev_read(microphone, frame, FRAME_SAMPLES * sizeof(*frame));
            if (read_error != ESP_CODEC_DEV_OK) {
                ESP_LOGW(TAG, "Microphone frame read failed: %d", read_error);
                break;
            }
            unsigned energy = 0;
            for (size_t i = 0; i < FRAME_SAMPLES; ++i) energy += abs((int)frame[i]);
            energy /= FRAME_SAMPLES;
            if (energy > loudest) loudest = energy;
            ++frame_count;
        }
        esp_codec_dev_close(microphone);
        xSemaphoreGive(audio_lock);
        ESP_LOGI(TAG, "Captured %u ms, peak mean amplitude %u", frame_count * 20, loudest);
        if (frame_count < 10 || loudest <= 20) {
            show_voice(VOICE_UNCLEAR);
        } else {
            show_voice(VOICE_RECOGNIZING);
            usage_add(VOICE_REQUESTS, 1);
            VoiceState result = recognize(recording, frame_count * FRAME_SAMPLES, authorization);
            if (result == VOICE_IDLE) usage_add(VOICE_OK, 1);
            show_voice(result);
        }
        ulTaskNotifyTake(pdTRUE, 0);
    }
}

void voice_start(i2c_master_bus_handle_t bus)
{
    nvs_handle_t h;
    uint32_t value;
    if (nvs_open("stock", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u32(h, "opening_audio", &value) == ESP_OK && (value & 255) <= 100) {
            volume = value & 255;
            wake_enabled = (value >> 8) & 1;
        }
        nvs_close(h);
    }
    if (xTaskCreate(voice_worker, "stock-mic", 9216, bus, 4, &voice_task) != pdPASS) show_voice(VOICE_ERROR);
}

void voice_listen(void)
{
    if (voice_task) xTaskNotifyGive(voice_task);
}
