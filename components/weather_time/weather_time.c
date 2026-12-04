#include "weather_time.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "geo_search.h"

static const char *TAG = "weather_time";

#define WEATHER_SYNC_TASK_STACK_BYTES   8192U
#define WEATHER_SYNC_TASK_PRIO          (tskIDLE_PRIORITY + 2U)
#define WEATHER_HTTP_TIMEOUT_MS         6000
#define WEATHER_SNTP_TIMEOUT_MS         5000
#define WEATHER_TLS_LOCK_WAIT_MS        2000U
#define WEATHER_TLS_BUSY_RETRY_SEC      8LL
#define WEATHER_RX_BUF_SIZE             16384U
#define WEATHER_URL_BUF_SIZE            448U
#define WEATHER_IDLE_POLL_MS            30000U

/* Task notification bitmask flags */
#define NOTIFY_INTERNET_CHANGED         (1U << 0)
#define NOTIFY_LOCATION_CHANGED         (1U << 1)
#define NOTIFY_MANUAL_SYNC_DUMP         (1U << 2)

typedef struct {
    char *buf;
    size_t buf_size;
    size_t len;
    bool overflowed;
    char http_date[48];
} weather_http_rx_ctx_t;

static SemaphoreHandle_t s_state_mutex = NULL;
static TaskHandle_t s_sync_task = NULL;

static weather_clock_state_t s_clock;
static weather_forecast_snapshot_t s_forecast;
static weather_forecast_snapshot_t s_staging_forecast;
static weather_sync_diagnostics_t s_diag;
static bool s_internet_available = false;
static weather_validity_t s_last_logged_validity = WEATHER_VALIDITY_UNAVAILABLE;

/* Static 16KB RX buffer used exclusively by weather_sync_task (Constitution Principle III) */
static char s_rx_buf[WEATHER_RX_BUF_SIZE];

static int64_t get_uptime_sec(void)
{
    return esp_timer_get_time() / 1000000LL;
}

static int64_t backoff_delay_sec(uint16_t failures)
{
    if (failures <= 1U) {
        return 30LL;
    }
    if (failures == 2U) {
        return 60LL;
    }
    return 300LL;
}

static void apply_synced_utc_locked(int64_t utc_epoch, int64_t now_uptime, weather_time_source_t src)
{
    s_clock.synced = true;
    s_clock.source = src;
    s_clock.synced_utc_epoch = utc_epoch;
    s_clock.synced_uptime_sec = now_uptime;
    if (!s_clock.tz_from_location) {
        s_clock.utc_offset_sec = weather_time_kyiv_utc_offset(utc_epoch);
        strncpy(s_clock.tz_name, "Europe/Kyiv", sizeof(s_clock.tz_name) - 1U);
        s_clock.tz_name[sizeof(s_clock.tz_name) - 1U] = '\0';
        strncpy(s_clock.tz_abbr, (s_clock.utc_offset_sec == 10800) ? "EEST" : "EET",
                sizeof(s_clock.tz_abbr) - 1U);
        s_clock.tz_abbr[sizeof(s_clock.tz_abbr) - 1U] = '\0';
    }

    struct timeval tv = {
        .tv_sec = (time_t)utc_epoch,
        .tv_usec = 0
    };
    (void)settimeofday(&tv, NULL);
}

static esp_err_t weather_http_event_handler(esp_http_client_event_t *evt)
{
    weather_http_rx_ctx_t *ctx = (weather_http_rx_ctx_t *)evt->user_data;
    if (ctx == NULL) {
        return ESP_OK;
    }

    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key != NULL && evt->header_value != NULL) {
        if (strcasecmp(evt->header_key, "Date") == 0) {
            size_t len = strlen(evt->header_value);
            if (len >= sizeof(ctx->http_date)) {
                len = sizeof(ctx->http_date) - 1U;
            }
            memcpy(ctx->http_date, evt->header_value, len);
            ctx->http_date[len] = '\0';
        }
    } else if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        if (ctx->len + (size_t)evt->data_len < ctx->buf_size) {
            memcpy(ctx->buf + ctx->len, evt->data, (size_t)evt->data_len);
            ctx->len += (size_t)evt->data_len;
            ctx->buf[ctx->len] = '\0';
        } else {
            ctx->overflowed = true;
        }
    }
    return ESP_OK;
}

