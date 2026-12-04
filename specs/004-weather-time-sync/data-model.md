# Data Model: Синхронізація поточного часу та погодинного прогнозу погоди

**Feature**: `004-weather-time-sync` | **Date**: 2026-12-04

Усі структури нижче зберігаються в оперативній пам'яті (RAM) компонента `weather_time` та захищаються FreeRTOS-м'ютексом `s_state_mutex`. Схема NVS (`config_store`, `schema_ver = 2`) не змінюється.

## 1. Константи та обмеження

| Константа | Значення | Призначення |
|-----------|----------|-------------|
| `WEATHER_MAX_HOURS` | `72` | 3 повні календарні доби (поточний день + 2 наступні дні × 24 год) |
| `WEATHER_TZ_NAME_MAX_LEN` | `32` | Максимальна довжина IANA-назви часового поясу (наприклад, `"Europe/Kyiv"`) |
| `WEATHER_TZ_ABBR_MAX_LEN` | `12` | Коротка абревіатура часового поясу (наприклад, `"EET"`, `"GMT+2"`) |
| `WEATHER_REFRESH_INTERVAL_SEC` | `3600` | Планове оновлення прогнозу щогодини (60 хв, Уточнення Q3) |
| `WEATHER_TIME_RESYNC_INTERVAL_SEC` | `21600` | Планова корекція часу раз на 6 годин (Уточнення Q3) |
| `WEATHER_COORD_EPSILON` | `0.0001` | Поріг порівняння координат локації (~11 м) для виявлення зміни локації |

## 2. Сутності (C-структури)

### 2.1 `weather_time_source_t` — Джерело синхронізації часу

```c
typedef enum {
    WEATHER_TIME_SRC_NONE = 0,       // Час ще не синхронізовано
    WEATHER_TIME_SRC_SNTP,           // Синхронізовано через SNTP (основне джерело)
    WEATHER_TIME_SRC_HTTP_DATE       // Резервна синхронізація з HTTP-заголовка Date Open-Meteo
} weather_time_source_t;
```

### 2.2 `weather_clock_state_t` — Стан синхронізованого годинника

| Поле | Тип | Опис |
|------|-----|------|
| `synced` | `bool` | Чи відбулася принаймні одна успішна синхронізація часу |
| `source` | `weather_time_source_t` | Джерело останньої синхронізації |
| `synced_utc_epoch` | `int64_t` | UTC Unix timestamp (секунди) у момент останньої синхронізації |
| `synced_uptime_sec` | `int64_t` | Значення монотонного лічильника `esp_timer` (секунди) у момент синхронізації |
| `utc_offset_sec` | `int32_t` | Актуальне зміщення локального часу відносно UTC у секундах (наприклад, `+7200` або `+10800`) |
| `tz_from_location` | `bool` | `true`, якщо часовий пояс отримано за координатами локації; `false` — використовується резервний `Europe/Kyiv` |
| `tz_name` | `char[33]` | Назва часового поясу (за замовчуванням `"Europe/Kyiv"`) |
| `tz_abbr` | `char[13]` | Коротка назва поясу (`"EET"`, `"EEST"`, `"GMT+2"` тощо) |

**Правило обчислення поточного часу (FR-004, FR-005)**:
- `current_utc = synced_utc_epoch + (now_uptime_sec - synced_uptime_sec)` (за умови `synced == true` та `now_uptime_sec >= synced_uptime_sec`).
- Якщо `tz_from_location == false`, `utc_offset_sec` обчислюється динамічно за правилом DST для `Europe/Kyiv` (остання неділя березня 01:00 UTC → `+10800`, остання неділя жовтня 01:00 UTC → `+7200`).
- `local_epoch = current_utc + utc_offset_sec`, календарні поля (`YYYY-MM-DD HH:MM:SS`) отримуються через `gmtime_r(&local_epoch, &tm)`.

### 2.3 `weather_hourly_point_t` — Погодинна точка прогнозу (розширений набір, Уточнення Q2)

Компактна структура фіксованого розміру (**24 байти**):

| Поле | Тип | Одиниця / діапазон | Поле Open-Meteo |
|------|-----|--------------------|-----------------|
| `timestamp_utc` | `int64_t` | UTC Unix epoch (секунди, початок години) | `hourly.time[i]` |
| `temp_x10` | `int16_t` | `0.1 °C` (наприклад, `-45` = `-4.5 °C`) | `hourly.temperature_2m[i]` |
| `apparent_temp_x10` | `int16_t` | `0.1 °C` | `hourly.apparent_temperature[i]` |
| `precip_x10` | `uint16_t` | `0.1 мм` (`0..6553.5 мм`) | `hourly.precipitation[i]` |
| `pressure_x10` | `uint16_t` | `0.1 гПа` (наприклад, `10132` = `1013.2 hPa`) | `hourly.surface_pressure[i]` |
| `wind_speed_x10` | `uint16_t` | `0.1 км/год` | `hourly.wind_speed_10m[i]` |
| `wind_dir_deg` | `uint16_t` | `0..360°` | `hourly.wind_direction_10m[i]` |
| `humidity_pct` | `uint8_t` | `0..100 %` | `hourly.relative_humidity_2m[i]` |
| `precip_prob_pct` | `uint8_t` | `0..100 %` | `hourly.precipitation_probability[i]` |
| `weather_code` | `uint8_t` | WMO код `0..99` | `hourly.weather_code[i]` |
| `is_day` | `uint8_t` | `0` (ніч) або `1` (день) | `hourly.is_day[i]` |

