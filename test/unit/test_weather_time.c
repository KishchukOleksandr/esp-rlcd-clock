#include "unity.h"
#include "weather_time.h"

#include <stdio.h>
#include <string.h>

/* Helper: build a valid N-hour Open-Meteo Forecast JSON payload in a caller buffer */
static void build_open_meteo_json(char *buf, size_t buf_size, int64_t start_utc, int hours)
{
    size_t pos = (size_t)snprintf(buf, buf_size,
        "{\"utc_offset_seconds\":7200,\"timezone\":\"Europe/Kyiv\","
        "\"timezone_abbreviation\":\"EET\",\"hourly\":{");

    static const char *const k_names[11] = {
        "time", "temperature_2m", "apparent_temperature", "relative_humidity_2m",
        "precipitation_probability", "precipitation", "weather_code",
        "surface_pressure", "wind_speed_10m", "wind_direction_10m", "is_day"
    };

    for (int f = 0; f < 11; ++f) {
        pos += (size_t)snprintf(buf + pos, buf_size - pos, "%s\"%s\":[",
                                (f == 0) ? "" : ",", k_names[f]);
        for (int i = 0; i < hours; ++i) {
            if (i > 0) {
                pos += (size_t)snprintf(buf + pos, buf_size - pos, ",");
            }
            switch (f) {
                case 0:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%lld", (long long)(start_utc + (int64_t)i * 3600LL)); break;
                case 1:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%.1f", -2.5 + 0.2 * i); break;
                case 2:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%.1f", -5.0 + 0.2 * i); break;
                case 3:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%d", 70 + (i % 20)); break;
                case 4:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%d", (i * 5) % 100); break;
                case 5:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%.1f", (i % 4 == 0) ? 1.4 : 0.0); break;
                case 6:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%d", (i % 2 == 0) ? 3 : 61); break;
                case 7:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%.1f", 1013.2 + 0.1 * (i % 10)); break;
                case 8:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%.1f", 12.5 + 0.1 * (i % 5)); break;
                case 9:  pos += (size_t)snprintf(buf + pos, buf_size - pos, "%d", (i * 15) % 360); break;
                case 10: pos += (size_t)snprintf(buf + pos, buf_size - pos, "%d", (i % 24 >= 7 && i % 24 <= 16) ? 1 : 0); break;
                default: break;
            }
        }
        pos += (size_t)snprintf(buf + pos, buf_size - pos, "]");
    }
    (void)snprintf(buf + pos, buf_size - pos, "}}");
}

TEST_CASE("weather_time: parse valid 72h Open-Meteo Forecast JSON with all 10 extended metrics", "[weather_time]")
{
    static char json_buf[8192];
    /* 2026-12-04 00:00:00 EET = 2026-12-03 22:00:00 UTC = 1796335200 */
    const int64_t start_utc = 1796335200LL;
    build_open_meteo_json(json_buf, sizeof(json_buf), start_utc, 72);

    location_config_t loc = {
        .name = "Київ",
        .latitude = 50.4501,
        .longitude = 30.5234,
        .configured = true
    };
    weather_forecast_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));

    esp_err_t err = weather_time_parse_open_meteo_json(json_buf, &loc, start_utc + 100LL, 50LL, &snap);
    TEST_ASSERT_EQUAL(ESP_OK, err);
    TEST_ASSERT_TRUE(snap.has_data);
    TEST_ASSERT_EQUAL_UINT8(72U, snap.count);
    TEST_ASSERT_EQUAL_INT32(7200, snap.utc_offset_sec);
    TEST_ASSERT_EQUAL_STRING("Europe/Kyiv", snap.tz_name);
    TEST_ASSERT_EQUAL_STRING("EET", snap.tz_abbr);
    TEST_ASSERT_EQUAL_STRING("Київ", snap.location_name);
    TEST_ASSERT_EQUAL_INT64(start_utc, snap.valid_from_utc);
    TEST_ASSERT_EQUAL_INT64(start_utc + 71LL * 3600LL + 3599LL, snap.valid_until_utc);

    /* Verify point[0] extended metrics */
    TEST_ASSERT_EQUAL_INT16(-25, snap.points[0].temp_x10);
    TEST_ASSERT_EQUAL_INT16(-50, snap.points[0].apparent_temp_x10);
    TEST_ASSERT_EQUAL_UINT8(70U, snap.points[0].humidity_pct);
    TEST_ASSERT_EQUAL_UINT8(0U, snap.points[0].precip_prob_pct);
    TEST_ASSERT_EQUAL_UINT16(14U, snap.points[0].precip_x10);
    TEST_ASSERT_EQUAL_UINT8(3U, snap.points[0].weather_code);
    TEST_ASSERT_EQUAL_UINT16(10132U, snap.points[0].pressure_x10);
    TEST_ASSERT_EQUAL_UINT16(125U, snap.points[0].wind_speed_x10);
    TEST_ASSERT_EQUAL_UINT16(0U, snap.points[0].wind_dir_deg);
    TEST_ASSERT_EQUAL_UINT8(0U, snap.points[0].is_day);
    TEST_ASSERT_EQUAL_UINT8(1U, snap.points[8].is_day);
}

