# UI Contract: Перша сторінка екрану «Swiss RLCD» (400 × 300 px)

**Feature**: `007-swiss-rlcd-home-screen`  
**Scope**: `components/display_rlcd` (`ui_style.h`, `display_ui.c`, `display_gfx.c`, `display_fonts_swiss.c`)

## 1. Публічний заголовок токенів стилю (`components/display_rlcd/include/ui_style.h`)

```c
#define UI_SCREEN_W             400
#define UI_SCREEN_H             300

#define UI_COLOR_BG             0x00  /* Світлий (рефлективний) */
#define UI_COLOR_FG             0x01  /* Темний (активний піксель) */

#define UI_MARGIN_X             16
#define UI_CONTENT_PAD_X        24
#define UI_STROKE_W             2

/* 1. Інверсний статус-бар */
#define UI_STATUS_BAR_Y         0
#define UI_STATUS_BAR_H         24
#define UI_STATUS_CITY_X        14
#define UI_STATUS_CITY_Y        4
#define UI_STATUS_WIFI_X        368
#define UI_STATUS_WIFI_Y        5
#define UI_STATUS_WIFI_W        18
#define UI_STATUS_WIFI_H        14

/* 2. Зона дати та розділювач */
#define UI_DATE_ROW_Y           24
#define UI_DATE_ROW_H           32
#define UI_DATE_TEXT_Y          31
#define UI_DIVIDER_Y            56
#define UI_DIVIDER_X1           UI_MARGIN_X
#define UI_DIVIDER_X2           (UI_SCREEN_W - UI_MARGIN_X)

/* 3. Головна зона годинника */
#define UI_CLOCK_ZONE_Y         58
#define UI_CLOCK_ZONE_H         158
#define UI_CLOCK_CENTER_X       (UI_SCREEN_W / 2)
#define UI_CLOCK_CENTER_Y       137
#define UI_CLOCK_FONT_H         112

/* 4. Нижня зона сенсорів */
#define UI_SENSOR_ZONE_Y        216
#define UI_SENSOR_ZONE_H        84
#define UI_SENSOR_BASELINE_Y    276
#define UI_SENSOR_FONT_H        46
#define UI_SENSOR_ICON_GAP      10

/* Лівий блок (Температура) */
#define UI_TEMP_ICON_X          24
#define UI_TEMP_TEXT_X          56

/* Правий блок (Вологість) */
#define UI_HUM_ICON_RIGHT_X     376
#define UI_HUM_TEXT_RIGHT_X     340
```

## 2. Контракт графічних примітивів (`display_rlcd.h`)

Додаткові чисті (off-target testable) функції рендерингу на `display_canvas_t`:

- `uint32_t display_utf8_to_upper_cp(uint32_t cp);`  
  Перетворює кодову точку ASCII або української кирилиці у верхній регістр (`a-z`, `а-я`, `є/і/ї/ґ`).
- `void display_gfx_fill_round_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint8_t color);`  
  Малює заповнений прямокутник із заокругленими кутами без anti-aliasing (використовується зокрема для двокрапки `14×14 px`, `r=2`).
- `void display_gfx_draw_bitmap_1bpp(display_canvas_t *c, int32_t x, int32_t y, uint16_t w, uint16_t h, const uint8_t *bitmap, uint8_t color);`  
  Малює 1-бітний растр (MSB-left, row-major) лише встановленими бітами заданого кольору (прозорий фон).
- `void display_gfx_draw_text_upper_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w, display_font_id_t font, const char *utf8, uint8_t color);`  
  Рендерить UTF-8 рядок у верхньому регістрі з обрізанням та трикрапкою `…`, якщо ширина перевищує `max_w`.

## 3. Інваріанти рендерингу `DISPLAY_SCREEN_MAIN`

1. **Інверсія**: єдина інверсна область — прямокутник `(0, 0, 400, 24)`.
2. **Розділювач**: єдина горизонтальна лінія `(16, 56, 368, 2)`. Ліворуч (`0..15`) і праворуч (`384..399`) на `y=56..57` — строго `UI_COLOR_BG`.
3. **Годинник**: горизонтально центрований відносно `UI_CLOCK_CENTER_X = 200`, вертикально центрований у зоні `58..215` (висота гліфів 112 px). Двокрапка — два заокруглені квадрати `14×14 px` (`r=2`), відстань між ними по вертикалі 24 px.
4. **Світла площа**: у штатному стані (`09:14`, `22.5°`, `48%`, `ВІННИЦЯ`, `СЕРЕДА`, `09 ГРУДНЯ 2026`) частка пікселів `UI_COLOR_BG` становить ≥ 75% від 120 000 пікселів.
5. **Ізоляція екранів**: `DISPLAY_SCREEN_FORECAST`, `DISPLAY_SCREEN_SYSTEM`, `DISPLAY_SCREEN_TEST` не змінюють свою поведінку й зовнішній вигляд.
6. **Сигнатура оновлення**: `display_ui_compute_signature(DISPLAY_SCREEN_MAIN, ...)` не реагує на `second`, `uptime_sec`, `free_heap_bytes`, погодні поля (`weather_*`, `current`, `strip`), але реагує на зміну хвилини/дати, `indoor_temp_x10`, округленої вологості, локації, `wifi_state` та `sta_connected`.