static bool perform_sntp_sync(int64_t *out_utc_epoch)
{
    static const char *const k_sntp_servers[2] = {
        "pool.ntp.org",
        "time.google.com"
    };

    for (size_t i = 0U; i < 2U; ++i) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(k_sntp_servers[i]);

        esp_netif_sntp_deinit();
        esp_err_t err = esp_netif_sntp_init(&cfg);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "SNTP init (%s) failed: %s", k_sntp_servers[i], esp_err_to_name(err));
            continue;
        }

        err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(WEATHER_SNTP_TIMEOUT_MS));
        esp_netif_sntp_deinit();

        if (err == ESP_OK) {
            struct timeval tv = {0};
            gettimeofday(&tv, NULL);
            if ((int64_t)tv.tv_sec >= 1700000000LL) {
                *out_utc_epoch = (int64_t)tv.tv_sec;
                return true;
            }
        } else {
            ESP_LOGW(TAG, "SNTP sync (%s) timed out (%s)", k_sntp_servers[i], esp_err_to_name(err));
        }
    }

    return false;
}

typedef enum {
    FETCH_OK = 0,
    FETCH_TLS_BUSY,
    FETCH_ERR_NETWORK,
    FETCH_ERR_PARSE
} weather_fetch_status_t;

static weather_fetch_status_t perform_weather_fetch(const location_config_t *loc,
                                                    int64_t *out_http_date_utc,
                                                    bool *out_has_http_date)
{
    *out_has_http_date = false;
    *out_http_date_utc = 0;

    if (!geo_search_acquire_tls_lock(WEATHER_TLS_LOCK_WAIT_MS)) {
        ESP_LOGW(TAG, "TLS lock busy (city search active); deferring weather fetch");
        return FETCH_TLS_BUSY;
    }

    char url[WEATHER_URL_BUF_SIZE];
    int written = snprintf(
        url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast"
        "?latitude=%.4f&longitude=%.4f"
        "&hourly=temperature_2m,apparent_temperature,relative_humidity_2m,"
        "precipitation_probability,precipitation,weather_code,surface_pressure,"
        "wind_speed_10m,wind_direction_10m,is_day"
        "&timezone=auto&forecast_days=3&timeformat=unixtime",
        loc->latitude, loc->longitude);
    if (written <= 0 || (size_t)written >= sizeof(url)) {
        geo_search_release_tls_lock();
        return FETCH_ERR_NETWORK;
    }

    weather_http_rx_ctx_t rx = {
        .buf = s_rx_buf,
        .buf_size = sizeof(s_rx_buf),
        .len = 0U,
        .overflowed = false,
        .http_date = {0}
    };
    s_rx_buf[0] = '\0';

    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = WEATHER_HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = &weather_http_event_handler,
        .user_data = &rx,
        .buffer_size = 2048,
        .buffer_size_tx = 1024
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        geo_search_release_tls_lock();
        return FETCH_ERR_NETWORK;
    }

    esp_err_t err = esp_http_client_perform(client);
    int http_status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    geo_search_release_tls_lock();

    if (rx.http_date[0] != '\0') {
        int64_t parsed_date = 0;
        if (weather_time_parse_http_date(rx.http_date, &parsed_date) == ESP_OK) {
            *out_http_date_utc = parsed_date;
            *out_has_http_date = true;
        }
    }

    if (err != ESP_OK || http_status != 200 || rx.overflowed || rx.len == 0U) {
        ESP_LOGW(TAG, "Open-Meteo forecast HTTP failed: err=%s status=%d len=%u overflow=%d",
                 esp_err_to_name(err), http_status, (unsigned)rx.len, (int)rx.overflowed);
        return FETCH_ERR_NETWORK;
    }

    int64_t now_uptime = get_uptime_sec();
    int64_t fetched_utc = 0;
    if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (!weather_time_compute_utc(&s_clock, now_uptime, &fetched_utc) && *out_has_http_date) {
            fetched_utc = *out_http_date_utc;
        }
        xSemaphoreGive(s_state_mutex);
    }

    esp_err_t parse_err = weather_time_parse_open_meteo_json(
        s_rx_buf, loc, fetched_utc, now_uptime, &s_staging_forecast);
    if (parse_err != ESP_OK) {
        ESP_LOGW(TAG, "Open-Meteo forecast JSON parse failed (len=%u)", (unsigned)rx.len);
        return FETCH_ERR_PARSE;
    }

    if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        /* Apply HTTP Date fallback if clock was not yet synced via SNTP */
        if (!s_clock.synced && *out_has_http_date) {
            apply_synced_utc_locked(*out_http_date_utc, now_uptime, WEATHER_TIME_SRC_HTTP_DATE);
            s_staging_forecast.fetched_utc_epoch = *out_http_date_utc;
        }

        /* Update timezone from Open-Meteo response for configured location (FR-002) */
        s_clock.utc_offset_sec = s_staging_forecast.utc_offset_sec;
        s_clock.tz_from_location = true;
        strncpy(s_clock.tz_name, s_staging_forecast.tz_name, sizeof(s_clock.tz_name) - 1U);
        s_clock.tz_name[sizeof(s_clock.tz_name) - 1U] = '\0';
        strncpy(s_clock.tz_abbr, s_staging_forecast.tz_abbr, sizeof(s_clock.tz_abbr) - 1U);
        s_clock.tz_abbr[sizeof(s_clock.tz_abbr) - 1U] = '\0';

        s_forecast = s_staging_forecast;
        xSemaphoreGive(s_state_mutex);
    }

    return FETCH_OK;
}