TEST_CASE("weather_time: malformed or mismatched JSON preserves existing snapshot (FR-009)", "[weather_time]")
{
    location_config_t loc = { .name = "Львів", .latitude = 49.8397, .longitude = 24.0297, .configured = true };
    weather_forecast_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.has_data = true;
    snap.count = 24U;
    snap.valid_until_utc = 1796500000LL;

    /* Malformed JSON */
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      weather_time_parse_open_meteo_json("{broken", &loc, 1796335200LL, 10LL, &snap));
    TEST_ASSERT_TRUE(snap.has_data);
    TEST_ASSERT_EQUAL_UINT8(24U, snap.count);

    /* Mismatched array lengths & null element */
    const char *bad_len =
        "{\"utc_offset_seconds\":7200,\"hourly\":{"
        "\"time\":[1796335200,1796338800],"
        "\"temperature_2m\":[1.0],"
        "\"apparent_temperature\":[0.0,0.0],"
        "\"relative_humidity_2m\":[80,80],"
        "\"precipitation_probability\":[10,10],"
        "\"precipitation\":[0.0,0.0],"
        "\"weather_code\":[3,3],"
        "\"surface_pressure\":[1015.0,1015.0],"
        "\"wind_speed_10m\":[10.0,10.0],"
        "\"wind_direction_10m\":[180,180],"
        "\"is_day\":[0,0]}}";
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      weather_time_parse_open_meteo_json(bad_len, &loc, 1796335200LL, 10LL, &snap));
    TEST_ASSERT_EQUAL_UINT8(24U, snap.count);
}

TEST_CASE("weather_time: parse RFC 7231 HTTP Date header", "[weather_time]")
{
    int64_t utc = 0;
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Fri, 04 Dec 2026 08:15:30 GMT", &utc));
    /* 2026-12-04 08:15:30 UTC */
    char iso[32];
    weather_time_format_local_iso(utc, 0, true, 'T', iso, sizeof(iso));
    TEST_ASSERT_EQUAL_STRING("2026-12-04T08:15:30", iso);

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, weather_time_parse_http_date("invalid date", &utc));
}

TEST_CASE("weather_time: Europe/Kyiv winter and summer DST offsets", "[weather_time]")
{
    /* 2026-03-29 is the last Sunday of March 2026 (DST starts at 01:00:00 UTC) */
    int64_t before_dst = 0;
    int64_t at_dst = 0;
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Sun, 29 Mar 2026 00:59:59 GMT", &before_dst));
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Sun, 29 Mar 2026 01:00:00 GMT", &at_dst));
    TEST_ASSERT_EQUAL_INT32(7200, weather_time_kyiv_utc_offset(before_dst));
    TEST_ASSERT_EQUAL_INT32(10800, weather_time_kyiv_utc_offset(at_dst));

    /* 2026-10-25 is the last Sunday of October 2026 (DST ends at 01:00:00 UTC) */
    int64_t before_end = 0;
    int64_t at_end = 0;
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Sun, 25 Oct 2026 00:59:59 GMT", &before_end));
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Sun, 25 Oct 2026 01:00:00 GMT", &at_end));
    TEST_ASSERT_EQUAL_INT32(10800, weather_time_kyiv_utc_offset(before_end));
    TEST_ASSERT_EQUAL_INT32(7200, weather_time_kyiv_utc_offset(at_end));
}

