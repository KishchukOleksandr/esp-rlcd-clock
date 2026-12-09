#include "display_rlcd.h"
#include "ui_style.h"
#include "unity.h"

#include <string.h>

static uint8_t s_test_fb[DISPLAY_FB_SIZE];

TEST_CASE("display: ST7305 2x4 pixel packing maps 4 corners and clips out-of-bounds", "[display]")
{
    display_canvas_t c;
    st7305_canvas_init(&c, s_test_fb, sizeof(s_test_fb));
    st7305_canvas_clear(&c, 0x00U);

    TEST_ASSERT_EQUAL_UINT16(400U, c.width);
    TEST_ASSERT_EQUAL_UINT16(300U, c.height);
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 0, 0));

    /* Set all 4 corners of 400x300 landscape */
    st7305_canvas_set_pixel(&c, 0, 0, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 399, 0, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 0, 299, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 399, 299, DISPLAY_COLOR_BLACK);

    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 0, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 399, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 0, 299));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 399, 299));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 1, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 398, 299));

    /* Out-of-bounds pixels must be clipped safely without corrupting valid pixels */
    st7305_canvas_set_pixel(&c, -1, 0, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 400, 0, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 0, -5, DISPLAY_COLOR_BLACK);
    st7305_canvas_set_pixel(&c, 0, 300, DISPLAY_COLOR_BLACK);
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, -1, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 400, 300));
}

TEST_CASE("display: UTF-8 decoder handles Ukrainian Cyrillic and degree symbol", "[display]")
{
    uint32_t cp = 0U;
    /* "ЄІЇҐ°" */
    const char *s = "\xD0\x84\xD0\x86\xD0\x87\xD2\x90\xC2\xB0";
    size_t n = display_utf8_next(s, &cp);
    TEST_ASSERT_EQUAL_UINT32(2U, n);
    TEST_ASSERT_EQUAL_HEX32(0x0404U, cp); /* Є */
    s += n;

    n = display_utf8_next(s, &cp);
    TEST_ASSERT_EQUAL_HEX32(0x0406U, cp); /* І */
    s += n;

    n = display_utf8_next(s, &cp);
    TEST_ASSERT_EQUAL_HEX32(0x0407U, cp); /* Ї */
    s += n;

    n = display_utf8_next(s, &cp);
    TEST_ASSERT_EQUAL_HEX32(0x0490U, cp); /* Ґ */
    s += n;

    n = display_utf8_next(s, &cp);
    TEST_ASSERT_EQUAL_HEX32(0x00B0U, cp); /* ° */

    /* Clipped long Ukrainian city name must stay within canvas bounds */
    display_canvas_t c;
    st7305_canvas_init(&c, s_test_fb, sizeof(s_test_fb));
    st7305_canvas_clear(&c, 0x00U);
    display_gfx_draw_text_clipped(&c, 10, 10, 60, DISPLAY_FONT_SMALL,
                                  "Івано-Франківськ дуже довга назва", DISPLAY_COLOR_BLACK);
    /* Pixels far to the right of max_w must remain white */
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 90, 15));
}

TEST_CASE("display: dirty signature ignores seconds on Main screen and detects real changes", "[display]")
{
    display_view_data_t d;
    memset(&d, 0, sizeof(d));
    d.time_synced = true;
    d.year = 2026;
    d.month = 12;
    d.day = 8;
    d.hour = 10;
    d.minute = 15;
    d.second = 0;
    d.sensor_valid = true;
    d.indoor_temp_x10 = 234;
    d.indoor_rh_x10 = 486;

    uint32_t sig1 = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);

    /* Seconds-only tick must NOT dirty Main screen */
    d.second = 42;
    d.uptime_sec = 9999;
    d.free_heap_bytes = 123456;
    uint32_t sig2 = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_EQUAL_HEX32(sig1, sig2);

    /* Minute change MUST alter signature */
    d.minute = 16;
    uint32_t sig3 = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_NOT_EQUAL(sig1, sig3);

    /* Indoor temperature change MUST alter signature */
    d.indoor_temp_x10 = 235;
    uint32_t sig4 = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_NOT_EQUAL(sig3, sig4);
}

