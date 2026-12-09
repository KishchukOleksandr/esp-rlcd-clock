#include "display_rlcd.h"
#include "display_fonts_priv.h"
#include "ui_style.h"

#include <stdlib.h>
#include <string.h>

size_t display_utf8_next(const char *str, uint32_t *out_cp)
{
    if (str == NULL || str[0] == '\0') {
        if (out_cp != NULL) {
            *out_cp = 0U;
        }
        return 0U;
    }

    const uint8_t *s = (const uint8_t *)str;
    uint32_t cp = 0x3FU; /* '?' */
    size_t consumed = 1U;

    if ((s[0] & 0x80U) == 0x00U) {
        cp = s[0];
        consumed = 1U;
    } else if ((s[0] & 0xE0U) == 0xC0U && (s[1] & 0xC0U) == 0x80U) {
        cp = ((uint32_t)(s[0] & 0x1FU) << 6U) | (uint32_t)(s[1] & 0x3FU);
        consumed = 2U;
    } else if ((s[0] & 0xF0U) == 0xE0U && (s[1] & 0xC0U) == 0x80U && (s[2] & 0xC0U) == 0x80U) {
        cp = ((uint32_t)(s[0] & 0x0FU) << 12U) |
             ((uint32_t)(s[1] & 0x3FU) << 6U) |
             (uint32_t)(s[2] & 0x3FU);
        consumed = 3U;
    } else if ((s[0] & 0xF8U) == 0xF0U && (s[1] & 0xC0U) == 0x80U &&
               (s[2] & 0xC0U) == 0x80U && (s[3] & 0xC0U) == 0x80U) {
        cp = ((uint32_t)(s[0] & 0x07U) << 18U) |
             ((uint32_t)(s[1] & 0x3FU) << 12U) |
             ((uint32_t)(s[2] & 0x3FU) << 6U) |
             (uint32_t)(s[3] & 0x3FU);
        consumed = 4U;
    }

    if (out_cp != NULL) {
        *out_cp = cp;
    }
    return consumed;
}

uint32_t display_utf8_to_upper_cp(uint32_t cp)
{
    if (cp >= 0x0061U && cp <= 0x007AU) {
        return cp - 0x20U; /* ASCII a-z -> A-Z */
    }
    if (cp >= 0x0430U && cp <= 0x044FU) {
        return cp - 0x20U; /* Cyrillic а-я -> А-Я */
    }
    switch (cp) {
    case 0x0454U: return 0x0404U; /* є -> Є */
    case 0x0456U: return 0x0406U; /* і -> І */
    case 0x0457U: return 0x0407U; /* ї -> Ї */
    case 0x0491U: return 0x0490U; /* ґ -> Ґ */
    case 0x0451U: return 0x0401U; /* ё -> Ё */
    default:      return cp;
    }
}

void display_gfx_fill_round_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                                 int32_t r, uint8_t color)
{
    if (c == NULL || w <= 0 || h <= 0) {
        return;
    }
    if (r <= 0) {
        st7305_canvas_fill_rect(c, x, y, w, h, color);
        return;
    }
    int32_t max_r = (w < h ? w : h) / 2;
    if (r > max_r) {
        r = max_r;
    }

    int32_t r2 = r * r;
    for (int32_t py = 0; py < h; ++py) {
        for (int32_t px = 0; px < w; ++px) {
            int32_t dx = 0;
            int32_t dy = 0;
            bool in_corner = false;
            if (px < r && py < r) {
                dx = r - px;
                dy = r - py;
                in_corner = true;
            } else if (px >= (w - r) && py < r) {
                dx = px - (w - 1 - r);
                dy = r - py;
                in_corner = true;
            } else if (px < r && py >= (h - r)) {
                dx = r - px;
                dy = py - (h - 1 - r);
                in_corner = true;
            } else if (px >= (w - r) && py >= (h - r)) {
                dx = px - (w - 1 - r);
                dy = py - (h - 1 - r);
                in_corner = true;
            }
            if (!in_corner || (dx * dx + dy * dy) <= r2) {
                st7305_canvas_set_pixel(c, x + px, y + py, color);
            }
        }
    }
}

