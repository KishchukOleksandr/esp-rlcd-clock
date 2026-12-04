# Implementation Plan: Підтримка датчика температури та вологості GY-213V-HDC1080

**Branch**: `005-hdc1080-temp-humidity` | **Date**: 2026-12-04 | **Spec**: [spec.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/spec.md)

**Input**: Feature specification from `/specs/005-hdc1080-temp-humidity/spec.md`

## Summary

Реалізація повної підтримки цифрового датчика температури та відносної вологості **GY-213V-HDC1080 (U06-04)** на базі **Texas Instruments HDC1080** для плати **Waveshare ESP32-C6-DEV-KIT-N8**. Архітектура поділена на три рівні: (1) багаторазова абстракція I²C-шини в `components/board_hal/` (`hal_i2c.h/.c`) на сучасному API ESP-IDF v6.1 `esp_driver_i2c` (`driver/i2c_master.h`, за замовчуванням `GPIO6` SDA / `GPIO7` SCL @ `100 кГц`, конфігурується через `Kconfig`); (2) новий ізольований компонент `components/hdc1080/`, розділений на апаратно-незалежне чисте ядро (`hdc1080_core.c` — перевірка ID `0x5449`/`0x1050`, формули перетворення SNAS672A, перевірка резервних бітів `[1:0]`, конфігурація `0x1000` з 14-бітною точністю й вимкненим нагрівачем, детекція `BTST < 2.8 В` та FSM відновлення після 3 помилок) і фоновий рантайм (`hdc1080.c` — задача FreeRTOS `hdc1080_task` зі стеком `3072` Б, інтервалом опитування `5 с`, повторним виявленням `15 с`, підпискою на TWDT та потокобезпечним знімком); (3) інтеграція з `components/web_server/` (розширення `GET /api/status` об'єктом `"sensor"` і нова окрема картка **«Клімат у приміщенні (HDC1080)»** на головній сторінці) та `components/app_core/` (неблокуюча ініціалізація й Serial-діагностика).

## Technical Context

**Language/Version**: C11 (ESP-IDF v6.1)

**Primary Dependencies**: `esp_driver_i2c` (`driver/i2c_master.h`), `FreeRTOS` (`freertos/task.h`, `freertos/semphr.h`), `esp_timer`, `esp_task_wdt`, `esp_http_server`, `cJSON`, існуючі компоненти `board_hal`, `weather_time` (опційно для UTC-мітки останнього зчитування), `web_server`, `app_core`

**Storage**: Оперативна пам'ять (RAM) — статична структура знімка `hdc1080_snapshot_t` (< 96 байтів), захищена м'ютексом; без змін схеми NVS (`config_store`, `schema_ver = 2`)

**Testing**: Unity Test Framework — новий набір модульних тестів `test/unit/test_hdc1080.c` для `hdc1080_core.c` (перевірка ID, кодування/перевірка конфігурації та `BTST`, формули перетворення температури й вологості включно з від'ємними температурами й межами `0 %`/`100 %`, відсікання пошкоджених кадрів із ненульовими LSB `[1:0]` та повний цикл переходів FSM помилок і відновлення)

**Target Platform**: Waveshare ESP32-C6-DEV-KIT-N8 (32-bit RISC-V одноядерний @ 160 MHz, 512KB SRAM, 8MB Quad SPI Flash, 2.4 GHz Wi-Fi 6)

**Project Type**: Embedded Firmware (ESP-IDF CMake project із модульною архітектурою компонентів)

**Performance Goals**: Перше виявлення та валідне зчитування `< 5 с` після старту (`SC-001`, очікування старту датчика `20 мс`, конверсія 14-біт Temp+RH `20 мс`), оновлення кожні `5 с` із відображенням змін у UI `< 10 с` (`SC-002`), автопоновлення після перепідключення `< 30 с` (`SC-005`, інтервал повторного зондування `15 с`), нульове блокування годинника, Wi-Fi та веб-сервера (`FR-012`)

**Constraints**: 512KB SRAM (нуль динамічних алокацій у циклі опитування датчика, стек `hdc1080_task` `3072` байтів із контролем `uxTaskGetStackHighWaterMark`, активний TWDT), частота опитування `0.2 вим/с` (`<= 1 вим/с` за datasheet для уникнення саморозігріву), вбудований нагрівач постійно вимкнений (`HEAT = 0`), нуль попереджень компілятора при `-Wall -Wextra`, повна автономність без Wi-Fi/Інтернету (`FR-011`)

**Scale/Scope**: Розширення `components/board_hal/` (`hal_i2c.h/.c`), новий компонент `components/hdc1080/` (`Kconfig`, `include/hdc1080.h`, `hdc1080_core.c`, `hdc1080.c`), точкові інтеграції в `components/web_server/` (`GET /api/status` + картка «Клімат у приміщенні (HDC1080)» в `index.html`/`style.css`/`app.js`), `components/app_core/` (ініціалізація та Serial-діагностика) і `test/unit/test_hdc1080.c`

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

- [x] **I. Modular Architecture & HAL**: Низькорівнева шина I²C ізольована в `components/board_hal/hal_i2c.c` (`hal_i2c.h`), а вся доменна логіка HDC1080 (валідація заводських ID, конфігурація регістра `0x02`, формули перетворення SNAS672A, контроль цілісності LSB `[1:0]` та FSM працездатності) винесена в апаратно-незалежний файл `components/hdc1080/hdc1080_core.c`, який компілюється й тестується в Unity без фізичного датчика.
- [x] **II. Resilient Network & FSM**: Вимірювання датчика повністю незалежні від Wi-Fi FSM та Інтернету (`FR-011`); відсутність або від'єднання датчика ніколи не блокує і не порушує мережевий автомат станів, годинник чи веб-сервер (`FR-009`, `FR-012`).
- [x] **III. Memory & Concurrency Safety (NON-NEGOTIABLE)**: Статичний знімок `hdc1080_snapshot_t` захищений FreeRTOS-м'ютексом; жодних динамічних алокацій у циклі опитування; детермінований стек `hdc1080_task` (`3072` Б) контролюється через `uxTaskGetStackHighWaterMark`; задача підписана на TWDT із кроковим очікуванням по `1 с`; HTTP-серіалізація в `GET /api/status` використовує існуючий безпечний шлях звільнення `cJSON`.
- [x] **IV. Safe Config & NVS Persistence**: Схема NVS (`config_store`, `schema_ver = 2`) не змінюється (відповідно до `Clarifications`: заводське калібрування без користувацького offset); сирі дані I²C суворо валідуються перед оновленням стану (перевірка ID, конфігурації, резервних бітів `[1:0]` і фізичних меж температури/вологості).
- [x] **V. Testability, Observability & Diagnostics**: Структуроване логування `ESP_LOGx` із тегом `"hdc1080"`, експорт стану та лічильників помилок у `GET /api/status` (поле `"sensor"`) і в Serial-діагностиці `app_core_log_diagnostics()`, повне покриття чистого ядра модульними тестами Unity в `test/unit/test_hdc1080.c`.

## Project Structure

### Documentation (this feature)

```text
specs/005-hdc1080-temp-humidity/
├── plan.md              # Цей файл (план реалізації)
├── research.md          # Результати технічного дослідження Phase 0 (SNAS672A, esp_driver_i2c, GPIO, TWDT)
├── data-model.md        # Стани FSM, структури даних у RAM, формули перетворення та правила валідації (Phase 1)
├── quickstart.md        # Інструкція зі збірки, підключення, Unity-тестів та верифікації на платі (Phase 1)
├── contracts/           # Контракти інтерфейсів (Phase 1)
│   └── sensor-api.md    # HAL I2C API, HDC1080 C API, розширення GET /api/status, Web UI та Serial формат
└── tasks.md             # Декомпозиція задач Phase 2 (створюється командою /speckit-tasks)
```

### Source Code (repository root)

```text
CMakeLists.txt
sdkconfig.defaults                      # Без обов'язкових змін (дефолти I2C задаються в components/hdc1080/Kconfig)
main/
├── CMakeLists.txt
└── main.c
components/
├── board_hal/
│   ├── CMakeLists.txt                  # Додавання hal_i2c.c та залежності esp_driver_i2c
│   ├── include/
│   │   ├── hal_button.h                # Без змін
│   │   └── hal_i2c.h                   # НОВИЙ: HAL-інтерфейс шини I2C (esp_driver_i2c)
│   ├── hal_button.c                    # Без змін
│   └── hal_i2c.c                       # НОВИЙ: Реалізація I2C master bus/device API
├── hdc1080/                            # НОВИЙ компонент: драйвер і сервіс датчика GY-213V-HDC1080
│   ├── CMakeLists.txt                  # Реєстрація hdc1080_core.c, hdc1080.c, залежності board_hal, weather_time, esp_timer
│   ├── Kconfig                         # Конфігурація I2C порту, SDA (GPIO6), SCL (GPIO7), частоти (100 кГц), інтервалів (5с/15с)
│   ├── include/
│   │   └── hdc1080.h                   # Публічний C API, регістри SNAS672A, структури та чисті функції для Unity
│   ├── hdc1080_core.c                  # Чисті функції: перевірка ID, конфіг 0x02, декодування raw->°C/%RH, FSM помилок
│   └── hdc1080.c                       # Фонова FreeRTOS-задача hdc1080_task, м'ютекс, TWDT, I2C-протокол, Serial status
├── config_store/                       # Без змін (schema_ver = 2)
├── geo_search/                         # Без змін
├── weather_time/                       # Без змін
├── wifi_manager/                       # Без змін
├── web_server/
│   ├── CMakeLists.txt                  # Додавання залежності на hdc1080
│   ├── web_server.c                    # Розширення GET /api/status об'єктом "sensor"
│   └── assets/
│       ├── index.html                  # Нова окрема картка «Клімат у приміщенні (HDC1080)»
│       ├── style.css                   # Стилі картки клімату, великих показників T/RH та бейджів статусу/живлення
│       └── app.js                      # Рендеринг поля status.sensor (значення або --.- при помилці, діагностика)
└── app_core/
    ├── CMakeLists.txt                  # Додавання залежності на hdc1080
    └── app_core.c                      # Ініціалізація hdc1080_init(), додавання hwm і статусу датчика в app_core_log_diagnostics()
test/
└── unit/
    ├── CMakeLists.txt                  # Додавання test_hdc1080.c та залежності hdc1080
    └── test_hdc1080.c                  # НОВІ модульні тести Unity для hdc1080_core.c
```

**Structure Decision**: Додається низькорівнева абстракція `hal_i2c` у `components/board_hal/` та окремий компонент `components/hdc1080/` із чітким розділенням на тестоване ядро (`hdc1080_core.c`) і FreeRTOS/ESP-IDF рантайм (`hdc1080.c`). Така структура строго відповідає Принципу I Конституції, перевикористовує існуючий цикл опитування `GET /api/status` у веб-інтерфейсі без додаткових HTTP-ендпоінтів і не змінює схему NVS.

## Complexity Tracking

> Порушень Конституції проєкту немає. Таблиця обґрунтування ускладнень не потрібна.
