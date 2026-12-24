#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "app.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"

enum { ROWS_PER_PAGE = 4, DISPLAY_DIAMETER = 466 };
enum { OVERVIEW_PRICE_WIDTH = 102 };
enum { ACTION_Y = 377, ACTION_WIDTH = 112, ACTION_HEIGHT = 54, ACTION_GAP = 12,
       ACTION_LEFT = (DISPLAY_DIAMETER - 2 * ACTION_WIDTH - ACTION_GAP) / 2,
       ACTION_RIGHT = ACTION_LEFT + ACTION_WIDTH + ACTION_GAP };
enum { BG = 0x050a0e, CARD = 0x101b22, TEXT = 0xf1f7f7, MUTED = 0x9aacb6,
       MINT = 0x70e5cb, RISE = 0xff667b, FALL = 0x51daa2, WARN = 0xffcd72 };
typedef enum { WATCHLIST, QUOTE, NEWS_PAGE, ARTICLE_PAGE, SETTINGS_PAGE, MANAGE_PAGE, EDIT_PAGE, REMOVE_PAGE, LOOKUP_PAGE, OVERVIEW, OVERVIEW_PICKER, UPDATE_PAGE, WIFI_LIST, WIFI_PASSWORD, WIFI_PROGRESS, JOIN_WIFI, JOIN_WEB, ABOUT_PAGE, ADMIN_PAGE, RESET_PAGE, ALERT_PAGE } Page;

typedef struct {
    lv_obj_t *name;
    lv_obj_t *period;
    lv_obj_t *price;
    lv_obj_t *plot;
    lv_obj_t *message;
} OverviewTile;

static unsigned rows = 3;
static uint32_t last_turn;
static bool chart_dirty, tile_dirty[OVERVIEW_COUNT];

static Page page;
static Page settings_return;
static Page quote_return;
static unsigned watch_page;
static unsigned picker_page;
static OverviewSymbols picker_selection;
static size_t picker_count;
static char selected[SYMBOL_SIZE];
static bool temporary_selection;
static ChartPeriod cn_period;
static char input_code[SYMBOL_SIZE];
static bool us_input, can_add;
static Page lookup_return = WATCHLIST;
static char editing[SYMBOL_SIZE];
static char managed[WATCH_LIMIT][SYMBOL_SIZE];
static char managed_names[WATCH_LIMIT][64];
static int32_t manage_scroll;
static lv_obj_t *manage_list;
static lv_obj_t *input_digits;
static lv_obj_t *input_hint;
static lv_obj_t *period_button;
static lv_obj_t *pin_button;
static Article opened_article;
static lv_obj_t *root;
static lv_obj_t *title;
static lv_obj_t *status;
static lv_obj_t *pagination;
static lv_obj_t *empty;
static lv_obj_t *row_box[ROWS_PER_PAGE];
static lv_obj_t *row_name[ROWS_PER_PAGE];
static lv_obj_t *row_code[ROWS_PER_PAGE];
static lv_obj_t *row_price[ROWS_PER_PAGE];
static lv_obj_t *row_pct[ROWS_PER_PAGE];
static char row_symbol[ROWS_PER_PAGE][SYMBOL_SIZE];
static lv_obj_t *price;
static lv_obj_t *change;
static lv_obj_t *plot;
static lv_obj_t *chart_top;
static lv_obj_t *clock_panel, *clock_time, *clock_date, *home_time;
static bool clock_visible;
static lv_obj_t *chart_bottom;
static lv_obj_t *news_box[NEWS_LIMIT];
static lv_obj_t *news_title[NEWS_LIMIT];
static lv_obj_t *news_meta[NEWS_LIMIT];
static lv_obj_t *news_retry;
static lv_obj_t *setup_address;
static lv_obj_t *setup_key;
static lv_obj_t *setup_note;
static lv_obj_t *notice_box;
static lv_obj_t *notice_label;
static lv_obj_t *settings_pull;
static News *news_snapshot;
static lv_obj_t *news_list, *battery_label;
static int32_t news_offset;
static Chart *chart_snapshot;
static Chart *overview_snapshot;
static OverviewTile overview_tiles[OVERVIEW_COUNT];
static uint32_t rendered_revision = UINT32_MAX;
static uint32_t rendered_settings;
static bool clock_ready;
static uint32_t displayed_voice_revision;
static uint32_t notice_started;
static uint32_t notice_duration;
static uint32_t alert_above, alert_below;
static char alert_symbol[SYMBOL_SIZE];
static lv_obj_t *alert_price_label, *alert_above_label, *alert_below_label;

static lv_obj_t *label(lv_obj_t *parent, int x, int y, int width, const lv_font_t *font,
                       uint32_t color, const char *text)
{
    lv_obj_t *object = lv_label_create(parent);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_width(object, width);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
    lv_label_set_text(object, text);
    return object;
}

static lv_obj_t *centered_label(lv_obj_t *parent, int y, int width, const lv_font_t *font,
                                uint32_t color, const char *text)
{
    int parent_width = parent == root ? DISPLAY_DIAMETER : lv_obj_get_style_width(parent, 0);
    lv_obj_t *object = label(parent, (parent_width - width) / 2, y, width, font, color, text);
    lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
    return object;
}

static void set_text(lv_obj_t *object, const char *text)
{
    if (strcmp(lv_label_get_text(object), text) != 0) lv_label_set_text(object, text);
}

static void set_color(lv_obj_t *object, uint32_t color)
{
    lv_color_t rgb = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_text_color(object, 0), rgb)) {
        lv_obj_set_style_text_color(object, rgb, 0);
    }
}

static void visible(lv_obj_t *object, bool show)
{
    if (show) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int width, int height, uint32_t color, int radius)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(object, radius, 0);
    return object;
}

static lv_obj_t *sized_button(int x, int y, int width, int height, const char *text, uint32_t color,
                             lv_event_cb_t event, void *data)
{
    lv_obj_t *object = box(root, x, y, width, height, CARD, 15);
    lv_obj_set_style_bg_color(object, lv_color_hex(0x1b3037), LV_STATE_PRESSED);
    lv_obj_t *caption = label(object, 0, 0, width, &stock_font, color, text);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(caption);
    lv_obj_add_event_cb(object, event, LV_EVENT_CLICKED, data);
    return object;
}

static lv_obj_t *button(int x, int y, int width, const char *text, uint32_t color,
                        lv_event_cb_t event, void *data)
{
    return sized_button(x, y, width, 46, text, color, event, data);
}

static uint32_t price_color(const char *pct)
{
    if (strcmp(pct, "+0.00") == 0 || strcmp(pct, "-0.00") == 0 || !pct[0]) return MUTED;
    return pct[0] == '-' ? FALL : RISE;
}

static void render(Page destination);
static void update_screen(lv_timer_t *timer);

static void open_page(lv_event_t *event)
{
    Page target = (Page)(intptr_t)lv_event_get_user_data(event);
    if (target == MANAGE_PAGE && page == WATCHLIST) manage_scroll = 0;
    if (target == LOOKUP_PAGE) {
        lookup_return = page;
        input_code[0] = 0;
        us_input = false;
        if (page == MANAGE_PAGE) manage_scroll = lv_obj_get_scroll_y(manage_list);
    }
    if (target == NEWS_PAGE) {
        if (page != ARTICLE_PAGE) news_offset = 0;
        market_request_news(selected);
    }
    if (target == OVERVIEW) ESP_LOGI("stock-screen", "Opened three-stock K-line view");
    render(target);
}

static void pull_settings(lv_event_t *event)
{
    lv_indev_t *input = lv_event_get_param(event);
    if (lv_indev_get_gesture_dir(input) != LV_DIR_BOTTOM) return;
    lv_indev_wait_release(input);
    settings_return = page;
    ESP_LOGI("stock-screen", "Opened settings from top edge");
    render(SETTINGS_PAGE);
}

static void swipe_screen(lv_event_t *event)
{
    if (page != WATCHLIST && page != OVERVIEW && page != OVERVIEW_PICKER && page != QUOTE &&
        page != MANAGE_PAGE && page != EDIT_PAGE && page != REMOVE_PAGE && page != LOOKUP_PAGE &&
        page != ALERT_PAGE) return;
    lv_indev_t *input = lv_event_get_param(event);
    lv_dir_t direction = lv_indev_get_gesture_dir(input);
    if (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT) return;
    lv_indev_wait_release(input);
    last_turn = lv_tick_get();
    if (page == QUOTE || page == MANAGE_PAGE || page == EDIT_PAGE || page == REMOVE_PAGE || page == LOOKUP_PAGE ||
        page == ALERT_PAGE) {
        if (direction == LV_DIR_RIGHT) {
            if (page == QUOTE) render(quote_return);
            else if (page == ALERT_PAGE) render(QUOTE);
            else if (page == LOOKUP_PAGE) render(lookup_return);
            else if (page == EDIT_PAGE) render(MANAGE_PAGE);
            else if (page == REMOVE_PAGE) render(EDIT_PAGE);
            else render(WATCHLIST);
        }
        return;
    }
    if (page == OVERVIEW) {
        if (direction == LV_DIR_RIGHT) {
            ESP_LOGI("stock-screen", "Left three-stock K-line view by swipe");
            render(WATCHLIST);
        }
        return;
    }
    unsigned *list_page = page == OVERVIEW_PICKER ? &picker_page : &watch_page;
    if (direction == LV_DIR_LEFT) ++*list_page;
    else if (*list_page > 0) --*list_page;
    rendered_revision = UINT32_MAX;
    update_screen(NULL);
}

static void open_stock(lv_event_t *event)
{
    const char *symbol = lv_event_get_user_data(event);
    if (!symbol[0]) return;
    usage_view(symbol);
    strcpy(selected, symbol);
    temporary_selection = false;
    quote_return = page == OVERVIEW ? OVERVIEW : WATCHLIST;
    cn_period = CHART_MINUTE;
    render(QUOTE);
}

static void open_lookup(const char *symbol)
{
    usage_view(symbol);
    strcpy(selected, symbol);
    temporary_selection = true;
    quote_return = LOOKUP_PAGE;
    cn_period = CHART_MINUTE;
    render(QUOTE);
}

