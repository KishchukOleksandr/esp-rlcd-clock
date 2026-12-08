#include "display_rlcd.h"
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