TEST_CASE("display: FT3269 coordinate mapping, gesture debounce, long press, and wake", "[display]")
{
    uint16_t lx = 0U;
    uint16_t ly = 0U;

    /* 4 corners of landscape 400x300 */
    ft3269_core_map_landscape(0U, 0U, &lx, &ly);
    TEST_ASSERT_EQUAL_UINT16(0U, lx);
    TEST_ASSERT_EQUAL_UINT16(299U, ly);

    ft3269_core_map_landscape(299U, 399U, &lx, &ly);
    TEST_ASSERT_EQUAL_UINT16(399U, lx);
    TEST_ASSERT_EQUAL_UINT16(0U, ly);

    /* Out-of-range raw coordinates clamp cleanly */
    ft3269_core_map_landscape(500U, 999U, &lx, &ly);
    TEST_ASSERT_EQUAL_UINT16(399U, lx);
    TEST_ASSERT_EQUAL_UINT16(0U, ly);

    /* Gesture FSM: short bounce (<40ms) ignored */
    ft3269_gesture_fsm_t fsm;
    ft3269_core_gesture_reset(&fsm);
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 100, 100, 1000, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 100, 100, 1020, false));
    TEST_ASSERT_EQUAL(FT3269_GFSM_IDLE, fsm.state);

    /* Valid short tap: held 120ms, released 80ms */
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 120, 140, 2000, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 120, 140, 2060, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 120, 140, 2120, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_SHORT_TAP, ft3269_core_gesture_step(&fsm, false, 120, 140, 2200, false));
    /* Wait cooldown */
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 0, 0, 2500, false));

    /* Single-shot long press >= 1500ms: fires ONCE and never repeats while held or on release */
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 200, 150, 3000, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 200, 150, 3050, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_LONG_PRESS, ft3269_core_gesture_step(&fsm, true, 200, 150, 4500, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 200, 150, 5000, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 200, 150, 5100, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 200, 150, 5200, false));

    /* First touch while display is sleeping emits WAKE and absorbs release */
    ft3269_core_gesture_reset(&fsm);
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, true, 50, 50, 6000, true));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_WAKE, ft3269_core_gesture_step(&fsm, true, 50, 50, 6050, true));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 50, 50, 6100, false));
    TEST_ASSERT_EQUAL(FT3269_GESTURE_NONE, ft3269_core_gesture_step(&fsm, false, 50, 50, 6200, false));

    /* 3-screen cycle */
    TEST_ASSERT_EQUAL(DISPLAY_SCREEN_FORECAST, display_ui_next_screen(DISPLAY_SCREEN_MAIN));
    TEST_ASSERT_EQUAL(DISPLAY_SCREEN_SYSTEM, display_ui_next_screen(DISPLAY_SCREEN_FORECAST));
    TEST_ASSERT_EQUAL(DISPLAY_SCREEN_MAIN, display_ui_next_screen(DISPLAY_SCREEN_SYSTEM));
}

