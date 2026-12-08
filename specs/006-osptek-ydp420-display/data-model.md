# Data Model & State Machines: Підтримка дисплея Osptek YDP420HT004-V3

**Feature**: `006-osptek-ydp420-display` | **Date**: 2026-12-08

---

## 1. Константи геометрії та пакування панелі ST7305 (400×300 Landscape)

| Параметр | Значення | Пояснення |
|----------|----------|-----------|
| `DISPLAY_WIDTH` | `400` | Фіксована ширина в альбомній орієнтації (`FR-004`) |
| `DISPLAY_HEIGHT` | `300` | Фіксована висота в альбомній орієнтації (`FR-004`) |
| `DISPLAY_DATA_WIDTH` | `200` (`400 / 2`) | Кількість горизонтальних пар пікселів |
| `DISPLAY_DATA_HEIGHT` | `75` (`300 / 4`) | Кількість вертикальних блоків по 4 пікселі |
| `DISPLAY_FB_SIZE` | `15000` байт | Розмір статичного DMA-сумісного кадрового буфера (`200 × 75`) |
| `DISPLAY_COLOR_WHITE` | `0` | Світлий рефлективний фон (початкове заповнення `0x00`) |
| `DISPLAY_COLOR_BLACK` | `1` | Темний контрастний піксель контенту |
| `ST7305_SPI_CHUNK_BYTES` | `4096` | Максимальний розмір одного SPI DMA-фрагмента |
| `FT3269_I2C_ADDR` | `0x38` | 7-бітна I²C-адреса контролера дотику FT3269 |
| `FT3269_ERROR_THRESHOLD` | `3` | Кількість послідовних помилок I²C до `FT3269_STATE_COMM_ERROR` |

### Формули відображення координат (чисті функції, тестовані в Unity)

1. **Піксель `(x, y)` → індекс байта та біт у буфері ST7305** (`x ∈ [0..399]`, `y ∈ [0..299]`):
   - Якщо `x >= 400` або `y >= 300`: операція ігнорується (безпечний кліпінг).
   - `byte_x = x / 2`
   - `inv_y = 299 - y`
   - `block_y = inv_y / 4`
   - `idx = byte_x * 75 + block_y` (`0..14999`)
   - `bit = 7 - (((inv_y % 4) << 1) | (x % 2))` (`0..7`)
   - `BLACK` встановлює `fb[idx] |= (1U << bit)`; `WHITE` очищує `fb[idx] &= ~(1U << bit)`.

2. **Сирі координати FT3269 `(raw_x, raw_y)` → альбомні координати екрана `(x, y)`**:
   - `clamped_raw_x = (raw_x >= 300) ? 299 : raw_x`
   - `clamped_raw_y = (raw_y >= 400) ? 399 : raw_y`
   - `x = clamped_raw_y` (`0..399`)
   - `y = 299 - clamped_raw_x` (`0..299`)

---

## 2. Сутності та структури даних у RAM (без змін NVS)

### 2.1. `display_canvas_t` — Логічне полотно кадру

```c
typedef struct {
    uint8_t *buf;        /* Вказівник на статичний DMA_ATTR буфер [15000] */
    size_t buf_size;     /* 15000 байт */
    uint16_t width;      /* 400 */
    uint16_t height;     /* 300 */
    bool dirty;          /* true, якщо буфер змінено після останнього flush */
} display_canvas_t;
```

### 2.2. Переліки станів дисплея, екранів, тестів і сенсора

