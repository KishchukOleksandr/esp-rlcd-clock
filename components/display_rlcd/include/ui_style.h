#ifndef UI_STYLE_H
#define UI_STYLE_H

/* Display resolution (Landscape 400x300) */
#define UI_SCREEN_W             400
#define UI_SCREEN_H             300

/* 1-bit palette (for ST7305 / ST7306) */
#define UI_COLOR_BG             0x00U  /* Light (reflective) */
#define UI_COLOR_FG             0x01U  /* Dark (active pixel) */

/* Base margins and strokes */
#define UI_MARGIN_X             16
#define UI_CONTENT_PAD_X        24
#define UI_STROKE_W             2

/* 1. Inverted status bar */
#define UI_STATUS_BAR_Y         0
#define UI_STATUS_BAR_H         24
#define UI_STATUS_CITY_X        14
#define UI_STATUS_CITY_Y        4
#define UI_STATUS_WIFI_X        368
#define UI_STATUS_WIFI_Y        5
#define UI_STATUS_WIFI_W        18
#define UI_STATUS_WIFI_H        14

/* 2. Date row and divider */
#define UI_DATE_ROW_Y           24
#define UI_DATE_ROW_H           32
#define UI_DATE_TEXT_Y          31
#define UI_DIVIDER_Y            56
#define UI_DIVIDER_X1           UI_MARGIN_X
#define UI_DIVIDER_X2           (UI_SCREEN_W - UI_MARGIN_X)

/* 3. Main hero clock zone */
#define UI_CLOCK_ZONE_Y         58
#define UI_CLOCK_ZONE_H         158
#define UI_CLOCK_CENTER_X       (UI_SCREEN_W / 2)
#define UI_CLOCK_CENTER_Y       137
#define UI_CLOCK_FONT_H         112
#define UI_CLOCK_COLON_SIZE     14
#define UI_CLOCK_COLON_RADIUS   2
#define UI_CLOCK_COLON_GAP      24

/* 4. Bottom indoor sensor zone */
#define UI_SENSOR_ZONE_Y        216
#define UI_SENSOR_ZONE_H        84
#define UI_SENSOR_BASELINE_Y    276
#define UI_SENSOR_FONT_H        46
#define UI_SENSOR_ICON_GAP      10

/* Left block (Temperature) */
#define UI_TEMP_ICON_X          24
#define UI_TEMP_TEXT_X          56

/* Right block (Humidity) */
#define UI_HUM_ICON_RIGHT_X     376
#define UI_HUM_TEXT_RIGHT_X     340

#endif /* UI_STYLE_H */