bool screen_request_cn_lookup(const char *code)
{
    char symbol[SYMBOL_SIZE];
    if (strlen(code) != 6 || !normalize_symbol(code, symbol)) return false;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    strcpy(app.pending_lookup, symbol);
    xSemaphoreGive(app_mutex);
    return true;
}

static void input_key(lv_event_t *event)
{
    const char *key = lv_event_get_user_data(event);
    size_t length = strlen(input_code);
    if (key[0] == '<') {
        if (length) input_code[length - 1] = '\0';
    } else if (length < (us_input ? SYMBOL_SIZE - 1 : 6)) {
        input_code[length] = key[0];
        input_code[length + 1] = '\0';
    }
    set_text(input_digits, input_code[0] ? input_code : "------");
    set_text(input_hint, us_input ? "输入美股代码" : "输入 6 位 A 股代码");
}

static void submit_code(lv_event_t *event)
{
    char symbol[SYMBOL_SIZE];
    if ((!us_input && strlen(input_code) != 6) || !normalize_symbol(input_code, symbol) || is_us_symbol(symbol) != us_input) {
        set_text(input_hint, us_input ? "请检查美股代码" : "请输入有效的 6 位代码");
        return;
    }
    open_lookup(symbol);
}

static void show_notice(const char *message, uint32_t duration)
{
    if (message) set_text(notice_label, message);
    visible(notice_box, message != NULL);
    notice_started = lv_tick_get();
    notice_duration = duration;
}

static void open_overview_picker(lv_event_t *event)
{
    picker_page = 0;
    picker_count = 0;
    memset(picker_selection, 0, sizeof(picker_selection));
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    for (size_t slot = 0; slot < OVERVIEW_COUNT; ++slot) {
        int index = overview_watch_index(slot);
        if (index >= 0) strcpy(picker_selection[picker_count++], app.settings.symbols[index]);
    }
    xSemaphoreGive(app_mutex);
    render(OVERVIEW_PICKER);
}

static size_t picker_index(const char *symbol)
{
    size_t index = 0;
    while (index < picker_count && strcmp(picker_selection[index], symbol)) ++index;
    return index;
}

static void toggle_picker_stock(lv_event_t *event)
{
    const char *symbol = lv_event_get_user_data(event);
    size_t index = picker_index(symbol);
    if (index < picker_count) {
        --picker_count;
        memmove(picker_selection + index, picker_selection + index + 1,
                (picker_count - index) * sizeof(picker_selection[0]));
        memset(picker_selection[picker_count], 0, sizeof(picker_selection[0]));
    } else if (picker_count < OVERVIEW_COUNT) {
        strcpy(picker_selection[picker_count++], symbol);
    } else {
        show_notice("请先取消一只已选股票", 2000);
        return;
    }
    rendered_revision = UINT32_MAX;
    update_screen(NULL);
}

static void save_overview_picker(lv_event_t *event)
{
    if (!picker_count) {
        show_notice("请至少选择一只股票", 2000);
        return;
    }
    esp_err_t result = overview_save(picker_selection);
    if (result == ESP_ERR_NOT_FOUND) {
        open_overview_picker(NULL);
        show_notice("自选已更新，请重新选择", 2500);
    } else if (result != ESP_OK) {
        show_notice("保存失败，请重试", 2500);
    } else {
        render(OVERVIEW);
    }
}

static void update_voice_notice(uint32_t revision, VoiceState state, bool connected)
{
    if (revision == displayed_voice_revision) return;
    displayed_voice_revision = revision;
    switch (state) {
        case VOICE_IDLE: show_notice(NULL, 0); break;
        case VOICE_LISTENING: show_notice("请说股票代码", 0); break;
        case VOICE_RECOGNIZING: show_notice("圆盯正在识别", 0); break;
        case VOICE_UNCLEAR: show_notice("没听清，请再说一次", 3000); break;
        case VOICE_ERROR: show_notice("语音暂不可用", 3000); break;
        case VOICE_UNPAIRED: show_notice(connected ? "请完成配对并对时" : "请先连接 Wi-Fi", 3000); break;
    }
}

static void pin_stock(lv_event_t *event)
{
    esp_err_t result = watchlist_edit(selected, can_add ? WATCH_ADD : WATCH_PIN);
    if (result == ESP_OK) {
        watch_page = 0;
        bool added = can_add;
        if (added && lookup_return == MANAGE_PAGE) {
            manage_scroll = WATCH_LIMIT * 72;
            render(MANAGE_PAGE);
        } else update_screen(NULL);
        show_notice(added ? "已加入自选" : "已置顶到自选", 1600);
    } else if (result == ESP_ERR_INVALID_SIZE) show_notice("自选已满，请先移除一只", 2400);
    else if (result == ESP_ERR_NOT_FOUND) show_notice("暂未获取报价，请检查代码", 2000);
    else show_notice("保存失败，请重试", 1800);
}

static void toggle_cn_period(lv_event_t *event)
{
    cn_period = cn_period == CHART_MINUTE ? CHART_DAILY : CHART_MINUTE;
    market_chart_select(selected, cn_period);
    update_screen(NULL);
}

static void plot_line(lv_layer_t *layer, int x, int y, int end_x, int end_y, uint32_t color, int width)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.p1 = (lv_point_precise_t){x, y};
    line.p2 = (lv_point_precise_t){end_x, end_y};
    line.color = lv_color_hex(color);
    line.width = width;
    lv_draw_line(layer, &line);
}

static void chart_range(const Chart *chart, double *low, double *high)
{
    *low = chart->candles[0].low;
    *high = chart->candles[0].high;
    for (unsigned i = 1; i < chart->count; ++i) {
        Candle candle = chart->candles[i];
        if (candle.low < *low) *low = candle.low;
        if (candle.high > *high) *high = candle.high;
    }
    double padding = (*high - *low) * .06 + .005;
    *low -= padding;
    *high += padding;
}

static void draw_candles(lv_event_t *event)
{
    const Chart *chart = lv_event_get_user_data(event);
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_target_obj(event), &area);
    lv_layer_t *layer = lv_event_get_layer(event);
    bool compact = lv_area_get_height(&area) < 90;
    int inset = compact ? 5 : 10;
    int top = area.y1 + inset, bottom = area.y2 - inset;
    int left = area.x1 + 10, right = area.x2 - 10;
    for (int i = 0; i <= 3; ++i) {
        int y = top + (bottom - top) * i / 3;
        plot_line(layer, left, y, right, y, 0x263940, 1);
    }
    if (!chart->count) return;
    double low, high;
    chart_range(chart, &low, &high);
    int columns = LV_MAX(chart->count, RECENT_CANDLES);
    int unused = columns - chart->count;
    int span = right - left;
    int body_width = LV_MAX(1, LV_MIN(compact ? 3 : 5, span / columns - 1));
    double scale = (bottom - top) / (high - low);
    bool us = is_us_symbol(chart->symbol);
    for (unsigned i = 0; i < chart->count; ++i) {
        Candle bar = chart->candles[i];
        int column = unused + i;
        int x = left + (2 * column + 1) * span / (2 * columns);
        uint32_t color = bar.close == bar.open ? TEXT :
                         ((bar.close > bar.open) == us ? FALL : RISE);
        plot_line(layer, x, bottom - (int)((bar.high - low) * scale), x,
                  bottom - (int)((bar.low - low) * scale), color, 1);
        int open = bottom - (int)((bar.open - low) * scale);
        int close = bottom - (int)((bar.close - low) * scale);
        if (open == close) {
            plot_line(layer, x, open - 1, x, open + 1, color, body_width);
        } else {
            plot_line(layer, x, open, x, close, color, body_width);
        }
    }
}

static void open_article(lv_event_t *event)
{
    size_t index = (size_t)lv_event_get_user_data(event);
    if (index >= news_snapshot->count) return;
    news_offset = lv_obj_get_scroll_y(news_list);
    usage_add(ARTICLES, 1);
    opened_article = news_snapshot->items[index];
    render(ARTICLE_PAGE);
}

static void retry_news(lv_event_t *event)
{
    market_request_news(selected);
    update_screen(NULL);
}

static void update_clock(lv_timer_t *timer)
{
    time_t now = time(NULL);
    bool ready = now >= 1735689600;
    now += 8 * 3600;
    struct tm local;
    gmtime_r(&now, &local);
    char text[40] = "--:--";
    if (ready) strftime(text, sizeof(text), "%H:%M", &local);
    if (page == WATCHLIST && home_time) set_text(home_time, text);
    if (!clock_visible) return;
    set_text(clock_time, text);
    if (ready) strftime(text, sizeof(text), "%Y-%m-%d", &local);
    else strcpy(text, "正在对时");
    set_text(clock_date, text);
}

void screen_clock(bool show)
{
    if (!clock_panel) return;
    clock_visible = show;
    if (show) update_clock(NULL);
    visible(clock_panel, show);
    last_turn = lv_tick_get();
}

