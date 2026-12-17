#include <string.h>
#include "app.h"

extern const uint8_t font_start[] asm("_binary_stock_font_bin_start");
enum { GLYPH_RECORD_BYTES = 14 };

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool get_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph, uint32_t code, uint32_t next)
{
    uint32_t count = read_le32(font_start);
    uint32_t first = 0, last = count;
    while (first < last) {
        uint32_t middle = first + (last - first) / 2;
        const uint8_t *entry = font_start + 4 + GLYPH_RECORD_BYTES * middle;
        uint32_t current = read_le32(entry);
        if (code > current) first = middle + 1;
        else if (code < current) last = middle;
        else {
            glyph->gid.index = read_le32(entry + 4);
            glyph->adv_w = entry[8];
            glyph->box_w = entry[9];
            glyph->box_h = entry[10];
            glyph->ofs_x = (int8_t)entry[11];
            glyph->ofs_y = (int8_t)entry[12];
            glyph->stride = (glyph->box_w + 3) / 4;
            glyph->format = LV_FONT_GLYPH_FORMAT_A2;
            glyph->is_placeholder = 0;
            return true;
        }
    }
    return false;
}

static const void *get_bitmap(lv_font_glyph_dsc_t *glyph, lv_draw_buf_t *draw)
{
    const uint8_t *data = font_start + 4 + GLYPH_RECORD_BYTES * read_le32(font_start) + glyph->gid.index;
    if (glyph->req_raw_bitmap) return data;
    if (!glyph->box_w || !glyph->box_h) return NULL;
    uint32_t stride = lv_draw_buf_width_to_stride(glyph->box_w, LV_COLOR_FORMAT_A8);
    for (size_t y = 0; y < glyph->box_h; ++y) {
        for (size_t x = 0; x < glyph->box_w; ++x) {
            uint8_t packed = data[y * glyph->stride + x / 4];
            draw->data[y * stride + x] = ((packed >> (6 - 2 * (x % 4))) & 3) * 85;
        }
    }
    return draw;
}

// The clock atlas stores 0–9, colon and dash at native resolution, one alpha byte per pixel.
extern const uint8_t clock_digits[] asm("_binary_clock_digits_bin_start");
enum { DIGIT_WIDTH = 96, DIGIT_HEIGHT = 128 };

static bool clock_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *g, uint32_t code, uint32_t next)
{
    if (code >= '0' && code <= '9') g->gid.index = code - '0';
    else if (code == ':') g->gid.index = 10;
    else if (code == '-') g->gid.index = 11;
    else return false;
    g->adv_w = g->box_w = code == ':' ? 32 : DIGIT_WIDTH;
    g->box_h = DIGIT_HEIGHT;
    g->stride = DIGIT_WIDTH;
    g->ofs_x = g->ofs_y = 0;
    g->format = LV_FONT_GLYPH_FORMAT_A8;
    g->is_placeholder = 0;
    return true;
}

static const void *clock_bitmap(lv_font_glyph_dsc_t *g, lv_draw_buf_t *draw)
{
    return clock_digits + g->gid.index * DIGIT_WIDTH * DIGIT_HEIGHT + (DIGIT_WIDTH - g->box_w) / 2;
}

const lv_font_t clock_font = {
    .get_glyph_dsc = clock_glyph,
    .get_glyph_bitmap = clock_bitmap,
    .line_height = DIGIT_HEIGHT,
    .static_bitmap = 1,
};

const lv_font_t stock_font = {
    .get_glyph_dsc = get_glyph,
    .get_glyph_bitmap = get_bitmap,
    .line_height = 24,
    .base_line = 5,
    .static_bitmap = 1,
};
