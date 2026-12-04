# Interface Contracts: Синхронізація часу та погодинного прогнозу погоди

**Feature**: `004-weather-time-sync` | **Date**: 2026-12-04

## 1. REST API (ESP32 Web Server — `application/json`)

### 1.1 Розширення `GET /api/status` (та `GET /api/health`)

До існуючої відповіді (`fsm_state`, `sta_ip`, `location`, `internet`, `free_heap` тощо) додаються два компактні блоки `clock` та `weather_summary`:

```json
{
  "fsm_state": "CONNECTED_STA",
  "internet": {
    "available": true,
    "checked": true,
    "checking": false,
    "last_check_uptime_sec": 42
  },
  "clock": {
    "synced": true,
    "source": "sntp",
    "local_iso": "2026-12-04T10:15:30",
    "utc_epoch": 1796372130,
    "utc_offset_sec": 7200,
    "timezone": "Europe/Kyiv",
    "tz_abbr": "EET",
    "tz_from_location": true,
    "last_sync_utc": 1796372105
  },
  "weather_summary": {
    "validity": "valid",
    "has_data": true,
    "sync_in_progress": false,
    "location_name": "Київ",
    "hours_count": 72,
    "fetched_utc": 1796372106,
    "valid_until_utc": 1796594399,
    "valid_until_local": "2026-12-06T23:59:59",
    "last_error": "",
    "current_hour": {
      "local_iso": "2026-12-04T10:00",
      "temp_c": 3.4,
      "apparent_temp_c": 0.8,
      "humidity_pct": 78,
      "precip_prob_pct": 20,
      "precip_mm": 0.0,
      "weather_code": 3,
      "weather_desc": "Хмарно",
      "pressure_hpa": 1016.5,
      "wind_speed_kmh": 14.2,
      "wind_dir_deg": 245,
      "is_day": 1
    }
  }
}
```

Можливі значення `weather_summary.validity`: `"unavailable"`, `"no_location"`, `"location_mismatch"`, `"valid"`, `"expired"`.
Якщо `current_hour` недоступний (немає даних або час поза межами), поле має значення `null`.

### 1.2 Новий маршрут `GET /api/debug/weather`

Повертає повний діагностичний зріз поточного часу, стану синхронізації та масиву погодинного прогнозу (до 72 записів на 3 дні).
Реалізується через потокову відправку (`httpd_resp_send_chunk`) для нульової фрагментації SRAM.

**HTTP 200 OK (`application/json`)**:
```json
{
  "internet_available": true,
  "clock": {
    "synced": true,
    "source": "sntp",
    "local_iso": "2026-12-04T10:15:30",
    "utc_epoch": 1796372130,
    "utc_offset_sec": 7200,
    "timezone": "Europe/Kyiv",
    "tz_abbr": "EET",
    "tz_from_location": true,
    "last_sync_utc": 1796372105
  },
  "forecast": {
    "validity": "valid",
    "has_data": true,
    "sync_in_progress": false,
    "location_name": "Київ",
    "latitude": 50.4501,
    "longitude": 30.5234,
    "fetched_utc": 1796372106,
    "valid_from_local": "2026-12-04T00:00",
    "valid_until_local": "2026-12-06T23:59:59",
    "current_hour_index": 10,
    "count": 72,
    "last_error": "",
    "hourly": [
      {
        "t": 1796335200,
        "local": "2026-12-04T00:00",
        "temp": 1.2,
        "app": -1.5,
        "hum": 84,
        "pp": 10,
        "pr": 0.0,
        "code": 2,
        "pres": 1018.1,
        "ws": 11.5,
        "wd": 230,
        "day": 0
      }
    ]
  }
}
```

### 1.3 Новий маршрут `POST /api/debug/weather/sync`

Допоміжний діагностичний тригер для тестування:
- Ініціює позачергову синхронізацію часу й прогнозу (якщо є Інтернет) та виводить поточний стан і 3-денну таблицю прогнозу в Serial/UART.
- **HTTP 200 OK**: `{"status":"triggered","internet_available":true}` (або `"internet_available":false`, при цьому поточний офлайн-стан і кеш усе одно виводяться у Serial).

## 2. Зовнішні контракти

### 2.1 ESP32 → Open-Meteo Forecast API (HTTPS)

- **URL**:
  ```text
  https://api.open-meteo.com/v1/forecast?latitude={lat:.4f}&longitude={lon:.4f}&hourly=temperature_2m,apparent_temperature,relative_humidity_2m,precipitation_probability,precipitation,weather_code,surface_pressure,wind_speed_10m,wind_direction_10m,is_day&timezone=auto&forecast_days=3&timeformat=unixtime
  ```
- **Method**: `GET`, TLS із `esp_crt_bundle_attach`, таймаут `6000 ms`, статичний буфер прийому `16384 B`.
- **Очікувані поля відповіді**:
  - `utc_offset_seconds` (int), `timezone` (string), `timezone_abbreviation` (string)
  - `hourly.time[]`, `hourly.temperature_2m[]`, `hourly.apparent_temperature[]`, `hourly.relative_humidity_2m[]`, `hourly.precipitation_probability[]`, `hourly.precipitation[]`, `hourly.weather_code[]`, `hourly.surface_pressure[]`, `hourly.wind_speed_10m[]`, `hourly.wind_direction_10m[]`, `hourly.is_day[]`
  - HTTP-заголовок `Date` (RFC 7231) читається як резервне джерело UTC-часу, якщо SNTP недоступний.

