#include "display_rlcd.h"
#include "display_drivers_priv.h"

#include <string.h>
#include <time.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "geo_search.h"
#include "sdkconfig.h"

static const char *TAG = "display_rlcd";

#define DISPLAY_TASK_STACK_BYTES        4096U
#define DISPLAY_TASK_PRIORITY           4U
#define DISPLAY_CMD_QUEUE_DEPTH         8U
#define DISPLAY_DATA_POLL_MS            500LL

/* Static DMA-capable packed framebuffer (15000 B) and static snapshots (zero stack/heap pressure, C1) */
DMA_ATTR static uint8_t s_fb[DISPLAY_FB_SIZE];
static display_canvas_t s_canvas;
static display_view_data_t s_view_data;
static weather_forecast_snapshot_t s_weather_snap;
static display_status_snapshot_t s_status;
static ft3269_gesture_fsm_t s_gesture_fsm;

static SemaphoreHandle_t s_state_mutex = NULL;
static QueueHandle_t s_cmd_queue = NULL;
static TaskHandle_t s_task_handle = NULL;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000LL;
}

static int64_t now_uptime_sec(void)
{
    return esp_timer_get_time() / 1000000LL;
}

static void epoch_to_tm_utc(int64_t epoch_sec, struct tm *out_tm)
{
    time_t t = (time_t)epoch_sec;
    gmtime_r(&t, out_tm);
}