static void check_and_log_validity_transition(void)
{
    weather_forecast_summary_t summary = {0};
    weather_time_get_forecast_summary(&summary);
    if (summary.validity != s_last_logged_validity) {
        ESP_LOGI(TAG, "Forecast validity changed: %s -> %s",
                 weather_time_validity_to_str(s_last_logged_validity),
                 weather_time_validity_to_str(summary.validity));
        s_last_logged_validity = summary.validity;
        weather_time_log_debug_status(false);
    }
}

/*
 * Background synchronization task (FR-008, FR-012).
 * Intentionally NOT subscribed to TWDT so event-driven ulTaskNotifyTake waits
 * yield cleanly to Idle without tripping the 10s TWDT timeout.
 */
static void weather_sync_task(void *arg)
{
    (void)arg;

    for (;;) {
        uint32_t flags = 0U;
        (void)xTaskNotifyWait(0U, UINT32_MAX, &flags, pdMS_TO_TICKS(WEATHER_IDLE_POLL_MS));

        bool manual_dump = ((flags & NOTIFY_MANUAL_SYNC_DUMP) != 0U);
        bool loc_changed = ((flags & NOTIFY_LOCATION_CHANGED) != 0U);
        bool inet_changed = ((flags & NOTIFY_INTERNET_CHANGED) != 0U);

        int64_t now_uptime = get_uptime_sec();
        bool inet_now = false;
        bool need_time_sync = false;
        bool need_weather_sync = false;

        location_config_t loc = {0};
        config_store_get_location(&loc);

        if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            inet_now = s_internet_available;
            if (loc_changed && !loc.configured) {
                s_clock.tz_from_location = false;
            }
            if (inet_now) {
                if (!s_clock.synced || inet_changed || manual_dump ||
                    now_uptime >= s_diag.next_time_sync_uptime_sec) {
                    need_time_sync = true;
                }
                if (loc.configured &&
                    (!s_forecast.has_data || loc_changed || inet_changed || manual_dump ||
                     now_uptime >= s_diag.next_weather_sync_uptime_sec)) {
                    need_weather_sync = true;
                }
            }
            if (need_time_sync || need_weather_sync) {
                s_diag.sync_in_progress = true;
            }
            xSemaphoreGive(s_state_mutex);
        }

        if (!inet_now) {
            check_and_log_validity_transition();
            if (manual_dump) {
                weather_time_log_debug_status(true);
            }
            continue;
        }

        bool time_ok = false;
        if (need_time_sync) {
            int64_t sntp_utc = 0;
            if (perform_sntp_sync(&sntp_utc)) {
                int64_t sync_up = get_uptime_sec();
                if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                    apply_synced_utc_locked(sntp_utc, sync_up, WEATHER_TIME_SRC_SNTP);
                    s_diag.next_time_sync_uptime_sec = sync_up + WEATHER_TIME_RESYNC_INTERVAL_SEC;
                    xSemaphoreGive(s_state_mutex);
                }
                time_ok = true;
                ESP_LOGI(TAG, "SNTP time synchronized (utc=%lld)", (long long)sntp_utc);
            }
        }

        bool weather_updated = false;
        if (need_weather_sync && loc.configured) {
            int64_t http_date_utc = 0;
            bool has_http_date = false;
            weather_fetch_status_t st = perform_weather_fetch(&loc, &http_date_utc, &has_http_date);
            int64_t done_up = get_uptime_sec();

            if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                if (st == FETCH_OK) {
                    s_diag.consecutive_failures = 0U;
                    s_diag.last_error[0] = '\0';
                    s_diag.next_weather_sync_uptime_sec = done_up + WEATHER_REFRESH_INTERVAL_SEC;
                    if (!time_ok && has_http_date && need_time_sync) {
                        apply_synced_utc_locked(http_date_utc, done_up, WEATHER_TIME_SRC_HTTP_DATE);
                        s_diag.next_time_sync_uptime_sec = done_up + WEATHER_TIME_RESYNC_INTERVAL_SEC;
                        time_ok = true;
                    }
                    weather_updated = true;
                } else if (st == FETCH_TLS_BUSY) {
                    /* Transient lock contention: retry shortly without incrementing failure counter */
                    s_diag.next_weather_sync_uptime_sec = done_up + WEATHER_TLS_BUSY_RETRY_SEC;
                } else {
                    s_diag.consecutive_failures++;
                    int64_t delay = backoff_delay_sec(s_diag.consecutive_failures);
                    s_diag.next_weather_sync_uptime_sec = done_up + delay;
                    (void)snprintf(s_diag.last_error, sizeof(s_diag.last_error),
                                   "%s (retry in %llds)",
                                   (st == FETCH_ERR_PARSE) ? "Forecast parse error" : "Open-Meteo HTTP error",
                                   (long long)delay);
                }
                xSemaphoreGive(s_state_mutex);
            }
        }

        if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            if (need_time_sync && !time_ok) {
                s_diag.next_time_sync_uptime_sec = get_uptime_sec() + 60LL;
                if (s_diag.last_error[0] == '\0') {
                    strncpy(s_diag.last_error, "SNTP sync timeout", sizeof(s_diag.last_error) - 1U);
                }
            }
            s_diag.sync_in_progress = false;
            xSemaphoreGive(s_state_mutex);
        }

        check_and_log_validity_transition();

        if (weather_updated || manual_dump) {
            weather_time_log_debug_status(true);
        } else if (time_ok) {
            weather_time_log_debug_status(false);
        }
    }
}