### 2.2 ESP32 → SNTP (UDP 123)

- Сервери: `pool.ntp.org` (основний), `time.google.com` (резервний).
- Неблокуючий режим (`esp_netif_sntp`), очікування синхронізації у `weather_sync_task` з обмеженим таймаутом `5000 ms`, періодична повторна синхронізація кожні `6 годин` (`21600 s`).

## 3. Контракт Serial/UART Debug-інтерфейсу (`ESP_LOGI`, тег `"weather_time"`)

1. **Рядок статусу (при кожній події синхронізації/зміни стану та кожні 60 с у діагностиці)**:
   ```text
   I (12345) weather_time: [CLOCK] 2026-12-04 10:15:30 EET (UTC+02:00) | synced=1 src=sntp | inet=1
   I (12346) weather_time: [WEATHER] status=VALID loc='Київ' (50.4501,30.5234) | valid_until=2026-12-06 23:59:59 | now: 3.4C (feels 0.8C) WMO=3 hum=78% pop=20% precip=0.0mm pres=1016.5hPa wind=14.2km/h@245deg day=1
   ```
2. **Повний 3-денний дамп (після успішного завантаження прогнозу або за `POST /api/debug/weather/sync`)**:
   ```text
   I (12350) weather_time: === 3-Day Hourly Forecast (72h) for 'Київ' ===
   I (12351) weather_time: LocalTime        | Temp  | Feels | WMO | Hum | PoP | Rain | Press  | Wind       | D
   I (12352) weather_time: 2026-12-04 00:00 |  1.2C | -1.5C |   2 | 84% | 10% | 0.0  | 1018.1 | 11.5@230   | 0
   ...
   I (12410) weather_time: === End Forecast (valid until 2026-12-06 23:59:59) ===
   ```
   *(З короткою паузою `5 ms` кожні 12 рядків для надійної передачі в UART без втрати символів).*

## 4. Контракт діагностичної панелі Веб-інтерфейсу (`index.html`, `app.js`, `style.css`)

- На головній сторінці налаштувань додається окрема картка **«Debug: Час та прогноз погоди (3 дні)»**:
  - **Живий локальний годинник** (`HH:MM:SS` + дата `YYYY-MM-DD`), часовий пояс, бейдж синхронізації (`Синхронізовано` / `Не синхронізовано`), час останньої синхронізації.
  - **Бейдж актуальності прогнозу** (`Актуальний` зелений / `Застарілий` червоний / `Локацію змінено` жовтий / `Відсутній` сірий) + межа актуальності (`Дійсний до: ...`).
  - **Картка поточної години** з усіма розширеними метриками (температура, відчутна, стан погоди, вологість, імовірність/кількість опадів, тиск, вітер + напрямок, день/ніч).
  - **Перемикач днів** (`Сьогодні`, `Завтра`, `Післязавтра`) + компактна прокручувана таблиця погодинного прогнозу (24 рядки на день) з виділенням поточної години.
  - **Кнопки керування**: «Оновити дані» (перечитує `GET /api/debug/weather`) та «Синхронізувати / Дамп у Serial» (викликає `POST /api/debug/weather/sync`).

## 5. Внутрішні C-контракти компонентів

- `geo_search.h`:
  - `typedef void (*geo_internet_cb_t)(bool available, void *ctx);`
  - `void geo_search_register_internet_cb(geo_internet_cb_t cb, void *ctx);`
  - `bool geo_search_acquire_tls_lock(uint32_t timeout_ms);` / `void geo_search_release_tls_lock(void);`
- `weather_time.h`:
  - `esp_err_t weather_time_init(void);`
  - `void weather_time_notify_internet_changed(bool available);`
  - `void weather_time_notify_location_changed(void);`
  - `void weather_time_request_sync_and_dump(void);`
  - `void weather_time_get_clock_snapshot(weather_clock_state_t *out_clock, int64_t *out_now_utc);`
  - `weather_validity_t weather_time_get_forecast_summary(...);`
  - `esp_err_t weather_time_copy_forecast_snapshot(weather_forecast_snapshot_t *out_snapshot);`
  - `void weather_time_log_debug_status(bool include_hourly_table);`
  - `uint32_t weather_time_get_sync_stack_hwm_bytes(void);`
  - Чисті тестовані функції (`weather_time_core.c`):
    - `esp_err_t weather_time_parse_open_meteo_json(...)`
    - `esp_err_t weather_time_parse_http_date(...)`
    - `int32_t weather_time_kyiv_utc_offset(int64_t utc_epoch)`
    - `bool weather_time_compute_utc(const weather_clock_state_t *clock, int64_t now_uptime_sec, int64_t *out_utc)`
    - `weather_validity_t weather_time_evaluate_validity(...)`
    - `int weather_time_find_hour_index(...)`
    - `const char *weather_time_wmo_to_uk_str(uint8_t wmo_code)`