/* Populate s_view_data from thread-safe snapshots of all subsystems (never blocks) */
static void collect_view_data(display_status_snapshot_t *cur_st,
                              bool touch_test_has_pt, uint16_t touch_test_x, uint16_t touch_test_y)
{
    memset(&s_view_data, 0, sizeof(s_view_data));

    /* 1. Clock */
    weather_clock_state_t clk = {0};
    int64_t now_utc = 0;
    int32_t eff_off = 0;
    weather_time_get_clock_snapshot(&clk, &now_utc, &eff_off);
    s_view_data.time_synced = clk.synced && (now_utc > 0);
    s_view_data.time_source = clk.source;
    strncpy(s_view_data.tz_abbr, clk.tz_abbr, sizeof(s_view_data.tz_abbr) - 1U);
    if (s_view_data.time_synced) {
        struct tm tm_loc;
        epoch_to_tm_utc(now_utc + eff_off, &tm_loc);
        s_view_data.year = (uint16_t)(tm_loc.tm_year + 1900);
        s_view_data.month = (uint8_t)(tm_loc.tm_mon + 1);
        s_view_data.day = (uint8_t)tm_loc.tm_mday;
        s_view_data.weekday = (uint8_t)tm_loc.tm_wday;
        s_view_data.hour = (uint8_t)tm_loc.tm_hour;
        s_view_data.minute = (uint8_t)tm_loc.tm_min;
        s_view_data.second = (uint8_t)tm_loc.tm_sec;
    }

    /* 2. Indoor Climate (HDC1080) */
    hdc1080_snapshot_t sens = {0};
    hdc1080_get_snapshot(&sens);
    s_view_data.sensor_state = sens.state;
    s_view_data.sensor_valid = sens.valid;
    s_view_data.indoor_temp_x10 = sens.reading.temp_x10;
    s_view_data.indoor_rh_x10 = sens.reading.humidity_x10;
    s_view_data.sensor_low_voltage = sens.low_voltage;

    /* 3. Location */
    location_config_t loc = {0};
    config_store_get_location(&loc);
    s_view_data.location_configured = loc.configured;
    strncpy(s_view_data.location_name, loc.name, sizeof(s_view_data.location_name) - 1U);

    /* 4. Weather Forecast (using static s_weather_snap, never stack-allocated) */
    weather_validity_t validity = WEATHER_VALIDITY_UNAVAILABLE;
    weather_sync_diagnostics_t wdiag = {0};
    int cur_idx = -1;
    memset(&s_weather_snap, 0, sizeof(s_weather_snap));
    (void)weather_time_copy_forecast_snapshot(&s_weather_snap, &validity, &wdiag, &cur_idx);

    s_view_data.weather_validity = validity;
    s_view_data.weather_has_data = s_weather_snap.has_data;
    s_view_data.weather_syncing = wdiag.sync_in_progress;
    s_view_data.weather_fetched_utc = s_weather_snap.fetched_utc_epoch;

    if (s_weather_snap.has_data && s_weather_snap.count > 0U) {
        int base_idx = (cur_idx >= 0 && cur_idx < (int)s_weather_snap.count) ? cur_idx : 0;
        s_view_data.has_current = true;
        s_view_data.current = s_weather_snap.points[base_idx];

        /* Main strip: +3h, +6h, +9h, +12h */
        for (uint8_t i = 0U; i < DISPLAY_STRIP_SLOTS; ++i) {
            int idx = base_idx + ((int)(i + 1U) * 3);
            if (idx >= (int)s_weather_snap.count) {
                break;
            }
            const weather_hourly_point_t *p = &s_weather_snap.points[idx];
            struct tm pt_tm;
            epoch_to_tm_utc(p->timestamp_utc + s_weather_snap.utc_offset_sec, &pt_tm);
            s_view_data.strip[s_view_data.strip_count].hour_local = (uint8_t)pt_tm.tm_hour;
            s_view_data.strip[s_view_data.strip_count].temp_x10 = p->temp_x10;
            s_view_data.strip[s_view_data.strip_count].precip_prob_pct = p->precip_prob_pct;
            s_view_data.strip[s_view_data.strip_count].weather_code = p->weather_code;
            s_view_data.strip[s_view_data.strip_count].is_day = p->is_day;
            s_view_data.strip_count++;
        }

        /* Screen 2 hourly grid: 8 slots in 3h steps (24h) */
        for (uint8_t i = 0U; i < DISPLAY_HOURLY_SLOTS; ++i) {
            int idx = base_idx + ((int)i * 3);
            if (idx >= (int)s_weather_snap.count) {
                break;
            }
            const weather_hourly_point_t *p = &s_weather_snap.points[idx];
            struct tm pt_tm;
            epoch_to_tm_utc(p->timestamp_utc + s_weather_snap.utc_offset_sec, &pt_tm);
            s_view_data.hourly[s_view_data.hourly_count].hour_local = (uint8_t)pt_tm.tm_hour;
            s_view_data.hourly[s_view_data.hourly_count].temp_x10 = p->temp_x10;
            s_view_data.hourly[s_view_data.hourly_count].precip_prob_pct = p->precip_prob_pct;
            s_view_data.hourly[s_view_data.hourly_count].weather_code = p->weather_code;
            s_view_data.hourly[s_view_data.hourly_count].is_day = p->is_day;
            s_view_data.hourly_count++;
        }

        /* Screen 2 3-day daily summary grouped by local calendar day */
        uint8_t d_cnt = 0U;
        uint8_t prev_day = 0xFFU;
        for (uint8_t i = 0U; i < s_weather_snap.count; ++i) {
            const weather_hourly_point_t *p = &s_weather_snap.points[i];
            struct tm pt_tm;
            epoch_to_tm_utc(p->timestamp_utc + s_weather_snap.utc_offset_sec, &pt_tm);
            uint8_t cur_day = (uint8_t)pt_tm.tm_mday;
            if (cur_day != prev_day) {
                if (d_cnt >= DISPLAY_DAILY_SLOTS) {
                    break;
                }
                display_daily_summary_t *ds = &s_view_data.daily[d_cnt];
                ds->day = cur_day;
                ds->month = (uint8_t)(pt_tm.tm_mon + 1);
                ds->weekday = (uint8_t)pt_tm.tm_wday;
                ds->temp_min_x10 = p->temp_x10;
                ds->temp_max_x10 = p->temp_x10;
                ds->max_precip_prob_pct = p->precip_prob_pct;
                ds->precip_sum_x10 = p->precip_x10;
                ds->dominant_wmo_code = p->weather_code;
                prev_day = cur_day;
                d_cnt++;
            } else if (d_cnt > 0U) {
                display_daily_summary_t *ds = &s_view_data.daily[d_cnt - 1U];
                if (p->temp_x10 < ds->temp_min_x10) ds->temp_min_x10 = p->temp_x10;
                if (p->temp_x10 > ds->temp_max_x10) ds->temp_max_x10 = p->temp_x10;
                if (p->precip_prob_pct > ds->max_precip_prob_pct) ds->max_precip_prob_pct = p->precip_prob_pct;
                uint32_t sum = (uint32_t)ds->precip_sum_x10 + (uint32_t)p->precip_x10;
                ds->precip_sum_x10 = (sum > 65535U) ? 65535U : (uint16_t)sum;
                if (pt_tm.tm_hour == 12 || p->weather_code > ds->dominant_wmo_code) {
                    ds->dominant_wmo_code = p->weather_code;
                }
            }
        }
        s_view_data.daily_count = d_cnt;
    }

    /* 5. Wi-Fi & System */
    wifi_runtime_status_t wst = {0};
    wifi_manager_get_status(&wst);
    geo_internet_status_t inet = {0};
    geo_search_get_internet_status(&inet);

    s_view_data.wifi_state = wst.fsm_state;
    s_view_data.sta_connected = wst.sta_connected;
    s_view_data.internet_available = inet.available;
    strncpy(s_view_data.sta_ssid, wst.sta_ssid, sizeof(s_view_data.sta_ssid) - 1U);
    strncpy(s_view_data.sta_ip, wst.sta_ip, sizeof(s_view_data.sta_ip) - 1U);
    s_view_data.sta_rssi = wst.sta_rssi;
    s_view_data.ap_clients = wst.ap_client_count;
    strncpy(s_view_data.ap_ip, wst.ap_ip, sizeof(s_view_data.ap_ip) - 1U);
    s_view_data.uptime_sec = (uint32_t)now_uptime_sec();
    s_view_data.free_heap_bytes = esp_get_free_heap_size();

    /* 6. Display & Touch Diagnostics */
    s_view_data.disp_state = cur_st->state;
    s_view_data.disp_power_mode = cur_st->power_mode;
    s_view_data.refresh_count = cur_st->refresh_count;
    s_view_data.disp_err_count = cur_st->err_count;
    s_view_data.touch_state = cur_st->touch_state;
    s_view_data.touch_chip_id = cur_st->touch_chip_id;
    s_view_data.touch_count = cur_st->touch_count;
    s_view_data.touch_test_has_point = touch_test_has_pt;
    s_view_data.touch_test_x = touch_test_x;
    s_view_data.touch_test_y = touch_test_y;
}

