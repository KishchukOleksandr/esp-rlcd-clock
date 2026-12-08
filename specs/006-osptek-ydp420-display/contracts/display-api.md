# Interface Contracts: Підтримка дисплея Osptek YDP420HT004-V3

**Feature**: `006-osptek-ydp420-display` | **Date**: 2026-12-08

---

## 1. HAL SPI Contract (`components/board_hal/include/hal_spi.h`)

Абстракція 4-провідної шини SPI + ліній керування дисплеєм (`DC`, `RST`, опційно `CS`) поверх ESP-IDF v6.1 `esp_driver_spi` (`driver/spi_master.h`).

```c
typedef struct {
    int host_id;          /* SPI2_HOST */
    int sclk_gpio;        /* Default: GPIO18 */
    int mosi_gpio;        /* Default: GPIO19 */
    int cs_gpio;          /* Default: GPIO20 */
    int dc_gpio;          /* Default: GPIO21 */
    int rst_gpio;         /* Default: GPIO22 */
    int clock_hz;         /* Default: 20000000 (20 MHz) */
    size_t max_chunk_sz;  /* Default: 4096 bytes */
} hal_spi_lcd_config_t;

typedef struct hal_spi_lcd_ctx *hal_spi_lcd_handle_t;

esp_err_t hal_spi_lcd_init(const hal_spi_lcd_config_t *cfg, hal_spi_lcd_handle_t *out_dev);
esp_err_t hal_spi_lcd_deinit(hal_spi_lcd_handle_t dev);
esp_err_t hal_spi_lcd_set_rst(hal_spi_lcd_handle_t dev, int level);
esp_err_t hal_spi_lcd_write_cmd(hal_spi_lcd_handle_t dev, uint8_t cmd);
esp_err_t hal_spi_lcd_write_data(hal_spi_lcd_handle_t dev, const uint8_t *data, size_t len);
```

- **Гарантії**:
  - `hal_spi_lcd_write_data()` автоматично розбиває передачу `len > max_chunk_sz` на фрагменти по `<= max_chunk_sz` байтів із утримуванням `DC = 1`.
  - Усі помилки ESP-IDF повертаються явно (`esp_err_t`), без `ESP_ERROR_CHECK` усередині runtime-передач (`FR-011`).

---

## 2. Public Component API (`components/display_rlcd/include/display_rlcd.h`)

### 2.1. Runtime Service API (викликається з `app_core` та `web_server`)

```c
/* Ініціалізація SPI/ST7305, I²C/FT3269, буфера, м'ютекса, черги та задачі display_task.
 * Неблокуюча і нефатальна при відсутності дисплея чи тачскрина (FR-011). */
esp_err_t display_rlcd_init(void);

/* Потокобезпечне копіювання актуального діагностичного знімка стану дисплея й FT3269. */
void display_rlcd_get_status(display_status_snapshot_t *out_status);

/* Неблокуюче поставлення команди у чергу display_task (xQueueSend(..., 0)).
 * Повертає ESP_ERR_TIMEOUT, якщо черга переповнена, ESP_ERR_INVALID_ARG при невалідній команді. */
esp_err_t display_rlcd_post_cmd(const display_cmd_t *cmd);

/* Залишок стеку display_task у байтах (uxTaskGetStackHighWaterMark) для діагностики. */
uint32_t display_rlcd_get_task_stack_hwm_bytes(void);

/* Структурований вивід стану дисплея та тачскрина в Serial-консоль (FR-010). */
void display_rlcd_log_status(void);
```

### 2.2. Pure Hardware-Independent Core APIs (для модульних тестів Unity)

- **ST7305 Canvas (`st7305_core.c`)**:
  - `void st7305_canvas_init(display_canvas_t *c, uint8_t *buf, size_t buf_size);`
  - `void st7305_canvas_clear(display_canvas_t *c, uint8_t fill_byte);`
  - `void st7305_canvas_set_pixel(display_canvas_t *c, int32_t x, int32_t y, uint8_t color);`
  - `uint8_t st7305_canvas_get_pixel(const display_canvas_t *c, int32_t x, int32_t y);`
  - `void st7305_canvas_fill_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);`
  - `void st7305_canvas_invert_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h);`
- **Graphics & Ukrainian UTF-8 Fonts (`display_gfx.c`, `display_fonts.c`)**:
  - `size_t display_utf8_next(const char *str, uint32_t *out_cp);`
  - `void display_gfx_draw_line(display_canvas_t *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color);`
  - `void display_gfx_draw_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);`
  - `int32_t display_gfx_measure_text(display_font_id_t font, const char *utf8);`
  - `void display_gfx_draw_text_clipped(display_canvas_t *c, int32_t x, int32_t y, int32_t max_w, display_font_id_t font, const char *utf8, uint8_t color);`
  - `void display_gfx_draw_wmo_icon(display_canvas_t *c, int32_t x, int32_t y, uint8_t wmo_code, bool is_day, bool large_32px);`
- **FT3269 Coordinate & Gesture Core (`ft3269_core.c`)**:
  - `bool ft3269_core_validate_chip_id(uint8_t chip_id);`
  - `void ft3269_core_map_landscape(uint16_t raw_x, uint16_t raw_y, uint16_t *out_x, uint16_t *out_y);`
  - `ft3269_gesture_t ft3269_core_gesture_step(ft3269_gesture_fsm_t *fsm, bool pressed, uint16_t x, uint16_t y, int64_t now_ms, bool display_sleeping);`
  - `void ft3269_core_health_on_not_found(display_status_snapshot_t *snap);`
  - `void ft3269_core_health_on_success(display_status_snapshot_t *snap, uint8_t chip_id);`
  - `void ft3269_core_health_on_error(display_status_snapshot_t *snap);`
