#ifndef DISPLAY_FONTS_PRIV_H
#define DISPLAY_FONTS_PRIV_H

#include <stdbool.h>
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

/**
 * @brief Lookup 8x12 monochrome glyph bitmap (12 bytes, MSB-left) for a Unicode codepoint.
 *        Supports ASCII, full Ukrainian Cyrillic (А-Я, а-я, Є/є, І/і, Ї/ї, Ґ/ґ), and symbols.
 */
const uint8_t *display_fonts_get_glyph_8x12(uint32_t cp);

/**
 * @brief Map WMO weather code (0..99) + day/night flag to a 1-bit 16x16 icon bitmap (32 bytes).
 */
const uint8_t *display_fonts_get_wmo_icon_16x16(uint8_t wmo_code, bool is_day);

#endif /* DISPLAY_FONTS_PRIV_H */
