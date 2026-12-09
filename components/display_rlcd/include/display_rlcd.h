#ifndef DISPLAY_RLCD_H
#define DISPLAY_RLCD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config_store.h"
#include "esp_err.h"
#include "hdc1080.h"
#include "weather_time.h"
#include "wifi_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed landscape 400x300 geometry for Osptek YDP420HT004-V3 (ST7305, FR-004) */
#define DISPLAY_WIDTH                   400U
#define DISPLAY_HEIGHT                  300U
#define DISPLAY_DATA_WIDTH              (DISPLAY_WIDTH / 2U)    /* 200 */
#define DISPLAY_DATA_HEIGHT             (DISPLAY_HEIGHT / 4U)   /* 75 */
#define DISPLAY_FB_SIZE                 (DISPLAY_DATA_WIDTH * DISPLAY_DATA_HEIGHT) /* 15000 bytes */

#define DISPLAY_COLOR_WHITE             0U
#define DISPLAY_COLOR_BLACK             1U

/* FT3269 capacitive touch controller constants */
#define FT3269_I2C_ADDR                 0x38U
#define FT3269_ERROR_THRESHOLD          3U
#define FT3269_DEBOUNCE_DOWN_MS         40LL
#define FT3269_DEBOUNCE_UP_MS           60LL
#define FT3269_COOLDOWN_MS              200LL
#define FT3269_LONG_PRESS_MS            1500LL

/* Forecast display limits */
#define DISPLAY_STRIP_SLOTS             4U   /* +3h, +6h, +9h, +12h on Main screen */
#define DISPLAY_HOURLY_SLOTS            8U   /* 24h in 3h steps on Forecast screen */
#define DISPLAY_DAILY_SLOTS             3U   /* Today, Tomorrow, Day+2 on Forecast screen */

/**
 * @brief Operational lifecycle state of the ST7305 display subsystem.
 */
typedef enum {
    DISPLAY_STATE_UNINITIALIZED = 0,
    DISPLAY_STATE_READY,
    DISPLAY_STATE_TEST,
    DISPLAY_STATE_SLEEP,
    DISPLAY_STATE_ERROR,
} display_state_t;

/**
 * @brief ST7305 power/refresh mode.
 */
typedef enum {
    DISPLAY_POWER_LPM = 0,
    DISPLAY_POWER_HPM,
    DISPLAY_POWER_SLEEP,
} display_power_mode_t;

/**
 * @brief Active UI screen mode.
 */
typedef enum {
    DISPLAY_SCREEN_MAIN = 0,
    DISPLAY_SCREEN_FORECAST,
    DISPLAY_SCREEN_SYSTEM,
    DISPLAY_SCREEN_TEST,
} display_screen_t;

/**
 * @brief Built-in visual and touch verification patterns (FR-010).
 */
typedef enum {
    DISPLAY_TEST_NONE = 0,
    DISPLAY_TEST_WHITE,
    DISPLAY_TEST_BLACK,
    DISPLAY_TEST_BORDER,
    DISPLAY_TEST_CHECKER,
    DISPLAY_TEST_TEXT,
    DISPLAY_TEST_TOUCH,
    DISPLAY_TEST_COUNT
} display_test_pattern_t;

/**
 * @brief Operational health state of the FT3269 touch controller.
 */
typedef enum {
    FT3269_STATE_UNINITIALIZED = 0,
    FT3269_STATE_NOT_FOUND,
    FT3269_STATE_OK,
    FT3269_STATE_COMM_ERROR,
} ft3269_state_t;

/**
 * @brief Recognized touch gestures from ft3269_core.
 */
typedef enum {
    FT3269_GESTURE_NONE = 0,
    FT3269_GESTURE_SHORT_TAP,
    FT3269_GESTURE_LONG_PRESS,
    FT3269_GESTURE_WAKE,
} ft3269_gesture_t;

/**
 * @brief Embedded monochrome font identifiers.
 */
typedef enum {
    DISPLAY_FONT_SMALL = 0,   /* 8x14 Cyrillic + Latin + symbols */
    DISPLAY_FONT_MEDIUM,      /* 12x20 Cyrillic + Latin + symbols (scaled/crisp) */
    DISPLAY_FONT_CLOCK_LG,    /* Large high-contrast clock digits 0-9, :, - */
    DISPLAY_FONT_SWISS_STATUS,/* 14-16 px Swiss RLCD status bar font (UPPERCASE) */
    DISPLAY_FONT_SWISS_DATE,  /* 16-18 px Swiss RLCD date row font (UPPERCASE) */
    DISPLAY_FONT_SWISS_SENSOR,/* 46-48 px Swiss RLCD indoor sensor digits */
    DISPLAY_FONT_SWISS_CLOCK, /* 108-116 px Swiss RLCD monolithic clock digits */
} display_font_id_t;

/**
 * @brief Logical 400x300 1-bit monochrome canvas backed by packed ST7305 buffer.
 */