esp_err_t weather_time_init(void)
{
    if (s_state_mutex != NULL) {
        return ESP_OK;
    }

    s_state_mutex = xSemaphoreCreateMutex();
    if (s_state_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_clock, 0, sizeof(s_clock));
    memset(&s_forecast, 0, sizeof(s_forecast));
    memset(&s_diag, 0, sizeof(s_diag));
    s_internet_available = false;

    strncpy(s_clock.tz_name, "Europe/Kyiv", sizeof(s_clock.tz_name) - 1U);
    strncpy(s_clock.tz_abbr, "EET", sizeof(s_clock.tz_abbr) - 1U);
    s_clock.utc_offset_sec = 7200;

    BaseType_t ok = xTaskCreate(&weather_sync_task,
                                "weather_sync",
                                WEATHER_SYNC_TASK_STACK_BYTES,
                                NULL,
                                WEATHER_SYNC_TASK_PRIO,
                                &s_sync_task);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create weather_sync task");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "weather_time subsystem initialized");
    return ESP_OK;
}

void weather_time_notify_internet_changed(bool available)
{
    if (s_state_mutex == NULL) {
        return;
    }

    if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_internet_available = available;
        if (available) {
            s_diag.consecutive_failures = 0U;
        }
        xSemaphoreGive(s_state_mutex);
    }

    ESP_LOGI(TAG, "Internet status notification: %s", available ? "ONLINE" : "OFFLINE");

    if (s_sync_task != NULL) {
        (void)xTaskNotify(s_sync_task, NOTIFY_INTERNET_CHANGED, eSetBits);
    }
}

