#include "weather_time.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

#define WEATHER_MIN_VALID_EPOCH     1700000000LL /* Nov 2023 */
#define WEATHER_MIN_UTC_OFFSET_SEC  (-43200)
#define WEATHER_MAX_UTC_OFFSET_SEC  50400
#define WEATHER_KYIV_WINTER_OFFSET  7200
#define WEATHER_KYIV_SUMMER_OFFSET  10800

/*
 * Howard Hinnant's civil-to-days algorithm (days since 1970-01-01).
 * Exact across all Gregorian leap years without platform timegm() quirks.
 */
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2U) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);                                 /* [0, 399] */
    const unsigned doy = (153U * (m + (m > 2U ? (unsigned)-3 : 9U)) + 2U) / 5U + d - 1U; /* [0, 365] */
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;                  /* [0, 146096] */
    return (int64_t)era * 146097LL + (int64_t)doe - 719468LL;
}

/*
 * Inverse algorithm: convert days since 1970-01-01 to Gregorian (year, month, day).
 */
static void civil_from_days(int64_t z, int *out_y, unsigned *out_m, unsigned *out_d)
{
    z += 719468LL;
    const int64_t era = (z >= 0 ? z : z - 146096LL) / 146097LL;
    const unsigned doe = (unsigned)(z - era * 146097LL);
    const unsigned yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    const int64_t y = (int64_t)yoe + era * 400LL;
    const unsigned doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const unsigned mp = (5U * doy + 2U) / 153U;
    const unsigned d = doy - (153U * mp + 2U) / 5U + 1U;
    const unsigned m = mp + (mp < 10U ? 3U : (unsigned)-9);
    *out_y = (int)(y + (m <= 2U ? 1LL : 0LL));
    *out_m = m;
    *out_d = d;
}

/* 0 = Sunday .. 6 = Saturday (1970-01-01 was Thursday = 4) */
static unsigned weekday_from_days(int64_t days)
{
    int64_t w = (days + 4LL) % 7LL;
    if (w < 0) {
        w += 7LL;
    }
    return (unsigned)w;
}

static int64_t last_sunday_utc_0100(int year, unsigned month, unsigned days_in_month)
{
    int64_t last_day = days_from_civil(year, month, days_in_month);
    unsigned wd = weekday_from_days(last_day);
    int64_t last_sun = last_day - (int64_t)wd;
    return last_sun * 86400LL + 3600LL; /* 01:00:00 UTC */
}

int32_t weather_time_kyiv_utc_offset(int64_t utc_epoch)
{
    int64_t days = (utc_epoch >= 0) ? (utc_epoch / 86400LL) : ((utc_epoch - 86399LL) / 86400LL);
    int year = 1970;
    unsigned month = 1U;
    unsigned day = 1U;
    civil_from_days(days, &year, &month, &day);

    int64_t dst_start = last_sunday_utc_0100(year, 3U, 31U);
    int64_t dst_end = last_sunday_utc_0100(year, 10U, 31U);

    if (utc_epoch >= dst_start && utc_epoch < dst_end) {
        return WEATHER_KYIV_SUMMER_OFFSET;
    }
    return WEATHER_KYIV_WINTER_OFFSET;
}

bool weather_time_compute_utc(const weather_clock_state_t *clock,
                              int64_t now_uptime_sec,
                              int64_t *out_utc)
{
    if (clock == NULL || out_utc == NULL || !clock->synced) {
        return false;
    }
    if (now_uptime_sec < clock->synced_uptime_sec) {
        return false;
    }
    *out_utc = clock->synced_utc_epoch + (now_uptime_sec - clock->synced_uptime_sec);
    return true;
}

int32_t weather_time_effective_utc_offset(const weather_clock_state_t *clock, int64_t utc_epoch)
{
    if (clock != NULL && clock->tz_from_location) {
        return clock->utc_offset_sec;
    }
    return weather_time_kyiv_utc_offset(utc_epoch);
}

