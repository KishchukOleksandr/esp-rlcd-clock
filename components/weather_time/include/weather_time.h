#ifndef WEATHER_TIME_H
#define WEATHER_TIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config_store.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEATHER_MAX_HOURS                   72U
#define WEATHER_TZ_NAME_MAX_LEN             32U
#define WEATHER_TZ_ABBR_MAX_LEN             12U
#define WEATHER_LAST_ERR_MAX_LEN            64U
#define WEATHER_REFRESH_INTERVAL_SEC        3600LL
#define WEATHER_TIME_RESYNC_INTERVAL_SEC    21600LL
#define WEATHER_COORD_EPSILON               0.0001

/**
 * @brief Source of the last successful UTC time synchronization.
 */
typedef enum {
    WEATHER_TIME_SRC_NONE = 0,
    WEATHER_TIME_SRC_SNTP,
    WEATHER_TIME_SRC_HTTP_DATE
} weather_time_source_t;

/**
 * @brief Forecast validity status relative to current local time and active location.
 */
typedef enum {
    WEATHER_VALIDITY_UNAVAILABLE = 0,
    WEATHER_VALIDITY_NO_LOCATION,
    WEATHER_VALIDITY_LOCATION_MISMATCH,
    WEATHER_VALIDITY_VALID,
    WEATHER_VALIDITY_EXPIRED
} weather_validity_t;

/**
 * @brief Thread-safe snapshot of synchronized clock state (FR-002, FR-004, FR-005).
 */
typedef struct {
    bool synced;
    weather_time_source_t source;
    int64_t synced_utc_epoch;
    int64_t synced_uptime_sec;
    int32_t utc_offset_sec;
    bool tz_from_location;
    char tz_name[WEATHER_TZ_NAME_MAX_LEN + 1U];
    char tz_abbr[WEATHER_TZ_ABBR_MAX_LEN + 1U];
} weather_clock_state_t;

/**
 * @brief Compact 24-byte extended hourly weather forecast point (FR-003).
 */
typedef struct {
    int64_t timestamp_utc;      /* UTC unix timestamp of hour start */
    int16_t temp_x10;           /* 0.1 deg C */
    int16_t apparent_temp_x10;  /* 0.1 deg C */
    uint16_t precip_x10;        /* 0.1 mm */
    uint16_t pressure_x10;      /* 0.1 hPa */
    uint16_t wind_speed_x10;    /* 0.1 km/h */
    uint16_t wind_dir_deg;      /* 0..360 deg */
    uint8_t humidity_pct;       /* 0..100 % */
    uint8_t precip_prob_pct;    /* 0..100 % */
    uint8_t weather_code;       /* WMO code 0..99 */
    uint8_t is_day;             /* 0 = night, 1 = day */
} weather_hourly_point_t;

/**
 * @brief Complete 3-day (up to 72h) hourly forecast snapshot in RAM (FR-001, FR-006, FR-007).
 */
typedef struct {
    bool has_data;
    char location_name[LOC_NAME_MAX_LEN + 1U];
    double latitude;
    double longitude;
    int32_t utc_offset_sec;
    char tz_name[WEATHER_TZ_NAME_MAX_LEN + 1U];
    char tz_abbr[WEATHER_TZ_ABBR_MAX_LEN + 1U];
    int64_t fetched_utc_epoch;
    int64_t fetched_uptime_sec;
    int64_t valid_from_utc;
    int64_t valid_until_utc;
    uint8_t count;
    weather_hourly_point_t points[WEATHER_MAX_HOURS];
} weather_forecast_snapshot_t;

/**
 * @brief Background synchronization diagnostics state.
 */
typedef struct {
    bool sync_in_progress;
    char last_error[WEATHER_LAST_ERR_MAX_LEN + 1U];
    uint16_t consecutive_failures;
    int64_t next_weather_sync_uptime_sec;
    int64_t next_time_sync_uptime_sec;
} weather_sync_diagnostics_t;

/**
 * @brief Compact forecast summary for /api/status and Serial status output.
 */