```c
typedef enum {
    DISPLAY_STATE_UNINITIALIZED = 0,
    DISPLAY_STATE_READY,        /* Активний штатний режим (HPM або LPM) */
    DISPLAY_STATE_TEST,         /* Активний режим візуальних/сенсорних тестів */
    DISPLAY_STATE_SLEEP,        /* Панель у ручному режимі сну (0x28 + 0x10) */
    DISPLAY_STATE_ERROR,        /* Збій ініціалізації або передачі по SPI */
} display_state_t;

typedef enum {
    DISPLAY_POWER_LPM = 0,      /* ST7305 Low Power Mode (0x39, 1 Гц AC) */
    DISPLAY_POWER_HPM,          /* ST7305 High Power Mode (0x38, 16 Гц) */
    DISPLAY_POWER_SLEEP,        /* ST7305 Display OFF + Sleep In */
} display_power_mode_t;

typedef enum {
    DISPLAY_SCREEN_MAIN = 0,    /* Екран 1: Головний (годинник + клімат + погода + смужка +3/+6/+9/+12г) */
    DISPLAY_SCREEN_FORECAST,    /* Екран 2: Детальний прогноз погоди (12–24 год + 3 дні) */
    DISPLAY_SCREEN_SYSTEM,      /* Екран 3: Система (Wi-Fi/IP/SoftAP, час, HDC1080, дисплей/тач) */
    DISPLAY_SCREEN_TEST,        /* Режим тестування (відображає active_test_pattern) */
} display_screen_t;

typedef enum {
    DISPLAY_TEST_NONE = 0,
    DISPLAY_TEST_WHITE,         /* Суцільний світлий фон (0x00) */
    DISPLAY_TEST_BLACK,         /* Суцільний темний екран (0xFF) */
    DISPLAY_TEST_BORDER,        /* 1-піксельна периметральна рамка + кутові мітки 400×300 */
    DISPLAY_TEST_CHECKER,       /* Шаховий/сітковий візерунок перевірки контрасту */
    DISPLAY_TEST_TEXT,          /* Тест української кирилиці (Є/І/Ї/Ґ), латиниці, цифр та іконок */
    DISPLAY_TEST_TOUCH,         /* Інтерактивний тест координат дотику FT3269 (перехрестя + X,Y) */
    DISPLAY_TEST_COUNT
} display_test_pattern_t;

typedef enum {
    FT3269_STATE_UNINITIALIZED = 0,
    FT3269_STATE_NOT_FOUND,     /* Не відповідає на I²C 0x38 під час зондування */
    FT3269_STATE_OK,            /* Ініціалізовано, штатне опитування кожні 30 мс */
    FT3269_STATE_COMM_ERROR,    /* >= 3 послідовних помилок I²C; повторне зондування раз на 15 с */
} ft3269_state_t;
```

### 2.3. `display_view_data_t` — Агрегований знімок даних для рендерингу (чисте ядро `display_ui.c`)

Формується раз на `500 мс` (або миттєво при команді/дотику) з потокобезпечних знімків існуючих сервісів (`weather_time`, `hdc1080`, `wifi_manager`, `config_store`, `geo_search`) без жодних прямих викликів ESP-IDF усередині `display_ui.c`:

- **Час та дата**: `bool time_synced`, `int64_t local_epoch` (або розкладені `year, month, day, weekday, hour, minute`), `char tz_abbr[13]`, `weather_time_source_t time_source`.
- **Кімнатний мікроклімат (HDC1080)**: `hdc1080_state_t sensor_state`, `bool sensor_valid`, `int16_t indoor_temp_x10`, `uint16_t indoor_rh_x10`, `bool sensor_low_voltage`.
- **Локація**: `bool location_configured`, `char location_name[65]`.
- **Зовнішня погода та прогноз**:
  - `weather_validity_t weather_validity`, `bool weather_has_data`, `bool weather_syncing`, `int64_t weather_fetched_utc`.
  - Поточна година: `bool has_current`, `weather_hourly_point_t current` (`temp_x10`, `apparent_temp_x10`, `wind_speed_x10`, `humidity_pct`, `pressure_x10`, `precip_prob_pct`, `weather_code`, `is_day`).
  - Смужка найближчого прогнозу для Екрана 1 (`4` кроки: `+3г`, `+6г`, `+9г`, `+12г`): `uint8_t strip_count`, `display_forecast_slot_t strip[4]` (`hour_local`, `temp_x10`, `precip_prob_pct`, `weather_code`, `is_day`).
  - Детальні дані для Екрана 2:
    - Погодинні слоти (до `8` рядків із кроком 3 год на 24 год): `uint8_t hourly_count`, `display_forecast_slot_t hourly[8]`.
    - Зведення на `3` дні (Сьогодні / Завтра / Післязавтра): `uint8_t daily_count`, `display_daily_summary_t daily[3]` (`day`, `month`, `weekday`, `temp_min_x10`, `temp_max_x10`, `max_precip_prob_pct`, `precip_sum_x10`, `dominant_wmo_code`).