void weather_time_notify_location_changed(void)
{
    if (s_state_mutex == NULL) {
        return;
    }

    if (xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_diag.consecutive_failures = 0U;
        xSemaphoreGive(s_state_mutex);
    }

    ESP_LOGI(TAG, "Location changed notification received");

    if (s_sync_task != NULL) {
        (void)xTaskNotify(s_sync_task, NOTIFY_LOCATION_CHANGED, eSetBits);
    }
}

void weather_time_request_sync_and_dump(void)
{
    if (s_sync_task != NULL) {
        (void)xTaskNotify(s_sync_task, NOTIFY_MANUAL_SYNC_DUMP, eSetBits);
    }
}

void weather_time_get_clock_snapshot(weather_clock_state_t *out_clock,
                                     int64_t *out_now_utc,
                                     int32_t *out_effective_offset_sec)
{
    weather_clock_state_t clk = {0};
    int64_t now_up = get_uptime_sec();

    if (s_state_mutex != NULL && xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        clk = s_clock;
        xSemaphoreGive(s_state_mutex);
    }

    int64_t now_utc = 0;
    if (weather_time_compute_utc(&clk, now_up, &now_utc)) {
        int32_t eff_off = weather_time_effective_utc_offset(&clk, now_utc);
        if (!clk.tz_from_location) {
            clk.utc_offset_sec = eff_off;
            strncpy(clk.tz_abbr, (eff_off == 10800) ? "EEST" : "EET", sizeof(clk.tz_abbr) - 1U);
        }
        if (out_now_utc != NULL) {
            *out_now_utc = now_utc;
        }
        if (out_effective_offset_sec != NULL) {
            *out_effective_offset_sec = eff_off;
        }
    } else {
        if (out_now_utc != NULL) {
            *out_now_utc = 0;
        }
        if (out_effective_offset_sec != NULL) {
            *out_effective_offset_sec = clk.utc_offset_sec;
        }
    }

    if (out_clock != NULL) {
        *out_clock = clk;
    }
}