- **UI Renderer & Signature (`display_ui.c`)**:
  - `uint32_t display_ui_compute_signature(display_screen_t screen, display_test_pattern_t pattern, const display_view_data_t *data);`
  - `void display_ui_render(display_canvas_t *c, display_screen_t screen, display_test_pattern_t pattern, const display_view_data_t *data);`
  - `display_screen_t display_ui_next_screen(display_screen_t current);`
  - `display_test_pattern_t display_ui_next_test_pattern(display_test_pattern_t current);`
  - Рядкові конвертери `display_state_to_str/uk_str`, `display_screen_to_str/uk_str`, `display_test_to_str/uk_str`, `ft3269_state_to_str/uk_str`.

---

## 3. HTTP API Contracts (`components/web_server/`)

### 3.1. Розширення `GET /api/status` (і `/api/health`)

До існуючого JSON-кореня (`wifi`, `weather`, `sensor`, `location`, `system`) додається об'єкт `"display"`:

```json
{
  "display": {
    "model": "Osptek YDP420HT004-V3",
    "state": "ready",
    "state_label": "Активний (LPM)",
    "power_mode": "lpm",
    "width": 400,
    "height": 300,
    "orientation": "landscape",
    "active_screen": "main",
    "active_screen_label": "Головний",
    "test_pattern": "none",
    "refresh_count": 42,
    "err_count": 0,
    "last_refresh_uptime_sec": 3605,
    "last_refresh_local_iso": "2026-12-08T10:15:00",
    "touch": {
      "model": "FT3269",
      "state": "ok",
      "state_label": "Активний / OK",
      "chip_id": "0x69",
      "touch_count": 7,
      "err_count": 0,
      "last_x": 215,
      "last_y": 148,
      "last_touch_uptime_sec": 3590,
      "last_touch_local_iso": "2026-12-08T10:14:45"
    }
  }
}
```

### 3.2. Новий ендпоінт `POST /api/display/action`

- **Обмеження запиту**: `Content-Type: application/json`, максимальний розмір тіла `256` байтів (`HTTP_MAX_POST_BODY_LEN`), парсер `web_server_parse_display_action_json()` покритий тестами в `test/unit/test_http_validation.c`.
- **Підтримувані запити**:
  - `{"action":"refresh"}` — примусове оновлення поточного екрана.
  - `{"action":"sleep"}` — переведення панелі ST7305 у ручний режим сну.
  - `{"action":"wake"}` — пробудження панелі зі сну.
  - `{"action":"reinit"}` — повторна ініціалізація ST7305 та повторне зондування FT3269 без перезавантаження пристрою.
  - `{"action":"screen","screen":"main"|"forecast"|"system"}` — перемикання активного екрана.
  - `{"action":"test","pattern":"white"|"black"|"border"|"checker"|"text"|"touch"}` — запуск або перемикання тестового шаблону (скидає 60-с таймер автовиходу).
  - `{"action":"exit_test"}` — негайний вихід із тестового режиму на `Головний` екран.
- **Відповіді**:
  - `200 OK`: `{"status":"accepted","action":"<action>","message":"Команду дисплея прийнято."}`
  - `400 Bad Request`: `{"error":"INVALID_INPUT","message":"Некоректна дія або параметр дисплея."}`
  - `503 Service Unavailable`: `{"error":"QUEUE_FULL","message":"Черга команд дисплея переповнена, повторіть спробу."}`
- **Неблокуюча гарантія**: обробник виконує лише валідацію JSON і `display_rlcd_post_cmd(&cmd)` (`0` тіків очікування), без жодних `vTaskDelay` чи прямих викликів SPI/I²C!

---

## 4. Web UI Card Contract (`components/web_server/assets/`)

На головній сторінці `index.html` (одразу після картки «Клімат у приміщенні (HDC1080)») додається окрема картка **`Дисплей та сенсор (YDP420HT004-V3)`**:
- Бейдж стану дисплея (`Активний`, `Тестування`, `Сон`, `Помилка`).
- Короткі метрики: активний екран (`Головний` / `Прогноз` / `Система` / `Тест`), статус тачскрина FT3269 + останні координати `(X, Y)`.
- Кнопки швидкого керування: **«Оновити»**, **«Сон / Пробудження»** (динамічний підпис залежно від `state`), **«Повторна ініціалізація»**, швидке перемикання екранів (`Головний` / `Прогноз` / `Система`).
- Панель візуальних тестів: вибір шаблону (`Світлий`, `Темний`, `Рамка 400×300`, `Шахівниця`, `Текст UA`, `Тест дотику`) + кнопка **«Вийти з тесту»** (із підказкою про автовихід через 60 с або довге натискання ≥ 1.5 с).
- Згорнутий блок `<details>` **«Діагностика дисплея й тачскрина»**: роздільна здатність (`400×300, альбомна`), режим живлення (`LPM` / `HPM` / `Sleep`), кількість оновлень / помилок дисплея, час останнього оновлення, Chip ID FT3269, лічильник дотиків / помилок тачскрина.

---

## 5. Serial / UART Diagnostic Log Contract

Викликається в `app_core_log_diagnostics()` кожні 30 с (і при зміні стану):
- У рядку `app_core`: додається `disp_hwm=%lu B`.
- Функція `display_rlcd_log_status()` виводить структурований рядок із тегом `display_rlcd`:
  ```text
  [DISPLAY] state=ready(lpm) screen=main test=none res=400x300 refreshes=42 errs=0 last_ok=3605s | [TOUCH] FT3269 state=ok id=0x69 taps=7 errs=0 last=(215,148)
  ```