typedef struct {
    weather_validity_t validity;
    bool has_data;
    bool sync_in_progress;
    char location_name[LOC_NAME_MAX_LEN + 1U];
    double latitude;
    double longitude;
    uint8_t hours_count;
    int64_t fetched_utc_epoch;
    int64_t valid_from_utc;
    int64_t valid_until_utc;
    int32_t utc_offset_sec;
    char last_error[WEATHER_LAST_ERR_MAX_LEN + 1U];
    bool has_current_hour;
    int current_hour_index;
    weather_hourly_point_t current_hour;
} weather_forecast_summary_t;

/* --- Runtime API (weather_time.c) --- */

esp_err_t weather_time_init(void);
void weather_time_notify_internet_changed(bool available);
void weather_time_notify_location_changed(void);
void weather_time_request_sync_and_dump(void);

void weather_time_get_clock_snapshot(weather_clock_state_t *out_clock,
                                     int64_t *out_now_utc,
                                     int32_t *out_effective_offset_sec);

void weather_time_get_forecast_summary(weather_forecast_summary_t *out_summary);

esp_err_t weather_time_copy_forecast_snapshot(weather_forecast_snapshot_t *out_snapshot,
                                              weather_validity_t *out_validity,
                                              weather_sync_diagnostics_t *out_diag,
                                              int *out_current_hour_index);

/**
 * @brief Emit structured [CLOCK] and [WEATHER] lines to Serial/UART.
 *
 * IMPORTANT: include_hourly_table=true uses short 5ms vTaskDelay pacing and
 * MUST ONLY be called from weather_sync_task (never from httpd or event callbacks).
 */
void weather_time_log_debug_status(bool include_hourly_table);

uint32_t weather_time_get_sync_stack_hwm_bytes(void);

/* --- Pure unit-testable domain functions (weather_time_core.c) --- */

/**
 * @brief Compute Europe/Kyiv UTC offset (+7200 EET or +10800 EEST) for a given UTC epoch.
 */
int32_t weather_time_kyiv_utc_offset(int64_t utc_epoch);

/**
 * @brief Compute current UTC epoch from monotonic uptime delta since last sync.
 */
bool weather_time_compute_utc(const weather_clock_state_t *clock,
                              int64_t now_uptime_sec,
                              int64_t *out_utc);

/**
 * @brief Get effective UTC offset (location offset if tz_from_location, else Kyiv DST).
 */
int32_t weather_time_effective_utc_offset(const weather_clock_state_t *clock, int64_t utc_epoch);

/**
 * @brief Format local epoch (utc_epoch + offset_sec) as "YYYY-MM-DDTHH:MM:SS" or "YYYY-MM-DD HH:MM".
 */
void weather_time_format_local_iso(int64_t utc_epoch,
                                   int32_t utc_offset_sec,
                                   bool include_seconds,
                                   char sep,
                                   char *out_buf,
                                   size_t out_size);

/**
 * @brief Parse RFC 7231 HTTP Date header (e.g. "Fri, 04 Dec 2026 08:15:30 GMT") to UTC epoch.
 */
esp_err_t weather_time_parse_http_date(const char *date_str, int64_t *out_utc_epoch);

/**
 * @brief Parse Open-Meteo Forecast API JSON response into a weather_forecast_snapshot_t.
 *
 * Validates array lengths, strictly ascending timestamps, and physical ranges before
 * populating out_snapshot. On error, returns ESP_ERR_INVALID_ARG without corrupting caller cache.
 */
esp_err_t weather_time_parse_open_meteo_json(const char *json_str,
                                             const location_config_t *loc,
                                             int64_t fetched_utc,
                                             int64_t fetched_uptime_sec,
                                             weather_forecast_snapshot_t *out_snapshot);

/**
 * @brief Evaluate forecast validity relative to current UTC time and active location.
 */
weather_validity_t weather_time_evaluate_validity(const weather_forecast_snapshot_t *snapshot,
                                                  int64_t current_utc,
                                                  bool clock_synced,
                                                  const location_config_t *current_loc);

/**
 * @brief Find hourly point index matching current_utc ([t, t+3599]), or -1 if out of range.
 */
int weather_time_find_hour_index(const weather_forecast_snapshot_t *snapshot, int64_t current_utc);

const char *weather_time_validity_to_str(weather_validity_t validity);
const char *weather_time_source_to_str(weather_time_source_t source);
const char *weather_time_wmo_to_uk_str(uint8_t wmo_code);

#ifdef __cplusplus
}
#endif

#endif /* WEATHER_TIME_H */
