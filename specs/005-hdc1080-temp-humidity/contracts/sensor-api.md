# Interface Contracts: Підтримка датчика температури та вологості GY-213V-HDC1080

**Feature**: `005-hdc1080-temp-humidity` | **Date**: 2026-12-04

---

## 1. HAL I²C Bus Contract (`components/board_hal/include/hal_i2c.h`)

Абстракція шини I²C поверх ESP-IDF v6.1 `esp_driver_i2c` (`driver/i2c_master.h`).

```c
typedef struct {
    int port_num;           /* I2C_NUM_0 */
    int sda_gpio;           /* Default: CONFIG_HDC1080_I2C_SDA_GPIO (6) */
    int scl_gpio;           /* Default: CONFIG_HDC1080_I2C_SCL_GPIO (7) */
    bool enable_pullup;     /* true */
} hal_i2c_bus_config_t;

typedef struct hal_i2c_dev_ctx *hal_i2c_dev_handle_t;

esp_err_t hal_i2c_bus_init(const hal_i2c_bus_config_t *cfg);
esp_err_t hal_i2c_bus_probe(uint8_t addr_7bit, uint32_t timeout_ms);
esp_err_t hal_i2c_add_device(uint8_t addr_7bit, uint32_t scl_speed_hz, hal_i2c_dev_handle_t *out_dev);
esp_err_t hal_i2c_remove_device(hal_i2c_dev_handle_t dev);
esp_err_t hal_i2c_write(hal_i2c_dev_handle_t dev, const uint8_t *tx_buf, size_t tx_len, uint32_t timeout_ms);
esp_err_t hal_i2c_read(hal_i2c_dev_handle_t dev, uint8_t *rx_buf, size_t rx_len, uint32_t timeout_ms);
esp_err_t hal_i2c_write_read(hal_i2c_dev_handle_t dev,
                             const uint8_t *tx_buf, size_t tx_len,
                             uint8_t *rx_buf, size_t rx_len,
                             uint32_t timeout_ms);
```

- **Гарантії**: `hal_i2c_bus_init()` ідемпотентна (повторний виклик повертає `ESP_OK`). Усі транзакції мають явний `timeout_ms` (`100 мс`) і ніколи не блокують назавжди.

---

## 2. HDC1080 Component C API Contract (`components/hdc1080/include/hdc1080.h`)

### 2.1. Константи протоколу HDC1080 (SNAS672A)

- `HDC1080_I2C_ADDR = 0x40U`
- `HDC1080_REG_TEMP = 0x00U`
- `HDC1080_REG_HUMIDITY = 0x01U`
- `HDC1080_REG_CONFIG = 0x02U`
- `HDC1080_REG_MANUF_ID = 0xFEU` (очікуване значення: `0x5449U`)
- `HDC1080_REG_DEVICE_ID = 0xFFU` (очікуване значення: `0x1050U`)
- `HDC1080_CONFIG_DEFAULT_14BIT = 0x1000U` (`MODE=1`, `HEAT=0`, `TRES=14b`, `HRES=14b`)
- `HDC1080_CONFIG_BTST_MASK = 0x0800U` (`1` = VDD < 2.8 В)
- `HDC1080_ERROR_THRESHOLD = 3U`

### 2.2. Чисті функції ядра (`hdc1080_core.c` — без залежностей від ESP-IDF, для Unity)

```c
bool hdc1080_core_validate_ids(uint16_t manuf_id, uint16_t device_id);
uint16_t hdc1080_core_build_config(void);
bool hdc1080_core_verify_config(uint16_t readback, bool *out_low_voltage);
bool hdc1080_core_decode_raw(uint16_t raw_temp, uint16_t raw_humidity, hdc1080_reading_t *out);
void hdc1080_core_fsm_init(hdc1080_snapshot_t *snap);
void hdc1080_core_fsm_on_probe_not_found(hdc1080_snapshot_t *snap);
void hdc1080_core_fsm_on_wrong_device(hdc1080_snapshot_t *snap, uint16_t manuf_id, uint16_t device_id);
void hdc1080_core_fsm_on_read_success(hdc1080_snapshot_t *snap,
                                      const hdc1080_reading_t *reading,
                                      bool low_voltage,
                                      uint16_t manuf_id,
                                      uint16_t device_id,
                                      int64_t uptime_sec,
                                      int64_t utc_epoch);
void hdc1080_core_fsm_on_read_failure(hdc1080_snapshot_t *snap);
const char *hdc1080_state_to_str(hdc1080_state_t state);
const char *hdc1080_state_to_uk_str(hdc1080_state_t state);
```

### 2.3. Рантайм API (`hdc1080.c`)