typedef struct {
    uint8_t *buf;
    size_t buf_size;
    uint16_t width;
    uint16_t height;
    bool dirty;
} display_canvas_t;

/**
 * @brief Compact forecast slot for Main strip (+3/+6/+9/+12h) and Forecast hourly list.
 */
typedef struct {
    uint8_t hour_local;
    int16_t temp_x10;
    uint8_t precip_prob_pct;
    uint8_t weather_code;
    uint8_t is_day;
} display_forecast_slot_t;

/**
 * @brief Daily summary for 3-day Forecast screen (Screen 2).
 */
typedef struct {
    uint8_t day;
    uint8_t month;
    uint8_t weekday;           /* 0=Sun..6=Sat */
    int16_t temp_min_x10;
    int16_t temp_max_x10;
    uint8_t max_precip_prob_pct;
    uint16_t precip_sum_x10;
    uint8_t dominant_wmo_code;
} display_daily_summary_t;

/**
 * @brief Aggregated read-only view data passed to pure display_ui_render().
 */
typedef struct {
    /* Time & Date */
    bool time_synced;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t weekday;           /* 0=Sun..6=Sat */
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    char tz_abbr[WEATHER_TZ_ABBR_MAX_LEN + 1U];
    weather_time_source_t time_source;

    /* Indoor Climate (HDC1080) */
    hdc1080_state_t sensor_state;
    bool sensor_valid;
    int16_t indoor_temp_x10;
    uint16_t indoor_rh_x10;
    bool sensor_low_voltage;

    /* Location */
    bool location_configured;
    char location_name[LOC_NAME_MAX_LEN + 1U];

    /* Outdoor Weather & Forecast */
    weather_validity_t weather_validity;
    bool weather_has_data;
    bool weather_syncing;
    int64_t weather_fetched_utc;
    bool has_current;
    weather_hourly_point_t current;
    uint8_t strip_count;
    display_forecast_slot_t strip[DISPLAY_STRIP_SLOTS];
    uint8_t hourly_count;
    display_forecast_slot_t hourly[DISPLAY_HOURLY_SLOTS];
    uint8_t daily_count;
    display_daily_summary_t daily[DISPLAY_DAILY_SLOTS];

    /* Network & System (Screens 1 & 3) */
    wifi_fsm_state_t wifi_state;
    bool sta_connected;
    bool internet_available;
    char sta_ssid[WIFI_SSID_MAX_LEN + 1U];
    char sta_ip[16];
    int8_t sta_rssi;
    uint8_t ap_clients;
    char ap_ip[16];
    uint32_t uptime_sec;
    uint32_t free_heap_bytes;

    /* Display & Touch Diagnostics (Screen 3 & Test Touch) */
    display_state_t disp_state;
    display_power_mode_t disp_power_mode;
    uint32_t refresh_count;
    uint32_t disp_err_count;
    ft3269_state_t touch_state;
    uint8_t touch_chip_id;
    uint32_t touch_count;
    bool touch_test_has_point;
    uint16_t touch_test_x;
    uint16_t touch_test_y;
} display_view_data_t;

/**
 * @brief Thread-safe diagnostic status snapshot for GET /api/status and Serial logs.
 */
typedef struct {
    display_state_t state;
    display_power_mode_t power_mode;
    display_screen_t active_screen;
    display_test_pattern_t test_pattern;
    uint16_t width;
    uint16_t height;
    uint32_t refresh_count;
    uint32_t err_count;
    int64_t last_refresh_uptime_sec;
    int64_t last_refresh_utc_epoch;
    /* Touch controller FT3269 status */
    ft3269_state_t touch_state;
    uint8_t touch_chip_id;
    uint32_t touch_count;
    uint32_t touch_consecutive_errors;
    uint32_t touch_err_count;
    uint16_t last_touch_x;
    uint16_t last_touch_y;
    int64_t last_touch_uptime_sec;
    int64_t last_touch_utc_epoch;
} display_status_snapshot_t;

/**
 * @brief Non-blocking command queue message types for display_task.
 */
typedef enum {
    DISPLAY_CMD_REFRESH = 0,
    DISPLAY_CMD_SLEEP,
    DISPLAY_CMD_WAKE,
    DISPLAY_CMD_REINIT,
    DISPLAY_CMD_SET_SCREEN,
    DISPLAY_CMD_START_TEST,
    DISPLAY_CMD_EXIT_TEST,
} display_cmd_type_t;

typedef struct {
    display_cmd_type_t type;
    display_screen_t screen;
    display_test_pattern_t pattern;
} display_cmd_t;

/**
 * @brief Internal state for pure FT3269 debounce & gesture FSM.
 */
typedef enum {
    FT3269_GFSM_IDLE = 0,
    FT3269_GFSM_DEBOUNCE_DOWN,
    FT3269_GFSM_PRESSED,
    FT3269_GFSM_LONG_FIRED,
    FT3269_GFSM_DEBOUNCE_UP,
    FT3269_GFSM_COOLDOWN,
} ft3269_gfsm_state_t;

