#include "display_rlcd.h"
#include "display_fonts_priv.h"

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

static int32_t glyph_advance(display_font_id_t font, uint32_t cp)
{
    if (font == DISPLAY_FONT_CLOCK_LG) {
        return draw_clock_lg_char(NULL, 0, 0, cp, DISPLAY_COLOR_BLACK);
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

int32_t display_gfx_measure_text(display_font_id_t font, const char *utf8)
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
        width += glyph_advance(font, cp);
        p += n;
    }
    return width;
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
        if (font == DISPLAY_FONT_CLOCK_LG) {
            cx += draw_clock_lg_char(c, cx, y, cp, color);
        } else {
            int32_t scale = (font == DISPLAY_FONT_MEDIUM) ? 2 : 1;
            draw_glyph_scaled(c, cx, y, cp, scale, color);
            cx += glyph_advance(font, cp);
        }
        p += n;
    }
}

void display_gfx_draw_text_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                   display_font_id_t font, const char *utf8, uint8_t color)
{
    if (c == NULL || utf8 == NULL || max_w <= 0) {
        return;
    }

    int32_t total_w = display_gfx_measure_text(font, utf8);
    if (total_w <= max_w) {
        display_gfx_draw_text(c, x, y, font, utf8, color);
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
        int32_t adv = glyph_advance(font, cp);
        if ((cx - x) + adv > limit) {
            break;
        }
        if (font == DISPLAY_FONT_CLOCK_LG) {
            cx += draw_clock_lg_char(c, cx, y, cp, color);
        } else {
            int32_t scale = (font == DISPLAY_FONT_MEDIUM) ? 2 : 1;
            draw_glyph_scaled(c, cx, y, cp, scale, color);
            cx += adv;
        }
        p += n;
    }

    if (font != DISPLAY_FONT_CLOCK_LG && max_w >= ell_w) {
        int32_t scale = (font == DISPLAY_FONT_MEDIUM) ? 2 : 1;
        draw_glyph_scaled(c, cx, y, 0x2026U, scale, color);
    }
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