void weather_time_format_local_iso(int64_t utc_epoch,
                                   int32_t utc_offset_sec,
                                   bool include_seconds,
                                   char sep,
                                   char *out_buf,
                                   size_t out_size)
{
    if (out_buf == NULL || out_size == 0U) {
        return;
    }

    int64_t local_epoch = utc_epoch + (int64_t)utc_offset_sec;
    int64_t days = (local_epoch >= 0) ? (local_epoch / 86400LL) : ((local_epoch - 86399LL) / 86400LL);
    int64_t rem = local_epoch - days * 86400LL;
    unsigned hour = (unsigned)(rem / 3600LL);
    unsigned min = (unsigned)((rem % 3600LL) / 60LL);
    unsigned sec = (unsigned)(rem % 60LL);

    int year = 1970;
    unsigned month = 1U;
    unsigned day = 1U;
    civil_from_days(days, &year, &month, &day);

    if (include_seconds) {
        (void)snprintf(out_buf, out_size, "%04d-%02u-%02u%c%02u:%02u:%02u",
                       year, month, day, sep, hour, min, sec);
    } else {
        (void)snprintf(out_buf, out_size, "%04d-%02u-%02u%c%02u:%02u",
                       year, month, day, sep, hour, min);
    }
}

static int parse_month_abbr(const char *mon)
{
    static const char *const k_months[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    for (int i = 0; i < 12; ++i) {
        if (strncmp(mon, k_months[i], 3U) == 0) {
            return i + 1;
        }
    }
    return 0;
}

esp_err_t weather_time_parse_http_date(const char *date_str, int64_t *out_utc_epoch)
{
    if (date_str == NULL || out_utc_epoch == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Example RFC 7231: "Fri, 04 Dec 2026 08:15:30 GMT" */
    const char *p = strchr(date_str, ',');
    if (p == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    p++;
    while (*p == ' ' || *p == '\t') {
        p++;
    }

    unsigned day = 0U;
    char mon_str[4] = {0};
    int year = 0;
    unsigned hour = 0U;
    unsigned min = 0U;
    unsigned sec = 0U;
    char tz_str[4] = {0};

    int matched = sscanf(p, "%u %3s %d %u:%u:%u %3s",
                         &day, mon_str, &year, &hour, &min, &sec, tz_str);
    if (matched != 7) {
        return ESP_ERR_INVALID_ARG;
    }

    int month = parse_month_abbr(mon_str);
    if (month < 1 || month > 12 || year < 2023 || year > 2100 ||
        day < 1U || day > 31U || hour > 23U || min > 59U || sec > 59U) {
        return ESP_ERR_INVALID_ARG;
    }

    if (strcmp(tz_str, "GMT") != 0 && strcmp(tz_str, "UTC") != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    int64_t days = days_from_civil(year, (unsigned)month, day);
    int64_t epoch = days * 86400LL + (int64_t)hour * 3600LL + (int64_t)min * 60LL + (int64_t)sec;
    if (epoch < WEATHER_MIN_VALID_EPOCH) {
        return ESP_ERR_INVALID_ARG;
    }

    *out_utc_epoch = epoch;
    return ESP_OK;
}

static int16_t clamp_i16(double val, int16_t min_v, int16_t max_v)
{
    long rounded = lround(val);
    if (rounded < (long)min_v) {
        return min_v;
    }
    if (rounded > (long)max_v) {
        return max_v;
    }
    return (int16_t)rounded;
}

static uint16_t clamp_u16(double val, uint16_t min_v, uint16_t max_v)
{
    long rounded = lround(val);
    if (rounded < (long)min_v) {
        return min_v;
    }
    if (rounded > (long)max_v) {
        return max_v;
    }
    return (uint16_t)rounded;
}

static uint8_t clamp_u8(double val, uint8_t min_v, uint8_t max_v)
{
    long rounded = lround(val);
    if (rounded < (long)min_v) {
        return min_v;
    }
    if (rounded > (long)max_v) {
        return max_v;
    }
    return (uint8_t)rounded;
}

static void copy_safe_str(const char *src, char *dst, size_t dst_size)
{
    if (dst == NULL || dst_size == 0U) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_size) {
        len = dst_size - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

esp_err_t weather_time_parse_open_meteo_json(const char *json_str,
                                             const location_config_t *loc,
                                             int64_t fetched_utc,
                                             int64_t fetched_uptime_sec,
                                             weather_forecast_snapshot_t *out_snapshot)
{
    if (json_str == NULL || loc == NULL || out_snapshot == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t result = ESP_ERR_INVALID_ARG;
    const cJSON *j_offset = cJSON_GetObjectItemCaseSensitive(root, "utc_offset_seconds");
    const cJSON *j_tz = cJSON_GetObjectItemCaseSensitive(root, "timezone");
    const cJSON *j_tz_abbr = cJSON_GetObjectItemCaseSensitive(root, "timezone_abbreviation");
    const cJSON *j_hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");

    if (!cJSON_IsNumber(j_offset) || !cJSON_IsObject(j_hourly)) {
        goto cleanup;
    }

    int32_t utc_offset = (int32_t)llround(j_offset->valuedouble);
    if (utc_offset < WEATHER_MIN_UTC_OFFSET_SEC || utc_offset > WEATHER_MAX_UTC_OFFSET_SEC) {
        goto cleanup;
    }

    static const char *const k_fields[11] = {
        "time",
        "temperature_2m",
        "apparent_temperature",
        "relative_humidity_2m",
        "precipitation_probability",
        "precipitation",
        "weather_code",
        "surface_pressure",
        "wind_speed_10m",
        "wind_direction_10m",
        "is_day"
    };

    const cJSON *arrays[11] = {0};
    int count = 0;

    for (size_t f = 0; f < 11U; ++f) {
        arrays[f] = cJSON_GetObjectItemCaseSensitive(j_hourly, k_fields[f]);
        if (!cJSON_IsArray(arrays[f])) {
            goto cleanup;
        }
        int sz = cJSON_GetArraySize(arrays[f]);
        if (f == 0U) {
            if (sz < 1 || sz > (int)WEATHER_MAX_HOURS) {
                goto cleanup;
            }
            count = sz;
        } else if (sz != count) {
            goto cleanup;
        }
    }

    /* Pass 1: Validate all elements before mutating out_snapshot (FR-009) */
    const cJSON *it[11];
    for (size_t f = 0; f < 11U; ++f) {
        it[f] = arrays[f]->child;
    }

    int64_t prev_ts = 0;
    for (int i = 0; i < count; ++i) {
        for (size_t f = 0; f < 11U; ++f) {
            if (it[f] == NULL || !cJSON_IsNumber(it[f]) || !isfinite(it[f]->valuedouble)) {
                goto cleanup;
            }
        }
        int64_t ts = (int64_t)llround(it[0]->valuedouble);
        if (ts < WEATHER_MIN_VALID_EPOCH || (i > 0 && ts <= prev_ts)) {
            goto cleanup;
        }
        prev_ts = ts;

        for (size_t f = 0; f < 11U; ++f) {
            it[f] = it[f]->next;
        }
    }

    /* Pass 2: Populate out_snapshot atomically after full validation */
    memset(out_snapshot, 0, sizeof(*out_snapshot));
    out_snapshot->has_data = true;
    copy_safe_str(loc->name, out_snapshot->location_name, sizeof(out_snapshot->location_name));
    out_snapshot->latitude = loc->latitude;
    out_snapshot->longitude = loc->longitude;
    out_snapshot->utc_offset_sec = utc_offset;
    copy_safe_str(cJSON_IsString(j_tz) ? j_tz->valuestring : "Europe/Kyiv",
                  out_snapshot->tz_name, sizeof(out_snapshot->tz_name));
    copy_safe_str(cJSON_IsString(j_tz_abbr) ? j_tz_abbr->valuestring : "UTC",
                  out_snapshot->tz_abbr, sizeof(out_snapshot->tz_abbr));
    out_snapshot->fetched_utc_epoch = fetched_utc;
    out_snapshot->fetched_uptime_sec = fetched_uptime_sec;
    out_snapshot->count = (uint8_t)count;

    for (size_t f = 0; f < 11U; ++f) {
        it[f] = arrays[f]->child;
    }

    for (int i = 0; i < count; ++i) {
        weather_hourly_point_t *pt = &out_snapshot->points[i];
        pt->timestamp_utc     = (int64_t)llround(it[0]->valuedouble);
        pt->temp_x10          = clamp_i16(it[1]->valuedouble * 10.0, -900, 900);
        pt->apparent_temp_x10 = clamp_i16(it[2]->valuedouble * 10.0, -1000, 1000);
        pt->humidity_pct      = clamp_u8(it[3]->valuedouble, 0U, 100U);
        pt->precip_prob_pct   = clamp_u8(it[4]->valuedouble, 0U, 100U);
        pt->precip_x10        = clamp_u16(it[5]->valuedouble * 10.0, 0U, 65000U);
        pt->weather_code      = clamp_u8(it[6]->valuedouble, 0U, 99U);
        pt->pressure_x10      = clamp_u16(it[7]->valuedouble * 10.0, 3000U, 12000U);
        pt->wind_speed_x10    = clamp_u16(it[8]->valuedouble * 10.0, 0U, 5000U);
        pt->wind_dir_deg      = clamp_u16(it[9]->valuedouble, 0U, 360U);
        pt->is_day            = (it[10]->valuedouble >= 0.5) ? 1U : 0U;

        for (size_t f = 0; f < 11U; ++f) {
            it[f] = it[f]->next;
        }
    }

    out_snapshot->valid_from_utc = out_snapshot->points[0].timestamp_utc;
    out_snapshot->valid_until_utc = out_snapshot->points[count - 1].timestamp_utc + 3599LL;
    result = ESP_OK;

cleanup:
    cJSON_Delete(root);
    return result;
}

weather_validity_t weather_time_evaluate_validity(const weather_forecast_snapshot_t *snapshot,
                                                  int64_t current_utc,
                                                  bool clock_synced,
                                                  const location_config_t *current_loc)
{
    if (current_loc == NULL || !current_loc->configured) {
        return WEATHER_VALIDITY_NO_LOCATION;
    }
    if (snapshot == NULL || !snapshot->has_data || snapshot->count == 0U) {
        return WEATHER_VALIDITY_UNAVAILABLE;
    }

    double dlat = fabs(snapshot->latitude - current_loc->latitude);
    double dlon = fabs(snapshot->longitude - current_loc->longitude);
    if (dlat > WEATHER_COORD_EPSILON || dlon > WEATHER_COORD_EPSILON) {
        return WEATHER_VALIDITY_LOCATION_MISMATCH;
    }

    if (!clock_synced) {
        return WEATHER_VALIDITY_UNAVAILABLE;
    }

    if (current_utc <= snapshot->valid_until_utc) {
        return WEATHER_VALIDITY_VALID;
    }
    return WEATHER_VALIDITY_EXPIRED;
}

int weather_time_find_hour_index(const weather_forecast_snapshot_t *snapshot, int64_t current_utc)
{
    if (snapshot == NULL || !snapshot->has_data || snapshot->count == 0U) {
        return -1;
    }
    for (int i = 0; i < (int)snapshot->count; ++i) {
        int64_t start = snapshot->points[i].timestamp_utc;
        if (current_utc >= start && current_utc <= start + 3599LL) {
            return i;
        }
    }
    return -1;
}

const char *weather_time_validity_to_str(weather_validity_t validity)
{
    switch (validity) {
        case WEATHER_VALIDITY_NO_LOCATION:       return "no_location";
        case WEATHER_VALIDITY_LOCATION_MISMATCH: return "location_mismatch";
        case WEATHER_VALIDITY_VALID:             return "valid";
        case WEATHER_VALIDITY_EXPIRED:           return "expired";
        case WEATHER_VALIDITY_UNAVAILABLE:
        default:                                 return "unavailable";
    }
}

const char *weather_time_source_to_str(weather_time_source_t source)
{
    switch (source) {
        case WEATHER_TIME_SRC_SNTP:      return "sntp";
        case WEATHER_TIME_SRC_HTTP_DATE: return "http_date";
        case WEATHER_TIME_SRC_NONE:
        default:                         return "none";
    }
}

const char *weather_time_wmo_to_uk_str(uint8_t wmo_code)
{
    switch (wmo_code) {
        case 0:  return "Ясно";
        case 1:  return "Переважно ясно";
        case 2:  return "Мінлива хмарність";
        case 3:  return "Хмарно";
        case 45: return "Туман";
        case 48: return "Паморозь";
        case 51: return "Слабка мряка";
        case 53: return "Помірна мряка";
        case 55: return "Сильна мряка";
        case 56:
        case 57: return "Крижана мряка";
        case 61: return "Слабкий дощ";
        case 63: return "Помірний дощ";
        case 65: return "Сильний дощ";
        case 66:
        case 67: return "Крижаний дощ";
        case 71: return "Слабкий сніг";
        case 73: return "Помірний сніг";
        case 75: return "Сильний сніг";
        case 77: return "Снігові зерна";
        case 80: return "Слабка злива";
        case 81: return "Помірна злива";
        case 82: return "Сильна злива";
        case 85:
        case 86: return "Снігопад";
        case 95: return "Гроза";
        case 96:
        case 99: return "Гроза з градом";
        default: return "Невідомо";
    }
}
