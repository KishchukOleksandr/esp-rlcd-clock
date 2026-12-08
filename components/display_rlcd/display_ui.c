#include "display_rlcd.h"

#include <stdio.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * FNV-1a 32-bit dirty-signature helpers (FR-007)
 * ------------------------------------------------------------------------- */
static uint32_t fnv_init(void)
{
    return 2166136261U;
}

static uint32_t fnv_bytes(uint32_t h, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0U; i < len; ++i) {
        h ^= p[i];
        h *= 16777619U;
    }
    return h;
}

static uint32_t fnv_u32(uint32_t h, uint32_t v)
{
    return fnv_bytes(h, &v, sizeof(v));
}

static uint32_t fnv_str(uint32_t h, const char *s)
{
    if (s == NULL) {
        return fnv_u32(h, 0U);
    }
    return fnv_bytes(h, s, strlen(s));
}

uint32_t display_ui_compute_signature(display_screen_t screen,
                                      display_test_pattern_t pattern,
                                      const display_view_data_t *d)
{
    uint32_t h = fnv_init();
    h = fnv_u32(h, (uint32_t)screen);
    if (d == NULL) {
        return h;
    }

    if (screen == DISPLAY_SCREEN_TEST) {
        h = fnv_u32(h, (uint32_t)pattern);
        if (pattern == DISPLAY_TEST_TOUCH) {
            h = fnv_u32(h, d->touch_test_has_point ? 1U : 0U);
            h = fnv_u32(h, d->touch_test_x);
            h = fnv_u32(h, d->touch_test_y);
        }
        return h;
    }

    if (screen == DISPLAY_SCREEN_MAIN) {
        /* Exclude seconds, uptime, and heap so Main screen refreshes only on real visual change */
        h = fnv_u32(h, d->time_synced ? 1U : 0U);
        h = fnv_u32(h, d->year);
        h = fnv_u32(h, d->month);
        h = fnv_u32(h, d->day);
        h = fnv_u32(h, d->weekday);
        h = fnv_u32(h, d->hour);
        h = fnv_u32(h, d->minute);
        h = fnv_u32(h, (uint32_t)d->sensor_state);
        h = fnv_u32(h, d->sensor_valid ? 1U : 0U);
        h = fnv_u32(h, (uint32_t)(int32_t)d->indoor_temp_x10);
        h = fnv_u32(h, d->indoor_rh_x10);
        h = fnv_u32(h, d->sensor_low_voltage ? 1U : 0U);
        h = fnv_u32(h, d->location_configured ? 1U : 0U);
        h = fnv_str(h, d->location_name);
        h = fnv_u32(h, (uint32_t)d->weather_validity);
        h = fnv_u32(h, d->weather_has_data ? 1U : 0U);
        h = fnv_u32(h, d->weather_syncing ? 1U : 0U);
        h = fnv_u32(h, d->has_current ? 1U : 0U);
        if (d->has_current) {
            h = fnv_bytes(h, &d->current, sizeof(d->current));
        }
        h = fnv_u32(h, d->strip_count);
        for (uint8_t i = 0U; i < d->strip_count && i < DISPLAY_STRIP_SLOTS; ++i) {
            h = fnv_bytes(h, &d->strip[i], sizeof(d->strip[i]));
        }
        h = fnv_u32(h, (uint32_t)d->wifi_state);
        h = fnv_u32(h, d->sta_connected ? 1U : 0U);
        h = fnv_u32(h, d->internet_available ? 1U : 0U);
        return h;
    }

    if (screen == DISPLAY_SCREEN_FORECAST) {
        h = fnv_u32(h, d->location_configured ? 1U : 0U);
        h = fnv_str(h, d->location_name);
        h = fnv_u32(h, (uint32_t)d->weather_validity);
        h = fnv_u32(h, d->weather_has_data ? 1U : 0U);
        h = fnv_u32(h, d->hourly_count);
        for (uint8_t i = 0U; i < d->hourly_count && i < DISPLAY_HOURLY_SLOTS; ++i) {
            h = fnv_bytes(h, &d->hourly[i], sizeof(d->hourly[i]));
        }
        h = fnv_u32(h, d->daily_count);
        for (uint8_t i = 0U; i < d->daily_count && i < DISPLAY_DAILY_SLOTS; ++i) {
            h = fnv_bytes(h, &d->daily[i], sizeof(d->daily[i]));
        }
        return h;
    }

    /* DISPLAY_SCREEN_SYSTEM */
    h = fnv_u32(h, (uint32_t)d->wifi_state);
    h = fnv_u32(h, d->sta_connected ? 1U : 0U);
    h = fnv_u32(h, d->internet_available ? 1U : 0U);
    h = fnv_str(h, d->sta_ssid);
    h = fnv_str(h, d->sta_ip);
    h = fnv_u32(h, (uint32_t)(int32_t)d->sta_rssi);
    h = fnv_u32(h, d->ap_clients);
    h = fnv_str(h, d->ap_ip);
    h = fnv_u32(h, d->time_synced ? 1U : 0U);
    h = fnv_u32(h, (uint32_t)d->time_source);
    h = fnv_u32(h, (uint32_t)d->weather_validity);
    h = fnv_u32(h, (uint32_t)d->sensor_state);
    h = fnv_u32(h, (uint32_t)(int32_t)d->indoor_temp_x10);
    h = fnv_u32(h, d->indoor_rh_x10);
    h = fnv_u32(h, (uint32_t)d->disp_state);
    h = fnv_u32(h, (uint32_t)d->touch_state);
    h = fnv_u32(h, d->touch_chip_id);
    h = fnv_u32(h, d->touch_count);
    h = fnv_u32(h, d->uptime_sec / 10U); /* Bucket system uptime by 10s */
    return h;
}

