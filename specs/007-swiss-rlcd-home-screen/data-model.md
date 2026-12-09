# Phase 1 Data Model: Оновлення вигляду першої сторінки екрану у стилі «Swiss RLCD»

**Feature**: `007-swiss-rlcd-home-screen`  
**Date**: 2026-12-09

## 1. Існуюча модель даних (без змін структури `display_view_data_t`)

Перша сторінка використовує наявну незмінну (read-only) структуру `display_view_data_t` із `components/display_rlcd/include/display_rlcd.h`. Додавання нових полів або зміна NVS-схеми не потрібні.

### Поля, що використовуються на першій сторінці (`DISPLAY_SCREEN_MAIN`)

| Група | Поле `display_view_data_t` | Тип | Правило відображення / Валідація |
| :--- | :--- | :--- | :--- |
| **Статус-бар (ліворуч)** | `wifi_state` | `wifi_fsm_state_t` | Якщо `WIFI_FSM_AP_PROVISIONING_MODE` → `AP: НАЛАШТУВАННЯ` |
| **Статус-бар (ліворуч)** | `location_configured`, `location_name` | `bool`, `char[]` | Якщо не SoftAP і `location_configured == true` та рядок не порожній → UTF-8 UPPERCASE з обрізанням `…` до `x < UI_STATUS_WIFI_X - 8`; інакше → `ЛОКАЦІЯ НЕ ЗАДАНА` |
| **Статус-бар (праворуч)** | `sta_connected` | `bool` | `true` → `icon_wifi_ok` (`18×14`); `false` → `icon_wifi_off` (`18×14`, перекреслена) |
| **Рядок дати** | `time_synced`, `weekday`, `day`, `month`, `year` | `bool`, `uint8_t`, `uint16_t` | Якщо `time_synced == true`: ліворуч `uk_weekday_upper(weekday)` (`НЕДІЛЯ..СУБОТА`), праворуч `%02u %s %04u` (`09 ГРУДНЯ 2026`). Якщо `false`: ліворуч `ЧАС НЕ СИНХРОНІЗОВАНО`, праворуч `-- --- ----` |
| **Головний годинник** | `time_synced`, `hour`, `minute` | `bool`, `uint8_t` | Якщо `time_synced == true`: `%02u:%02u` (моноширинні `FONT_CLOCK_HERO` + статична двокрапка `14×14`). Якщо `false`: `--:--` |
| **Нижня зона (Температура)** | `sensor_valid`, `indoor_temp_x10` | `bool`, `int16_t` | Якщо `sensor_valid == true`: `%s%ld.%ld°` (1 десятковий знак без `C`, наприклад `22.5°`, `-5.0°`). Якщо `false`: `--.-°` |
| **Нижня зона (Вологість)** | `sensor_valid`, `indoor_rh_x10` | `bool`, `uint16_t` | Якщо `sensor_valid == true`: округлене ціле `((indoor_rh_x10 + 5) / 10)` у межах `0..100` → `%u%%` (наприклад `48%`). Якщо `false`: `--%` |

## 2. Нові дескриптори 1-бітних шрифтів та іконок (Flash-only)

### `display_bitmap_glyph_t` (внутрішня структура `display_fonts_priv.h`)

| Поле | Тип | Опис |
| :--- | :--- | :--- |
| `cp` | `uint32_t` | Unicode codepoint (ASCII, кирилиця `А-Я`, `Є`, `І`, `Ї`, `Ґ`, символи `°`, `%`, `.`, `-`, `+`, `'`, `:`, `…`) |
| `width` | `uint8_t` | Ширина гліфа в пікселях |
| `height` | `uint8_t` | Висота гліфа в пікселях |
| `advance` | `uint8_t` | Горизонтальний крок до наступного символу (для `FONT_CLOCK_HERO` — фіксований моноширинний) |
| `y_offset` | `int8_t` | Вертикальне зміщення від верхньої лінії рядка |
| `bitmap` | `const uint8_t *` | Вказівник на 1-бітний масив у Flash (row-major, MSB-left, `ceil(width / 8)` байтів на рядок) |

### `display_icon_1bpp_t` (внутрішня структура `display_fonts_priv.h`)

| Поле | Тип | Опис |
| :--- | :--- | :--- |
| `width` | `uint8_t` | Ширина іконки в пікселях |
| `height` | `uint8_t` | Висота іконки в пікселях |
| `bitmap` | `const uint8_t *` | 1-бітний растр у Flash (`ceil(width / 8)` байтів на рядок, MSB-left) |

### Розширення `display_font_id_t` (`display_rlcd.h`)

Зберігаємо наявні ідентифікатори для повної зворотної сумісності Екранів 2/3/Тест і додаємо 4 нових рівні «Swiss RLCD»:
- `DISPLAY_FONT_SMALL` (існуючий 8×12)
- `DISPLAY_FONT_MEDIUM` (існуючий 16×24)
- `DISPLAY_FONT_CLOCK_LG` (існуючий 36×56)
- `DISPLAY_FONT_SWISS_STATUS` (`14–16 px`, UPPERCASE кирилиця/латиниця)
- `DISPLAY_FONT_SWISS_DATE` (`16–18 px`, UPPERCASE кирилиця/цифри)
- `DISPLAY_FONT_SWISS_SENSOR` (`46–48 px`, `0-9`, `.`, `-`, `+`, `°`, `%`)
- `DISPLAY_FONT_SWISS_CLOCK` (`112 px`, моноширинні `0-9`, `-`, `:`)

## 3. Геометрія зон («Swiss RLCD», `ui_style.h`)

| Зона | Координати (`x, y`) | Розмір (`w × h`) | Фон / Контент |
| :--- | :--- | :--- | :--- |
| 1. Статус-бар | `0, 0` | `400 × 24 px` | `UI_COLOR_FG` / `UI_COLOR_BG` (інверсна) |
| 2. Рядок дати | `0, 24` | `400 × 32 px` | `UI_COLOR_BG` / `UI_COLOR_FG` |
| 3. Лінія-розділювач | `16, 56` | `368 × 2 px` | `UI_COLOR_FG` |
| 4. Головна зона годинника | `0, 58` | `400 × 158 px` | `UI_COLOR_BG` / `UI_COLOR_FG` |
| 5. Нижня зона сенсорів | `0, 216` | `400 × 84 px` | `UI_COLOR_BG` / `UI_COLOR_FG` |