```c
esp_err_t hdc1080_init(void);
void hdc1080_get_snapshot(hdc1080_snapshot_t *out_snap);
uint32_t hdc1080_get_task_stack_hwm_bytes(void);
void hdc1080_log_status(void);
```

- `hdc1080_init()` ініціалізує шину через `hal_i2c_bus_init()`, створює м'ютекс і запускає фонову задачу `hdc1080_task`. Відсутність датчика на шині **НЕ** є фатальною помилкою — `hdc1080_init()` повертає `ESP_OK`, а стан встановлюється у `HDC1080_STATE_NOT_FOUND` із періодичним автопошуком кожні 15 с.

---

## 3. HTTP REST API Contract (`GET /api/status` — розширення)

До існуючої JSON-відповіді `GET /api/status` додається новий об'єкт `"sensor"` верхнього рівня. Зворотної несумісності з існуючими клієнтами немає.

### Приклад відповіді (датчик активний, `state == "ok"`):

```json
{
  "sensor": {
    "model": "GY-213V-HDC1080",
    "state": "ok",
    "state_label": "Активний",
    "valid": true,
    "temp_c": 23.4,
    "humidity_pct": 48.6,
    "low_voltage": false,
    "last_ok_uptime_sec": 1245,
    "last_ok_local_iso": "2026-12-04T14:50:12",
    "consecutive_errors": 0,
    "ok_count": 248,
    "err_count": 0,
    "manufacturer_id": "0x5449",
    "device_id": "0x1050"
  }
}
```

### Приклад відповіді (втрата зв'язку після успішної роботи, `state == "comm_error"`):

```json
{
  "sensor": {
    "model": "GY-213V-HDC1080",
    "state": "comm_error",
    "state_label": "Помилка зв'язку",
    "valid": false,
    "temp_c": null,
    "humidity_pct": null,
    "low_voltage": false,
    "last_ok_uptime_sec": 1245,
    "last_ok_local_iso": "2026-12-04T14:50:12",
    "consecutive_errors": 3,
    "ok_count": 248,
    "err_count": 3,
    "manufacturer_id": "0x5449",
    "device_id": "0x1050"
  }
}
```

### Приклад відповіді (датчик відсутній при старті, `state == "not_found"`):

```json
{
  "sensor": {
    "model": "GY-213V-HDC1080",
    "state": "not_found",
    "state_label": "Датчик не виявлено",
    "valid": false,
    "temp_c": null,
    "humidity_pct": null,
    "low_voltage": false,
    "last_ok_uptime_sec": 0,
    "last_ok_local_iso": "",
    "consecutive_errors": 1,
    "ok_count": 0,
    "err_count": 1,
    "manufacturer_id": "0x0000",
    "device_id": "0x0000"
  }
}
```

---

## 4. Web UI & Serial Debug Contract

### 4.1. Веб-інтерфейс (`index.html`, `style.css`, `app.js`)
- Окрема картка **«Клімат у приміщенні (HDC1080)»** на головній сторінці (розміщена перед картками мережевих налаштувань / прогнозу або одразу після «Стан підключення», візуально відокремлена від онлайн-прогнозу погоди).
- Відображає:
  - Фактичну температуру: `23.4 °C` (при `valid === true`) або `--.- °C` (при `valid === false`).
  - Фактичну вологість: `48.6 %` (при `valid === true`) або `--.- %` (при `valid === false`).
  - Бейдж статусу датчика (`Активний` — зелений, `Ініціалізація…` — нейтральний, `Датчик не виявлено` / `Несумісний пристрій` / `Помилка зв'язку` — червоний/попередження).
  - Попередження про низьку напругу живлення (`Низька напруга живлення (< 2.8 В)`), якщо `low_voltage === true`.
  - Рядок діагностики: час останнього успішного зчитування (`last_ok_local_iso` або `uptime`), лічильники успішних/невдалих зчитувань, ідентифікатори (`0x5449 / 0x1050`).
- Автоматично оновлюється існуючим циклом опитування `GET /api/status` (кожні 5 с).

### 4.2. Послідовна консоль (Serial/UART)
- При запуску та зміні стану: структурований `ESP_LOGI` / `ESP_LOGW` з тегом `"hdc1080"`:
  - `HDC1080 detected: manuf=0x5449, dev=0x1050, cfg=0x1000, low_v=0`
  - `HDC1080 not found at 0x40 (retry in 15s)`
- У періодичній діагностиці `app_core_log_diagnostics()`:
  - `HDC1080: state=ok, T=23.4 C, RH=48.6 %, low_v=0, ok=120, err=0, hwm=1420 B`