void weather_time_get_forecast_summary(weather_forecast_summary_t *out_summary)
{
    if (out_summary == NULL) {
        return;
    }
    memset(out_summary, 0, sizeof(*out_summary));
    out_summary->current_hour_index = -1;

    location_config_t loc = {0};
    config_store_get_location(&loc);

    int64_t now_up = get_uptime_sec();
    if (s_state_mutex == NULL || xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        return;
    }

    int64_t now_utc = 0;
    bool synced = weather_time_compute_utc(&s_clock, now_up, &now_utc);
    weather_validity_t val = weather_time_evaluate_validity(&s_forecast, now_utc, synced, &loc);

    out_summary->validity = val;
    out_summary->has_data = s_forecast.has_data;
    out_summary->sync_in_progress = s_diag.sync_in_progress;
    strncpy(out_summary->location_name,
            s_forecast.has_data ? s_forecast.location_name : (loc.configured ? loc.name : ""),
            sizeof(out_summary->location_name) - 1U);
    out_summary->latitude = s_forecast.has_data ? s_forecast.latitude : loc.latitude;
    out_summary->longitude = s_forecast.has_data ? s_forecast.longitude : loc.longitude;
    out_summary->hours_count = s_forecast.count;
    out_summary->fetched_utc_epoch = s_forecast.fetched_utc_epoch;
    out_summary->valid_from_utc = s_forecast.valid_from_utc;
    out_summary->valid_until_utc = s_forecast.valid_until_utc;
    out_summary->utc_offset_sec = s_forecast.has_data ? s_forecast.utc_offset_sec : s_clock.utc_offset_sec;
    strncpy(out_summary->last_error, s_diag.last_error, sizeof(out_summary->last_error) - 1U);

    if (val == WEATHER_VALIDITY_VALID && synced) {
        int idx = weather_time_find_hour_index(&s_forecast, now_utc);
        if (idx >= 0) {
            out_summary->has_current_hour = true;
            out_summary->current_hour_index = idx;
            out_summary->current_hour = s_forecast.points[idx];
        }
    }

    xSemaphoreGive(s_state_mutex);
}