static void publish_status(const display_status_snapshot_t *local_st)
{
    if (s_state_mutex != NULL && xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_status = *local_st;
        xSemaphoreGive(s_state_mutex);
    }
}

static int64_t current_utc_if_synced(void)
{
    weather_clock_state_t clk = {0};
    int64_t utc = 0;
    int32_t off = 0;
    weather_time_get_clock_snapshot(&clk, &utc, &off);
    return (clk.synced && utc > 0) ? utc : 0;
}

static void flush_current_view(display_status_snapshot_t *st,
                               bool use_hpm,
                               int64_t *last_interactive_ms,
                               bool touch_test_has_pt, uint16_t touch_test_x, uint16_t touch_test_y,
                               uint32_t *last_sig, bool *has_sig)
{
    if (st->state == DISPLAY_STATE_SLEEP) {
        return;
    }

    collect_view_data(st, touch_test_has_pt, touch_test_x, touch_test_y);
    uint32_t sig = display_ui_compute_signature(st->active_screen, st->test_pattern, &s_view_data);

    if (use_hpm && st->power_mode != DISPLAY_POWER_HPM) {
        if (st7305_driver_set_power_mode(DISPLAY_POWER_HPM) == ESP_OK) {
            st->power_mode = DISPLAY_POWER_HPM;
        }
    }

    display_ui_render(&s_canvas, st->active_screen, st->test_pattern, &s_view_data);
    esp_err_t err = st7305_driver_flush(s_fb, DISPLAY_FB_SIZE);
    if (err == ESP_OK) {
        s_canvas.dirty = false;
        st->refresh_count++;
        st->last_refresh_uptime_sec = now_uptime_sec();
        st->last_refresh_utc_epoch = current_utc_if_synced();
        if (st->state == DISPLAY_STATE_ERROR) {
            st->state = (st->active_screen == DISPLAY_SCREEN_TEST) ? DISPLAY_STATE_TEST : DISPLAY_STATE_READY;
        }
        *last_sig = sig;
        *has_sig = true;
        if (use_hpm) {
            *last_interactive_ms = now_ms();
        }
    } else {
        st->err_count++;
        st->state = DISPLAY_STATE_ERROR;
        ESP_LOGW(TAG, "Display flush error #%lu: %s", (unsigned long)st->err_count, esp_err_to_name(err));
    }
    publish_status(st);
}