/* -------------------------------------------------------------------------
 * Ukrainian date/temperature formatting helpers
 * ------------------------------------------------------------------------- */
static const char *uk_weekday_name(uint8_t wd)
{
    static const char *const names[7] = {
        "Неділя", "Понеділок", "Вівторок", "Середа", "Четвер", "П'ятниця", "Субота"
    };
    return (wd < 7U) ? names[wd] : "—";
}

static const char *uk_weekday_short(uint8_t wd)
{
    static const char *const names[7] = { "Нд", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб" };
    return (wd < 7U) ? names[wd] : "--";
}

static const char *uk_month_genitive(uint8_t m)
{
    static const char *const names[12] = {
        "січ.", "лют.", "бер.", "квіт.", "трав.", "черв.",
        "лип.", "серп.", "вер.", "жовт.", "лист.", "груд."
    };
    return (m >= 1U && m <= 12U) ? names[m - 1U] : "—";
}

static void format_temp_x10(int16_t t_x10, char *out, size_t out_sz, bool with_unit)
{
    int32_t abs_t = (t_x10 < 0) ? -(int32_t)t_x10 : (int32_t)t_x10;
    const char *sign = (t_x10 < 0) ? "-" : "";
    snprintf(out, out_sz, "%s%ld.%ld%s", sign, (long)(abs_t / 10), (long)(abs_t % 10),
             with_unit ? "°C" : "°");
}

static void format_temp_int(int16_t t_x10, char *out, size_t out_sz)
{
    int32_t rounded = (t_x10 >= 0) ? ((int32_t)t_x10 + 5) / 10 : ((int32_t)t_x10 - 5) / 10;
    snprintf(out, out_sz, "%+ld°", (long)rounded);
    if (rounded == 0) {
        snprintf(out, out_sz, "0°");
    }
}

static void draw_header_bar(display_canvas_t *c, const char *left_text, const char *right_text)
{
    st7305_canvas_fill_rect(c, 0, 0, (int32_t)DISPLAY_WIDTH, 22, DISPLAY_COLOR_BLACK);
    int32_t rw = display_gfx_measure_text(DISPLAY_FONT_SMALL, right_text);
    int32_t rx = (int32_t)DISPLAY_WIDTH - rw - 6;
    if (rx < 180) {
        rx = 180;
    }
    display_gfx_draw_text_clipped(c, 6, 5, rx - 12, DISPLAY_FONT_SMALL, left_text, DISPLAY_COLOR_WHITE);
    display_gfx_draw_text(c, rx, 5, DISPLAY_FONT_SMALL, right_text, DISPLAY_COLOR_WHITE);
}

/* -------------------------------------------------------------------------
 * Screen 1: Main Clock Dashboard (FR-005)
 * ------------------------------------------------------------------------- */
static void render_screen_main(display_canvas_t *c, const display_view_data_t *d)
{
    st7305_canvas_clear(c, 0x00U);

    /* Top header bar: Location + Wi-Fi/sync badge */
    const char *loc_title = d->location_configured ? d->location_name : "Локацію не задано";
    char net_badge[32];
    if (d->sta_connected) {
        snprintf(net_badge, sizeof(net_badge), "%s%s",
                 d->internet_available ? "Wi-Fi OK" : "Wi-Fi LAN",
                 d->weather_syncing ? " *" : "");
    } else if (d->wifi_state == WIFI_FSM_AP_PROVISIONING_MODE) {
        snprintf(net_badge, sizeof(net_badge), "AP 192.168.4.1");
    } else {
        snprintf(net_badge, sizeof(net_badge), "Офлайн");
    }
    draw_header_bar(c, loc_title, net_badge);

    /* Left hero: Large Clock HH:MM (y=30..86) + Ukrainian Date (y=94..108) */
    char time_buf[8];
    if (d->time_synced) {
        snprintf(time_buf, sizeof(time_buf), "%02u:%02u", (unsigned)d->hour, (unsigned)d->minute);
    } else {
        snprintf(time_buf, sizeof(time_buf), "--:--");
    }
    display_gfx_draw_text(c, 12, 30, DISPLAY_FONT_CLOCK_LG, time_buf, DISPLAY_COLOR_BLACK);

    char date_buf[48];
    if (d->time_synced) {
        snprintf(date_buf, sizeof(date_buf), "%s, %u %s %u",
                 uk_weekday_name(d->weekday), (unsigned)d->day,
                 uk_month_genitive(d->month), (unsigned)d->year);
    } else {
        snprintf(date_buf, sizeof(date_buf), "Час не синхронізовано");
    }
    display_gfx_draw_text_clipped(c, 12, 95, 200, DISPLAY_FONT_SMALL, date_buf, DISPLAY_COLOR_BLACK);

    /* Right top card: Indoor Climate (HDC1080) x=218..392, y=28..112 */
    display_gfx_draw_rect(c, 218, 28, 174, 84, DISPLAY_COLOR_BLACK);
    st7305_canvas_fill_rect(c, 218, 28, 174, 16, DISPLAY_COLOR_BLACK);
    display_gfx_draw_text(c, 224, 30, DISPLAY_FONT_SMALL, "КІМНАТА (HDC1080)", DISPLAY_COLOR_WHITE);

    char in_t[16];
    char in_rh[16];
    if (d->sensor_valid) {
        format_temp_x10(d->indoor_temp_x10, in_t, sizeof(in_t), true);
        snprintf(in_rh, sizeof(in_rh), "%u.%u%%",
                 (unsigned)(d->indoor_rh_x10 / 10U), (unsigned)(d->indoor_rh_x10 % 10U));
    } else {
        snprintf(in_t, sizeof(in_t), "--.-°C");
        snprintf(in_rh, sizeof(in_rh), "--.-%%");
    }
    display_gfx_draw_text(c, 226, 48, DISPLAY_FONT_MEDIUM, in_t, DISPLAY_COLOR_BLACK);
    display_gfx_draw_text(c, 226, 76, DISPLAY_FONT_MEDIUM, in_rh, DISPLAY_COLOR_BLACK);
    if (d->sensor_valid && d->sensor_low_voltage) {
        display_gfx_draw_text(c, 336, 96, DISPLAY_FONT_SMALL, "<2.8В!", DISPLAY_COLOR_BLACK);
    } else if (!d->sensor_valid) {
        display_gfx_draw_text_clipped(c, 326, 96, 62, DISPLAY_FONT_SMALL, "Немає", DISPLAY_COLOR_BLACK);
    }

    /* Horizontal divider above Outdoor Weather */
    st7305_canvas_fill_rect(c, 8, 118, 384, 2, DISPLAY_COLOR_BLACK);

    /* Middle band: Outdoor Current Weather (y=124..204) */
    display_gfx_draw_text(c, 10, 124, DISPLAY_FONT_SMALL, "НА ВУЛИЦІ", DISPLAY_COLOR_BLACK);

    if (d->weather_has_data && d->has_current &&
        d->weather_validity == WEATHER_VALIDITY_VALID) {
        const weather_hourly_point_t *cur = &d->current;
        display_gfx_draw_wmo_icon(c, 12, 144, cur->weather_code, cur->is_day != 0U, true);

        char out_t[16];
        format_temp_x10(cur->temp_x10, out_t, sizeof(out_t), true);
        display_gfx_draw_text(c, 54, 144, DISPLAY_FONT_MEDIUM, out_t, DISPLAY_COLOR_BLACK);

        const char *desc = weather_time_wmo_to_uk_str(cur->weather_code);
        display_gfx_draw_text_clipped(c, 54, 174, 155, DISPLAY_FONT_SMALL, desc, DISPLAY_COLOR_BLACK);

        char app_t[16];
        format_temp_x10(cur->apparent_temp_x10, app_t, sizeof(app_t), true);
        char line1[40];
        char line2[40];
        char line3[40];
        snprintf(line1, sizeof(line1), "Відч.: %s", app_t);
        snprintf(line2, sizeof(line2), "Вітер: %u.%u км/г",
                 (unsigned)(cur->wind_speed_x10 / 10U), (unsigned)(cur->wind_speed_x10 % 10U));
        snprintf(line3, sizeof(line3), "Вол.: %u%%  Тиск: %u",
                 (unsigned)cur->humidity_pct, (unsigned)(cur->pressure_x10 / 10U));

        display_gfx_draw_text_clipped(c, 218, 134, 174, DISPLAY_FONT_SMALL, line1, DISPLAY_COLOR_BLACK);
        display_gfx_draw_text_clipped(c, 218, 154, 174, DISPLAY_FONT_SMALL, line2, DISPLAY_COLOR_BLACK);
        display_gfx_draw_text_clipped(c, 218, 174, 174, DISPLAY_FONT_SMALL, line3, DISPLAY_COLOR_BLACK);
    } else {
        const char *wmsg = "Очікування прогнозу погоди...";
        if (!d->location_configured) {
            wmsg = "Локацію не задано (веб-інтерфейс)";
        } else if (d->weather_validity == WEATHER_VALIDITY_EXPIRED) {
            wmsg = "Прогноз застарів — очікування мережі";
        }
        display_gfx_draw_text(c, 12, 148, DISPLAY_FONT_MEDIUM, "--.-°C", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text_clipped(c, 136, 156, 254, DISPLAY_FONT_SMALL, wmsg, DISPLAY_COLOR_BLACK);
    }

    /* Horizontal divider above Forecast Strip */
    st7305_canvas_fill_rect(c, 8, 206, 384, 1, DISPLAY_COLOR_BLACK);

    /* Bottom band: 4 upcoming forecast slots (+3h, +6h, +9h, +12h) y=210..294 */
    if (d->strip_count > 0U && d->weather_validity == WEATHER_VALIDITY_VALID) {
        const int32_t col_w = 96;
        for (uint8_t i = 0U; i < d->strip_count && i < DISPLAY_STRIP_SLOTS; ++i) {
            const display_forecast_slot_t *s = &d->strip[i];
            int32_t bx = 8 + (int32_t)i * col_w;
            if (i > 0U) {
                st7305_canvas_fill_rect(c, bx, 212, 1, 80, DISPLAY_COLOR_BLACK);
            }

            char hr[8];
            snprintf(hr, sizeof(hr), "%02u:00", (unsigned)s->hour_local);
            display_gfx_draw_text(c, bx + 22, 214, DISPLAY_FONT_SMALL, hr, DISPLAY_COLOR_BLACK);
            display_gfx_draw_wmo_icon(c, bx + 38, 230, s->weather_code, s->is_day != 0U, false);

            char st[12];
            format_temp_int(s->temp_x10, st, sizeof(st));
            display_gfx_draw_text(c, bx + 10, 254, DISPLAY_FONT_SMALL, st, DISPLAY_COLOR_BLACK);

            char pp[12];
            snprintf(pp, sizeof(pp), "%u%%", (unsigned)s->precip_prob_pct);
            display_gfx_draw_text(c, bx + 54, 254, DISPLAY_FONT_SMALL, pp, DISPLAY_COLOR_BLACK);

            char step[8];
            snprintf(step, sizeof(step), "+%uг", (unsigned)((i + 1U) * 3U));
            display_gfx_draw_text(c, bx + 30, 274, DISPLAY_FONT_SMALL, step, DISPLAY_COLOR_BLACK);
        }
    } else {
        display_gfx_draw_text(c, 12, 242, DISPLAY_FONT_SMALL,
                              "Найближчий прогноз (+3/+6/+9/+12г): немає даних", DISPLAY_COLOR_BLACK);
    }
}

/* -------------------------------------------------------------------------
 * Screen 2: Detailed Forecast (12-24h hourly + 3-day summary)
 * ------------------------------------------------------------------------- */
static void render_screen_forecast(display_canvas_t *c, const display_view_data_t *d)
{
    st7305_canvas_clear(c, 0x00U);

    char title[96];
    snprintf(title, sizeof(title), "ПРОГНОЗ: %s",
             d->location_configured ? d->location_name : "Локацію не задано");
    draw_header_bar(c, title, "2/3");

    if (!d->weather_has_data || d->weather_validity != WEATHER_VALIDITY_VALID) {
        display_gfx_draw_text(c, 16, 130, DISPLAY_FONT_SMALL,
                              "Детальний прогноз тимчасово недоступний.", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 16, 152, DISPLAY_FONT_SMALL,
                              "Утримуйте екран 1.5с для синхронізації.", DISPLAY_COLOR_BLACK);
        return;
    }

    /* Top section: 24h hourly grid (2 rows x 4 cols, y=26..154) */
    display_gfx_draw_text(c, 8, 26, DISPLAY_FONT_SMALL, "ПОГОДИННО (24 ГОД):", DISPLAY_COLOR_BLACK);
    for (uint8_t i = 0U; i < d->hourly_count && i < DISPLAY_HOURLY_SLOTS; ++i) {
        const display_forecast_slot_t *s = &d->hourly[i];
        int32_t col = (int32_t)(i % 4U);
        int32_t row = (int32_t)(i / 4U);
        int32_t bx = 8 + col * 96;
        int32_t by = 42 + row * 56;
        display_gfx_draw_rect(c, bx, by, 92, 52, DISPLAY_COLOR_BLACK);

        char hr[8];
        snprintf(hr, sizeof(hr), "%02u:00", (unsigned)s->hour_local);
        display_gfx_draw_text(c, bx + 4, by + 4, DISPLAY_FONT_SMALL, hr, DISPLAY_COLOR_BLACK);
        display_gfx_draw_wmo_icon(c, bx + 68, by + 4, s->weather_code, s->is_day != 0U, false);

        char st[12];
        format_temp_int(s->temp_x10, st, sizeof(st));
        display_gfx_draw_text(c, bx + 4, by + 24, DISPLAY_FONT_SMALL, st, DISPLAY_COLOR_BLACK);

        char pp[12];
        snprintf(pp, sizeof(pp), "Оп:%u%%", (unsigned)s->precip_prob_pct);
        display_gfx_draw_text(c, bx + 4, by + 38, DISPLAY_FONT_SMALL, pp, DISPLAY_COLOR_BLACK);
    }

    /* Bottom section: 3-day summary (y=160..294) */
    st7305_canvas_fill_rect(c, 8, 158, 384, 2, DISPLAY_COLOR_BLACK);
    display_gfx_draw_text(c, 8, 164, DISPLAY_FONT_SMALL, "ЗВЕДЕННЯ НА 3 ДНІ:", DISPLAY_COLOR_BLACK);

    static const char *const day_labels[3] = { "Сьогодні", "Завтра", "Післяз." };
    for (uint8_t i = 0U; i < d->daily_count && i < DISPLAY_DAILY_SLOTS; ++i) {
        const display_daily_summary_t *day = &d->daily[i];
        int32_t ry = 184 + (int32_t)i * 36;
        if (i > 0U) {
            st7305_canvas_fill_rect(c, 8, ry - 4, 384, 1, DISPLAY_COLOR_BLACK);
        }

        char dstr[32];
        snprintf(dstr, sizeof(dstr), "%s %s %02u.%02u",
                 day_labels[i], uk_weekday_short(day->weekday),
                 (unsigned)day->day, (unsigned)day->month);
        display_gfx_draw_text_clipped(c, 10, ry + 6, 146, DISPLAY_FONT_SMALL, dstr, DISPLAY_COLOR_BLACK);

        display_gfx_draw_wmo_icon(c, 162, ry + 4, day->dominant_wmo_code, true, false);

        char tmin[12];
        char tmax[12];
        char trange[32];
        format_temp_int(day->temp_min_x10, tmin, sizeof(tmin));
        format_temp_int(day->temp_max_x10, tmax, sizeof(tmax));
        snprintf(trange, sizeof(trange), "%s..%s", tmin, tmax);
        display_gfx_draw_text(c, 188, ry + 6, DISPLAY_FONT_SMALL, trange, DISPLAY_COLOR_BLACK);

        char prec[32];
        snprintf(prec, sizeof(prec), "%u%% %u.%uмм",
                 (unsigned)day->max_precip_prob_pct,
                 (unsigned)(day->precip_sum_x10 / 10U),
                 (unsigned)(day->precip_sum_x10 % 10U));
        display_gfx_draw_text_clipped(c, 286, ry + 6, 106, DISPLAY_FONT_SMALL, prec, DISPLAY_COLOR_BLACK);
    }
}

/* -------------------------------------------------------------------------
 * Screen 3: System & Diagnostics
 * ------------------------------------------------------------------------- */
static void render_screen_system(display_canvas_t *c, const display_view_data_t *d)
{
    st7305_canvas_clear(c, 0x00U);
    draw_header_bar(c, "СИСТЕМА ТА ДІАГНОСТИКА", "3/3");

    char line[96];
    int32_t y = 30;

    snprintf(line, sizeof(line), "Wi-Fi STA: %s (%s)",
             d->sta_connected ? d->sta_ssid : "Не підключено",
             d->sta_connected ? d->sta_ip : "0.0.0.0");
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 20;

    snprintf(line, sizeof(line), "Сигнал: %d дБм | Інтернет: %s",
             (int)d->sta_rssi, d->internet_available ? "OK" : "Немає");
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 20;

    snprintf(line, sizeof(line), "SoftAP: ESP Weather Clock (%s, кл.: %u)",
             (d->ap_ip[0] != '\0') ? d->ap_ip : "192.168.4.1", (unsigned)d->ap_clients);
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 24;

    st7305_canvas_fill_rect(c, 8, y - 4, 384, 1, DISPLAY_COLOR_BLACK);

    snprintf(line, sizeof(line), "Час: %s (%s) | Погода: %s",
             d->time_synced ? "OK" : "Немає",
             weather_time_source_to_str(d->time_source),
             weather_time_validity_to_str(d->weather_validity));
    display_gfx_draw_text_clipped(c, 10, y + 4, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 26;

    char in_t[16];
    if (d->sensor_valid) {
        format_temp_x10(d->indoor_temp_x10, in_t, sizeof(in_t), true);
        snprintf(line, sizeof(line), "HDC1080: %s (%s, %u.%u%%)",
                 hdc1080_state_to_uk_str(d->sensor_state), in_t,
                 (unsigned)(d->indoor_rh_x10 / 10U), (unsigned)(d->indoor_rh_x10 % 10U));
    } else {
        snprintf(line, sizeof(line), "HDC1080: %s", hdc1080_state_to_uk_str(d->sensor_state));
    }
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 24;

    st7305_canvas_fill_rect(c, 8, y - 4, 384, 1, DISPLAY_COLOR_BLACK);

    snprintf(line, sizeof(line), "Дисплей ST7305: %s | Оновл.: %lu | Пом.: %lu",
             display_state_to_uk_str(d->disp_state, d->disp_power_mode),
             (unsigned long)d->refresh_count, (unsigned long)d->disp_err_count);
    display_gfx_draw_text_clipped(c, 10, y + 4, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 26;

    snprintf(line, sizeof(line), "Тач FT3269: %s (ID 0x%02X) | Дотики: %lu",
             ft3269_state_to_uk_str(d->touch_state),
             (unsigned)d->touch_chip_id, (unsigned long)d->touch_count);
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);
    y += 24;

    snprintf(line, sizeof(line), "Uptime: %lu с | Heap: %lu КБ",
             (unsigned long)d->uptime_sec, (unsigned long)(d->free_heap_bytes / 1024U));
    display_gfx_draw_text_clipped(c, 10, y, 380, DISPLAY_FONT_SMALL, line, DISPLAY_COLOR_BLACK);

    display_gfx_draw_text(c, 10, 276, DISPLAY_FONT_SMALL,
                          "Тап: Головний | Утримання 1.5с: Оновити", DISPLAY_COLOR_BLACK);
}

/* -------------------------------------------------------------------------
 * 6 Built-in Diagnostic Test Patterns (FR-010, SC-005)
 * ------------------------------------------------------------------------- */
static void render_screen_test(display_canvas_t *c,
                               display_test_pattern_t pattern,
                               const display_view_data_t *d)
{
    switch (pattern) {
    case DISPLAY_TEST_WHITE:
        st7305_canvas_clear(c, 0x00U);
        break;

    case DISPLAY_TEST_BLACK:
        st7305_canvas_clear(c, 0xFFU);
        break;

    case DISPLAY_TEST_BORDER:
        st7305_canvas_clear(c, 0x00U);
        display_gfx_draw_rect(c, 0, 0, (int32_t)DISPLAY_WIDTH, (int32_t)DISPLAY_HEIGHT, DISPLAY_COLOR_BLACK);
        /* Corner alignment ticks */
        display_gfx_draw_line(c, 0, 0, 20, 20, DISPLAY_COLOR_BLACK);
        display_gfx_draw_line(c, 399, 0, 379, 20, DISPLAY_COLOR_BLACK);
        display_gfx_draw_line(c, 0, 299, 20, 279, DISPLAY_COLOR_BLACK);
        display_gfx_draw_line(c, 399, 299, 379, 279, DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 110, 128, DISPLAY_FONT_MEDIUM, "400x300", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 84, 160, DISPLAY_FONT_SMALL, "РАМКА 1px (0,0)-(399,299)", DISPLAY_COLOR_BLACK);
        break;

    case DISPLAY_TEST_CHECKER:
        st7305_canvas_clear(c, 0x00U);
        for (int32_t py = 0; py < (int32_t)DISPLAY_HEIGHT; py += 20) {
            for (int32_t px = 0; px < (int32_t)DISPLAY_WIDTH; px += 20) {
                if (((px / 20) + (py / 20)) % 2 == 0) {
                    st7305_canvas_fill_rect(c, px, py, 20, 20, DISPLAY_COLOR_BLACK);
                }
            }
        }
        break;

    case DISPLAY_TEST_TEXT:
        st7305_canvas_clear(c, 0x00U);
        draw_header_bar(c, "ТЕСТ ШРИФТІВ ТА КИРИЛИЦІ UA", "TEST");
        display_gfx_draw_text(c, 14, 34, DISPLAY_FONT_CLOCK_LG, "12:34", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 224, 42, DISPLAY_FONT_MEDIUM, "-24.5°C", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 224, 70, DISPLAY_FONT_MEDIUM, "88.0%", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 12, 108, DISPLAY_FONT_SMALL, "АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 12, 128, DISPLAY_FONT_SMALL, "абвгґдеєжзиіїйклмнопрстуфхцчшщьюя", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 12, 148, DISPLAY_FONT_SMALL, "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789", DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 12, 168, DISPLAY_FONT_SMALL, "Київ, Львів, Єнакієве, Їжак, Ґанок ±°%—…", DISPLAY_COLOR_BLACK);
        /* WMO icons preview row */
        display_gfx_draw_wmo_icon(c, 16, 200, 0U, true, true);
        display_gfx_draw_wmo_icon(c, 64, 200, 0U, false, true);
        display_gfx_draw_wmo_icon(c, 112, 200, 2U, true, true);
        display_gfx_draw_wmo_icon(c, 160, 200, 3U, true, true);
        display_gfx_draw_wmo_icon(c, 208, 200, 45U, true, true);
        display_gfx_draw_wmo_icon(c, 256, 200, 61U, true, true);
        display_gfx_draw_wmo_icon(c, 304, 200, 73U, true, true);
        display_gfx_draw_wmo_icon(c, 352, 200, 95U, true, true);
        display_gfx_draw_text(c, 12, 274, DISPLAY_FONT_SMALL, "Тап: далі | Утримання 1.5с: вихід", DISPLAY_COLOR_BLACK);
        break;

    case DISPLAY_TEST_TOUCH: {
        st7305_canvas_clear(c, 0x00U);
        display_gfx_draw_rect(c, 0, 0, (int32_t)DISPLAY_WIDTH, (int32_t)DISPLAY_HEIGHT, DISPLAY_COLOR_BLACK);
        display_gfx_draw_text(c, 12, 8, DISPLAY_FONT_SMALL, "ТЕСТ ДОТИКУ FT3269 (400x300)", DISPLAY_COLOR_BLACK);
        if (d != NULL && d->touch_test_has_point) {
            int32_t cx = (int32_t)d->touch_test_x;
            int32_t cy = (int32_t)d->touch_test_y;
            st7305_canvas_fill_rect(c, 0, cy - 1, (int32_t)DISPLAY_WIDTH, 3, DISPLAY_COLOR_BLACK);
            st7305_canvas_fill_rect(c, cx - 1, 0, 3, (int32_t)DISPLAY_HEIGHT, DISPLAY_COLOR_BLACK);
            char coord[32];
            snprintf(coord, sizeof(coord), "X=%u Y=%u", (unsigned)d->touch_test_x, (unsigned)d->touch_test_y);
            st7305_canvas_fill_rect(c, 10, 26, 150, 18, DISPLAY_COLOR_WHITE);
            display_gfx_draw_text(c, 12, 28, DISPLAY_FONT_SMALL, coord, DISPLAY_COLOR_BLACK);
        } else {
            display_gfx_draw_text(c, 12, 138, DISPLAY_FONT_SMALL, "Торкніться екрана в будь-якій точці...", DISPLAY_COLOR_BLACK);
        }
        display_gfx_draw_text(c, 12, 276, DISPLAY_FONT_SMALL, "Утримання 1.5с або 60с: вихід", DISPLAY_COLOR_BLACK);
        break;
    }

    default:
        st7305_canvas_clear(c, 0x00U);
        break;
    }
}

void display_ui_render(display_canvas_t *c,
                       display_screen_t screen,
                       display_test_pattern_t pattern,
                       const display_view_data_t *data)
{
    if (c == NULL || c->buf == NULL || data == NULL) {
        return;
    }

    switch (screen) {
    case DISPLAY_SCREEN_MAIN:
        render_screen_main(c, data);
        break;
    case DISPLAY_SCREEN_FORECAST:
        render_screen_forecast(c, data);
        break;
    case DISPLAY_SCREEN_SYSTEM:
        render_screen_system(c, data);
        break;
    case DISPLAY_SCREEN_TEST:
        render_screen_test(c, pattern, data);
        break;
    default:
        render_screen_main(c, data);
        break;
    }
}

display_screen_t display_ui_next_screen(display_screen_t current)
{
    switch (current) {
    case DISPLAY_SCREEN_MAIN:
        return DISPLAY_SCREEN_FORECAST;
    case DISPLAY_SCREEN_FORECAST:
        return DISPLAY_SCREEN_SYSTEM;
    case DISPLAY_SCREEN_SYSTEM:
    default:
        return DISPLAY_SCREEN_MAIN;
    }
}

display_test_pattern_t display_ui_next_test_pattern(display_test_pattern_t current)
{
    if (current < DISPLAY_TEST_WHITE || current >= DISPLAY_TEST_TOUCH) {
        return DISPLAY_TEST_WHITE;
    }
    return (display_test_pattern_t)((int)current + 1);
}

/* -------------------------------------------------------------------------
 * Canonical string mappers
 * ------------------------------------------------------------------------- */
const char *display_state_to_str(display_state_t state)
{
    switch (state) {
    case DISPLAY_STATE_UNINITIALIZED: return "uninitialized";
    case DISPLAY_STATE_READY:         return "ready";
    case DISPLAY_STATE_TEST:          return "test";
    case DISPLAY_STATE_SLEEP:         return "sleep";
    case DISPLAY_STATE_ERROR:         return "error";
    default:                          return "error";
    }
}

const char *display_state_to_uk_str(display_state_t state, display_power_mode_t pwr)
{
    switch (state) {
    case DISPLAY_STATE_UNINITIALIZED: return "Не ініціалізовано";
    case DISPLAY_STATE_READY:
        return (pwr == DISPLAY_POWER_HPM) ? "Активний (HPM)" : "Активний (LPM)";
    case DISPLAY_STATE_TEST:          return "Режим тестування";
    case DISPLAY_STATE_SLEEP:         return "Режим сну";
    case DISPLAY_STATE_ERROR:         return "Помилка дисплея";
    default:                          return "Помилка";
    }
}

const char *display_power_mode_to_str(display_power_mode_t pwr)
{
    switch (pwr) {
    case DISPLAY_POWER_LPM:   return "lpm";
    case DISPLAY_POWER_HPM:   return "hpm";
    case DISPLAY_POWER_SLEEP: return "sleep";
    default:                  return "lpm";
    }
}

const char *display_screen_to_str(display_screen_t screen)
{
    switch (screen) {
    case DISPLAY_SCREEN_MAIN:     return "main";
    case DISPLAY_SCREEN_FORECAST: return "forecast";
    case DISPLAY_SCREEN_SYSTEM:   return "system";
    case DISPLAY_SCREEN_TEST:     return "test";
    default:                      return "main";
    }
}

const char *display_screen_to_uk_str(display_screen_t screen)
{
    switch (screen) {
    case DISPLAY_SCREEN_MAIN:     return "Головний";
    case DISPLAY_SCREEN_FORECAST: return "Детальний прогноз";
    case DISPLAY_SCREEN_SYSTEM:   return "Система";
    case DISPLAY_SCREEN_TEST:     return "Тестування";
    default:                      return "Головний";
    }
}

const char *display_test_to_str(display_test_pattern_t pattern)
{
    switch (pattern) {
    case DISPLAY_TEST_NONE:    return "none";
    case DISPLAY_TEST_WHITE:   return "white";
    case DISPLAY_TEST_BLACK:   return "black";
    case DISPLAY_TEST_BORDER:  return "border";
    case DISPLAY_TEST_CHECKER: return "checker";
    case DISPLAY_TEST_TEXT:    return "text";
    case DISPLAY_TEST_TOUCH:   return "touch";
    default:                   return "none";
    }
}

const char *ft3269_state_to_str(ft3269_state_t state)
{
    switch (state) {
    case FT3269_STATE_UNINITIALIZED: return "uninitialized";
    case FT3269_STATE_NOT_FOUND:     return "not_found";
    case FT3269_STATE_OK:            return "ok";
    case FT3269_STATE_COMM_ERROR:    return "comm_error";
    default:                         return "comm_error";
    }
}

const char *ft3269_state_to_uk_str(ft3269_state_t state)
{
    switch (state) {
    case FT3269_STATE_UNINITIALIZED: return "Ініціалізація...";
    case FT3269_STATE_NOT_FOUND:     return "Не виявлено";
    case FT3269_STATE_OK:            return "Активний / OK";
    case FT3269_STATE_COMM_ERROR:    return "Помилка зв'язку";
    default:                         return "Помилка";
    }
}