typedef struct {
    ft3269_gfsm_state_t state;
    int64_t press_start_ms;
    int64_t release_start_ms;
    int64_t last_event_ms;
    uint16_t last_x;
    uint16_t last_y;
    bool pending_short_tap;
} ft3269_gesture_fsm_t;

/* -------------------------------------------------------------------------
 * Pure ST7305 2x4 packed canvas API (st7305_core.c, unit-testable)
 * ------------------------------------------------------------------------- */
void st7305_canvas_init(display_canvas_t *c, uint8_t *buf, size_t buf_size);
void st7305_canvas_clear(display_canvas_t *c, uint8_t fill_byte);
void st7305_canvas_set_pixel(display_canvas_t *c, int32_t x, int32_t y, uint8_t color);
uint8_t st7305_canvas_get_pixel(const display_canvas_t *c, int32_t x, int32_t y);
void st7305_canvas_fill_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);
void st7305_canvas_invert_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h);

/* -------------------------------------------------------------------------
 * Pure 1-bit monochrome graphics & UTF-8 font API (display_gfx.c, display_fonts.c)
 * ------------------------------------------------------------------------- */
size_t display_utf8_next(const char *str, uint32_t *out_cp);
uint32_t display_utf8_to_upper_cp(uint32_t cp);
void display_gfx_draw_line(display_canvas_t *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color);
void display_gfx_draw_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);
void display_gfx_fill_round_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                                 int32_t r, uint8_t color);
void display_gfx_draw_bitmap_1bpp(display_canvas_t *c, int32_t x, int32_t y,
                                  uint16_t w, uint16_t h, const uint8_t *bitmap, uint8_t color);
int32_t display_gfx_measure_text(display_font_id_t font, const char *utf8);
void display_gfx_draw_text(display_canvas_t *c, int32_t x, int32_t y, display_font_id_t font, const char *utf8, uint8_t color);
void display_gfx_draw_text_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                   display_font_id_t font, const char *utf8, uint8_t color);
void display_gfx_draw_text_upper_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w,
                                         display_font_id_t font, const char *utf8, uint8_t color);
void display_gfx_draw_wmo_icon(display_canvas_t *c, int32_t x, int32_t y,
                               uint8_t wmo_code, bool is_day, bool large_32px);

/* -------------------------------------------------------------------------
 * Pure FT3269 touch coordinate, gesture & health core (ft3269_core.c)
 * ------------------------------------------------------------------------- */
bool ft3269_core_validate_chip_id(uint8_t chip_id);
void ft3269_core_map_landscape(uint16_t raw_x, uint16_t raw_y, uint16_t *out_x, uint16_t *out_y);
void ft3269_core_gesture_reset(ft3269_gesture_fsm_t *fsm);
ft3269_gesture_t ft3269_core_gesture_step(ft3269_gesture_fsm_t *fsm,
                                          bool pressed, uint16_t x, uint16_t y,
                                          int64_t now_ms, bool display_sleeping);
void ft3269_core_health_on_not_found(display_status_snapshot_t *snap);
void ft3269_core_health_on_success(display_status_snapshot_t *snap, uint8_t chip_id);
void ft3269_core_health_on_error(display_status_snapshot_t *snap);

/* -------------------------------------------------------------------------
 * Pure UI layout, test patterns & dirty signature (display_ui.c)
 * ------------------------------------------------------------------------- */
uint32_t display_ui_compute_signature(display_screen_t screen,
                                      display_test_pattern_t pattern,
                                      const display_view_data_t *data);
void display_ui_render(display_canvas_t *c,
                       display_screen_t screen,
                       display_test_pattern_t pattern,
                       const display_view_data_t *data);
display_screen_t display_ui_next_screen(display_screen_t current);
display_test_pattern_t display_ui_next_test_pattern(display_test_pattern_t current);

const char *display_state_to_str(display_state_t state);
const char *display_state_to_uk_str(display_state_t state, display_power_mode_t pwr);
const char *display_power_mode_to_str(display_power_mode_t pwr);
const char *display_screen_to_str(display_screen_t screen);
const char *display_screen_to_uk_str(display_screen_t screen);
const char *display_test_to_str(display_test_pattern_t pattern);
const char *ft3269_state_to_str(ft3269_state_t state);
const char *ft3269_state_to_uk_str(ft3269_state_t state);

/* -------------------------------------------------------------------------
 * ESP-IDF Runtime Service API (display_rlcd.c)
 * ------------------------------------------------------------------------- */
esp_err_t display_rlcd_init(void);
void display_rlcd_get_status(display_status_snapshot_t *out_status);
esp_err_t display_rlcd_post_cmd(const display_cmd_t *cmd);
uint32_t display_rlcd_get_task_stack_hwm_bytes(void);
void display_rlcd_log_status(void);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_RLCD_H */