static void display_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    display_status_snapshot_t st;
    memset(&st, 0, sizeof(st));
    st.width = DISPLAY_WIDTH;
    st.height = DISPLAY_HEIGHT;
    st.state = DISPLAY_STATE_UNINITIALIZED;
    st.power_mode = DISPLAY_POWER_HPM;
    st.active_screen = DISPLAY_SCREEN_MAIN;
    st.test_pattern = DISPLAY_TEST_NONE;
    st.touch_state = FT3269_STATE_UNINITIALIZED;

    st7305_canvas_init(&s_canvas, s_fb, sizeof(s_fb));
    st7305_canvas_clear(&s_canvas, 0x00U);
    ft3269_core_gesture_reset(&s_gesture_fsm);

    /* 1. Initialize ST7305 display (non-fatal on failure, FR-011) */
    if (st7305_driver_init() == ESP_OK) {
        st.state = DISPLAY_STATE_READY;
        st.power_mode = DISPLAY_POWER_HPM;
    } else {
        st.state = DISPLAY_STATE_ERROR;
        st.err_count++;
        ESP_LOGW(TAG, "ST7305 display init failed — continuing in degraded mode");
    }
    (void)esp_task_wdt_reset();

    /* 2. Initialize FT3269 touch (non-fatal & isolated from ST7305, FR-011) */
    uint8_t chip_id = 0U;
    if (ft3269_driver_init(&chip_id) == ESP_OK) {
        ft3269_core_health_on_success(&st, chip_id);
    } else {
        ft3269_core_health_on_not_found(&st);
    }
    (void)esp_task_wdt_reset();

    bool touch_test_has_pt = false;
    uint16_t touch_test_x = 0U;
    uint16_t touch_test_y = 0U;
    uint32_t last_sig = 0U;
    bool has_sig = false;

    int64_t t_now = now_ms();
    int64_t last_interactive_ms = t_now;
    int64_t last_activity_ms = t_now;
    int64_t last_data_check_ms = t_now;
    int64_t last_touch_recovery_ms = t_now;

    /* Initial clean render & flush of Screen 1 (SC-001 < 3s) */
    if (st.state == DISPLAY_STATE_READY) {
        flush_current_view(&st, true, &last_interactive_ms,
                           touch_test_has_pt, touch_test_x, touch_test_y,
                           &last_sig, &has_sig);
    } else {
        publish_status(&st);
    }

    for (;;) {
        display_cmd_t cmd;
        bool got_cmd = (xQueueReceive(s_cmd_queue, &cmd, pdMS_TO_TICKS(CONFIG_DISPLAY_TOUCH_POLL_MS)) == pdTRUE);
        (void)esp_task_wdt_reset();
        t_now = now_ms();

        bool force_flush = false;
        bool interactive_flush = false;

        /* --- Handle queued Web UI / App commands --- */
        if (got_cmd) {
            switch (cmd.type) {
            case DISPLAY_CMD_REFRESH:
                if (st.state == DISPLAY_STATE_SLEEP) {
                    if (st7305_driver_wake() == ESP_OK) {
                        st.state = DISPLAY_STATE_READY;
                        st.power_mode = DISPLAY_POWER_HPM;
                    }
                }
                force_flush = true;
                interactive_flush = true;
                break;

            case DISPLAY_CMD_SLEEP:
                if (st.state != DISPLAY_STATE_SLEEP) {
                    if (st7305_driver_sleep() == ESP_OK) {
                        st.state = DISPLAY_STATE_SLEEP;
                        st.power_mode = DISPLAY_POWER_SLEEP;
                        st.active_screen = DISPLAY_SCREEN_MAIN;
                        st.test_pattern = DISPLAY_TEST_NONE;
                        publish_status(&st);
                    } else {
                        st.err_count++;
                        st.state = DISPLAY_STATE_ERROR;
                        publish_status(&st);
                    }
                }
                break;

            case DISPLAY_CMD_WAKE:
                if (st.state == DISPLAY_STATE_SLEEP) {
                    if (st7305_driver_wake() == ESP_OK) {
                        st.state = DISPLAY_STATE_READY;
                        st.power_mode = DISPLAY_POWER_HPM;
                        st.active_screen = DISPLAY_SCREEN_MAIN;
                        st.test_pattern = DISPLAY_TEST_NONE;
                        last_activity_ms = t_now;
                        force_flush = true;
                        interactive_flush = true;
                    } else {
                        st.err_count++;
                        st.state = DISPLAY_STATE_ERROR;
                        publish_status(&st);
                    }
                }
                break;

            case DISPLAY_CMD_REINIT:
                if (st7305_driver_reinit() == ESP_OK) {
                    st.state = DISPLAY_STATE_READY;
                    st.power_mode = DISPLAY_POWER_HPM;
                    st.active_screen = DISPLAY_SCREEN_MAIN;
                    st.test_pattern = DISPLAY_TEST_NONE;
                    has_sig = false;
                    force_flush = true;
                    interactive_flush = true;
                } else {
                    st.state = DISPLAY_STATE_ERROR;
                    st.err_count++;
                }
                if (ft3269_driver_init(&chip_id) == ESP_OK) {
                    ft3269_core_health_on_success(&st, chip_id);
                    ft3269_core_gesture_reset(&s_gesture_fsm);
                } else {
                    ft3269_core_health_on_not_found(&st);
                    ft3269_core_gesture_reset(&s_gesture_fsm);
                }
                last_touch_recovery_ms = t_now;
                publish_status(&st);
                break;

            case DISPLAY_CMD_SET_SCREEN:
                if (cmd.screen == DISPLAY_SCREEN_MAIN ||
                    cmd.screen == DISPLAY_SCREEN_FORECAST ||
                    cmd.screen == DISPLAY_SCREEN_SYSTEM) {
                    if (st.state == DISPLAY_STATE_SLEEP) {
                        (void)st7305_driver_wake();
                    }
                    st.state = DISPLAY_STATE_READY;
                    st.active_screen = cmd.screen;
                    st.test_pattern = DISPLAY_TEST_NONE;
                    last_activity_ms = t_now;
                    force_flush = true;
                    interactive_flush = true;
                }
                break;

            case DISPLAY_CMD_START_TEST:
                if (cmd.pattern >= DISPLAY_TEST_WHITE && cmd.pattern < DISPLAY_TEST_COUNT) {
                    if (st.state == DISPLAY_STATE_SLEEP) {
                        (void)st7305_driver_wake();
                    }
                    st.state = DISPLAY_STATE_TEST;
                    st.active_screen = DISPLAY_SCREEN_TEST;
                    st.test_pattern = cmd.pattern;
                    touch_test_has_pt = false;
                    last_activity_ms = t_now;
                    force_flush = true;
                    interactive_flush = true;
                }
                break;

            case DISPLAY_CMD_EXIT_TEST:
                if (st.active_screen == DISPLAY_SCREEN_TEST) {
                    st.state = DISPLAY_STATE_READY;
                    st.active_screen = DISPLAY_SCREEN_MAIN;
                    st.test_pattern = DISPLAY_TEST_NONE;
                    touch_test_has_pt = false;
                    last_activity_ms = t_now;
                    force_flush = true;
                    interactive_flush = true;
                }
                break;

            default:
                break;
            }
        }

        /* --- Poll FT3269 Touch or Recover (FR-006, FR-011) --- */
        if (st.touch_state == FT3269_STATE_OK) {
            bool skip = (s_gesture_fsm.state == FT3269_GFSM_IDLE) && ft3269_driver_can_skip_poll();
            if (!skip) {
                bool pressed = false;
                uint16_t raw_x = 0U;
                uint16_t raw_y = 0U;
                esp_err_t terr = ft3269_driver_read_point(&pressed, &raw_x, &raw_y);
                if (terr == ESP_OK) {
                    st.touch_consecutive_errors = 0U;
                    uint16_t lx = 0U;
                    uint16_t ly = 0U;
                    if (pressed) {
                        ft3269_core_map_landscape(raw_x, raw_y, &lx, &ly);
                        /* Live crosshair update in DISPLAY_TEST_TOUCH */
                        if (st.active_screen == DISPLAY_SCREEN_TEST &&
                            st.test_pattern == DISPLAY_TEST_TOUCH) {
                            if (!touch_test_has_pt || lx != touch_test_x || ly != touch_test_y) {
                                touch_test_has_pt = true;
                                touch_test_x = lx;
                                touch_test_y = ly;
                                last_activity_ms = t_now;
                                force_flush = true;
                                interactive_flush = true;
                            }
                        }
                    }

                    ft3269_gesture_t gest = ft3269_core_gesture_step(
                        &s_gesture_fsm, pressed, lx, ly, t_now, st.state == DISPLAY_STATE_SLEEP);

                    if (gest != FT3269_GESTURE_NONE) {
                        st.touch_count++;
                        st.last_touch_x = s_gesture_fsm.last_x;
                        st.last_touch_y = s_gesture_fsm.last_y;
                        st.last_touch_uptime_sec = now_uptime_sec();
                        st.last_touch_utc_epoch = current_utc_if_synced();
                        last_activity_ms = t_now;

                        if (gest == FT3269_GESTURE_WAKE) {
                            ESP_LOGI(TAG, "Touch wake from sleep at (%u,%u)", st.last_touch_x, st.last_touch_y);
                            if (st7305_driver_wake() == ESP_OK) {
                                st.state = DISPLAY_STATE_READY;
                                st.power_mode = DISPLAY_POWER_HPM;
                                st.active_screen = DISPLAY_SCREEN_MAIN;
                                st.test_pattern = DISPLAY_TEST_NONE;
                                force_flush = true;
                                interactive_flush = true;
                            }
                        } else if (gest == FT3269_GESTURE_LONG_PRESS) {
                            if (st.active_screen == DISPLAY_SCREEN_TEST) {
                                ESP_LOGI(TAG, "Long press -> exit test mode");
                                st.state = DISPLAY_STATE_READY;
                                st.active_screen = DISPLAY_SCREEN_MAIN;
                                st.test_pattern = DISPLAY_TEST_NONE;
                                touch_test_has_pt = false;
                            } else {
                                ESP_LOGI(TAG, "Long press -> manual refresh + weather/time sync");
                                weather_time_request_sync_and_dump();
                            }
                            force_flush = true;
                            interactive_flush = true;
                        } else if (gest == FT3269_GESTURE_SHORT_TAP) {
                            if (st.active_screen == DISPLAY_SCREEN_TEST) {
                                if (st.test_pattern != DISPLAY_TEST_TOUCH) {
                                    st.test_pattern = display_ui_next_test_pattern(st.test_pattern);
                                    touch_test_has_pt = false;
                                }
                            } else {
                                st.active_screen = display_ui_next_screen(st.active_screen);
                            }
                            force_flush = true;
                            interactive_flush = true;
                        }
                        publish_status(&st);
                    }
                } else {
                    ft3269_core_health_on_error(&st);
                    if (st.touch_state == FT3269_STATE_COMM_ERROR) {
                        ESP_LOGW(TAG, "FT3269 entered COMM_ERROR after %u failures (retry in %d ms)",
                                 FT3269_ERROR_THRESHOLD, CONFIG_DISPLAY_TOUCH_RECOVERY_MS);
                        ft3269_core_gesture_reset(&s_gesture_fsm);
                        last_touch_recovery_ms = t_now;
                        publish_status(&st);
                    }
                }
            }
        } else if ((t_now - last_touch_recovery_ms) >= (int64_t)CONFIG_DISPLAY_TOUCH_RECOVERY_MS) {
            last_touch_recovery_ms = t_now;
            if (ft3269_driver_probe(&chip_id) == ESP_OK) {
                ft3269_core_health_on_success(&st, chip_id);
                ft3269_core_gesture_reset(&s_gesture_fsm);
                ESP_LOGI(TAG, "FT3269 touch recovered (chip_id=0x%02X)", chip_id);
                publish_status(&st);
            } else {
                ft3269_core_health_on_not_found(&st);
                publish_status(&st);
            }
        }

        /* --- Auto-return timers (30s secondary screen, 60s test mode) --- */
        if (st.state != DISPLAY_STATE_SLEEP) {
            if (st.active_screen == DISPLAY_SCREEN_TEST &&
                (t_now - last_activity_ms) >= ((int64_t)CONFIG_DISPLAY_TEST_AUTO_EXIT_SEC * 1000LL)) {
                ESP_LOGI(TAG, "Test mode auto-exit after %ds inactivity", CONFIG_DISPLAY_TEST_AUTO_EXIT_SEC);
                st.state = DISPLAY_STATE_READY;
                st.active_screen = DISPLAY_SCREEN_MAIN;
                st.test_pattern = DISPLAY_TEST_NONE;
                touch_test_has_pt = false;
                force_flush = true;
                interactive_flush = true;
            } else if ((st.active_screen == DISPLAY_SCREEN_FORECAST || st.active_screen == DISPLAY_SCREEN_SYSTEM) &&
                       (t_now - last_activity_ms) >= ((int64_t)CONFIG_DISPLAY_AUTO_RETURN_SEC * 1000LL)) {
                ESP_LOGI(TAG, "Auto-return to Main screen after %ds inactivity", CONFIG_DISPLAY_AUTO_RETURN_SEC);
                st.active_screen = DISPLAY_SCREEN_MAIN;
                force_flush = true;
                interactive_flush = true;
            }
        }

        /* --- Periodic 500ms dirty-signature check & coalesced refresh (FR-007) --- */
        if (force_flush) {
            flush_current_view(&st, interactive_flush, &last_interactive_ms,
                               touch_test_has_pt, touch_test_x, touch_test_y,
                               &last_sig, &has_sig);
            last_data_check_ms = t_now;
        } else if (st.state == DISPLAY_STATE_READY &&
                   (t_now - last_data_check_ms) >= DISPLAY_DATA_POLL_MS) {
            last_data_check_ms = t_now;
            collect_view_data(&st, touch_test_has_pt, touch_test_x, touch_test_y);
            uint32_t sig = display_ui_compute_signature(st.active_screen, st.test_pattern, &s_view_data);
            if (!has_sig || sig != last_sig) {
                flush_current_view(&st, false, &last_interactive_ms,
                                   touch_test_has_pt, touch_test_x, touch_test_y,
                                   &last_sig, &has_sig);
            }
        }

        /* --- Transition ST7305 HPM -> LPM (0x39, 1 Hz AC) after idle delay (FR-002, FR-009) --- */
        if ((st.state == DISPLAY_STATE_READY || st.state == DISPLAY_STATE_TEST) &&
            st.power_mode == DISPLAY_POWER_HPM &&
            (t_now - last_interactive_ms) >= (int64_t)CONFIG_DISPLAY_LPM_IDLE_MS) {
            if (st7305_driver_set_power_mode(DISPLAY_POWER_LPM) == ESP_OK) {
                st.power_mode = DISPLAY_POWER_LPM;
                publish_status(&st);
            }
        }
    }
}