- **Мережа та система (для Екранів 1 і 3)**:
  - `wifi_fsm_state_t wifi_state`, `bool sta_connected`, `bool internet_available`, `char sta_ssid[33]`, `char sta_ip[16]`, `int8_t sta_rssi`, `uint8_t ap_clients`, `char ap_ip[16]`, `uint32_t uptime_sec`, `uint32_t free_heap_bytes`.
- **Діагностика дисплея/тачскрина (для Екрана 3 та тесту дотику)**:
  - `display_state_t disp_state`, `uint32_t refresh_count`, `uint32_t disp_err_count`, `ft3269_state_t touch_state`, `uint8_t touch_chip_id`, `uint32_t touch_count`, `bool touch_test_has_point`, `uint16_t touch_test_x`, `uint16_t touch_test_y`.

> **Оптимізація оновлень (Dirty Signature, `FR-007`)**: `display_ui_compute_signature(screen, test_pattern, &view_data)` обчислює 32-бітний FNV-1a хеш тільки тих полів, що **фактично відображаються** на поточному активному екрані (наприклад, на Екрані 1 — хвилина, дата, HDC1080 `temp_x10`/`rh_x10`, поточна година погоди, смужка `+3..+12г`, локація та стан Wi-Fi; секунди й вільна пам'ять не викликають зайвого перемальовування Екрана 1!). Перемальовування та `flush` виконуються лише при зміні сигнатури або при явному запиті `refresh`/`reinit`.

### 2.4. `display_status_snapshot_t` — Потокобезпечний стан для `/api/status` та Serial

Захищений `s_state_mutex` (`SemaphoreHandle_t`), без динамічних полів (~128 байт):

```c
typedef struct {
    display_state_t state;
    display_power_mode_t power_mode;
    display_screen_t active_screen;
    display_test_pattern_t test_pattern;
    uint16_t width;                  /* 400 */
    uint16_t height;                 /* 300 */
    uint32_t refresh_count;
    uint32_t err_count;
    int64_t last_refresh_uptime_sec;
    int64_t last_refresh_utc_epoch;
    /* Стан контролера дотику FT3269 */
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
```

### 2.5. `display_cmd_t` — Команди неблокуючої черги (`s_cmd_queue`, глибина `8`)

```c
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
    display_screen_t screen;          /* для DISPLAY_CMD_SET_SCREEN */
    display_test_pattern_t pattern;   /* для DISPLAY_CMD_START_TEST */
} display_cmd_t;
```

---

## 3. Автомати станів (FSM)

### 3.1. Життєвий цикл дисплея та екранів (`display_ui_fsm` / `display_rlcd`)

```text
[UNINITIALIZED]
   │ st7305_init() OK + clear(WHITE) + render(MAIN) + flush()
   ▼
[READY :: MAIN] ◄──── 30с бездіяльності (з FORECAST / SYSTEM) ────┐
   │ ▲                                                             │
   │ │ Короткий тап: MAIN -> FORECAST -> SYSTEM -> MAIN            │
   │ └─────────────────────────────────────────────────────────────┘
   │
   ├── Довгий тап (>= 1.5с) ──► Примусовий flush + weather_time_request_sync_and_dump()
   │
   ├── Команда SLEEP (Web UI) ──► [SLEEP] (ST7305 0x28 + 0x10)
   │                                │ Команда WAKE або перший дотик (поглинається)
   │                                └──► [READY :: MAIN] (0x11 + 0x29 + flush)
   │
   ├── Команда START_TEST(pattern) ──► [TEST :: pattern]
   │                                     │ Короткий тап:
   │                                     │   - якщо TEST_TOUCH: оновити маркер (x,y) і скинути 60с таймер
   │                                     │   - інакше: наступний шаблон і скинути 60с таймер
   │                                     │ Вихід (EXIT_TEST / довгий тап >= 1.5с / 60с бездіяльності):
   │                                     └──► [READY :: MAIN]
   │
   └── Помилка SPI flush ──► [ERROR] (err_count++, не блокує систему)
                               │ Команда REINIT (Web UI) або успішний flush
                               └──► [READY :: MAIN]
```

### 3.2. Автомат жестів тачскрина FT3269 (`ft3269_gesture_fsm_t` у `ft3269_core.c`)

```c
typedef enum {
    FT3269_GESTURE_NONE = 0,
    FT3269_GESTURE_SHORT_TAP,     /* Відпускання після 40..1499 мс */
    FT3269_GESTURE_LONG_PRESS,    /* Одноразово при утриманні >= 1500 мс */
    FT3269_GESTURE_TOUCH_POINT,   /* Миттєва точка для DISPLAY_TEST_TOUCH */
} ft3269_gesture_t;
```

Правила переходів (детерміновані, на основі монотонного часу `now_ms`, 100% тестовані в Unity):
1. `IDLE` → `DEBOUNCE_DOWN`: зчитано `point_count > 0`; запам'ятовуються `press_start_ms = now_ms`, координати `(x, y)`.
2. `DEBOUNCE_DOWN` → `PRESSED`: палець утримується `>= 40 мс` (інакше при зникненні раніше 40 мс — повернення в `IDLE`, брязкіт відфільтровано).
3. `PRESSED` → `LONG_FIRED`: утримання досягло `>= 1500 мс` → **одноразово** повертається `FT3269_GESTURE_LONG_PRESS`. Подальше утримання не генерує жодних подій (`SC-004`).
4. `PRESSED` → `RELEASE_COOLDOWN`: контакт зник (`point_count == 0` протягом `>= 60 мс` антидребезгу відпускання) до `1500 мс` → якщо пройшло `>= 200 мс` від попереднього жесту, повертається `FT3269_GESTURE_SHORT_TAP`.
5. `LONG_FIRED` → `RELEASE_COOLDOWN`: контакт зник протягом `>= 60 мс` → без генерації додаткових подій.
6. `RELEASE_COOLDOWN` → `IDLE`: минає `200 мс` після відпускання (захист від подвійного фантомного кліку).
7. **Режим сну дисплея**: коли `display_state == DISPLAY_STATE_SLEEP`, перехід у `PRESSED` одразу повертає подію пробудження та переводить автомат у `LONG_FIRED` (поглинання до повного відпускання), щоб пробудження не перемикало екран (`FR-006`, `FR-009`).

### 3.3. Автомат працездатності контролера FT3269

- `UNINITIALIZED` → зондування `0x38` + читання `CHIP_ID (0xA3)`:
  - Успіх (ACK та `chip_id != 0x00 && chip_id != 0xFF`) → `FT3269_STATE_OK`, `consecutive_errors = 0`.
  - NACK / timeout при первинному зондуванні → `FT3269_STATE_NOT_FOUND` (повторне зондування раз на `15 с`).
- `FT3269_STATE_OK` → помилка читання I²C:
  - `consecutive_errors++`, `err_count++`.
  - При `consecutive_errors < 3`: залишається `OK` (захист від поодинокої перешкоди).
  - При `consecutive_errors >= 3`: перехід у `FT3269_STATE_COMM_ERROR`, скидання автомата жестів у `IDLE` (жодних «залиплих» дотиків), повторне зондування раз на `15 с`.
- `NOT_FOUND` або `COMM_ERROR` → успішне повторне зондування (через `15 с` або за командою `REINIT`) → повернення в `FT3269_STATE_OK`.

---

## 4. Бюджет пам'яті (ESP32-C6 512KB SRAM / 3MB App Flash)

| Ресурс | Розмір | Тип алокації |
|--------|--------|--------------|
| Кадровий буфер ST7305 (`s_fb`) | `15 000` Б | Статична `DMA_ATTR` SRAM (0 heap) |
| Стек задачі `display_task` | `4 096` Б | FreeRTOS task stack (контроль HWM) |
| Черга команд `s_cmd_queue` (8 × 12 Б) | `~160` Б | Статична/одноразова при `init` |
| Знімки `display_view_data_t` + `display_status_snapshot_t` | `~2 200` Б | Статичні у `display_rlcd.c` (0 heap у циклі) |
| Буфер копії прогнозу `s_weather_snap` (`weather_forecast_snapshot_t`) | `~1 900` Б | Статичний у `display_rlcd.c` (ніколи на стеку `display_task`!) |
| Растрові шрифти + іконки WMO | `~25–35` КБ | Flash `.rodata` (0 SRAM) |
| **Разом додатково в SRAM** | **~23.4 КБ** | < 4.6% від 512 КБ SRAM |