TEST_CASE("display: built-in test patterns and Main/Forecast/System rendering", "[display]")
{
    display_canvas_t c;
    st7305_canvas_init(&c, s_test_fb, sizeof(s_test_fb));

    display_view_data_t d;
    memset(&d, 0, sizeof(d));
    d.touch_test_has_point = true;
    d.touch_test_x = 200;
    d.touch_test_y = 150;

    /* WHITE test pattern */
    display_ui_render(&c, DISPLAY_SCREEN_TEST, DISPLAY_TEST_WHITE, &d);
    TEST_ASSERT_EQUAL_HEX8(0x00U, s_test_fb[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, s_test_fb[DISPLAY_FB_SIZE - 1U]);

    /* BLACK test pattern */
    display_ui_render(&c, DISPLAY_SCREEN_TEST, DISPLAY_TEST_BLACK, &d);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, s_test_fb[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, s_test_fb[DISPLAY_FB_SIZE - 1U]);

    /* BORDER test pattern: all 4 outer corners must be BLACK */
    display_ui_render(&c, DISPLAY_SCREEN_TEST, DISPLAY_TEST_BORDER, &d);
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 0, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 399, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 0, 299));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 399, 299));

    /* TOUCH crosshair test pattern */
    display_ui_render(&c, DISPLAY_SCREEN_TEST, DISPLAY_TEST_TOUCH, &d);
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 200, 150));

    /* Main / Forecast / System screens render without crashing even with empty/missing data */
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    display_ui_render(&c, DISPLAY_SCREEN_FORECAST, DISPLAY_TEST_NONE, &d);
    display_ui_render(&c, DISPLAY_SCREEN_SYSTEM, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_TRUE(c.dirty);
}

TEST_CASE("display: FT3269 health FSM handles NOT_FOUND, 3-error threshold, and recovery", "[display]")
{
    display_status_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));

    TEST_ASSERT_FALSE(ft3269_core_validate_chip_id(0x00U));
    TEST_ASSERT_FALSE(ft3269_core_validate_chip_id(0xFFU));
    TEST_ASSERT_TRUE(ft3269_core_validate_chip_id(0x69U));

    ft3269_core_health_on_not_found(&snap);
    TEST_ASSERT_EQUAL(FT3269_STATE_NOT_FOUND, snap.touch_state);
    TEST_ASSERT_EQUAL_UINT32(1U, snap.touch_err_count);

    ft3269_core_health_on_success(&snap, 0x69U);
    TEST_ASSERT_EQUAL(FT3269_STATE_OK, snap.touch_state);
    TEST_ASSERT_EQUAL_HEX8(0x69U, snap.touch_chip_id);
    TEST_ASSERT_EQUAL_UINT32(0U, snap.touch_consecutive_errors);

    /* 1st and 2nd transient errors stay OK */
    ft3269_core_health_on_error(&snap);
    TEST_ASSERT_EQUAL(FT3269_STATE_OK, snap.touch_state);
    ft3269_core_health_on_error(&snap);
    TEST_ASSERT_EQUAL(FT3269_STATE_OK, snap.touch_state);

    /* 3rd consecutive error transitions to COMM_ERROR */
    ft3269_core_health_on_error(&snap);
    TEST_ASSERT_EQUAL(FT3269_STATE_COMM_ERROR, snap.touch_state);
    TEST_ASSERT_EQUAL_UINT32(3U, snap.touch_consecutive_errors);

    /* Recovery restores OK */
    ft3269_core_health_on_success(&snap, 0x69U);
    TEST_ASSERT_EQUAL(FT3269_STATE_OK, snap.touch_state);
    TEST_ASSERT_EQUAL_UINT32(0U, snap.touch_consecutive_errors);
}

static uint32_t count_pixels_in_rect(const display_canvas_t *c,
                                     int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color)
{
    uint32_t cnt = 0U;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            if (st7305_canvas_get_pixel(c, x, y) == color) {
                ++cnt;
            }
        }
    }
    return cnt;
}

static void init_nominal_swiss_view(display_view_data_t *d)
{
    memset(d, 0, sizeof(*d));
    d->time_synced = true;
    d->year = 2026U;
    d->month = 12U;
    d->day = 9U;
    d->weekday = 3U; /* СЕРЕДА */
    d->hour = 9U;
    d->minute = 14U;
    d->second = 0U;
    d->sensor_valid = true;
    d->indoor_temp_x10 = 225; /* 22.5° */
    d->indoor_rh_x10 = 480U;  /* 48% */
    d->location_configured = true;
    snprintf(d->location_name, sizeof(d->location_name), "Вінниця");
    d->wifi_state = WIFI_FSM_CONNECTED_STA;
    d->sta_connected = true;
    d->internet_available = true;
}