esp_err_t display_rlcd_init(void)
{
    if (s_task_handle != NULL) {
        return ESP_OK;
    }

    s_state_mutex = xSemaphoreCreateMutex();
    if (s_state_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_cmd_queue = xQueueCreate(DISPLAY_CMD_QUEUE_DEPTH, sizeof(display_cmd_t));
    if (s_cmd_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_status, 0, sizeof(s_status));
    s_status.width = DISPLAY_WIDTH;
    s_status.height = DISPLAY_HEIGHT;
    s_status.state = DISPLAY_STATE_UNINITIALIZED;
    s_status.touch_state = FT3269_STATE_UNINITIALIZED;

    BaseType_t ok = xTaskCreate(display_task, "display_task",
                                DISPLAY_TASK_STACK_BYTES, NULL,
                                DISPLAY_TASK_PRIORITY, &s_task_handle);
    if (ok != pdPASS) {
        s_task_handle = NULL;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Display RLCD service started (Osptek YDP420HT004-V3 400x300, stack=%u B)",
             (unsigned)DISPLAY_TASK_STACK_BYTES);
    return ESP_OK;
}

void display_rlcd_get_status(display_status_snapshot_t *out_status)
{
    if (out_status == NULL) {
        return;
    }
    if (s_state_mutex != NULL && xSemaphoreTake(s_state_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        *out_status = s_status;
        xSemaphoreGive(s_state_mutex);
    } else {
        memset(out_status, 0, sizeof(*out_status));
    }
}

esp_err_t display_rlcd_post_cmd(const display_cmd_t *cmd)
{
    if (cmd == NULL || s_cmd_queue == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xQueueSend(s_cmd_queue, cmd, 0) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

uint32_t display_rlcd_get_task_stack_hwm_bytes(void)
{
    if (s_task_handle == NULL) {
        return 0U;
    }
    return (uint32_t)(uxTaskGetStackHighWaterMark(s_task_handle) * sizeof(StackType_t));
}

void display_rlcd_log_status(void)
{
    display_status_snapshot_t st = {0};
    display_rlcd_get_status(&st);
    ESP_LOGI(TAG,
             "[DISPLAY] state=%s(%s) screen=%s test=%s res=%ux%u refreshes=%lu errs=%lu last_ok=%llds | "
             "[TOUCH] FT3269 state=%s id=0x%02X taps=%lu errs=%lu last=(%u,%u)",
             display_state_to_str(st.state),
             display_power_mode_to_str(st.power_mode),
             display_screen_to_str(st.active_screen),
             display_test_to_str(st.test_pattern),
             (unsigned)st.width, (unsigned)st.height,
             (unsigned long)st.refresh_count, (unsigned long)st.err_count,
             (long long)st.last_refresh_uptime_sec,
             ft3269_state_to_str(st.touch_state),
             (unsigned)st.touch_chip_id,
             (unsigned long)st.touch_count, (unsigned long)st.touch_err_count,
             (unsigned)st.last_touch_x, (unsigned)st.last_touch_y);
}
