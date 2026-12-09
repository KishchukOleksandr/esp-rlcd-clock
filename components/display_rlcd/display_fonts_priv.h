#ifndef DISPLAY_FONTS_PRIV_H
#define DISPLAY_FONTS_PRIV_H

#include "display_rlcd.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DISPLAY_GLYPH_W     8U
#define DISPLAY_GLYPH_H     12U

#define DISPLAY_ICON16_W    16U
#define DISPLAY_ICON16_H    16U

typedef enum {
    DISPLAY_WMO_ICON_SUN = 0,
    DISPLAY_WMO_ICON_MOON,
    DISPLAY_WMO_ICON_PARTLY_CLOUDY,
    DISPLAY_WMO_ICON_CLOUDY,
    DISPLAY_WMO_ICON_FOG,
    DISPLAY_WMO_ICON_RAIN,
    DISPLAY_WMO_ICON_SNOW,
    DISPLAY_WMO_ICON_STORM,
    DISPLAY_WMO_ICON_COUNT
} display_wmo_icon_id_t;

typedef enum {
    DISPLAY_SWISS_ICON_WIFI_OK = 0,
    DISPLAY_SWISS_ICON_WIFI_OFF,
    DISPLAY_SWISS_ICON_THERMOMETER,
    DISPLAY_SWISS_ICON_DROPLET,
    DISPLAY_SWISS_ICON_COUNT
} display_swiss_icon_id_t;

typedef struct {
    uint32_t cp;
    uint8_t width;
    uint8_t height;
    uint8_t advance;
    int8_t x_offset;
    int8_t y_offset;
    const uint8_t *bitmap;
} display_bitmap_glyph_t;

typedef struct {
    uint16_t line_height;
    uint16_t glyph_count;
    const display_bitmap_glyph_t *glyphs;
} display_bitmap_font_t;

typedef struct {
    uint8_t width;
    uint8_t height;
    const uint8_t *bitmap;
} display_icon_1bpp_t;

/**
 * @brief Lookup 8x12 monochrome glyph bitmap (12 bytes, MSB-left) for a Unicode codepoint.
 *        Supports ASCII, full Ukrainian Cyrillic (А-Я, а-я, Є/є, І/і, Ї/ї, Ґ/ґ), and symbols.
 */
const uint8_t *display_fonts_get_glyph_8x12(uint32_t cp);

/**
 * @brief Map WMO weather code (0..99) + day/night flag to a 1-bit 16x16 icon bitmap (32 bytes).
 */
const uint8_t *display_fonts_get_wmo_icon_16x16(uint8_t wmo_code, bool is_day);

/**
 * @brief Lookup Flash-only 1-bit Swiss RLCD bitmap font descriptor.
 */
const display_bitmap_font_t *display_fonts_get_swiss_font(display_font_id_t font_id);

/**
 * @brief Binary-search a Unicode codepoint in a Swiss RLCD bitmap font.
 */
const display_bitmap_glyph_t *display_fonts_find_glyph(const display_bitmap_font_t *font, uint32_t cp);

/**
 * @brief Lookup Flash-only 1-bit Swiss RLCD icon bitmap.
 */
const display_icon_1bpp_t *display_fonts_get_swiss_icon(display_swiss_icon_id_t icon_id);

#endif /* DISPLAY_FONTS_PRIV_H */