*Загальний обсяг масиву на 72 години*: `72 × 24 = 1728 байтів` (~1.7 КБ статичної SRAM).

### 2.4 `weather_validity_t` — Статус актуальності прогнозу

```c
typedef enum {
    WEATHER_VALIDITY_UNAVAILABLE = 0,     // Прогноз ще не завантажено або час не синхронізовано
    WEATHER_VALIDITY_NO_LOCATION,         // Локацію не налаштовано (FR-011)
    WEATHER_VALIDITY_LOCATION_MISMATCH,   // Локацію змінено, кеш належить попередній локації
    WEATHER_VALIDITY_VALID,               // Кеш чинний: current_utc <= valid_until_utc (FR-006)
    WEATHER_VALIDITY_EXPIRED              // Горизонт прогнозу перевищено: current_utc > valid_until_utc (FR-007)
} weather_validity_t;
```

### 2.5 `weather_forecast_snapshot_t` — Знімок 3-денного прогнозу погоди

| Поле | Тип | Опис |
|------|-----|------|
| `has_data` | `bool` | Чи містить структура успішно розпарсені погодинні дані |
| `location_name` | `char[LOC_NAME_MAX_LEN + 1]` | Назва населеного пункту, для якого отримано прогноз |
| `latitude` | `double` | Широта запитаної локації |
| `longitude` | `double` | Довгота запитаної локації |
| `utc_offset_sec` | `int32_t` | Зміщення часового поясу з відповіді Open-Meteo |
| `fetched_utc_epoch` | `int64_t` | UTC час успішного завантаження прогнозу |
| `fetched_uptime_sec` | `int64_t` | Uptime пристрою у момент завантаження |
| `valid_from_utc` | `int64_t` | `points[0].timestamp_utc` (початок 1-ї години 1-го дня) |
| `valid_until_utc` | `int64_t` | `points[count - 1].timestamp_utc + 3599` (кінець останньої години 3-го дня — `23:59:59`) |
| `count` | `uint8_t` | Кількість валідних погодинних записів (`0..72`) |
| `points` | `weather_hourly_point_t[72]` | Упорядкований масив погодинних записів |

### 2.6 `weather_sync_diagnostics_t` — Стан фонової синхронізації

| Поле | Тип | Опис |
|------|-----|------|
| `sync_in_progress` | `bool` | Чи виконується зараз мережевий запит |
| `last_error` | `char[64]` | Короткий опис останньої помилки (порожній рядок, якщо остання спроба успішна) |
| `consecutive_failures` | `uint16_t` | Лічильник послідовних невдалих спроб (для backoff 30с / 60с / 300с) |
| `next_weather_sync_uptime_sec` | `int64_t` | Запланований uptime наступного оновлення погоди |
| `next_time_sync_uptime_sec` | `int64_t` | Запланований uptime наступної корекції часу |

## 3. Машина станів актуальності прогнозу

```mermaid
stateDiagram-v2
    [*] --> NO_LOCATION : Старт без локації
    [*] --> UNAVAILABLE : Старт із локацією, до першої синхронізації
    NO_LOCATION --> UNAVAILABLE : Збережено локацію
    UNAVAILABLE --> VALID : Успішний fetch + synced clock
    VALID --> VALID : Поточний час <= valid_until_utc (онлайн або офлайн)
    VALID --> EXPIRED : Офлайн і поточний час > valid_until_utc
    VALID --> LOCATION_MISMATCH : Користувач змінив локацію
    EXPIRED --> LOCATION_MISMATCH : Користувач змінив локацію
    LOCATION_MISMATCH --> VALID : Успішний fetch для нової локації
    EXPIRED --> VALID : Інтернет відновлено + успішний fetch
    VALID --> NO_LOCATION : Factory Reset
    EXPIRED --> NO_LOCATION : Factory Reset
    LOCATION_MISMATCH --> NO_LOCATION : Factory Reset
```

## 4. Правила валідації при парсингу Open-Meteo

1. Обов'язкові поля верхнього рівня: `utc_offset_seconds` (число в межах `[-43200, +50400]`), об'єкт `hourly`.
2. Усі 11 масивів у `hourly` (`time`, `temperature_2m`, `apparent_temperature`, `relative_humidity_2m`, `precipitation_probability`, `precipitation`, `weather_code`, `surface_pressure`, `wind_speed_10m`, `wind_direction_10m`, `is_day`) ПОВИННІ бути JSON-масивами однакової довжини `N` (`1 <= N <= 72`, зазвичай `72`).
3. Масив `time` ПОВИНЕН бути строго зростаючим (`time[i] > time[i-1]`), значення > `1700000000` (після 2023 року).
4. Значення, що виходять за фізичні межі або мають `null` у JSON, клампуються або відхиляють запис як невалідний; при помилці парсингу функція повертає `ESP_ERR_INVALID_ARG` і **не модифікує** чинний кеш (`FR-009`).