TEST_CASE("display: Swiss RLCD home screen 5-zone geometry, colon, uppercase, and >=75% light area", "[display]")
{
    display_canvas_t c;
    st7305_canvas_init(&c, s_test_fb, sizeof(s_test_fb));

    /* UTF-8 uppercase helper */
    TEST_ASSERT_EQUAL_HEX32(0x005AU, display_utf8_to_upper_cp(0x007AU)); /* z -> Z */
    TEST_ASSERT_EQUAL_HEX32(0x0410U, display_utf8_to_upper_cp(0x0430U)); /* а -> А */
    TEST_ASSERT_EQUAL_HEX32(0x0404U, display_utf8_to_upper_cp(0x0454U)); /* є -> Є */
    TEST_ASSERT_EQUAL_HEX32(0x0406U, display_utf8_to_upper_cp(0x0456U)); /* і -> І */
    TEST_ASSERT_EQUAL_HEX32(0x0407U, display_utf8_to_upper_cp(0x0457U)); /* ї -> Ї */
    TEST_ASSERT_EQUAL_HEX32(0x0490U, display_utf8_to_upper_cp(0x0491U)); /* ґ -> Ґ */

    display_view_data_t d;
    init_nominal_swiss_view(&d);
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);

    /* 1. Inverted status bar (0, 0, 400x24) */
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 0, 0));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, 399, 23));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 0, 24));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, 399, 24));
    /* Status bar must contain white text & Wi-Fi icon pixels */
    TEST_ASSERT_GREATER_THAN_UINT32(20U, count_pixels_in_rect(&c, UI_STATUS_WIFI_X, UI_STATUS_WIFI_Y,
                                                              UI_STATUS_WIFI_X + UI_STATUS_WIFI_W - 1,
                                                              UI_STATUS_WIFI_Y + UI_STATUS_WIFI_H - 1,
                                                              DISPLAY_COLOR_WHITE));

    /* 2. Date row has dark text on light background on left and right */
    TEST_ASSERT_GREATER_THAN_UINT32(20U, count_pixels_in_rect(&c, UI_CONTENT_PAD_X, UI_DATE_ROW_Y,
                                                              140, UI_DIVIDER_Y - 1, DISPLAY_COLOR_BLACK));
    TEST_ASSERT_GREATER_THAN_UINT32(40U, count_pixels_in_rect(&c, 220, UI_DATE_ROW_Y,
                                                              UI_HUM_ICON_RIGHT_X, UI_DIVIDER_Y - 1, DISPLAY_COLOR_BLACK));

    /* 3. Single 2px divider line at y=56..57 with 16px clean margins */
    for (int32_t x = 0; x < UI_SCREEN_W; ++x) {
        uint8_t expected = (x >= UI_DIVIDER_X1 && x < UI_DIVIDER_X2) ? DISPLAY_COLOR_BLACK : DISPLAY_COLOR_WHITE;
        TEST_ASSERT_EQUAL(expected, st7305_canvas_get_pixel(&c, x, UI_DIVIDER_Y));
        TEST_ASSERT_EQUAL(expected, st7305_canvas_get_pixel(&c, x, UI_DIVIDER_Y + 1));
    }

    /* 4. Hero clock zone (112px centered) & static rounded-square colon (14x14, gap=24) */
    int32_t clock_y = UI_CLOCK_CENTER_Y - (UI_CLOCK_FONT_H / 2);
    int32_t colon_top_y = clock_y + ((UI_CLOCK_FONT_H - ((UI_CLOCK_COLON_SIZE * 2) + UI_CLOCK_COLON_GAP)) / 2);
    int32_t colon_bot_y = colon_top_y + UI_CLOCK_COLON_SIZE + UI_CLOCK_COLON_GAP;
    /* Rounded corners of 14x14 colon squares are cut, centers are black, 24px gap between is white */
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, UI_CLOCK_CENTER_X, colon_top_y + 7));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_WHITE, st7305_canvas_get_pixel(&c, UI_CLOCK_CENTER_X, colon_top_y + UI_CLOCK_COLON_SIZE + 12));
    TEST_ASSERT_EQUAL(DISPLAY_COLOR_BLACK, st7305_canvas_get_pixel(&c, UI_CLOCK_CENTER_X, colon_bot_y + 7));

    /* 5. Bottom sensor zone has thermometer + 22.5° on left and 48% + droplet on right */
    TEST_ASSERT_GREATER_THAN_UINT32(80U, count_pixels_in_rect(&c, UI_TEMP_ICON_X, UI_SENSOR_ZONE_Y,
                                                              UI_TEMP_ICON_X + 21, 299, DISPLAY_COLOR_BLACK));
    TEST_ASSERT_GREATER_THAN_UINT32(200U, count_pixels_in_rect(&c, UI_TEMP_TEXT_X, UI_SENSOR_ZONE_Y,
                                                               190, 299, DISPLAY_COLOR_BLACK));
    TEST_ASSERT_GREATER_THAN_UINT32(80U, count_pixels_in_rect(&c, UI_HUM_ICON_RIGHT_X - 28, UI_SENSOR_ZONE_Y,
                                                              UI_HUM_ICON_RIGHT_X, 299, DISPLAY_COLOR_BLACK));

    /* SC-002: >=75% of 400x300 (120000 px) must remain light (white) */
    uint32_t white_px = count_pixels_in_rect(&c, 0, 0, UI_SCREEN_W - 1, UI_SCREEN_H - 1, DISPLAY_COLOR_WHITE);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(90000U, white_px);
}