esp_err_t weather_time_copy_forecast_snapshot(weather_forecast_snapshot_t *out_snapshot,
                                              weather_validity_t *out_validity,
                                              weather_sync_diagnostics_t *out_diag,
                                              int *out_current_hour_index)
{
    if (out_snapshot == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    location_config_t loc = {0};
    config_store_get_location(&loc);
    int64_t now_up = get_uptime_sec();

    if (s_state_mutex == NULL || xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    *out_snapshot = s_forecast;
    int64_t now_utc = 0;
    bool synced = weather_time_compute_utc(&s_clock, now_up, &now_utc);
    weather_validity_t val = weather_time_evaluate_validity(&s_forecast, now_utc, synced, &loc);

    if (out_validity != NULL) {
        *out_validity = val;
    }
    if (out_diag != NULL) {
        *out_diag = s_diag;
    }
    if (out_current_hour_index != NULL) {
        *out_current_hour_index = (val == WEATHER_VALIDITY_VALID && synced)
                                      ? weather_time_find_hour_index(&s_forecast, now_utc)
                                      : -1;
    }

    xSemaphoreGive(s_state_mutex);
    return ESP_OK;
}

void weather_time_log_debug_status(bool include_hourly_table)
{
    weather_clock_state_t clk = {0};
    int64_t now_utc = 0;
    int32_t eff_off = 0;
    weather_time_get_clock_snapshot(&clk, &now_utc, &eff_off);

    geo_internet_status_t inet = {0};
    geo_search_get_internet_status(&inet);

    if (clk.synced) {
        char local_str[24];
        weather_time_format_local_iso(now_utc, eff_off, true, ' ', local_str, sizeof(local_str));
        int off_h = eff_off / 3600;
        int off_m = (eff_off >= 0 ? eff_off : -eff_off) % 3600 / 60;
        ESP_LOGI(TAG, "[CLOCK] %s %s (UTC%+03d:%02d) | synced=1 src=%s | inet=%d",
                 local_str, clk.tz_abbr, off_h, off_m,
                 weather_time_source_to_str(clk.source), (int)inet.available);
    } else {
        ESP_LOGI(TAG, "[CLOCK] UNSYNCED | tz=%s | inet=%d", clk.tz_name, (int)inet.available);
    }

    weather_forecast_summary_t sum = {0};
    weather_time_get_forecast_summary(&sum);

    if (sum.has_data) {
        char valid_until_str[24];
        weather_time_format_local_iso(sum.valid_until_utc, sum.utc_offset_sec,
                                      true, ' ', valid_until_str, sizeof(valid_until_str));
        if (sum.has_current_hour) {
            const weather_hourly_point_t *p = &sum.current_hour;
            ESP_LOGI(TAG,
                     "[WEATHER] status=%s loc='%s' (%.4f,%.4f) | valid_until=%s | "
                     "now: %.1fC (feels %.1fC) WMO=%u hum=%u%% pop=%u%% precip=%.1fmm pres=%.1fhPa wind=%.1fkm/h@%udeg day=%u",
                     weather_time_validity_to_str(sum.validity),
                     sum.location_name, sum.latitude, sum.longitude, valid_until_str,
                     p->temp_x10 / 10.0, p->apparent_temp_x10 / 10.0,
                     (unsigned)p->weather_code, (unsigned)p->humidity_pct,
                     (unsigned)p->precip_prob_pct, p->precip_x10 / 10.0,
                     p->pressure_x10 / 10.0, p->wind_speed_x10 / 10.0,
                     (unsigned)p->wind_dir_deg, (unsigned)p->is_day);
        } else {
            ESP_LOGI(TAG, "[WEATHER] status=%s loc='%s' (%.4f,%.4f) | valid_until=%s | hours=%u",
                     weather_time_validity_to_str(sum.validity),
                     sum.location_name, sum.latitude, sum.longitude,
                     valid_until_str, (unsigned)sum.hours_count);
        }
    } else {
        ESP_LOGI(TAG, "[WEATHER] status=%s | err='%s'",
                 weather_time_validity_to_str(sum.validity), sum.last_error);
    }

    if (!include_hourly_table || !sum.has_data) {
        return;
    }

    /* Copy snapshot once (on weather_sync_task static staging? use heap? no, read point-by-point safely or static dump buf) */
    static weather_forecast_snapshot_t s_dump_copy;
    weather_validity_t dump_val = WEATHER_VALIDITY_UNAVAILABLE;
    if (weather_time_copy_forecast_snapshot(&s_dump_copy, &dump_val, NULL, NULL) != ESP_OK ||
        !s_dump_copy.has_data) {
        return;
    }

    ESP_LOGI(TAG, "=== 3-Day Hourly Forecast (%uh) for '%s' [%s] ===",
             (unsigned)s_dump_copy.count, s_dump_copy.location_name,
             weather_time_validity_to_str(dump_val));
    ESP_LOGI(TAG, "LocalTime        | Temp  | Feels | WMO | Hum | PoP | Rain | Press  | Wind       | D");

    for (uint8_t i = 0; i < s_dump_copy.count; ++i) {
        const weather_hourly_point_t *p = &s_dump_copy.points[i];
        char ts_str[20];
        weather_time_format_local_iso(p->timestamp_utc, s_dump_copy.utc_offset_sec,
                                      false, ' ', ts_str, sizeof(ts_str));
        ESP_LOGI(TAG, "%s | %5.1f | %5.1f | %3u | %3u%%| %3u%%| %4.1f | %6.1f | %4.1f@%3u | %u",
                 ts_str,
                 p->temp_x10 / 10.0,
                 p->apparent_temp_x10 / 10.0,
                 (unsigned)p->weather_code,
                 (unsigned)p->humidity_pct,
                 (unsigned)p->precip_prob_pct,
                 p->precip_x10 / 10.0,
                 p->pressure_x10 / 10.0,
                 p->wind_speed_x10 / 10.0,
                 (unsigned)p->wind_dir_deg,
                 (unsigned)p->is_day);

        if (((i + 1U) % 12U) == 0U) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

    char end_str[24];
    weather_time_format_local_iso(s_dump_copy.valid_until_utc, s_dump_copy.utc_offset_sec,
                                  true, ' ', end_str, sizeof(end_str));
    ESP_LOGI(TAG, "=== End Forecast (valid until %s) ===", end_str);
}

uint32_t weather_time_get_sync_stack_hwm_bytes(void)
{
    if (s_sync_task == NULL) {
        return 0U;
    }
    return (uint32_t)(uxTaskGetStackHighWaterMark(s_sync_task) * sizeof(StackType_t));
}