void display_gfx_draw_bitmap_1bpp(display_canvas_t *c, int32_t x, int32_t y,
                                  uint16_t w, uint16_t h, const uint8_t *bitmap, uint8_t color)
{
    if (c == NULL || bitmap == NULL || w == 0U || h == 0U) {
        return;
    }
    uint16_t bpr = (uint16_t)((w + 7U) / 8U);
    for (uint16_t ry = 0U; ry < h; ++ry) {
        const uint8_t *row = &bitmap[(size_t)ry * bpr];
        for (uint16_t rx = 0U; rx < w; ++rx) {
            if ((row[rx >> 3U] & (uint8_t)(0x80U >> (rx & 7U))) != 0U) {
                st7305_canvas_set_pixel(c, x + (int32_t)rx, y + (int32_t)ry, color);
            }
        }
    }
}

void display_gfx_draw_line(display_canvas_t *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color)
{
    int32_t dx = abs(x1 - x0);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -abs(y1 - y0);
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;

    for (;;) {
        st7305_canvas_set_pixel(c, x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void display_gfx_draw_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    st7305_canvas_fill_rect(c, x, y, w, 1, color);
    st7305_canvas_fill_rect(c, x, y + h - 1, w, 1, color);
    st7305_canvas_fill_rect(c, x, y, 1, h, color);
    st7305_canvas_fill_rect(c, x + w - 1, y, 1, h, color);
}

/* Crisp bold 36x56 clock digits (0-9, ':', '-') rendered with clean geometric bars */
static int32_t draw_clock_lg_char(display_canvas_t *c, int32_t x, int32_t y, uint32_t cp, uint8_t color)
{
    const int32_t w = 36;
    const int32_t h = 56;
    const int32_t t = 7; /* stroke thickness */
    const int32_t mid = (h - t) / 2;

    if (cp == ':') {
        if (c != NULL) {
            st7305_canvas_fill_rect(c, x + 4, y + 14, 7, 7, color);
            st7305_canvas_fill_rect(c, x + 4, y + 35, 7, 7, color);
        }
        return 16;
    }
    if (cp == '-') {
        if (c != NULL) {
            st7305_canvas_fill_rect(c, x + 4, y + mid, w - 8, t, color);
        }
        return w + 6;
    }
    if (cp < '0' || cp > '9') {
        return 16;
    }

    /* 7-segment bitmask: bit0=A(top), bit1=B(tr), bit2=C(br), bit3=D(bot), bit4=E(bl), bit5=F(tl), bit6=G(mid) */
    static const uint8_t seg_mask[10] = {
        0x3F, /* 0 */
        0x06, /* 1 */
        0x5B, /* 2 */
        0x4F, /* 3 */
        0x66, /* 4 */
        0x6D, /* 5 */
        0x7D, /* 6 */
        0x07, /* 7 */
        0x7F, /* 8 */
        0x6F, /* 9 */
    };

    uint8_t m = seg_mask[cp - '0'];
    if (c != NULL) {
        if (m & 0x01U) st7305_canvas_fill_rect(c, x + 2, y, w - 4, t, color);
        if (m & 0x02U) st7305_canvas_fill_rect(c, x + w - t, y + 2, t, mid + t - 3, color);
        if (m & 0x04U) st7305_canvas_fill_rect(c, x + w - t, y + mid + 1, t, h - mid - 3, color);
        if (m & 0x08U) st7305_canvas_fill_rect(c, x + 2, y + h - t, w - 4, t, color);
        if (m & 0x10U) st7305_canvas_fill_rect(c, x, y + mid + 1, t, h - mid - 3, color);
        if (m & 0x20U) st7305_canvas_fill_rect(c, x, y + 2, t, mid + t - 3, color);
        if (m & 0x40U) st7305_canvas_fill_rect(c, x + 2, y + mid, w - 4, t, color);
    }
    return w + 6;
}

#define SWISS_CLOCK_COLON_PAD_X  8
#define SWISS_CLOCK_COLON_ADV    (UI_CLOCK_COLON_SIZE + (SWISS_CLOCK_COLON_PAD_X * 2))

static const display_bitmap_glyph_t *swiss_lookup_glyph(const display_bitmap_font_t *sf, uint32_t cp)
{
    const display_bitmap_glyph_t *g = display_fonts_find_glyph(sf, cp);
    if (g != NULL) {
        return g;
    }
    uint32_t up = display_utf8_to_upper_cp(cp);
    if (up != cp) {
        g = display_fonts_find_glyph(sf, up);
        if (g != NULL) {
            return g;
        }
    }
    g = display_fonts_find_glyph(sf, (uint32_t)'-');
    if (g != NULL) {
        return g;
    }
    return display_fonts_find_glyph(sf, (uint32_t)' ');
}

static int32_t draw_swiss_clock_colon(display_canvas_t *c, int32_t x, int32_t y, uint8_t color)
{
    if (c != NULL) {
        int32_t total_h = (UI_CLOCK_COLON_SIZE * 2) + UI_CLOCK_COLON_GAP;
        int32_t top_y = y + (((int32_t)UI_CLOCK_FONT_H - total_h) / 2);
        int32_t bot_y = top_y + UI_CLOCK_COLON_SIZE + UI_CLOCK_COLON_GAP;
        int32_t sq_x = x + SWISS_CLOCK_COLON_PAD_X;
        display_gfx_fill_round_rect(c, sq_x, top_y, UI_CLOCK_COLON_SIZE, UI_CLOCK_COLON_SIZE,
                                    UI_CLOCK_COLON_RADIUS, color);
        display_gfx_fill_round_rect(c, sq_x, bot_y, UI_CLOCK_COLON_SIZE, UI_CLOCK_COLON_SIZE,
                                    UI_CLOCK_COLON_RADIUS, color);
    }
    return SWISS_CLOCK_COLON_ADV;
}

static int32_t glyph_advance(display_font_id_t font, uint32_t cp)
{
    if (font == DISPLAY_FONT_CLOCK_LG) {
        return draw_clock_lg_char(NULL, 0, 0, cp, DISPLAY_COLOR_BLACK);
    }
    const display_bitmap_font_t *sf = display_fonts_get_swiss_font(font);
    if (sf != NULL) {
        if (font == DISPLAY_FONT_SWISS_CLOCK && cp == (uint32_t)':') {
            return SWISS_CLOCK_COLON_ADV;
        }
        const display_bitmap_glyph_t *g = swiss_lookup_glyph(sf, cp);
        return (g != NULL) ? (int32_t)g->advance : 0;
    }
    return (font == DISPLAY_FONT_MEDIUM) ? 18 : 9;
}

static void draw_glyph_scaled(display_canvas_t *c, int32_t x, int32_t y, uint32_t cp, int32_t scale, uint8_t color)
{
    const uint8_t *rows = display_fonts_get_glyph_8x12(cp);
    for (uint32_t ry = 0U; ry < DISPLAY_GLYPH_H; ++ry) {
        uint8_t bits = rows[ry];
        if (bits == 0U) {
            continue;
        }
        for (uint32_t rx = 0U; rx < DISPLAY_GLYPH_W; ++rx) {
            if ((bits & (uint8_t)(0x80U >> rx)) != 0U) {
                if (scale == 1) {
                    st7305_canvas_set_pixel(c, x + (int32_t)rx, y + (int32_t)ry, color);
                } else {
                    st7305_canvas_fill_rect(c, x + (int32_t)rx * scale, y + (int32_t)ry * scale, scale, scale, color);
                }
            }
        }
    }
}

static int32_t draw_single_glyph(display_canvas_t *c, int32_t x, int32_t y,
                                 display_font_id_t font, uint32_t cp, uint8_t color)
{
    if (font == DISPLAY_FONT_CLOCK_LG) {
        return draw_clock_lg_char(c, x, y, cp, color);
    }
    const display_bitmap_font_t *sf = display_fonts_get_swiss_font(font);
    if (sf != NULL) {
        if (font == DISPLAY_FONT_SWISS_CLOCK && cp == (uint32_t)':') {
            return draw_swiss_clock_colon(c, x, y, color);
        }
        const display_bitmap_glyph_t *g = swiss_lookup_glyph(sf, cp);
        if (g == NULL) {
            return 0;
        }
        if (g->bitmap != NULL && g->width > 0U && g->height > 0U) {
            display_gfx_draw_bitmap_1bpp(c, x + (int32_t)g->x_offset, y + (int32_t)g->y_offset,
                                         g->width, g->height, g->bitmap, color);
        }
        return (int32_t)g->advance;
    }
    int32_t scale = (font == DISPLAY_FONT_MEDIUM) ? 2 : 1;
    draw_glyph_scaled(c, x, y, cp, scale, color);
    return (font == DISPLAY_FONT_MEDIUM) ? 18 : 9;
}

static int32_t measure_text_internal(display_font_id_t font, const char *utf8, bool to_upper)
{
    if (utf8 == NULL) {
        return 0;
    }
    int32_t width = 0;
    const char *p = utf8;
    while (*p != '\0') {
        uint32_t cp = 0U;
        size_t n = display_utf8_next(p, &cp);
        if (n == 0U) {
            break;
        }
        if (to_upper) {
            cp = display_utf8_to_upper_cp(cp);
        }
        width += glyph_advance(font, cp);
        p += n;
    }
    return width;
}

int32_t display_gfx_measure_text(display_font_id_t font, const char *utf8)
{
    return measure_text_internal(font, utf8, false);
}

void display_gfx_draw_text(display_canvas_t *c, int32_t x, int32_t y,
                           display_font_id_t font, const char *utf8, uint8_t color)
{
    if (c == NULL || utf8 == NULL) {
        return;
    }
    int32_t cx = x;
    const char *p = utf8;
    while (*p != '\0') {
        uint32_t cp = 0U;
        size_t n = display_utf8_next(p, &cp);
        if (n == 0U) {
            break;
        }
        cx += draw_single_glyph(c, cx, y, font, cp, color);
        p += n;
    }
}

static void draw_text_clipped_internal(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                       display_font_id_t font, const char *utf8, uint8_t color, bool to_upper)
{
    if (c == NULL || utf8 == NULL || max_w <= 0) {
        return;
    }

    int32_t total_w = measure_text_internal(font, utf8, to_upper);
    if (total_w <= max_w) {
        int32_t cx = x;
        const char *p = utf8;
        while (*p != '\0') {
            uint32_t cp = 0U;
            size_t n = display_utf8_next(p, &cp);
            if (n == 0U) {
                break;
            }
            if (to_upper) {
                cp = display_utf8_to_upper_cp(cp);
            }
            cx += draw_single_glyph(c, cx, y, font, cp, color);
            p += n;
        }
        return;
    }

    int32_t ell_w = glyph_advance(font, 0x2026U); /* '…' */
    int32_t limit = (max_w > ell_w) ? (max_w - ell_w) : 0;
    int32_t cx = x;
    const char *p = utf8;

    while (*p != '\0') {
        uint32_t cp = 0U;
        size_t n = display_utf8_next(p, &cp);
        if (n == 0U) {
            break;
        }
        if (to_upper) {
            cp = display_utf8_to_upper_cp(cp);
        }
        int32_t adv = glyph_advance(font, cp);
        if ((cx - x) + adv > limit) {
            break;
        }
        cx += draw_single_glyph(c, cx, y, font, cp, color);
        p += n;
    }

    if (font != DISPLAY_FONT_CLOCK_LG && font != DISPLAY_FONT_SWISS_CLOCK && max_w >= ell_w) {
        (void)draw_single_glyph(c, cx, y, font, 0x2026U, color);
    }
}

void display_gfx_draw_text_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                   display_font_id_t font, const char *utf8, uint8_t color)
{
    draw_text_clipped_internal(c, x, y, max_w, font, utf8, color, false);
}

void display_gfx_draw_text_upper_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                         display_font_id_t font, const char *utf8, uint8_t color)
{
    draw_text_clipped_internal(c, x, y, max_w, font, utf8, color, true);
}

void display_gfx_draw_wmo_icon(display_canvas_t *c, int32_t x, int32_t y,
                               uint8_t wmo_code, bool is_day, bool large_32px)
{
    if (c == NULL) {
        return;
    }
    const uint8_t *icon = display_fonts_get_wmo_icon_16x16(wmo_code, is_day);
    int32_t scale = large_32px ? 2 : 1;

    for (uint32_t ry = 0U; ry < DISPLAY_ICON16_H; ++ry) {
        uint16_t row_bits = (uint16_t)(((uint16_t)icon[ry * 2U] << 8U) | icon[ry * 2U + 1U]);
        if (row_bits == 0U) {
            continue;
        }
        for (uint32_t rx = 0U; rx < DISPLAY_ICON16_W; ++rx) {
            if ((row_bits & (uint16_t)(0x8000U >> rx)) != 0U) {
                if (scale == 1) {
                    st7305_canvas_set_pixel(c, x + (int32_t)rx, y + (int32_t)ry, DISPLAY_COLOR_BLACK);
                } else {
                    st7305_canvas_fill_rect(c, x + (int32_t)rx * 2, y + (int32_t)ry * 2, 2, 2, DISPLAY_COLOR_BLACK);
                }
            }
        }
    }
}
