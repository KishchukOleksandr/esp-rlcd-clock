#include "web_server.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "config_store.h"
#include "display_rlcd.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "geo_search.h"
#include "hdc1080.h"
#include "weather_time.h"
#include "wifi_manager.h"

static const char *TAG = "web_server";

#define HTTP_MAX_POST_BODY_LEN  256U

/* Embedded static assets from components/web_server/assets/ (EMBED_TXTFILES) */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");
extern const uint8_t style_css_start[]  asm("_binary_style_css_start");
extern const uint8_t style_css_end[]    asm("_binary_style_css_end");
extern const uint8_t app_js_start[]     asm("_binary_app_js_start");
extern const uint8_t app_js_end[]       asm("_binary_app_js_end");

static httpd_handle_t s_server = NULL;

esp_err_t web_server_parse_sta_connect_json(const char *json_str,
                                            char *out_ssid, size_t ssid_buf_len,
                                            char *out_pass, size_t pass_buf_len)
{
    if (json_str == NULL || out_ssid == NULL || out_pass == NULL ||
        ssid_buf_len <= WIFI_SSID_MAX_LEN || pass_buf_len <= WIFI_PASS_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const cJSON *ssid_item = cJSON_GetObjectItemCaseSensitive(root, "ssid");
    const cJSON *pass_item = cJSON_GetObjectItemCaseSensitive(root, "password");

    if (!cJSON_IsString(ssid_item) || ssid_item->valuestring == NULL) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    const char *ssid_val = ssid_item->valuestring;
    const char *pass_val = "";
    if (pass_item != NULL && !cJSON_IsNull(pass_item)) {
        if (!cJSON_IsString(pass_item) || pass_item->valuestring == NULL) {
            cJSON_Delete(root);
            return ESP_ERR_INVALID_ARG;
        }
        pass_val = pass_item->valuestring;
    }

    if (!config_store_validate_ssid(ssid_val) ||
        !config_store_validate_password(pass_val, true)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    strncpy(out_ssid, ssid_val, WIFI_SSID_MAX_LEN);
    out_ssid[WIFI_SSID_MAX_LEN] = '\0';
    strncpy(out_pass, pass_val, WIFI_PASS_MAX_LEN);
    out_pass[WIFI_PASS_MAX_LEN] = '\0';

    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t web_server_parse_ap_password_json(const char *json_str,
                                            char *out_pass, size_t pass_buf_len)
{
    if (json_str == NULL || out_pass == NULL || pass_buf_len <= WIFI_PASS_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const cJSON *pass_item = cJSON_GetObjectItemCaseSensitive(root, "password");
    if (!cJSON_IsString(pass_item) || pass_item->valuestring == NULL ||
        !config_store_validate_password(pass_item->valuestring, false)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    strncpy(out_pass, pass_item->valuestring, WIFI_PASS_MAX_LEN);
    out_pass[WIFI_PASS_MAX_LEN] = '\0';

    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t web_server_parse_display_action_json(const char *json_str, display_cmd_t *out_cmd)
{
    if (json_str == NULL || out_cmd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const cJSON *action_item = cJSON_GetObjectItemCaseSensitive(root, "action");
    if (!cJSON_IsString(action_item) || action_item->valuestring == NULL) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    const char *act = action_item->valuestring;
    memset(out_cmd, 0, sizeof(*out_cmd));
    esp_err_t res = ESP_OK;

    if (strcmp(act, "refresh") == 0) {
        out_cmd->type = DISPLAY_CMD_REFRESH;
    } else if (strcmp(act, "sleep") == 0) {
        out_cmd->type = DISPLAY_CMD_SLEEP;
    } else if (strcmp(act, "wake") == 0) {
        out_cmd->type = DISPLAY_CMD_WAKE;
    } else if (strcmp(act, "reinit") == 0) {
        out_cmd->type = DISPLAY_CMD_REINIT;
    } else if (strcmp(act, "exit_test") == 0) {
        out_cmd->type = DISPLAY_CMD_EXIT_TEST;
    } else if (strcmp(act, "screen") == 0) {
        const cJSON *scr_item = cJSON_GetObjectItemCaseSensitive(root, "screen");
        if (!cJSON_IsString(scr_item) || scr_item->valuestring == NULL) {
            res = ESP_ERR_INVALID_ARG;
        } else if (strcmp(scr_item->valuestring, "main") == 0) {
            out_cmd->type = DISPLAY_CMD_SET_SCREEN;
            out_cmd->screen = DISPLAY_SCREEN_MAIN;
        } else if (strcmp(scr_item->valuestring, "forecast") == 0) {
            out_cmd->type = DISPLAY_CMD_SET_SCREEN;
            out_cmd->screen = DISPLAY_SCREEN_FORECAST;
        } else if (strcmp(scr_item->valuestring, "system") == 0) {
            out_cmd->type = DISPLAY_CMD_SET_SCREEN;
            out_cmd->screen = DISPLAY_SCREEN_SYSTEM;
        } else {
            res = ESP_ERR_INVALID_ARG;
        }
    } else if (strcmp(act, "test") == 0) {
        const cJSON *pat_item = cJSON_GetObjectItemCaseSensitive(root, "pattern");
        if (!cJSON_IsString(pat_item) || pat_item->valuestring == NULL) {
            res = ESP_ERR_INVALID_ARG;
        } else if (strcmp(pat_item->valuestring, "white") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_WHITE;
        } else if (strcmp(pat_item->valuestring, "black") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_BLACK;
        } else if (strcmp(pat_item->valuestring, "border") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_BORDER;
        } else if (strcmp(pat_item->valuestring, "checker") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_CHECKER;
        } else if (strcmp(pat_item->valuestring, "text") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_TEXT;
        } else if (strcmp(pat_item->valuestring, "touch") == 0) {
            out_cmd->type = DISPLAY_CMD_START_TEST;
            out_cmd->pattern = DISPLAY_TEST_TOUCH;
        } else {
            res = ESP_ERR_INVALID_ARG;
        }
    } else {
        res = ESP_ERR_INVALID_ARG;
    }

    cJSON_Delete(root);
    return res;
}

esp_err_t web_server_parse_location_json(const char *json_str,
                                         char *out_name, size_t name_buf_len,
                                         double *out_lat, double *out_lon)
{
    if (json_str == NULL || out_name == NULL || out_lat == NULL || out_lon == NULL ||
        name_buf_len <= LOC_NAME_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const cJSON *name_item = cJSON_GetObjectItemCaseSensitive(root, "name");
    const cJSON *lat_item = cJSON_GetObjectItemCaseSensitive(root, "latitude");
    const cJSON *lon_item = cJSON_GetObjectItemCaseSensitive(root, "longitude");

    if (!cJSON_IsString(name_item) || name_item->valuestring == NULL ||
        !cJSON_IsNumber(lat_item) || !cJSON_IsNumber(lon_item)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    const char *name_val = name_item->valuestring;
    double lat_val = lat_item->valuedouble;
    double lon_val = lon_item->valuedouble;

    if (!config_store_validate_location(name_val, lat_val, lon_val)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    strncpy(out_name, name_val, LOC_NAME_MAX_LEN);
    out_name[LOC_NAME_MAX_LEN] = '\0';
    *out_lat = lat_val;
    *out_lon = lon_val;

    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t web_server_extract_search_query(const char *query_str,
                                          char *out_query, size_t out_size)
{
    if (query_str == NULL || out_query == NULL || out_size <= GEO_QUERY_MAX_BYTES) {
        return ESP_ERR_INVALID_ARG;
    }

    char raw_q[GEO_QUERY_MAX_BYTES * 3U + 1U] = {0};
    if (httpd_query_key_value(query_str, "q", raw_q, sizeof(raw_q)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }

    char decoded_q[GEO_QUERY_MAX_BYTES + 16U] = {0};
    if (geo_search_url_decode(raw_q, decoded_q, sizeof(decoded_q)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!geo_search_validate_query(decoded_q, out_query, out_size)) {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

static esp_err_t send_json_response(httpd_req_t *req, const char *status, cJSON *json_obj)
{
    char *rendered = cJSON_PrintUnformatted(json_obj);
    if (rendered == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON serialization failed");
        return ESP_ERR_NO_MEM;
    }

    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, rendered);
    cJSON_free(rendered);
    return err;
}

static esp_err_t read_request_body(httpd_req_t *req, char *buf, size_t buf_size)
{
    if (req->content_len == 0U || req->content_len >= buf_size) {
        return ESP_ERR_INVALID_SIZE;
    }

    size_t received = 0U;
    while (received < req->content_len) {
        int ret = httpd_req_recv(req, buf + received, req->content_len - received);
        if (ret <= 0) {
            return ESP_FAIL;
        }
        received += (size_t)ret;
    }
    buf[received] = '\0';
    return ESP_OK;
}

static esp_err_t handle_get_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    size_t len = (size_t)(index_html_end - index_html_start);
    if (len > 0U && index_html_start[len - 1U] == '\0') {
        len--;
    }
    return httpd_resp_send(req, (const char *)index_html_start, (ssize_t)len);
}

static esp_err_t handle_get_style(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/css; charset=utf-8");
    size_t len = (size_t)(style_css_end - style_css_start);
    if (len > 0U && style_css_start[len - 1U] == '\0') {
        len--;
    }
    return httpd_resp_send(req, (const char *)style_css_start, (ssize_t)len);
}

static esp_err_t handle_get_app_js(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/javascript; charset=utf-8");
    size_t len = (size_t)(app_js_end - app_js_start);
    if (len > 0U && app_js_start[len - 1U] == '\0') {
        len--;
    }
    return httpd_resp_send(req, (const char *)app_js_start, (ssize_t)len);
}

static esp_err_t handle_get_status(httpd_req_t *req)
{
    wifi_runtime_status_t st = {0};
    wifi_manager_get_status(&st);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }

    cJSON_AddStringToObject(root, "fsm_state", wifi_fsm_state_to_str(st.fsm_state));

    cJSON *sta = cJSON_AddObjectToObject(root, "sta");
    if (sta != NULL) {
        cJSON_AddBoolToObject(sta, "configured", st.sta_configured);
        cJSON_AddBoolToObject(sta, "connected", st.sta_connected);
        cJSON_AddStringToObject(sta, "ssid", st.sta_ssid);
        cJSON_AddStringToObject(sta, "ip", st.sta_ip);
        cJSON_AddNumberToObject(sta, "rssi", st.sta_rssi);
        cJSON_AddStringToObject(sta, "last_error", wifi_disconnect_reason_to_str(st.last_error_reason));
    }

    cJSON *ap = cJSON_AddObjectToObject(root, "ap");
    if (ap != NULL) {
        cJSON_AddStringToObject(ap, "ssid", st.ap_ssid);
        cJSON_AddStringToObject(ap, "ip", st.ap_ip);
        cJSON_AddNumberToObject(ap, "client_count", st.ap_client_count);
        cJSON_AddNumberToObject(ap, "channel", st.ap_channel);
    }

    geo_internet_status_t inet = {0};
    geo_search_get_internet_status(&inet);
    cJSON *inet_obj = cJSON_AddObjectToObject(root, "internet");
    if (inet_obj != NULL) {
        cJSON_AddBoolToObject(inet_obj, "available", inet.available);
        cJSON_AddBoolToObject(inet_obj, "checked", inet.checked);
        cJSON_AddBoolToObject(inet_obj, "checking", inet.checking);
        cJSON_AddNumberToObject(inet_obj, "last_check_uptime_sec", (double)inet.last_check_uptime_sec);
    }

    weather_clock_state_t clk = {0};
    int64_t now_utc = 0;
    int32_t eff_off = 0;
    weather_time_get_clock_snapshot(&clk, &now_utc, &eff_off);
    cJSON *clk_obj = cJSON_AddObjectToObject(root, "clock");
    if (clk_obj != NULL) {
        char local_iso[24] = "";
        if (clk.synced) {
            weather_time_format_local_iso(now_utc, eff_off, true, 'T', local_iso, sizeof(local_iso));
        }
        cJSON_AddBoolToObject(clk_obj, "synced", clk.synced);
        cJSON_AddStringToObject(clk_obj, "source", weather_time_source_to_str(clk.source));
        cJSON_AddStringToObject(clk_obj, "local_iso", local_iso);
        cJSON_AddNumberToObject(clk_obj, "utc_epoch", (double)now_utc);
        cJSON_AddNumberToObject(clk_obj, "utc_offset_sec", eff_off);
        cJSON_AddStringToObject(clk_obj, "timezone", clk.tz_name);
        cJSON_AddStringToObject(clk_obj, "tz_abbr", clk.tz_abbr);
        cJSON_AddBoolToObject(clk_obj, "tz_from_location", clk.tz_from_location);
        cJSON_AddNumberToObject(clk_obj, "last_sync_utc", (double)clk.synced_utc_epoch);
    }

    weather_forecast_summary_t wsum = {0};
    weather_time_get_forecast_summary(&wsum);
    cJSON *w_obj = cJSON_AddObjectToObject(root, "weather_summary");
    if (w_obj != NULL) {
        char valid_until_iso[24] = "";
        if (wsum.has_data) {
            weather_time_format_local_iso(wsum.valid_until_utc, wsum.utc_offset_sec,
                                          true, 'T', valid_until_iso, sizeof(valid_until_iso));
        }
        cJSON_AddStringToObject(w_obj, "validity", weather_time_validity_to_str(wsum.validity));
        cJSON_AddBoolToObject(w_obj, "has_data", wsum.has_data);
        cJSON_AddBoolToObject(w_obj, "sync_in_progress", wsum.sync_in_progress);
        cJSON_AddStringToObject(w_obj, "location_name", wsum.location_name);
        cJSON_AddNumberToObject(w_obj, "hours_count", (double)wsum.hours_count);
        cJSON_AddNumberToObject(w_obj, "fetched_utc", (double)wsum.fetched_utc_epoch);
        cJSON_AddNumberToObject(w_obj, "valid_until_utc", (double)wsum.valid_until_utc);
        cJSON_AddStringToObject(w_obj, "valid_until_local", valid_until_iso);
        cJSON_AddStringToObject(w_obj, "last_error", wsum.last_error);

        if (wsum.has_current_hour) {
            const weather_hourly_point_t *pt = &wsum.current_hour;
            char hr_iso[20] = "";
            weather_time_format_local_iso(pt->timestamp_utc, wsum.utc_offset_sec,
                                          false, 'T', hr_iso, sizeof(hr_iso));
            cJSON *cur = cJSON_AddObjectToObject(w_obj, "current_hour");
            if (cur != NULL) {
                cJSON_AddStringToObject(cur, "local_iso", hr_iso);
                cJSON_AddNumberToObject(cur, "temp_c", pt->temp_x10 / 10.0);
                cJSON_AddNumberToObject(cur, "apparent_temp_c", pt->apparent_temp_x10 / 10.0);
                cJSON_AddNumberToObject(cur, "humidity_pct", pt->humidity_pct);
                cJSON_AddNumberToObject(cur, "precip_prob_pct", pt->precip_prob_pct);
                cJSON_AddNumberToObject(cur, "precip_mm", pt->precip_x10 / 10.0);
                cJSON_AddNumberToObject(cur, "weather_code", pt->weather_code);
                cJSON_AddStringToObject(cur, "weather_desc", weather_time_wmo_to_uk_str(pt->weather_code));
                cJSON_AddNumberToObject(cur, "pressure_hpa", pt->pressure_x10 / 10.0);
                cJSON_AddNumberToObject(cur, "wind_speed_kmh", pt->wind_speed_x10 / 10.0);
                cJSON_AddNumberToObject(cur, "wind_dir_deg", pt->wind_dir_deg);
                cJSON_AddNumberToObject(cur, "is_day", pt->is_day);
            }
        } else {
            cJSON_AddNullToObject(w_obj, "current_hour");
        }
    }

    hdc1080_snapshot_t sens = {0};
    hdc1080_get_snapshot(&sens);
    cJSON *sens_obj = cJSON_AddObjectToObject(root, "sensor");
    if (sens_obj != NULL) {
        char last_ok_iso[24] = "";
        if (sens.last_ok_utc_epoch > 0) {
            weather_time_format_local_iso(sens.last_ok_utc_epoch, eff_off,
                                          true, 'T', last_ok_iso, sizeof(last_ok_iso));
        }
        char manuf_hex[8] = "";
        char dev_hex[8] = "";
        snprintf(manuf_hex, sizeof(manuf_hex), "0x%04X", (unsigned)sens.manufacturer_id);
        snprintf(dev_hex, sizeof(dev_hex), "0x%04X", (unsigned)sens.device_id);

        cJSON_AddStringToObject(sens_obj, "model", "GY-213V-HDC1080");
        cJSON_AddStringToObject(sens_obj, "state", hdc1080_state_to_str(sens.state));
        cJSON_AddStringToObject(sens_obj, "state_label", hdc1080_state_to_uk_str(sens.state));
        cJSON_AddBoolToObject(sens_obj, "valid", sens.valid);
        if (sens.valid) {
            cJSON_AddNumberToObject(sens_obj, "temp_c", sens.reading.temp_x10 / 10.0);
            cJSON_AddNumberToObject(sens_obj, "humidity_pct", sens.reading.humidity_x10 / 10.0);
        } else {
            cJSON_AddNullToObject(sens_obj, "temp_c");
            cJSON_AddNullToObject(sens_obj, "humidity_pct");
        }
        cJSON_AddBoolToObject(sens_obj, "low_voltage", sens.low_voltage);
        cJSON_AddNumberToObject(sens_obj, "last_ok_uptime_sec", (double)sens.last_ok_uptime_sec);
        cJSON_AddStringToObject(sens_obj, "last_ok_local_iso", last_ok_iso);
        cJSON_AddNumberToObject(sens_obj, "consecutive_errors", (double)sens.consecutive_errors);
        cJSON_AddNumberToObject(sens_obj, "ok_count", (double)sens.ok_count);
        cJSON_AddNumberToObject(sens_obj, "err_count", (double)sens.err_count);
        cJSON_AddStringToObject(sens_obj, "manufacturer_id", manuf_hex);
        cJSON_AddStringToObject(sens_obj, "device_id", dev_hex);
    }

    display_status_snapshot_t dsp = {0};
    display_rlcd_get_status(&dsp);
    cJSON *dsp_obj = cJSON_AddObjectToObject(root, "display");
    if (dsp_obj != NULL) {
        char last_ref_iso[24] = "";
        if (dsp.last_refresh_utc_epoch > 0) {
            weather_time_format_local_iso(dsp.last_refresh_utc_epoch, eff_off,
                                          true, 'T', last_ref_iso, sizeof(last_ref_iso));
        }
        cJSON_AddStringToObject(dsp_obj, "model", "Osptek YDP420HT004-V3");
        cJSON_AddStringToObject(dsp_obj, "state", display_state_to_str(dsp.state));
        cJSON_AddStringToObject(dsp_obj, "state_label", display_state_to_uk_str(dsp.state, dsp.power_mode));
        cJSON_AddStringToObject(dsp_obj, "power_mode", display_power_mode_to_str(dsp.power_mode));
        cJSON_AddNumberToObject(dsp_obj, "width", dsp.width);
        cJSON_AddNumberToObject(dsp_obj, "height", dsp.height);
        cJSON_AddStringToObject(dsp_obj, "orientation", "landscape");
        cJSON_AddStringToObject(dsp_obj, "active_screen", display_screen_to_str(dsp.active_screen));
        cJSON_AddStringToObject(dsp_obj, "active_screen_label", display_screen_to_uk_str(dsp.active_screen));
        cJSON_AddStringToObject(dsp_obj, "test_pattern", display_test_to_str(dsp.test_pattern));
        cJSON_AddNumberToObject(dsp_obj, "refresh_count", (double)dsp.refresh_count);
        cJSON_AddNumberToObject(dsp_obj, "err_count", (double)dsp.err_count);
        cJSON_AddNumberToObject(dsp_obj, "last_refresh_uptime_sec", (double)dsp.last_refresh_uptime_sec);
        cJSON_AddStringToObject(dsp_obj, "last_refresh_local_iso", last_ref_iso);

        cJSON *tch_obj = cJSON_AddObjectToObject(dsp_obj, "touch");
        if (tch_obj != NULL) {
            char last_tch_iso[24] = "";
            if (dsp.last_touch_utc_epoch > 0) {
                weather_time_format_local_iso(dsp.last_touch_utc_epoch, eff_off,
                                              true, 'T', last_tch_iso, sizeof(last_tch_iso));
            }
            char chip_hex[8] = "";
            snprintf(chip_hex, sizeof(chip_hex), "0x%02X", (unsigned)dsp.touch_chip_id);

            cJSON_AddStringToObject(tch_obj, "model", "FT3269");
            cJSON_AddStringToObject(tch_obj, "state", ft3269_state_to_str(dsp.touch_state));
            cJSON_AddStringToObject(tch_obj, "state_label", ft3269_state_to_uk_str(dsp.touch_state));
            cJSON_AddStringToObject(tch_obj, "chip_id", chip_hex);
            cJSON_AddNumberToObject(tch_obj, "touch_count", (double)dsp.touch_count);
            cJSON_AddNumberToObject(tch_obj, "err_count", (double)dsp.touch_err_count);
            cJSON_AddNumberToObject(tch_obj, "last_x", dsp.last_touch_x);
            cJSON_AddNumberToObject(tch_obj, "last_y", dsp.last_touch_y);
            cJSON_AddNumberToObject(tch_obj, "last_touch_uptime_sec", (double)dsp.last_touch_uptime_sec);
            cJSON_AddStringToObject(tch_obj, "last_touch_local_iso", last_tch_iso);
        }
    }

    location_config_t loc = {0};
    config_store_get_location(&loc);
    cJSON *loc_obj = cJSON_AddObjectToObject(root, "location");
    if (loc_obj != NULL) {
        cJSON_AddBoolToObject(loc_obj, "configured", loc.configured);
        cJSON_AddStringToObject(loc_obj, "name", loc.name);
        cJSON_AddNumberToObject(loc_obj, "latitude", loc.latitude);
        cJSON_AddNumberToObject(loc_obj, "longitude", loc.longitude);
    }

    cJSON *sys = cJSON_AddObjectToObject(root, "system");
    if (sys != NULL) {
        uint64_t uptime_sec = (uint64_t)(esp_timer_get_time() / 1000000ULL);
        cJSON_AddNumberToObject(sys, "uptime_sec", (double)uptime_sec);
        cJSON_AddNumberToObject(sys, "free_heap_bytes", (double)esp_get_free_heap_size());
        cJSON_AddNumberToObject(sys, "min_free_heap_bytes", (double)esp_get_minimum_free_heap_size());
        cJSON_AddStringToObject(sys, "mdns_host", WIFI_MDNS_FQDN);
    }

    esp_err_t err = send_json_response(req, "200 OK", root);
    cJSON_Delete(root);
    return err;
}

static esp_err_t handle_get_wifi_scan(httpd_req_t *req)
{
    wifi_scan_item_t items[WIFI_MAX_SCAN_RESULTS];
    size_t count = 0U;
    wifi_manager_scan(items, WIFI_MAX_SCAN_RESULTS, &count);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }

    cJSON *arr = cJSON_AddArrayToObject(root, "networks");
    if (arr != NULL) {
        for (size_t i = 0U; i < count; ++i) {
            cJSON *net = cJSON_CreateObject();
            if (net != NULL) {
                cJSON_AddStringToObject(net, "ssid", items[i].ssid);
                cJSON_AddNumberToObject(net, "rssi", items[i].rssi);
                cJSON_AddNumberToObject(net, "channel", items[i].channel);
                cJSON_AddBoolToObject(net, "secure", items[i].secure);
                cJSON_AddItemToArray(arr, net);
            }
        }
    }

    esp_err_t err = send_json_response(req, "200 OK", root);
    cJSON_Delete(root);
    return err;
}

static esp_err_t handle_post_wifi_connect(httpd_req_t *req)
{
    char body[HTTP_MAX_POST_BODY_LEN];
    if (read_request_body(req, body, sizeof(body)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_PAYLOAD");
        cJSON_AddStringToObject(err_obj, "message", "Некоректний розмір або формат запиту.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    char ssid[WIFI_SSID_MAX_LEN + 1U] = {0};
    char pass[WIFI_PASS_MAX_LEN + 1U] = {0};

    if (web_server_parse_sta_connect_json(body, ssid, sizeof(ssid), pass, sizeof(pass)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_INPUT");
        cJSON_AddStringToObject(err_obj, "message",
            "SSID має містити від 1 до 32 символів, а пароль — від 8 до 63 символів (або бути порожнім для відкритої мережі).");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    esp_err_t conn_err = wifi_manager_connect_sta(ssid, pass);
    cJSON *resp = cJSON_CreateObject();
    if (conn_err != ESP_OK) {
        cJSON_AddStringToObject(resp, "error", "CONNECT_FAILED");
        cJSON_AddStringToObject(resp, "message", "Не вдалося застосувати конфігурацію Wi-Fi.");
        esp_err_t res = send_json_response(req, "500 Internal Server Error", resp);
        cJSON_Delete(resp);
        return res;
    }

    char msg[160];
    snprintf(msg, sizeof(msg), "Параметри збережено. Виконується підключення до %s...", ssid);
    cJSON_AddStringToObject(resp, "status", "connecting");
    cJSON_AddStringToObject(resp, "message", msg);

    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static esp_err_t handle_post_ap_password(httpd_req_t *req)
{
    char body[HTTP_MAX_POST_BODY_LEN];
    if (read_request_body(req, body, sizeof(body)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_PAYLOAD");
        cJSON_AddStringToObject(err_obj, "message", "Некоректний розмір запиту.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    char new_pass[WIFI_PASS_MAX_LEN + 1U] = {0};
    if (web_server_parse_ap_password_json(body, new_pass, sizeof(new_pass)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_PASSWORD");
        cJSON_AddStringToObject(err_obj, "message",
            "Пароль точки доступу має містити від 8 до 63 друкованих ASCII символів.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    esp_err_t err = wifi_manager_update_ap_password(new_pass);
    cJSON *resp = cJSON_CreateObject();
    if (err != ESP_OK) {
        cJSON_AddStringToObject(resp, "error", "UPDATE_FAILED");
        cJSON_AddStringToObject(resp, "message", "Не вдалося оновити пароль точки доступу.");
        esp_err_t res = send_json_response(req, "500 Internal Server Error", resp);
        cJSON_Delete(resp);
        return res;
    }

    cJSON_AddStringToObject(resp, "status", "updated");
    cJSON_AddStringToObject(resp, "message", "Пароль точки доступу 'ESP Weather Clock' успішно оновлено.");
    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static esp_err_t handle_post_wifi_reset(httpd_req_t *req)
{
    wifi_manager_apply_factory_reset();

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddStringToObject(resp, "status", "reset");
    cJSON_AddStringToObject(resp, "message",
        "Налаштування скинуто до заводських (пароль точки доступу: weather1, місце знаходження очищено).");
    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static esp_err_t handle_get_location(httpd_req_t *req)
{
    location_config_t loc = {0};
    config_store_get_location(&loc);

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }

    cJSON_AddBoolToObject(root, "configured", loc.configured);
    cJSON_AddStringToObject(root, "name", loc.name);
    cJSON_AddNumberToObject(root, "latitude", loc.latitude);
    cJSON_AddNumberToObject(root, "longitude", loc.longitude);

    esp_err_t res = send_json_response(req, "200 OK", root);
    cJSON_Delete(root);
    return res;
}

static esp_err_t handle_post_location(httpd_req_t *req)
{
    char body[HTTP_MAX_POST_BODY_LEN];
    if (read_request_body(req, body, sizeof(body)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_LOCATION");
        cJSON_AddStringToObject(err_obj, "message",
            "Вкажіть назву населеного пункту (1–64 символи), широту (-90..90) та довготу (-180..180).");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    char loc_name[LOC_NAME_MAX_LEN + 1U] = {0};
    double lat = 0.0;
    double lon = 0.0;

    if (web_server_parse_location_json(body, loc_name, sizeof(loc_name), &lat, &lon) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_LOCATION");
        cJSON_AddStringToObject(err_obj, "message",
            "Вкажіть назву населеного пункту (1–64 символи), широту (-90..90) та довготу (-180..180).");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    esp_err_t err = config_store_save_location(loc_name, lat, lon);
    cJSON *resp = cJSON_CreateObject();
    if (err != ESP_OK) {
        cJSON_AddStringToObject(resp, "error", "SAVE_FAILED");
        cJSON_AddStringToObject(resp, "message", "Не вдалося зберегти місце знаходження у пам'яті пристрою.");
        esp_err_t res = send_json_response(req, "500 Internal Server Error", resp);
        cJSON_Delete(resp);
        return res;
    }

    location_config_t saved_loc = {0};
    config_store_get_location(&saved_loc);
    weather_time_notify_location_changed();

    cJSON_AddStringToObject(resp, "status", "saved");
    cJSON_AddStringToObject(resp, "message", "Місце знаходження успішно збережено.");
    cJSON *loc_obj = cJSON_AddObjectToObject(resp, "location");
    if (loc_obj != NULL) {
        cJSON_AddBoolToObject(loc_obj, "configured", saved_loc.configured);
        cJSON_AddStringToObject(loc_obj, "name", saved_loc.name);
        cJSON_AddNumberToObject(loc_obj, "latitude", saved_loc.latitude);
        cJSON_AddNumberToObject(loc_obj, "longitude", saved_loc.longitude);
    }

    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static esp_err_t handle_get_location_search(httpd_req_t *req)
{
    size_t query_len = httpd_req_get_url_query_len(req);
    char query_str[320] = {0};
    char search_q[GEO_QUERY_MAX_BYTES + 1U] = {0};

    if (query_len == 0U || query_len >= sizeof(query_str) ||
        httpd_req_get_url_query_str(req, query_str, sizeof(query_str)) != ESP_OK ||
        web_server_extract_search_query(query_str, search_q, sizeof(search_q)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(err_obj, "error", "INVALID_QUERY");
        cJSON_AddStringToObject(err_obj, "message",
            "Введіть щонайменше 2 символи для пошуку населеного пункту.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    geo_search_item_t items[GEO_SEARCH_MAX_RESULTS];
    size_t count = 0U;
    geo_search_result_t sres = geo_search_query_ukraine(search_q, items, GEO_SEARCH_MAX_RESULTS, &count);

    cJSON *resp = cJSON_CreateObject();
    if (resp == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }

    if (sres != GEO_SEARCH_OK) {
        const char *http_status = "503 Service Unavailable";
        const char *err_code = "UPSTREAM_ERROR";
        const char *err_msg = "Не вдалося виконати онлайн-пошук у даний момент. Скористайтеся офлайн-списком або ручним вводом.";

        if (sres == GEO_SEARCH_ERR_BUSY) {
            http_status = "429 Too Many Requests";
            err_code = "SEARCH_BUSY";
            err_msg = "Пошук уже виконується. Зачекайте завершення поточного запиту.";
        } else if (sres == GEO_SEARCH_ERR_OFFLINE) {
            err_code = "OFFLINE";
            err_msg = "Онлайн-пошук недоступний без підключення пристрою до Інтернету. Скористайтеся офлайн-списком або ручним вводом.";
        } else if (sres == GEO_SEARCH_ERR_TIMEOUT) {
            err_code = "SEARCH_TIMEOUT";
            err_msg = "Перевищено час очікування відповіді сервісу пошуку. Спробуйте ще раз або скористайтеся офлайн-списком.";
        } else if (sres == GEO_SEARCH_ERR_INVALID_QUERY) {
            http_status = "400 Bad Request";
            err_code = "INVALID_QUERY";
            err_msg = "Введіть щонайменше 2 символи для пошуку населеного пункту.";
        }

        cJSON_AddStringToObject(resp, "error", err_code);
        cJSON_AddStringToObject(resp, "message", err_msg);
        esp_err_t res = send_json_response(req, http_status, resp);
        cJSON_Delete(resp);
        return res;
    }

    cJSON_AddStringToObject(resp, "query", search_q);
    cJSON_AddNumberToObject(resp, "count", (double)count);
    cJSON *arr = cJSON_AddArrayToObject(resp, "results");
    if (arr != NULL) {
        for (size_t i = 0U; i < count; ++i) {
            cJSON *obj = cJSON_CreateObject();
            if (obj != NULL) {
                cJSON_AddStringToObject(obj, "name", items[i].name);
                cJSON_AddStringToObject(obj, "admin1", items[i].admin1);
                cJSON_AddStringToObject(obj, "admin2", items[i].admin2);
                cJSON_AddNumberToObject(obj, "latitude", items[i].latitude);
                cJSON_AddNumberToObject(obj, "longitude", items[i].longitude);
                cJSON_AddItemToArray(arr, obj);
            }
        }
    }

    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static void json_escape_str(const char *src, char *dst, size_t dst_size)
{
    size_t w = 0U;
    if (dst_size == 0U) {
        return;
    }
    if (src != NULL) {
        for (size_t i = 0U; src[i] != '\0' && w + 2U < dst_size; ++i) {
            unsigned char c = (unsigned char)src[i];
            if (c == '"' || c == '\\') {
                dst[w++] = '\\';
                dst[w++] = (char)c;
            } else if (c >= 0x20U) {
                dst[w++] = (char)c;
            }
        }
    }
    dst[w] = '\0';
}

static esp_err_t handle_get_debug_weather(httpd_req_t *req)
{
    /* Static snapshot buffer used exclusively inside single-threaded httpd task (0 heap alloc) */
    static weather_forecast_snapshot_t s_http_snap;
    weather_validity_t validity = WEATHER_VALIDITY_UNAVAILABLE;
    weather_sync_diagnostics_t diag = {0};
    int cur_idx = -1;

    esp_err_t copy_err = weather_time_copy_forecast_snapshot(&s_http_snap, &validity, &diag, &cur_idx);
    if (copy_err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Weather state busy");
    }

    geo_internet_status_t inet = {0};
    geo_search_get_internet_status(&inet);

    weather_clock_state_t clk = {0};
    int64_t now_utc = 0;
    int32_t eff_off = 0;
    weather_time_get_clock_snapshot(&clk, &now_utc, &eff_off);

    char local_iso[24] = "";
    if (clk.synced) {
        weather_time_format_local_iso(now_utc, eff_off, true, 'T', local_iso, sizeof(local_iso));
    }

    char valid_from[20] = "";
    char valid_until[24] = "";
    if (s_http_snap.has_data) {
        weather_time_format_local_iso(s_http_snap.valid_from_utc, s_http_snap.utc_offset_sec,
                                      false, 'T', valid_from, sizeof(valid_from));
        weather_time_format_local_iso(s_http_snap.valid_until_utc, s_http_snap.utc_offset_sec,
                                      true, 'T', valid_until, sizeof(valid_until));
    }

    char esc_loc[LOC_NAME_MAX_LEN * 2U + 2U];
    char esc_err[WEATHER_LAST_ERR_MAX_LEN * 2U + 2U];
    char esc_tz[WEATHER_TZ_NAME_MAX_LEN * 2U + 2U];
    char esc_abbr[WEATHER_TZ_ABBR_MAX_LEN * 2U + 2U];
    json_escape_str(s_http_snap.location_name, esc_loc, sizeof(esc_loc));
    json_escape_str(diag.last_error, esc_err, sizeof(esc_err));
    json_escape_str(clk.tz_name, esc_tz, sizeof(esc_tz));
    json_escape_str(clk.tz_abbr, esc_abbr, sizeof(esc_abbr));

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    char chunk[512];
    int n = snprintf(
        chunk, sizeof(chunk),
        "{\"internet_available\":%s,\"clock\":{\"synced\":%s,\"source\":\"%s\","
        "\"local_iso\":\"%s\",\"utc_epoch\":%lld,\"utc_offset_sec\":%ld,"
        "\"timezone\":\"%s\",\"tz_abbr\":\"%s\",\"tz_from_location\":%s,"
        "\"last_sync_utc\":%lld},",
        inet.available ? "true" : "false",
        clk.synced ? "true" : "false",
        weather_time_source_to_str(clk.source),
        local_iso,
        (long long)now_utc,
        (long)eff_off,
        esc_tz,
        esc_abbr,
        clk.tz_from_location ? "true" : "false",
        (long long)clk.synced_utc_epoch);
    if (n <= 0 || httpd_resp_send_chunk(req, chunk, n) != ESP_OK) {
        return ESP_FAIL;
    }

    n = snprintf(
        chunk, sizeof(chunk),
        "\"forecast\":{\"validity\":\"%s\",\"has_data\":%s,\"sync_in_progress\":%s,"
        "\"location_name\":\"%s\",\"latitude\":%.4f,\"longitude\":%.4f,"
        "\"fetched_utc\":%lld,\"valid_from_local\":\"%s\",\"valid_until_local\":\"%s\","
        "\"current_hour_index\":%d,\"count\":%u,\"last_error\":\"%s\",\"hourly\":[",
        weather_time_validity_to_str(validity),
        s_http_snap.has_data ? "true" : "false",
        diag.sync_in_progress ? "true" : "false",
        esc_loc,
        s_http_snap.latitude,
        s_http_snap.longitude,
        (long long)s_http_snap.fetched_utc_epoch,
        valid_from,
        valid_until,
        cur_idx,
        (unsigned)s_http_snap.count,
        esc_err);
    if (n <= 0 || httpd_resp_send_chunk(req, chunk, n) != ESP_OK) {
        return ESP_FAIL;
    }

    for (uint8_t i = 0U; i < s_http_snap.count; ++i) {
        const weather_hourly_point_t *p = &s_http_snap.points[i];
        char pt_local[20];
        weather_time_format_local_iso(p->timestamp_utc, s_http_snap.utc_offset_sec,
                                      false, 'T', pt_local, sizeof(pt_local));
        n = snprintf(
            chunk, sizeof(chunk),
            "%s{\"t\":%lld,\"local\":\"%s\",\"temp\":%.1f,\"app\":%.1f,"
            "\"hum\":%u,\"pp\":%u,\"pr\":%.1f,\"code\":%u,\"pres\":%.1f,"
            "\"ws\":%.1f,\"wd\":%u,\"day\":%u}",
            (i == 0U) ? "" : ",",
            (long long)p->timestamp_utc,
            pt_local,
            p->temp_x10 / 10.0,
            p->apparent_temp_x10 / 10.0,
            (unsigned)p->humidity_pct,
            (unsigned)p->precip_prob_pct,
            p->precip_x10 / 10.0,
            (unsigned)p->weather_code,
            p->pressure_x10 / 10.0,
            p->wind_speed_x10 / 10.0,
            (unsigned)p->wind_dir_deg,
            (unsigned)p->is_day);
        if (n <= 0 || httpd_resp_send_chunk(req, chunk, n) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    if (httpd_resp_send_chunk(req, "]}}", 3) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t handle_post_debug_weather_sync(httpd_req_t *req)
{
    /* Strictly non-blocking: notifies weather_sync_task without any delay inside httpd */
    weather_time_request_sync_and_dump();

    geo_internet_status_t inet = {0};
    geo_search_get_internet_status(&inet);

    cJSON *resp = cJSON_CreateObject();
    if (resp == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }
    cJSON_AddStringToObject(resp, "status", "triggered");
    cJSON_AddBoolToObject(resp, "internet_available", inet.available);

    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}

static esp_err_t handle_post_display_action(httpd_req_t *req)
{
    char body[HTTP_MAX_POST_BODY_LEN];
    if (read_request_body(req, body, sizeof(body)) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        if (err_obj == NULL) {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        }
        cJSON_AddStringToObject(err_obj, "error", "INVALID_PAYLOAD");
        cJSON_AddStringToObject(err_obj, "message", "Некоректний розмір або формат запиту.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    display_cmd_t cmd;
    if (web_server_parse_display_action_json(body, &cmd) != ESP_OK) {
        cJSON *err_obj = cJSON_CreateObject();
        if (err_obj == NULL) {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        }
        cJSON_AddStringToObject(err_obj, "error", "INVALID_INPUT");
        cJSON_AddStringToObject(err_obj, "message", "Некоректна дія або параметр дисплея.");
        esp_err_t res = send_json_response(req, "400 Bad Request", err_obj);
        cJSON_Delete(err_obj);
        return res;
    }

    esp_err_t post_err = display_rlcd_post_cmd(&cmd);
    cJSON *resp = cJSON_CreateObject();
    if (resp == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
    }

    if (post_err != ESP_OK) {
        cJSON_AddStringToObject(resp, "error", "QUEUE_FULL");
        cJSON_AddStringToObject(resp, "message", "Черга команд дисплея переповнена, повторіть спробу.");
        esp_err_t res = send_json_response(req, "503 Service Unavailable", resp);
        cJSON_Delete(resp);
        return res;
    }

    cJSON_AddStringToObject(resp, "status", "accepted");
    cJSON_AddStringToObject(resp, "message", "Команду дисплея прийнято.");
    esp_err_t res = send_json_response(req, "200 OK", resp);
    cJSON_Delete(resp);
    return res;
}
static esp_err_t handle_captive_portal_redirect(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t handle_http_404_or_captive(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    char host[64] = {0};
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK) {
        wifi_runtime_status_t st = {0};
        wifi_manager_get_status(&st);
        /* T025: If request is targeting the LAN IP or weather-clock.local, return standard 404 */
        if ((st.sta_connected && strstr(host, st.sta_ip) != NULL) ||
            strstr(host, WIFI_MDNS_HOSTNAME) != NULL) {
            return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Route not found");
        }
    }
    /* For unknown routes/hosts arriving via SoftAP Captive Portal, redirect to root UI */
    return handle_captive_portal_redirect(req);
}

esp_err_t web_server_start(void)
{
    if (s_server != NULL) {
        return ESP_OK;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_uri_handlers = 24;
    config.lru_purge_enable = true;
    config.stack_size = 8192;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server: %s", esp_err_to_name(err));
        return err;
    }

    static const httpd_uri_t uri_handlers[] = {
        { .uri = "/",                    .method = HTTP_GET,  .handler = handle_get_index,              .user_ctx = NULL },
        { .uri = "/style.css",           .method = HTTP_GET,  .handler = handle_get_style,              .user_ctx = NULL },
        { .uri = "/app.js",              .method = HTTP_GET,  .handler = handle_get_app_js,             .user_ctx = NULL },
        { .uri = "/api/status",          .method = HTTP_GET,  .handler = handle_get_status,             .user_ctx = NULL },
        { .uri = "/api/health",          .method = HTTP_GET,  .handler = handle_get_status,             .user_ctx = NULL },
        { .uri = "/api/location",        .method = HTTP_GET,  .handler = handle_get_location,           .user_ctx = NULL },
        { .uri = "/api/location",        .method = HTTP_POST, .handler = handle_post_location,          .user_ctx = NULL },
        { .uri = "/api/location/search",    .method = HTTP_GET,  .handler = handle_get_location_search,     .user_ctx = NULL },
        { .uri = "/api/debug/weather",      .method = HTTP_GET,  .handler = handle_get_debug_weather,       .user_ctx = NULL },
        { .uri = "/api/debug/weather/sync", .method = HTTP_POST, .handler = handle_post_debug_weather_sync, .user_ctx = NULL },
        { .uri = "/api/display/action",     .method = HTTP_POST, .handler = handle_post_display_action,     .user_ctx = NULL },
        { .uri = "/api/wifi/scan",       .method = HTTP_GET,  .handler = handle_get_wifi_scan,          .user_ctx = NULL },
        { .uri = "/api/wifi/connect",    .method = HTTP_POST, .handler = handle_post_wifi_connect,      .user_ctx = NULL },
        { .uri = "/api/wifi/ap-password",.method = HTTP_POST, .handler = handle_post_ap_password,       .user_ctx = NULL },
        { .uri = "/api/wifi/reset",      .method = HTTP_POST, .handler = handle_post_wifi_reset,        .user_ctx = NULL },
        /* Captive Portal detection endpoints for Android, iOS/macOS, and Windows */
        { .uri = "/generate_204",        .method = HTTP_GET,  .handler = handle_captive_portal_redirect,.user_ctx = NULL },
        { .uri = "/hotspot-detect.html", .method = HTTP_GET,  .handler = handle_captive_portal_redirect,.user_ctx = NULL },
        { .uri = "/connecttest.txt",     .method = HTTP_GET,  .handler = handle_captive_portal_redirect,.user_ctx = NULL },
    };

    for (size_t i = 0U; i < sizeof(uri_handlers) / sizeof(uri_handlers[0]); ++i) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_handlers[i]));
    }

    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, handle_http_404_or_captive);

    ESP_LOGI(TAG, "Built-in HTTP web server started on 0.0.0.0:80 (AP: http://%s/, LAN mDNS: http://%s/)",
             WIFI_AP_DEFAULT_IP, WIFI_MDNS_FQDN);
    return ESP_OK;
}

void web_server_stop(void)
{
    if (s_server != NULL) {
        httpd_stop(s_server);
        s_server = NULL;
    }
}