static void build_watchlist(bool picking)
{
    title = centered_label(root, 39, 132, &stock_font, TEXT, picking ? "选择三股" : "自选行情");
    if (!picking) {
        lv_obj_set_style_transform_pivot_x(title, 66, 0);
        lv_obj_set_style_transform_pivot_y(title, 12, 0);
        lv_obj_set_style_transform_scale(title, 320, 0);
        home_time = label(root, 97, 51, 71, &lv_font_montserrat_20, MUTED, "");
        update_clock(NULL);
        battery_label = label(root, 295, 51, 76, &lv_font_montserrat_20, MINT, "");
        lv_obj_set_style_text_align(battery_label, LV_TEXT_ALIGN_RIGHT, 0);
    }
    status = centered_label(root, 70, 274, &stock_font, MUTED, "");
    for (size_t i = 0; i < rows; ++i) {
        lv_obj_t *row = box(root, 65, 98 + i * (rows == 3 ? 79 : 58), 336, rows == 3 ? 74 : 53, BG, 8);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x1b3037), LV_STATE_PRESSED);
        lv_obj_add_event_cb(row, picking ? toggle_picker_stock : open_stock, LV_EVENT_CLICKED, row_symbol[i]);
        row_box[i] = row;
        row_name[i] = label(row, 13, rows == 3 ? 7 : 1, 175, &stock_font, TEXT, "");
        row_code[i] = label(row, 13, rows == 3 ? 38 : 28, 142, &lv_font_montserrat_20, MUTED, "");
        row_price[i] = label(row, 188, picking ? 14 : rows == 3 ? 5 : 1, 135,
                             picking ? &stock_font : &lv_font_montserrat_24, TEXT, "");
        row_pct[i] = label(row, 188, rows == 3 ? 38 : 28, 135, &lv_font_montserrat_20, MINT, "");
        lv_obj_set_style_text_align(row_price[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_align(row_pct[i], LV_TEXT_ALIGN_RIGHT, 0);
    }
    empty = centered_label(root, 195, 302, &stock_font, MUTED, "点下方自选管理添加股票");
    pagination = centered_label(root, 335, 240, &stock_font, MUTED, "");
    if (picking) {
        sized_button(ACTION_LEFT, ACTION_Y, ACTION_WIDTH, ACTION_HEIGHT,
                     "取消", TEXT, open_page, (void *)(intptr_t)OVERVIEW);
        sized_button(ACTION_RIGHT, ACTION_Y, ACTION_WIDTH, ACTION_HEIGHT,
                     "保存", MINT, save_overview_picker, NULL);
    } else {
        button(91, 361, 78, "查股票", MINT, open_page, (void *)(intptr_t)LOOKUP_PAGE);
        button(176, 361, 102, "自选管理", TEXT, open_page, (void *)(intptr_t)MANAGE_PAGE);
        button(285, 361, 90, "三股K线", TEXT, open_page, (void *)(intptr_t)OVERVIEW);
    }
}

static void build_overview(void)
{
    const int width = 304;
    for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
        OverviewTile *tile = &overview_tiles[i];
        lv_obj_t *card = box(root, (DISPLAY_DIAMETER - width) / 2, 46 + i * 126, width, 122, BG, 8);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x1b3037), LV_STATE_PRESSED);
        lv_obj_add_event_cb(card, open_stock, LV_EVENT_CLICKED, overview_snapshot[i].symbol);
        tile->name = label(card, 12, 4, 112, &stock_font, TEXT, "");
        tile->period = label(card, 128, 4, 44, &stock_font, MUTED, "");
        lv_obj_set_style_text_align(tile->period, LV_TEXT_ALIGN_CENTER, 0);
        tile->price = label(card, width - 12 - OVERVIEW_PRICE_WIDTH, 3, OVERVIEW_PRICE_WIDTH,
                            &lv_font_montserrat_24, TEXT, "");
        lv_obj_set_style_text_align(tile->price, LV_TEXT_ALIGN_RIGHT, 0);
        tile->plot = box(card, 7, 31, width - 14, 86, BG, 8);
        lv_obj_remove_flag(tile->plot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(tile->plot, draw_candles, LV_EVENT_DRAW_MAIN_END, &overview_snapshot[i]);
        tile->message = centered_label(tile->plot, 30, width - 30, &stock_font, MUTED, "");
    }
    sized_button(180, 422, 106, 34, "选股", MINT, open_overview_picker, NULL);
}

static void open_editor(lv_event_t *event)
{
    manage_scroll = lv_obj_get_scroll_y(manage_list);
    strcpy(editing, lv_event_get_user_data(event));
    render(EDIT_PAGE);
}

static void edit_watch(lv_event_t *event)
{
    WatchAction action = (WatchAction)(intptr_t)lv_event_get_user_data(event);
    esp_err_t result = watchlist_edit(editing, action);
    if (result != ESP_OK) {
        render(MANAGE_PAGE);
        show_notice(result == ESP_ERR_NOT_FOUND ? "自选已变更" : "保存失败，请重试", 1800);
        return;
    }
    watch_page = 0;
    if (action == WATCH_PIN) manage_scroll = 0;
    if (action == WATCH_REMOVE || action == WATCH_PIN) render(MANAGE_PAGE);
    else render(EDIT_PAGE);
}

static void build_editor(bool removing)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    rendered_settings = app.settings_revision;
    unsigned count = app.settings.count, index = 0;
    while (index < count && strcmp(editing, app.settings.symbols[index])) ++index;
    xSemaphoreGive(app_mutex);
    if (index == count) {
        centered_label(root, 184, 280, &stock_font, MUTED, "该股票已移除");
        button(177, 274, 112, "返回", TEXT, open_page, (void *)(intptr_t)MANAGE_PAGE);
        return;
    }
    char position[40];
    snprintf(position, sizeof(position), "第 %u 位 / 共 %u 只", index + 1, count);
    centered_label(root, 73, 310, &lv_font_montserrat_24, MINT, is_us_symbol(editing) ? editing : editing + 2);
    if (removing) {
        centered_label(root, 175, 340, &stock_font, TEXT, "确认从自选中移除？");
        button(100, 270, 126, "取消", TEXT, open_page, (void *)(intptr_t)EDIT_PAGE);
        button(240, 270, 126, "确认移除", WARN, edit_watch, (void *)(intptr_t)WATCH_REMOVE);
        return;
    }
    centered_label(root, 115, 310, &stock_font, MUTED, position);
    button(96, 170, 130, "上移", index ? TEXT : MUTED, edit_watch, (void *)(intptr_t)WATCH_UP);
    button(240, 170, 130, "下移", index + 1 < count ? TEXT : MUTED, edit_watch, (void *)(intptr_t)WATCH_DOWN);
    button(96, 233, 130, index ? "置顶" : "已置顶", MINT, edit_watch, (void *)(intptr_t)WATCH_PIN);
    button(240, 233, 130, "移除", WARN, open_page, (void *)(intptr_t)REMOVE_PAGE);
    button(167, 328, 132, "完成", TEXT, open_page, (void *)(intptr_t)MANAGE_PAGE);
    manage_scroll = index > 1 ? (index - 1) * 72 : 0;
}