TEST_CASE("display: Swiss RLCD home screen fallback states, Wi-Fi off, SoftAP, and edge bounds", "[display]")
{
    display_canvas_t c;
    st7305_canvas_init(&c, s_test_fb, sizeof(s_test_fb));

    display_view_data_t d;
    init_nominal_swiss_view(&d);
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);

    /* Capture Wi-Fi OK icon signature inside status bar */
    uint8_t wifi_ok_buf[DISPLAY_FB_SIZE];
    memcpy(wifi_ok_buf, s_test_fb, sizeof(wifi_ok_buf));

    /* Disconnected Wi-Fi + SoftAP + unconfigured location */
    d.sta_connected = false;
    d.wifi_state = WIFI_FSM_AP_PROVISIONING_MODE;
    d.location_configured = false;
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);

    /* Wi-Fi icon area must differ from connected state (crossed-out icon) */
    display_canvas_t c_ok;
    st7305_canvas_init(&c_ok, wifi_ok_buf, sizeof(wifi_ok_buf));
    uint32_t diff_cnt = 0U;
    for (int32_t y = UI_STATUS_WIFI_Y; y < UI_STATUS_WIFI_Y + UI_STATUS_WIFI_H; ++y) {
        for (int32_t x = UI_STATUS_WIFI_X; x < UI_STATUS_WIFI_X + UI_STATUS_WIFI_W; ++x) {
            if (st7305_canvas_get_pixel(&c, x, y) != st7305_canvas_get_pixel(&c_ok, x, y)) {
                ++diff_cnt;
            }
        }
    }
    TEST_ASSERT_GREATER_THAN_UINT32(5U, diff_cnt);

    /* Very long Ukrainian city name must clip cleanly before Wi-Fi icon */
    d.wifi_state = WIFI_FSM_CONNECTED_STA;
    d.sta_connected = true;
    d.location_configured = true;
    snprintf(d.location_name, sizeof(d.location_name), "Кам'янець-Подільський, Хмельницька");
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    /* Gap columns 361..367 inside status bar must stay solid black (no text bleed into Wi-Fi icon) */
    TEST_ASSERT_EQUAL_UINT32(0U, count_pixels_in_rect(&c, 361, 0, 367, UI_STATUS_BAR_H - 1, DISPLAY_COLOR_WHITE));

    /* Unsynced time & missing sensor (--:--, --.-°, --%) */
    d.time_synced = false;
    d.sensor_valid = false;
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    /* Divider intact and dashes visible in clock center line */
    TEST_ASSERT_GREATER_THAN_UINT32(50U, count_pixels_in_rect(&c, 40, UI_CLOCK_CENTER_Y - 12,
                                                              360, UI_CLOCK_CENTER_Y + 12, DISPLAY_COLOR_BLACK));
    /* Thermometer and droplet outline icons remain visible even when sensor is invalid */
    TEST_ASSERT_GREATER_THAN_UINT32(80U, count_pixels_in_rect(&c, UI_TEMP_ICON_X, UI_SENSOR_ZONE_Y,
                                                              UI_TEMP_ICON_X + 21, 299, DISPLAY_COLOR_BLACK));
    TEST_ASSERT_GREATER_THAN_UINT32(80U, count_pixels_in_rect(&c, UI_HUM_ICON_RIGHT_X - 28, UI_SENSOR_ZONE_Y,
                                                              UI_HUM_ICON_RIGHT_X, 299, DISPLAY_COLOR_BLACK));

    /* Worst-case boundary values: -10.5° and 100% plus longest weekday/month ("ПОНЕДІЛОК", "28 ЛИСТОПАДА 2026") */
    d.time_synced = true;
    d.weekday = 1U;
    d.day = 28U;
    d.month = 11U;
    d.year = 2026U;
    d.sensor_valid = true;
    d.indoor_temp_x10 = -105;
    d.indoor_rh_x10 = 1000U;
    display_ui_render(&c, DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    /* Clean separation gap between left temp (-10.5°) and right humidity (100%) in x=204..211 */
    TEST_ASSERT_EQUAL_UINT32(0U, count_pixels_in_rect(&c, 204, UI_SENSOR_ZONE_Y, 211, 299, DISPLAY_COLOR_BLACK));
    /* Clean separation gap between weekday ("ПОНЕДІЛОК") and date ("28 ЛИСТОПАДА 2026") in x=144..165 */
    TEST_ASSERT_EQUAL_UINT32(0U, count_pixels_in_rect(&c, 144, UI_DATE_ROW_Y, 165, UI_DIVIDER_Y - 1, DISPLAY_COLOR_BLACK));
}