TEST_CASE("weather_time: offline monotonic clock progression across midnight, leap year, and 72h+ (FR-004, FR-005)", "[weather_time]")
{
    /* Start on leap year 2028-02-28 23:59:58 local (UTC+2 -> 21:59:58 UTC) */
    int64_t base_utc = 0;
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_http_date("Mon, 28 Feb 2028 21:59:58 GMT", &base_utc));

    weather_clock_state_t clk = {
        .synced = true,
        .source = WEATHER_TIME_SRC_SNTP,
        .synced_utc_epoch = base_utc,
        .synced_uptime_sec = 1000LL,
        .utc_offset_sec = 7200,
        .tz_from_location = true
    };

    int64_t now_utc = 0;
    char iso[32];

    /* +2 seconds -> 2028-02-29 00:00:00 (leap day!) */
    TEST_ASSERT_TRUE(weather_time_compute_utc(&clk, 1002LL, &now_utc));
    weather_time_format_local_iso(now_utc, clk.utc_offset_sec, true, 'T', iso, sizeof(iso));
    TEST_ASSERT_EQUAL_STRING("2028-02-29T00:00:00", iso);

    /* +24h + 2s -> 2028-03-01 00:00:00 */
    TEST_ASSERT_TRUE(weather_time_compute_utc(&clk, 1002LL + 86400LL, &now_utc));
    weather_time_format_local_iso(now_utc, clk.utc_offset_sec, true, 'T', iso, sizeof(iso));
    TEST_ASSERT_EQUAL_STRING("2028-03-01T00:00:00", iso);

    /* +72h + 2s -> 2028-03-03 00:00:00 (SC-002) */
    TEST_ASSERT_TRUE(weather_time_compute_utc(&clk, 1002LL + 72LL * 3600LL, &now_utc));
    weather_time_format_local_iso(now_utc, clk.utc_offset_sec, true, 'T', iso, sizeof(iso));
    TEST_ASSERT_EQUAL_STRING("2028-03-03T00:00:00", iso);
}

TEST_CASE("weather_time: exact forecast validity boundary and hour index lookup (FR-006, FR-007, FR-011)", "[weather_time]")
{
    static char json_buf[8192];
    const int64_t start_utc = 1796335200LL;
    build_open_meteo_json(json_buf, sizeof(json_buf), start_utc, 72);

    location_config_t kyiv = { .name = "Київ", .latitude = 50.4501, .longitude = 30.5234, .configured = true };
    location_config_t odesa = { .name = "Одеса", .latitude = 46.4825, .longitude = 30.7233, .configured = true };
    location_config_t unset = { .configured = false };

    weather_forecast_snapshot_t snap;
    TEST_ASSERT_EQUAL(ESP_OK, weather_time_parse_open_meteo_json(json_buf, &kyiv, start_utc, 10LL, &snap));

    /* No location -> NO_LOCATION */
    TEST_ASSERT_EQUAL(WEATHER_VALIDITY_NO_LOCATION,
                      weather_time_evaluate_validity(&snap, start_utc, true, &unset));

    /* Location changed offline -> LOCATION_MISMATCH */
    TEST_ASSERT_EQUAL(WEATHER_VALIDITY_LOCATION_MISMATCH,
                      weather_time_evaluate_validity(&snap, start_utc, true, &odesa));

    /* Last second of 3rd day (23:59:59) -> VALID */
    TEST_ASSERT_EQUAL(WEATHER_VALIDITY_VALID,
                      weather_time_evaluate_validity(&snap, snap.valid_until_utc, true, &kyiv));
    TEST_ASSERT_EQUAL_INT(71, weather_time_find_hour_index(&snap, snap.valid_until_utc));

    /* 1 second past 3rd day (00:00:00 of day 4) -> EXPIRED */
    TEST_ASSERT_EQUAL(WEATHER_VALIDITY_EXPIRED,
                      weather_time_evaluate_validity(&snap, snap.valid_until_utc + 1LL, true, &kyiv));
    TEST_ASSERT_EQUAL_INT(-1, weather_time_find_hour_index(&snap, snap.valid_until_utc + 1LL));

    /* Mid-window hour index check (hour 10, +1800s) */
    TEST_ASSERT_EQUAL_INT(10, weather_time_find_hour_index(&snap, start_utc + 10LL * 3600LL + 1800LL));
}