static void build_management(void)
{
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    unsigned count = app.settings.count;
    rendered_settings = app.settings_revision;
    memcpy(managed, app.settings.symbols, sizeof(managed));
    for (unsigned i = 0; i < count; ++i) strcpy(managed_names[i], app.quotes[i].name);
    xSemaphoreGive(app_mutex);
    char header[48];
    snprintf(header, sizeof(header), "自选管理  %u / %u", count, WATCH_LIMIT);
    centered_label(root, 44, 254, &stock_font, TEXT, header);
    manage_list = box(root, 65, 88, 336, 260, BG, 0);
    lv_obj_add_flag(manage_list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_set_scroll_dir(manage_list, LV_DIR_VER);
    if (!count) centered_label(manage_list, 103, 310, &stock_font, MUTED, "点下方添加股票");
    for (unsigned i = 0; i < count; ++i) {
        lv_obj_t *row = box(manage_list, 0, i * 72, 328, 65, CARD, 12);
        lv_obj_add_event_cb(row, open_editor, LV_EVENT_CLICKED, managed[i]);
        char text[40];
        bool us = is_us_symbol(managed[i]);
        snprintf(text, sizeof(text), "%02u   %s", i + 1, us ? managed[i] : managed[i] + 2);
        label(row, 14, 7, 235, &lv_font_montserrat_20, TEXT, text);
        const char *name = managed_names[i][0] ? managed_names[i] : us ? "美股" : "A 股";
        label(row, 14, 34, 228, &stock_font, MUTED, name);
        label(row, 262, 20, 60, &stock_font, MINT, "编辑");
    }
    lv_obj_update_layout(manage_list);
    int32_t bottom = lv_obj_get_scroll_bottom(manage_list);
    lv_obj_scroll_to_y(manage_list, LV_CLAMP(0, manage_scroll, LV_MAX(0, bottom)), LV_ANIM_OFF);
    button(115, 370, 112, "返回", TEXT, open_page, (void *)(intptr_t)WATCHLIST);
    button(239, 370, 112, "添加股票", MINT, open_page, (void *)(intptr_t)LOOKUP_PAGE);
}

static void choose_market(lv_event_t *event)
{
    bool us = (bool)(intptr_t)lv_event_get_user_data(event);
    if (us == us_input) return;
    us_input = us;
    input_code[0] = 0;
    render(LOOKUP_PAGE);
}

static void build_lookup(void)
{
    button(135, 32, 92, "A 股", us_input ? MUTED : MINT, choose_market, NULL);
    button(239, 32, 92, "美股", us_input ? MINT : MUTED, choose_market, (void *)1);
    input_digits = centered_label(root, 82, 300, &lv_font_montserrat_24, MINT, input_code[0] ? input_code : "------");
    input_hint = centered_label(root, 111, 300, &stock_font, MUTED, us_input ? "输入美股代码" : "输入 6 位 A 股代码");
    if (us_input) {
        static const char letters[][2] = {"A","B","C","D","E","F","G","H","I","J","K","L","M","N",
                                         "O","P","Q","R","S","T","U","V","W","X","Y","Z",".","<"};
        for (unsigned i = 0; i < 28; ++i) {
            sized_button(54 + i % 7 * 52, 143 + i / 7 * 51, 46, 46, letters[i],
                         i == 27 ? MINT : TEXT, input_key, (void *)letters[i]);
        }
        button(115, 363, 112, "返回", TEXT, open_page, (void *)(intptr_t)lookup_return);
        button(239, 363, 112, "查询", MINT, submit_code, NULL);
        return;
    }
    static const char *const digits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9"};
    for (size_t i = 0; i < 9; ++i) {
        button(92 + (i % 3) * 97, 137 + (i / 3) * 53, 88, digits[i], TEXT, input_key, (void *)digits[i]);
    }
    button(92, 296, 88, "删除", MUTED, input_key, "<");
    button(189, 296, 88, "0", TEXT, input_key, "0");
    button(286, 296, 88, "查询", MINT, submit_code, NULL);
    sized_button((DISPLAY_DIAMETER - ACTION_WIDTH) / 2, ACTION_Y, ACTION_WIDTH, ACTION_HEIGHT,
                 "返回", TEXT, open_page, (void *)(intptr_t)lookup_return);
}

static void format_cents(uint32_t cents, char *output, size_t size)
{
    if (!cents) snprintf(output, size, "--");
    else snprintf(output, size, "%u.%02u", (unsigned)(cents / 100), (unsigned)(cents % 100));
}

// 提醒价格按“分”存，步进取当前价的 1%，没有行情时退化为 1 分
static uint32_t alert_price_cents(void)
{
    double price = 0;
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    for (size_t i = 0; i < app.settings.count; ++i) {
        if (!strcmp(app.settings.symbols[i], alert_symbol)) {
            price = strtod(app.quotes[i].price, NULL);
            break;
        }
    }
    xSemaphoreGive(app_mutex);
    return price > 0 ? (uint32_t)(price * 100.0 + 0.5) : 0;
}

static void alert_refresh(void)
{
    char text[48], value[24];
    format_cents(alert_above, value, sizeof(value));
    snprintf(text, sizeof(text), "涨破 %s", value);
    set_text(alert_above_label, text);
    set_color(alert_above_label, alert_above ? RISE : MUTED);
    format_cents(alert_below, value, sizeof(value));
    snprintf(text, sizeof(text), "跌破 %s", value);
    set_text(alert_below_label, text);
    set_color(alert_below_label, alert_below ? FALL : MUTED);
    format_cents(alert_price_cents(), value, sizeof(value));
    set_text(alert_price_label, value);
}

static void alert_commit(void)
{
    alert_save(alert_symbol, alert_above, alert_below);
    alert_refresh();
}

static void alert_nudge(uint32_t *value, int direction)
{
    uint32_t step = alert_price_cents() / 100;
    if (!step) step = 1;
    if (!*value) {
        // 第一次点按以当前价为基准起算，避免从 0 起出现离谱的低价
        uint32_t base = alert_price_cents();
        int64_t start = (int64_t)base + (int64_t)direction * (int64_t)step;
        if (start < (int64_t)step) start = step;
        *value = (uint32_t)start;
        alert_commit();
        return;
    }
    int64_t next = (int64_t)*value + (int64_t)direction * (int64_t)step;
    if (next < (int64_t)step) next = step;
    if (next > 99999999LL) next = 99999999LL;
    *value = (uint32_t)next;
    alert_commit();
}

static void alert_above_down(lv_event_t *event) { (void)event; alert_nudge(&alert_above, -1); }
static void alert_above_up(lv_event_t *event) { (void)event; alert_nudge(&alert_above, 1); }
static void alert_below_down(lv_event_t *event) { (void)event; alert_nudge(&alert_below, -1); }
static void alert_below_up(lv_event_t *event) { (void)event; alert_nudge(&alert_below, 1); }

static void alert_clear(lv_event_t *event)
{
    (void)event;
    alert_above = alert_below = 0;
    alert_commit();
    show_notice("已清除提醒", 1500);
}

static void alert_back(lv_event_t *event)
{
    (void)event;
    render(QUOTE);
}

static void build_alert(void)
{
    alert_values(selected, &alert_above, &alert_below);
    strcpy(alert_symbol, selected);
    centered_label(root, 26, 240, &stock_font, TEXT, "涨跌提醒");
    centered_label(root, 68, 300, &stock_font, MUTED, selected);
    alert_price_label = centered_label(root, 94, 300, &lv_font_montserrat_40, TEXT, "--");
    alert_above_label = centered_label(root, 160, 250, &lv_font_montserrat_24, MUTED, "涨破 --");
    alert_below_label = centered_label(root, 220, 250, &lv_font_montserrat_24, MUTED, "跌破 --");
    sized_button(44, 154, 56, 46, "−", TEXT, alert_above_down, NULL);
    sized_button(366, 154, 56, 46, "+", TEXT, alert_above_up, NULL);
    sized_button(44, 214, 56, 46, "−", TEXT, alert_below_down, NULL);
    sized_button(366, 214, 56, 46, "+", TEXT, alert_below_up, NULL);
    centered_label(root, 274, 320, &stock_font, MUTED, "步进为当前价 1%，到价后响一声并弹提示");
    button(110, 306, 76, "清除", MUTED, alert_clear, NULL);
    button(280, 306, 76, "返回", MINT, alert_back, NULL);
    alert_refresh();
}

void screen_alert(const char *symbol, bool up)
{
    alert_beep();
    char message[64];
    snprintf(message, sizeof(message), "%s %s提醒", symbol, up ? "涨破" : "跌破");
    lvgl_port_lock(0);
    show_notice(message, 5000);
    lvgl_port_unlock();
}

static void build_quote(bool us)
{
    title = centered_label(root, 33, 270, us ? &lv_font_montserrat_24 : &stock_font, TEXT, us ? selected : selected + 2);
    price = centered_label(root, 61, 282, &lv_font_montserrat_40, TEXT, "--");
    change = centered_label(root, 108, 305, &stock_font, MINT, "1 分钟 K 线");
    chart_top = label(root, 54, 134, 358, &lv_font_montserrat_20, MUTED, "");
    lv_obj_set_style_text_align(chart_top, LV_TEXT_ALIGN_RIGHT, 0);
    plot = box(root, 45, 159, 376, 152, BG, 8);
    lv_obj_add_event_cb(plot, draw_candles, LV_EVENT_DRAW_MAIN_END, chart_snapshot);
    chart_bottom = label(root, 55, 313, 356, &lv_font_montserrat_20, MUTED, "");
    status = centered_label(root, 342, 320, &stock_font, MUTED, "");
    lv_obj_t *pin;
    if (us) {
        button(89, 373, 96, "个股新闻", TEXT, open_page, (void *)(intptr_t)NEWS_PAGE);
        button(185, 373, 96, "提醒", MINT, open_page, (void *)(intptr_t)ALERT_PAGE);
        pin = button(281, 373, 96, "置顶", MINT, pin_stock, NULL);
    } else {
        lv_obj_t *period = button(78, 373, 70, "日线", MINT, toggle_cn_period, NULL);
        period_button = lv_obj_get_child(period, 0);
        button(158, 373, 70, "新闻", TEXT, open_page, (void *)(intptr_t)NEWS_PAGE);
        button(238, 373, 70, "提醒", MINT, open_page, (void *)(intptr_t)ALERT_PAGE);
        pin = button(318, 373, 70, "置顶", MINT, pin_stock, NULL);
    }
    pin_button = lv_obj_get_child(pin, 0);
}

static void build_news(void)
{
    title = centered_label(root, 42, 246, &stock_font, MINT, "");
    news_list = box(root, 61, 83, 344, 285, BG, 0);
    lv_obj_add_flag(news_list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_set_scroll_dir(news_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(news_list, LV_SCROLLBAR_MODE_ACTIVE);
    for (size_t i = 0; i < NEWS_LIMIT; ++i) {
        lv_obj_t *card = box(news_list, 0, 96 * i, 338, 90, CARD, 12);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x1b3037), LV_STATE_PRESSED);
        lv_obj_add_event_cb(card, open_article, LV_EVENT_CLICKED, (void *)i);
        news_box[i] = card;
        news_title[i] = label(card, 13, 6, 312, &stock_font, TEXT, "");
        lv_obj_set_height(news_title[i], 48);
        news_meta[i] = label(card, 13, 59, 312, &stock_font, MUTED, "");
        lv_obj_set_height(news_meta[i], 24);
    }
    status = centered_label(root, 179, 320, &stock_font, MUTED, "");
    lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
    button(177, 381, 112, "返回", TEXT, open_page, (void *)(intptr_t)QUOTE);
    news_retry = button(190, 252, 86, "重试", MINT, retry_news, NULL);
}

static void build_article(void)
{
    centered_label(root, 36, 180, &stock_font, MINT, "新闻摘要");
    lv_obj_t *story = box(root, 70, 95, 326, 273, CARD, 18);
    lv_obj_add_flag(story, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(story, LV_DIR_VER);
    lv_obj_t *headline = label(story, 16, 12, 294, &stock_font, TEXT, opened_article.title);
    lv_label_set_long_mode(headline, LV_LABEL_LONG_WRAP);
    lv_obj_update_layout(headline);
    int y = 19 + lv_obj_get_height(headline);
    label(story, 16, y, 294, &stock_font, MUTED, opened_article.source);
    label(story, 16, y + 27, 294, &lv_font_montserrat_20, MUTED, opened_article.date);
    lv_obj_t *summary = label(story, 16, y + 64, 294, &stock_font, TEXT,
                              opened_article.summary[0] ? opened_article.summary : "这条新闻暂无摘要");
    lv_label_set_long_mode(summary, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(summary, 7, 0);
    button(184, 381, 98, "返回", TEXT, open_page, (void *)(intptr_t)NEWS_PAGE);
}

static NearbyWifi wifi_rows[NEARBY_LIMIT], chosen_wifi;
static Page wifi_return = WATCHLIST;
static bool offered_setup, reveal_password;
static char wifi_password[65];
static unsigned keyboard_mode;
static lv_obj_t *password_field, *wifi_list;
static NetworkState displayed_network;

static void start_search(lv_event_t *event)
{
    if (!network_search()) {
        show_notice("设备忙，请稍后重试", 1800);
        return;
    }
    if (page == SETTINGS_PAGE) wifi_return = SETTINGS_PAGE;
    render(WIFI_LIST);
}

static void connect_wifi(lv_event_t *event)
{
    if (!chosen_wifi.open && strlen(wifi_password) < 8) {
        show_notice("密码至少需要 8 位", 1800);
        return;
    }
    if (!network_join(chosen_wifi.name, wifi_password)) {
        show_notice("设备忙，请稍后重试", 1800);
        return;
    }
    render(WIFI_PROGRESS);
}

static void pick_wifi(lv_event_t *event)
{
    chosen_wifi = *(NearbyWifi *)lv_event_get_user_data(event);
    keyboard_mode = 0;
    reveal_password = false;
    if (chosen_wifi.open) connect_wifi(NULL);
    else render(WIFI_PASSWORD);
}

static void build_wifi_list(void)
{
    centered_label(root, 35, 230, &stock_font, TEXT, "选择 Wi-Fi");
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    bool hotspot = app.ap_active && !app.ip[0];
    char connected[33] = {0};
    if (app.ip[0]) strcpy(connected, app.settings.ssid);
    xSemaphoreGive(app_mutex);
    char line[64] = "附近的 2.4 GHz 网络";
    if (*connected) snprintf(line, sizeof(line), "已连接  %s", connected);
    centered_label(root, 66, 300, &stock_font, MINT, line);
    wifi_list = box(root, 60, 103, 346, 244, BG, 0);
    lv_obj_add_flag(wifi_list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_set_scroll_dir(wifi_list, LV_DIR_VER);
    centered_label(wifi_list, 102, 305, &stock_font, MUTED, "正在搜索附近网络");
    displayed_network = NET_SEARCH;
    button(hotspot ? 90 : 115, 361, hotspot ? 80 : 112, "返回", TEXT, open_page, (void *)(intptr_t)wifi_return);
    if (hotspot) button(177, 361, 112, "手机配网", TEXT, open_page, (void *)(intptr_t)JOIN_WIFI);
    button(hotspot ? 296 : 239, 361, hotspot ? 80 : 112, "刷新", MINT, start_search, NULL);
}

static void show_wifi_rows(void)
{
    unsigned count = 0;
    NetworkState state = network_snapshot(wifi_rows, &count);
    if (state == displayed_network) return;
    displayed_network = state;
    lv_obj_clean(wifi_list);
    if (!count) {
        centered_label(wifi_list, 102, 320, &stock_font, WARN,
            state == NET_SCAN_ERROR ? "搜索失败，请刷新" : "未发现网络，请刷新");
    }
    for (unsigned i = 0; i < count; ++i) {
        NearbyWifi *ap = &wifi_rows[i];
        lv_obj_t *row = box(wifi_list, 0, 62 * i, 338, 56, CARD, 14);
        lv_obj_add_event_cb(row, pick_wifi, LV_EVENT_CLICKED, ap);
        label(row, 12, 15, 218, &stock_font, TEXT, ap->name);
        label(row, 234, 15, 58, &stock_font, MUTED, ap->open ? "开放" : "加密");
        for (int j = 0; j < 3; ++j) {
            int height = 8 + j * 7;
            lv_obj_t *bar = box(row, 296 + 10 * j, 38 - height, 7, height,
                j == 0 || ap->signal >= -90 + 15 * j ? MINT : 0x34454b, 2);
            lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
        }
    }
}

static void show_password(void)
{
    size_t length = strlen(wifi_password);
    const char *tail = wifi_password + (length > 12 ? length - 12 : 0);
    char hidden[13] = {0};
    memset(hidden, '*', strlen(tail));
    set_text(password_field, !length ? "输入密码" : reveal_password ? tail : hidden);
}

enum { KEY_DELETE = 128, KEY_REVEAL, KEY_MODE };
static void password_key(lv_event_t *event)
{
    int key = (intptr_t)lv_event_get_user_data(event);
    size_t length = strlen(wifi_password);
    if (key >= KEY_MODE) {
        keyboard_mode = key - KEY_MODE;
        render(WIFI_PASSWORD);
        return;
    }
    if (key == KEY_REVEAL) {
        reveal_password = !reveal_password;
        lv_obj_t *button = lv_event_get_target_obj(event);
        set_text(lv_obj_get_child(button, 0), reveal_password ? "隐藏" : "显示");
    } else if (key == KEY_DELETE) {
        if (length) wifi_password[length - 1] = 0;
    } else if (length < 64) {
        wifi_password[length] = key;
        wifi_password[length + 1] = 0;
    } else show_notice("最多输入 64 位", 1500);
    show_password();
}

static void build_password(void)
{
    static const char *keys[][3] = {
        {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
        {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
        {"1234567890", "!@#$%^&*()", "-_=+.,?/"},
        {"[]{}<>|~", "\\:;\"'`", "!@#$%&*"}
    };
    static const char *modes[] = {"abc", "ABC", "123", "符号"};
    centered_label(root, 34, 224, &stock_font, TEXT, chosen_wifi.name);
    password_field = label(root, 85, 86, 212, &stock_font, TEXT, "");
    lv_obj_set_style_text_align(password_field, LV_TEXT_ALIGN_CENTER, 0);
    show_password();
    button(301, 74, 82, reveal_password ? "隐藏" : "显示", MINT, password_key, (void *)KEY_REVEAL);
    for (int row = 0; row < 3; ++row) {
        const char *chars = keys[keyboard_mode][row];
        int count = strlen(chars);
        int pitch = LV_MIN(55, (row == 0 ? 400 : 420) / count);
        int left = (466 - count * pitch) / 2;
        for (int i = 0; i < count; ++i) {
            char text[2] = {chars[i], 0};
            lv_obj_t *key = sized_button(left + pitch * i + 1, 132 + row * 53, pitch - 2, 49,
                text, TEXT, password_key, (void *)(intptr_t)chars[i]);
            lv_obj_set_style_text_font(lv_obj_get_child(key, 0), &lv_font_montserrat_24, 0);
        }
    }
    for (int i = 0; i < 4; ++i) {
        sized_button(50 + 61 * i, 295, 57, 48, modes[i], i == keyboard_mode ? MINT : TEXT,
                     password_key, (void *)(intptr_t)(KEY_MODE + i));
    }
    sized_button(294, 295, 59, 48, "空格", TEXT, password_key, (void *)(intptr_t)' ');
    sized_button(357, 295, 59, 48, "删除", WARN, password_key, (void *)KEY_DELETE);
    button(115, 361, 112, "返回", TEXT, start_search, NULL);
    button(239, 361, 112, "连接", MINT, connect_wifi, NULL);
}

static void build_wifi_progress(void)
{
    centered_label(root, 118, 336, &stock_font, TEXT, chosen_wifi.name);
    displayed_network = NET_JOINING;
    status = centered_label(root, 203, 410, &stock_font, MINT, "正在连接，请稍候");
}

static void show_wifi_progress(void)
{
    NetworkState state = network_snapshot(NULL, NULL);
    if (state == displayed_network) return;
    displayed_network = state;
    if (state == NET_JOINED) {
        render(WATCHLIST);
        show_notice("Wi-Fi 已连接", 1800);
        return;
    }
    set_text(status, state == NET_SAVE_ERROR ? "保存失败，请重试" : "连接失败，请检查网络或密码");
    button(104, 302, 120, "选网络", TEXT, start_search, NULL);
    if (chosen_wifi.open) button(242, 302, 120, "重试", MINT, connect_wifi, NULL);
    else button(242, 302, 120, "重新输入", MINT, open_page, (void *)(intptr_t)WIFI_PASSWORD);
}

static void build_join(bool web)
{
    char data[96];
    if (web) snprintf(data,sizeof(data),"http://192.168.4.1/#wifi=%s",app.setup_key);
    else snprintf(data,sizeof(data),"WIFI:T:WPA;S:%s;P:%s;;",app.ap_name,app.setup_key);
    centered_label(root, 48, 285, &stock_font, TEXT, web ? "扫码打开配网页" : "扫码连接圆屏热点");
    box(root, 124, 85, 217, 217, 0xffffff, 0);
    lv_obj_t *qr = lv_qrcode_create(root);
    lv_qrcode_set_size(qr, 185);
    lv_qrcode_set_dark_color(qr,lv_color_black());
    lv_qrcode_set_light_color(qr,lv_color_white());
    lv_obj_set_pos(qr,140,101);
    lv_qrcode_update(qr,data,strlen(data));
    centered_label(root, 311, 320, &lv_font_montserrat_20, MINT, web ? "192.168.4.1" : app.ap_name);
    centered_label(root, 339, 280, &lv_font_montserrat_24, TEXT, app.setup_key);
    button(104, 366, 84, "返回", TEXT, start_search, NULL);
    button(196, 366, 166, web ? "上一步" : "已连接，下一步", MINT, open_page,
           (void *)(intptr_t)(web ? JOIN_WIFI : JOIN_WEB));
}

static lv_obj_t *wake_switch, *volume_slider, *volume_text;

static void brightness_changed(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_target_obj(event);
    unsigned level = lv_slider_get_value(slider);
    if (!board_set_brightness(level, lv_event_get_code(event) == LV_EVENT_RELEASED)) {
        level = board_brightness();
        lv_slider_set_value(slider, level, LV_ANIM_OFF);
        show_notice("亮度设置失败", 1600);
    }
    char text[8];
    snprintf(text, sizeof(text), "%u%%", level);
    set_text(lv_event_get_user_data(event), text);
}

static lv_obj_t *settings_slider(int y, int width, int min_value, unsigned value,
                                 lv_event_cb_t callback, lv_obj_t **caption)
{
    char level[8];
    snprintf(level, sizeof(level), "%u%%", value);
    *caption = label(root, 148 + width, y - 6, 66, &lv_font_montserrat_20, MUTED, level);
    lv_obj_t *slider = lv_slider_create(root);
    lv_obj_set_pos(slider, 132, y);
    lv_obj_set_size(slider, width, 12);
    lv_obj_set_ext_click_area(slider, 15);
    lv_obj_set_style_bg_color(slider, lv_color_hex(MINT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(MINT), LV_PART_KNOB);
    lv_slider_set_range(slider, min_value, 100);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, callback, LV_EVENT_VALUE_CHANGED, *caption);
    lv_obj_add_event_cb(slider, callback, LV_EVENT_RELEASED, *caption);
    return slider;
}

static void audio_changed(lv_event_t *event)
{
    unsigned level = lv_slider_get_value(volume_slider);
    bool enabled = lv_obj_has_state(wake_switch, LV_STATE_CHECKED);
    if (lv_event_get_target_obj(event) == wake_switch || lv_event_get_code(event) == LV_EVENT_RELEASED) {
        if (!audio_preferences(level, enabled)) {
            level = speaker_volume();
            lv_slider_set_value(volume_slider, level, LV_ANIM_OFF);
            lv_obj_set_state(wake_switch, LV_STATE_CHECKED, opening_enabled());
            show_notice("保存失败", 1800);
        }
    }
    char text[8];
    snprintf(text, sizeof(text), "%u%%", level);
    set_text(volume_text, text);
}

static void preview_opening(lv_event_t *event)
{
    if (!opening_preview()) show_notice(speaker_volume() ? "语音暂不可用" : "请调高音量", 1600);
}

static void build_settings(void)
{
    centered_label(root, 32, 190, &stock_font, TEXT, "系统设置");
    sized_button(113, 73, 240, 50, "Wi-Fi 设置", MINT, start_search, NULL);
    label(root, 64, 145, 100, &stock_font, TEXT, "开盘叫醒");
    label(root, 171, 147, 150, &lv_font_montserrat_20, MUTED, "09:25  12:55");
    wake_switch = lv_switch_create(root);
    lv_obj_set_pos(wake_switch, 329, 139);
    lv_obj_set_size(wake_switch, 72, 39);
    lv_obj_set_style_bg_color(wake_switch, lv_color_hex(MINT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_state(wake_switch, LV_STATE_CHECKED, opening_enabled());
    lv_obj_add_event_cb(wake_switch, audio_changed, LV_EVENT_VALUE_CHANGED, NULL);
    label(root, 64, 204, 54, &stock_font, TEXT, "音量");
    volume_slider = settings_slider(211, 115, 0, speaker_volume(), audio_changed, &volume_text);
    button(331, 194, 70, "试听", MINT, preview_opening, NULL);
    label(root, 64, 261, 54, &stock_font, TEXT, "亮度");
    lv_obj_t *brightness_text;
    settings_slider(268, 183, 5, board_brightness(), brightness_changed, &brightness_text);
    sized_button(86, 306, 140, 50, "系统更新", MINT, open_page, (void *)UPDATE_PAGE);
    sized_button(240, 306, 140, 50, "关于设备", TEXT, open_page, (void *)ABOUT_PAGE);
    button(170, 372, 126, "返回", TEXT, open_page, (void *)(intptr_t)settings_return);
}

static void build_about(void)
{
    uint8_t mac[6];
    char serial[16] = "--";
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(serial, sizeof(serial), "%02X%02X%02X%02X%02X%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
    centered_label(root, 39, 224, &stock_font, TEXT, "关于设备");
    centered_label(root, 87, 312, &stock_font, MINT, "圆盯 DotWatch");
    label(root, 79, 137, 110, &stock_font, MUTED, "设备编号");
    label(root, 202, 139, 204, &lv_font_montserrat_20, TEXT, serial);
    label(root, 79, 181, 110, &stock_font, MUTED, "固件版本");
    label(root, 202, 183, 204, &lv_font_montserrat_20, TEXT, esp_app_get_description()->version);
    label(root, 79, 225, 110, &stock_font, MUTED, "Wi-Fi");
    status = label(root, 202, 225, 204, &stock_font, TEXT, "");
    lv_obj_set_height(status, stock_font.line_height);
    lv_label_set_long_mode(status, LV_LABEL_LONG_SCROLL_CIRCULAR);
    sized_button(75, 287, 138, 52, "高级管理", MINT, open_page, (void *)ADMIN_PAGE);
    sized_button(225, 287, 166, 52, "恢复出厂设置", WARN, open_page, (void *)RESET_PAGE);
    button(170, 366, 126, "返回", TEXT, open_page, (void *)SETTINGS_PAGE);
}

static void build_admin(void)
{
    centered_label(root, 50, 226, &stock_font, TEXT, "高级管理");
    status = centered_label(root, 107, 340, &stock_font, MUTED, "");
    setup_note = centered_label(root, 149, 340, &lv_font_montserrat_20, MINT, "");
    setup_address = centered_label(root, 189, 390, &lv_font_montserrat_20, TEXT, "");
    centered_label(root, 245, 180, &stock_font, MUTED, "管理码");
    setup_key = centered_label(root, 282, 300, &lv_font_montserrat_40, TEXT, "");
    button(170, 366, 126, "返回", TEXT, open_page, (void *)ABOUT_PAGE);
}

static void confirm_reset(lv_event_t *event)
{
    esp_err_t result = reset_device();
    show_notice(result == ESP_ERR_INVALID_STATE ? "设备忙，请稍后重试" : "重置失败，请重试", 2200);
}

static void build_reset(void)
{
    centered_label(root, 66, 290, &stock_font, WARN, "恢复出厂设置？");
    centered_label(root, 132, 350, &stock_font, TEXT, "将清除 Wi-Fi、自选股、");
    centered_label(root, 171, 370, &stock_font, TEXT, "语音配对和个人设置");
    centered_label(root, 228, 375, &stock_font, MUTED, "设备将重启并重新配网");
    centered_label(root, 264, 320, &stock_font, WARN, "此操作无法撤销");
    sized_button(95, 318, 120, 54, "取消", TEXT, open_page, (void *)ABOUT_PAGE);
    sized_button(229, 318, 142, 54, "确认清除", RISE, confirm_reset, NULL);
}

static lv_obj_t *update_action;

static void request_firmware(lv_event_t *event)
{
    update_request();
    update_screen(NULL);
}

static void build_update(void)
{
    centered_label(root, 65, 230, &stock_font, MINT, "系统更新");
    centered_label(root, 111, 320, &lv_font_montserrat_24, TEXT, esp_app_get_description()->version);
    battery_label = centered_label(root, 146, 180, &lv_font_montserrat_20, MINT, "");
    status = centered_label(root, 181, 396, &stock_font, TEXT, "");
    update_action = button(134, 265, 198, "检查更新", MINT, request_firmware, NULL);
    button(172, 343, 122, "返回", TEXT, open_page, (void *)(intptr_t)SETTINGS_PAGE);
}

static void show_update(void)
{
    UpdateInfo progress = update_status();
    char text[92];
    const char *message = text;
    switch (progress.state) {
        case FW_IDLE: message = "点击检查新版本"; break;
        case FW_CHECK: message = "正在检查更新"; break;
        case FW_AVAILABLE: snprintf(text, sizeof(text), "%s %s", progress.restore ? "恢复历史版本" : "发现新版本", progress.version); break;
        case FW_CURRENT: message = "已是最新版本"; break;
        case FW_DOWNLOAD: snprintf(text, sizeof(text), "下载中 %u%% · 请保持供电", progress.percent); break;
        case FW_RESTART: message = "校验通过，正在重启"; break;
        case FW_ERROR: message = "更新失败，已保留原版本"; break;
        case FW_WRONG: message = "版本不匹配，请重新检查"; break;
        case FW_OFFLINE: message = "请先联网并等待对时"; break;
        case FW_MISSING: message = "请在手机管理页设置更新地址"; break;
        case FW_TRIAL: message = "新版本自检中，请保持供电"; break;
        case FW_RESTORED: message = "上次更新异常，已恢复"; break;
    }
    set_text(status, message);
    visible(update_action, !update_busy());
    set_text(lv_obj_get_child(update_action, 0), progress.state == FW_AVAILABLE ?
             (progress.restore ? "确认恢复" : "立即更新") : "检查更新");
}

static void render(Page destination)
{
    last_turn = lv_tick_get();
    if (page == WIFI_PASSWORD && destination != WIFI_PASSWORD) {
        explicit_bzero(wifi_password, sizeof(wifi_password));
        reveal_password = false;
    }
    page = destination;
    bool us_quote = page == QUOTE && is_us_symbol(selected);
    bool keep_lookup = temporary_selection && (page == QUOTE || page == NEWS_PAGE || page == ARTICLE_PAGE);
    market_lookup_select(keep_lookup ? selected : "");
    market_chart_select(page == QUOTE ? selected : "", page == QUOTE && !us_quote ? cn_period : CHART_MINUTE);
    market_overview_select(page == OVERVIEW);
    visible(settings_pull, page != SETTINGS_PAGE && page != UPDATE_PAGE && page < WIFI_LIST);
    lv_obj_clean(root);
    switch (page) {
        case WATCHLIST: build_watchlist(false); break;
        case QUOTE: build_quote(us_quote); break;
        case ALERT_PAGE: build_alert(); break;
        case NEWS_PAGE: build_news(); break;
        case ARTICLE_PAGE: build_article(); break;
        case SETTINGS_PAGE: build_settings(); break;
        case ABOUT_PAGE: build_about(); break;
        case ADMIN_PAGE: build_admin(); break;
        case RESET_PAGE: build_reset(); break;
        case UPDATE_PAGE: build_update(); break;
        case WIFI_LIST: build_wifi_list(); break;
        case WIFI_PASSWORD: build_password(); break;
        case WIFI_PROGRESS: build_wifi_progress(); break;
        case JOIN_WIFI: case JOIN_WEB: build_join(page == JOIN_WEB); break;
        case MANAGE_PAGE: build_management(); break;
        case EDIT_PAGE: build_editor(false); break;
        case REMOVE_PAGE: build_editor(true); break;
        case LOOKUP_PAGE: build_lookup(); break;
        case OVERVIEW: usage_add(OVERVIEWS, 1); build_overview(); break;
        case OVERVIEW_PICKER: build_watchlist(true); break;
    }
    rendered_revision = UINT32_MAX;
    update_screen(NULL);
}

static void update_watchlist(const char *ip, bool ap_active, size_t count, bool has_cached_quotes,
                             const Quote *quotes, const char symbols[][SYMBOL_SIZE])
{
    bool picking = page == OVERVIEW_PICKER;
    unsigned list_page = picking ? picker_page : watch_page;
    unsigned pages = (count + rows - 1) / rows;
    char line[80];
    if (picking) {
        snprintf(line, sizeof(line), "已选 %u / %u", (unsigned)picker_count, OVERVIEW_COUNT);
    } else {
        snprintf(line, sizeof(line), "%s",
                 !ip[0] ? (ap_active ? "待配网" : "连接中") : !clock_ready ? "正在对时" :
                 has_cached_quotes ? "含缓存行情" : "");
        UpdateInfo update = update_status();
        if (ip[0] && update.state == FW_AVAILABLE) strcpy(line, update.restore ? "下拉查看恢复任务" : "有新版本 · 下拉更新");
    }
    set_text(status, line);
    visible(empty, count == 0);
    for (size_t i = 0; i < rows; ++i) {
        size_t index = list_page * rows + i;
        visible(row_box[i], index < count);
        if (index >= count) continue;
        const Quote *quote = &quotes[i];
        strcpy(row_symbol[i], symbols[i]);
        bool us = is_us_symbol(symbols[i]);
        set_text(row_code[i], us ? "USD" : symbols[i] + 2);
        set_text(row_name[i], us ? symbols[i] : quote->name[0] ? quote->name :
                              picking ? symbols[i] + 2 : quote->stale ? "暂无行情" : "等待行情");
        if (picking) {
            size_t slot = picker_index(symbols[i]);
            bool checked = slot < picker_count;
            snprintf(line, sizeof(line), "已选 %u", (unsigned)slot + 1);
            set_text(row_price[i], checked ? line : "选择");
            set_color(row_price[i], checked ? MINT : MUTED);
            continue;
        }
        set_text(row_price[i], quote->available ? quote->price : "--");
        snprintf(line, sizeof(line), "%s%s", quote->pct[0] ? quote->pct : "--", quote->pct[0] ? "%" : "");
        set_text(row_pct[i], line);
        bool cached = quote->stale || !ip[0];
        set_color(row_price[i], cached ? MUTED : TEXT);
        set_color(row_pct[i], cached ? MUTED : us && quote->pct[0] ?
                  (quote->pct[0] == '-' ? RISE : FALL) : price_color(quote->pct));
    }
    snprintf(line, sizeof(line), "%u / %u", list_page + 1, pages);
    set_text(pagination, pages > 1 ? line : "");
}

static void update_chart(bool us)
{
    if (!chart_dirty) return;
    char line[96];
    if (!chart_snapshot->count) {
        const char *message = chart_snapshot->status == US_OK ? "暂无 K 线" :
                              chart_snapshot->status == US_ERROR ? "K 线获取失败" : "正在加载 K 线";
        lv_obj_set_style_text_font(chart_top, &stock_font, 0);
        set_text(chart_top, message);
        set_text(chart_bottom, "");
    } else {
        double low, high;
        chart_range(chart_snapshot, &low, &high);
        lv_obj_set_style_text_font(chart_top, &lv_font_montserrat_20, 0);
        snprintf(line, sizeof(line), "%.2f %s", high, us ? "USD" : "CNY");
        set_text(chart_top, line);
        bool daily = chart_snapshot->displayed_period == CHART_DAILY;
        time_t from = chart_snapshot->candles[0].minute * 60;
        time_t to = chart_snapshot->candles[chart_snapshot->count - 1].minute * 60;
        struct tm tm_value;
        char start[13], end[13];
        strftime(start, sizeof(start), daily ? "%m-%d" : "%m-%d %H:%M", gmtime_r(&from, &tm_value));
        strftime(end, sizeof(end), daily ? "%m-%d" : "%H:%M", gmtime_r(&to, &tm_value));
        snprintf(line, sizeof(line), "%s-%s%s  %.2f", start, end, us && !daily ? " CST" : "", low);
        set_text(chart_bottom, line);
    }
    lv_obj_invalidate(plot);
}

static void update_us_quote(const Quote *quote, bool connected, UsStatus us_status)
{
    char line[96];
    snprintf(line, sizeof(line), "%s", quote->available ? quote->price : "--");
    set_text(price, line);
    const char *period = chart_snapshot->displayed_period == CHART_DAILY ? "日 K 线" : "1 分钟 K 线";
    if (quote->pct[0]) snprintf(line, sizeof(line), "%s%%  ·  %s", quote->pct, period);
    else snprintf(line, sizeof(line), "%s · 美元", period);
    set_text(change, line);
    update_chart(true);
    if (!connected) strcpy(line, "Wi-Fi 未连接");
    else if (!clock_ready) strcpy(line, "正在对时");
    else if (us_status == US_THROTTLED || chart_snapshot->status == US_THROTTLED) strcpy(line, "美股请求限流");
    else if (quote->available) {
        const char *t = quote->time;
        snprintf(line, sizeof(line), "%s%s %.2s-%.2s %.2s:%.2s:%.2s", "腾讯 ET", quote->stale ? " 缓存" : "",
                 t + 4, t + 6, t + 8, t + 10, t + 12);
    } else if (us_status == US_OK) strcpy(line, "美股暂无成交数据");
    else if (us_status == US_ERROR) strcpy(line, "美股行情暂不可用");
    else strcpy(line, "正在获取美股行情");
    set_text(status, line);
}

static void update_quote(const Quote *quote, bool connected)
{
    char line[96];
    snprintf(line, sizeof(line), "%s%s%s", quote->name, quote->name[0] ? " · " : "", selected + 2);
    set_text(title, line);
    set_text(price, quote->available ? quote->price : "--");
    bool daily = chart_snapshot->displayed_period == CHART_DAILY;
    bool fallback = daily && cn_period == CHART_MINUTE;
    const char *period = fallback ? "日线 · 暂无分钟线" : daily ? "日 K 线" : "1 分钟 K 线";
    const char *pct = quote->available && !fallback ? quote->pct : "";
    snprintf(line, sizeof(line), "%s%s%s", pct, pct[0] ? "%  ·  " : "", period);
    set_text(change, line);
    set_color(change, price_color(quote->pct));
    set_text(period_button, cn_period == CHART_MINUTE ? "日线" : "分钟");
    update_chart(false);
    bool cached = !connected || quote->stale || esp_timer_get_time() - quote->fetched_at > 45000000;
    if (quote->available) {
        const char *t = quote->time;
        snprintf(line, sizeof(line), "%s %.2s-%.2s %.2s:%.2s:%.2s", cached ? "已缓存" : "源时间",
                 t + 4, t + 6, t + 8, t + 10, t + 12);
        set_text(status, line);
        set_color(status, cached ? WARN : MUTED);
    } else {
        set_text(status, !connected ? "Wi-Fi 未连接" : !clock_ready ? "正在对时" :
                         quote->stale ? "暂无行情，请检查代码" : "正在获取行情");
    }
}

static void update_news(const Quote *quote, bool connected)
{
    char line[110];
    bool error = news_snapshot->state == NEWS_ERROR;
    bool cached = news_snapshot->count && (error || !connected);
    snprintf(line, sizeof(line), "%s · %s", quote->name[0] ? quote->name : is_us_symbol(selected) ? selected : selected + 2,
             cached ? "缓存" : "新闻");
    set_text(title, line);
    for (size_t i = 0; i < NEWS_LIMIT; ++i) {
        bool show = i < news_snapshot->count;
        visible(news_box[i], show);
        if (!show) continue;
        const Article *article = &news_snapshot->items[i];
        set_text(news_title[i], article->title);
        snprintf(line, sizeof(line), "%.11s  %s", strlen(article->date) > 5 ? article->date + 5 : "", article->source);
        set_text(news_meta[i], line);
    }
    set_text(status, error ? (!connected ? "连上 Wi-Fi 后点重试" : "新闻获取失败，请重试") :
             news_snapshot->state == NEWS_READY ? "暂无相关报道" : "正在查询相关新闻");
    visible(status, news_snapshot->count == 0);
    visible(news_retry, error && !news_snapshot->count);
    if (news_offset && news_snapshot->count) {
        lv_obj_update_layout(news_list);
        lv_obj_scroll_to_y(news_list, news_offset, LV_ANIM_OFF);
        news_offset = 0;
    }
}

static void update_overview(const Quote quotes[OVERVIEW_COUNT], bool connected, UsStatus us_status)
{
    for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
        const Chart *chart = &overview_snapshot[i];
        const OverviewTile *tile = &overview_tiles[i];
        const Quote *quote = &quotes[i];
        bool occupied = chart->symbol[0] != '\0';
        bool us = is_us_symbol(chart->symbol);
        const char *name = quote->name[0] ? quote->name : us ? chart->symbol : chart->symbol + 2;
        set_text(tile->name, occupied ? name : "未选股票");
        bool cached_quote = quote->available &&
                            (!connected || quote->stale || esp_timer_get_time() - quote->fetched_at > 45000000);
        bool cached_chart = chart->count && (!connected || chart->status == US_ERROR);
        const char *period = chart->displayed_period == CHART_DAILY ? "日线" : "1m";
        set_text(tile->period, cached_quote || cached_chart ? "缓存" : occupied ? period : "");
        char amount[PRICE_SIZE + 1] = "";
        if (quote->available) snprintf(amount, sizeof(amount), "%s%s", us ? "$" : "", quote->price);
        else if (occupied) strcpy(amount, "--");
        const lv_font_t *font = &lv_font_montserrat_24;
        lv_point_t text_size;
        lv_text_get_size(&text_size, amount, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (text_size.x > OVERVIEW_PRICE_WIDTH) {
            font = &lv_font_montserrat_20;
            lv_text_get_size(&text_size, amount, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (text_size.x > OVERVIEW_PRICE_WIDTH) font = &lv_font_montserrat_14;
        }
        if (lv_obj_get_style_text_font(tile->price, 0) != font) lv_obj_set_style_text_font(tile->price, font, 0);
        set_text(tile->price, amount);
        set_color(tile->price, quote->available && !cached_quote ? TEXT : MUTED);
        const char *message;
        if (!occupied) message = "添加自选后显示";
        else if (!connected) message = "Wi-Fi 未连接";
        else if (!clock_ready) message = "正在对时";
        else if (us && (us_status == US_THROTTLED || chart->status == US_THROTTLED)) message = "美股请求限流";
        else if (chart->status == US_ERROR) message = "K 线获取失败";
        else if (chart->status == US_OK) message = "暂无 K 线";
        else message = "正在加载 K 线";
        set_text(tile->message, message);
        visible(tile->message, chart->count == 0);
        if (tile_dirty[i]) lv_obj_invalidate(tile->plot);
    }
}

static void update_screen(lv_timer_t *timer)
{
    if (timer) update_heartbeat();
    if (notice_duration && lv_tick_elaps(notice_started) >= notice_duration) show_notice(NULL, 0);
    if (page == WIFI_LIST) {
        if (displayed_network == NET_SEARCH) show_wifi_rows();
        return;
    }
    if (page == WIFI_PROGRESS) {
        show_wifi_progress();
        return;
    }
    if (page == WIFI_PASSWORD) return;
    Quote quotes[ROWS_PER_PAGE] = {0};
    char symbols[ROWS_PER_PAGE][SYMBOL_SIZE];
    Quote selected_quote = {0};
    Quote overview_quotes[OVERVIEW_COUNT] = {0};
    char ip[16], ap_name[24];
    xSemaphoreTake(app_mutex, portMAX_DELAY);
    if (!clock_visible && page == WATCHLIST && app.settings.rotate_seconds && app.settings.count > rows &&
        lv_tick_elaps(last_turn) >= app.settings.rotate_seconds * 1000u) {
        watch_page = (watch_page + 1) % ((app.settings.count + rows - 1) / rows);
        last_turn = lv_tick_get();
        rendered_revision = UINT32_MAX;
    }
    if (app.pending_lookup[0]) {
        char symbol[SYMBOL_SIZE];
        strcpy(symbol, app.pending_lookup);
        app.pending_lookup[0] = '\0';
        xSemaphoreGive(app_mutex);
        lookup_return = WATCHLIST;
        us_input = false;
        input_code[0] = 0;
        open_lookup(symbol);
        return;
    }
    uint32_t revision = app.revision;
    uint32_t settings_revision = app.settings_revision;
    bool synchronized = time(NULL) >= 1735689600;
    static uint32_t last_age_check;
    if (revision == rendered_revision && synchronized == clock_ready && lv_tick_elaps(last_age_check) < 5000) {
        xSemaphoreGive(app_mutex);
        return;
    }
    last_age_check = lv_tick_get();
    clock_ready = synchronized;
    size_t count = app.settings.count;
    bool settings_changed = settings_revision != rendered_settings;
    bool has_cached_quotes = false;
    if (page == WATCHLIST || page == OVERVIEW_PICKER) {
        unsigned *list_page = page == OVERVIEW_PICKER ? &picker_page : &watch_page;
        unsigned pages = (count + rows - 1) / rows;
        if (settings_changed) *list_page = 0;
        if (*list_page >= pages) *list_page = pages ? pages - 1 : 0;
        size_t first = *list_page * rows;
        size_t visible_count = count - first;
        if (visible_count > rows) visible_count = rows;
        memcpy(quotes, app.quotes + first, visible_count * sizeof(*quotes));
        memcpy(symbols, app.settings.symbols + first, visible_count * sizeof(*symbols));
        for (size_t i = 0; i < count; ++i) {
            if (app.quotes[i].available && app.quotes[i].stale) {
                has_cached_quotes = true;
                break;
            }
        }
    }
    strcpy(ip, app.ip);
    strcpy(ap_name, app.ap_name);
    bool ap_active = app.ap_active;
    if (!ap_active) offered_setup = false;
    if (ap_active && !ip[0] && !offered_setup && (page == WATCHLIST || page == QUOTE || page == OVERVIEW)) {
        offered_setup = true;
        xSemaphoreGive(app_mutex);
        wifi_return = WATCHLIST;
        start_search(NULL);
        return;
    }
    if (ip[0] && (page == JOIN_WIFI || page == JOIN_WEB)) {
        xSemaphoreGive(app_mutex);
        render(WATCHLIST);
        return;
    }
    UsStatus us_status = app.us_status;
    VoiceState voice_state = app.voice_state;
    uint32_t voice_revision = app.voice_revision;
    int index = -1;
    for (size_t i = 0; i < count; ++i) {
        if (!strcmp(selected, app.settings.symbols[i])) index = i;
    }
    if (index < 0 && temporary_selection && strcmp(selected, app.lookup_symbol) == 0) index = LOOKUP_SLOT;
    bool quote_open = page == QUOTE;
    if (index >= 0 && (quote_open || page == NEWS_PAGE)) selected_quote = app.quotes[index];
    int battery = app.battery_percent;
    bool charging = app.charging;
    if (page == NEWS_PAGE && index >= 0 && (rendered_revision == UINT32_MAX ||
        news_snapshot->fetched_at != app.news[index].fetched_at || news_snapshot->state != app.news[index].state)) {
        *news_snapshot = app.news[index];
    }
    if (quote_open) {
        chart_dirty = rendered_revision == UINT32_MAX || memcmp(chart_snapshot, app.chart, sizeof(Chart));
        if (chart_dirty) *chart_snapshot = *app.chart;
        if (strcmp(chart_snapshot->symbol, selected) != 0) {
            chart_snapshot->count = 0;
            chart_snapshot->displayed_period = is_us_symbol(selected) ? CHART_MINUTE : cn_period;
        }
    }
    if (page == OVERVIEW) {
        for (size_t i = 0; i < OVERVIEW_COUNT; ++i) {
            int overview_index = overview_watch_index(i);
            const char *symbol = overview_index >= 0 ? app.settings.symbols[overview_index] : "";
            tile_dirty[i] = rendered_revision == UINT32_MAX || memcmp(&overview_snapshot[i], &app.overview[i], sizeof(Chart));
            if (!strcmp(app.overview[i].symbol, symbol)) {
                if (tile_dirty[i]) overview_snapshot[i] = app.overview[i];
            }
            else {
                memset(&overview_snapshot[i], 0, sizeof(Chart));
                strcpy(overview_snapshot[i].symbol, symbol);
            }
            if (overview_index >= 0) overview_quotes[i] = app.quotes[overview_index];
        }
    }
    int64_t now = esp_timer_get_time();
    for (unsigned i = 0; i < rows; ++i) {
        if (quotes[i].available && now - quotes[i].fetched_at > 45000000) {
            quotes[i].stale = true;
            has_cached_quotes = true;
        }
    }
    if (selected_quote.available && now - selected_quote.fetched_at > 45000000) selected_quote.stale = true;
    xSemaphoreGive(app_mutex);
    rendered_revision = revision;
    if (page == WATCHLIST || page == UPDATE_PAGE) {
        char level[16] = "";
        if (battery >= 0) snprintf(level, sizeof(level), "%s%d%%", charging ? "+" : "", battery);
        set_text(battery_label, level);
        set_color(battery_label, charging ? MINT : battery <= 20 ? WARN : MUTED);
    }
    bool selection_removed = index < 0 && (quote_open || page == NEWS_PAGE || page == ARTICLE_PAGE);
    if (settings_changed) {
        rendered_settings = settings_revision;
        watch_page = 0;
        if (page == MANAGE_PAGE || page == EDIT_PAGE || page == REMOVE_PAGE) {
            render(page);
            return;
        }
        if (page == NEWS_PAGE && !selection_removed) market_request_news(selected);
        if (quote_open && !selection_removed) market_chart_select(selected, is_us_symbol(selected) ? CHART_MINUTE : cn_period);
        if (page == OVERVIEW) market_overview_select(true);
    }
    if (selection_removed) {
        render(WATCHLIST);
        return;
    }
    if (page == WATCHLIST || page == OVERVIEW_PICKER) {
        update_watchlist(ip, ap_active, count, has_cached_quotes, quotes, symbols);
    }
    if (page == OVERVIEW) update_overview(overview_quotes, ip[0] != '\0', us_status);
    update_voice_notice(voice_revision, voice_state, ip[0] != '\0');
    if (quote_open) {
        can_add = index == LOOKUP_SLOT;
        set_text(pin_button, can_add ? (is_us_symbol(selected) ? "加入自选" : "加自选") : index == 0 ? "已置顶" : "置顶");
        if (is_us_symbol(selected)) update_us_quote(&selected_quote, ip[0], us_status);
        else update_quote(&selected_quote, ip[0]);
    }
    if (page == NEWS_PAGE) update_news(&selected_quote, ip[0]);
    if (page == UPDATE_PAGE) show_update();
    if (page == ABOUT_PAGE) {
        char ssid[33];
        xSemaphoreTake(app_mutex, portMAX_DELAY);
        strcpy(ssid, app.ip[0] ? app.settings.ssid : "未连接");
        xSemaphoreGive(app_mutex);
        set_text(status, ssid);
    }
    if (page == ADMIN_PAGE) {
        char address[40] = "正在连接 Wi-Fi";
        if (ip[0] || ap_active) snprintf(address, sizeof(address), "http://%s", ip[0] ? ip : "192.168.4.1");
        set_text(status, ip[0] ? "手机与设备连接同一 Wi-Fi" : ap_active ? "手机先连接设备热点" : "正在连接 Wi-Fi");
        set_text(setup_address, ip[0] || ap_active ? address : "");
        set_text(setup_note, !ip[0] && ap_active ? ap_name : "");
        set_text(setup_key, app.setup_key);
    }
}

void screen_start(void)
{
    chart_snapshot = heap_caps_calloc(1 + OVERVIEW_COUNT, sizeof(*chart_snapshot), MALLOC_CAP_SPIRAM);
    news_snapshot = heap_caps_calloc(1, sizeof(*news_snapshot), MALLOC_CAP_SPIRAM);
    assert(chart_snapshot && news_snapshot);
    overview_snapshot = chart_snapshot + 1;
    lvgl_port_lock(0);
    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(screen, swipe_screen, LV_EVENT_GESTURE, NULL);
    lv_obj_t *content = box(screen, 0, 0, DISPLAY_DIAMETER, DISPLAY_DIAMETER, BG, 0);
    root = content;
    settings_pull = box(lv_layer_top(), 132, 0, 202, 30, BG, 0);
    lv_obj_set_style_bg_opa(settings_pull, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(settings_pull, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(settings_pull, pull_settings, LV_EVENT_GESTURE, NULL);
    lv_obj_t *grip = box(settings_pull, 79, 15, 44, 4, 0x4a626c, 2);
    lv_obj_remove_flag(grip, LV_OBJ_FLAG_CLICKABLE);
    clock_panel = box(lv_layer_top(), 0, 0, 466, 466, BG, 0);
    clock_time = centered_label(clock_panel, 151, 424, &clock_font, TEXT, "--:--");
    clock_date = centered_label(clock_panel, 306, 240, &stock_font, MINT, "");
    visible(clock_panel, false);
    lv_timer_create(update_clock, 1000, NULL);
    notice_box = box(lv_layer_top(), 83, 101, 300, 44, 0x1b3c38, 15);
    lv_obj_remove_flag(notice_box, LV_OBJ_FLAG_CLICKABLE);
    notice_label = centered_label(notice_box, 10, 280, &stock_font, TEXT, "");
    visible(notice_box, false);
    rows = app.settings.compact ? 4 : 3;
    if (!app.settings.ssid[0]) {
        offered_setup = true;
        if (network_search()) render(WIFI_LIST);
        else render(JOIN_WIFI);
    }
    else if (app.settings.start_page == 2 && app.settings.count) {
        strcpy(selected, app.settings.symbols[0]);
        render(QUOTE);
    } else render(app.settings.start_page == 1 ? OVERVIEW : WATCHLIST);
    lv_timer_create(update_screen, 100, NULL);
    lvgl_port_unlock();
}