TEST_CASE("display: Swiss RLCD home signature ignores outdoor weather and tenths RH jitter", "[display]")
{
    display_view_data_t d;
    init_nominal_swiss_view(&d);
    d.indoor_rh_x10 = 482U; /* rounds to 48% */

    uint32_t sig_base = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);

    /* Outdoor weather updates and tenths-only RH jitter (482 -> 484, still 48%) must NOT dirty Home screen */
    d.weather_has_data = true;
    d.weather_validity = WEATHER_VALIDITY_VALID;
    d.weather_syncing = true;
    d.has_current = true;
    d.current.temp_x10 = -35;
    d.strip_count = 4U;
    d.indoor_rh_x10 = 484U;
    d.internet_available = false;
    d.sensor_low_voltage = true;
    TEST_ASSERT_EQUAL_HEX32(sig_base, display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d));

    /* Rounded RH change (484 -> 486 = 49%) MUST dirty Home screen */
    d.indoor_rh_x10 = 486U;
    uint32_t sig_rh = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_NOT_EQUAL(sig_base, sig_rh);

    /* Wi-Fi connection change MUST dirty Home screen */
    d.sta_connected = false;
    uint32_t sig_wifi = display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d);
    TEST_ASSERT_NOT_EQUAL(sig_rh, sig_wifi);

    /* Location name change MUST dirty Home screen */
    snprintf(d.location_name, sizeof(d.location_name), "Київ");
    TEST_ASSERT_NOT_EQUAL(sig_wifi, display_ui_compute_signature(DISPLAY_SCREEN_MAIN, DISPLAY_TEST_NONE, &d));
}
