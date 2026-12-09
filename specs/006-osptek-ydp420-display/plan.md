# Implementation Plan: Підтримка дисплея Osptek YDP420HT004-V3

**Branch**: `006-osptek-ydp420-display` | **Date**: 2026-12-08 | **Spec**: [spec.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/spec.md)

**Input**: Feature specification from `/specs/006-osptek-ydp420-display/spec.md`

## Summary

Реалізація повної підтримки 4.2-дюймового рефлективного монохромного дисплейного модуля **Osptek YDP420HT004-V3** (контролер відображення **ST7305**, фіксована альбомна орієнтація **400×300** зі світлим фоном і темним контентом, плюс ємнісний сенсор дотику **FT3269**) для плати **Waveshare ESP32-C6-DEV-KIT-N8**. Архітектура побудована на трьох рівнях:
1. **Рівень HAL (`components/board_hal/`)**: додавання багаторазової абстракції 4-провідної SPI-шини й керувальних ліній LCD (`hal_spi.h/.c` на ESP-IDF v6.1 `esp_driver_spi`, `SPI2_HOST` @ `20 МГц`, `GPIO18` SCLK / `GPIO19` MOSI / `GPIO20` CS / `GPIO21` DC / `GPIO22` RST) та перевикористання існуючої шини `hal_i2c` (`I2C_NUM_0`, `GPIO6` SDA / `GPIO7` SCL @ `100 кГц`) для спільного підключення сенсора FT3269 (`0x38`) поруч із HDC1080 (`0x40`).
2. **Ізольований компонент дисплея та тачскрина (`components/display_rlcd/`)**: чітке розділення на апаратно-незалежне чисте ядро C11 (100% тестоване в Unity: `st7305_core.c` із 2×4 бітовим пакуванням 15 000 Б і кліпінгом; `display_gfx.c` та `display_fonts.c` із вбудованими українськими UTF-8 шрифтами включно з `Є/І/Ї/Ґ` та 1-бітними іконками WMO; `ft3269_core.c` із трансформацією координат 400×300, дебаунсингом, коротким тапом / довгим натисканням ≥ 1.5 с та FSM працездатності; `display_ui.c` із рендерингом 3 робочих екранів, 6 тестових шаблонів та FNV-1a dirty-сигнатурою) і рантайм-сервіс (`st7305_driver.c`, `ft3269_driver.c`, `display_rlcd.c` — єдина FreeRTOS-задача `display_task` зі стеком `4096` Б, тіком `30 мс`, підпискою на TWDT, динамічним HPM/LPM `0x38`/`0x39`, ручним Sleep/Wake, 30 с/60 с автотаймерами та взаємною ізоляцією відмов ST7305/FT3269).
3. **Інтеграція (`components/web_server/`, `components/app_core/`)**: розширення `GET /api/status` об'єктом `"display"` (з вкладеним `"touch"`), додавання неблокуючого командного ендпоінта `POST /api/display/action`, окрема картка **«Дисплей та сенсор (YDP420HT004-V3)»** у веб-інтерфейсі (`index.html`, `style.css`, `app.js`), неблокуючий запуск `display_rlcd_init()` і Serial-діагностика в `app_core`.

## Technical Context

**Language/Version**: C11 (ESP-IDF v6.1)

**Primary Dependencies**: `esp_driver_spi` (`driver/spi_master.h`), `esp_driver_gpio` (`driver/gpio.h`), `esp_driver_i2c` (через існуючий `board_hal/hal_i2c`), `FreeRTOS` (`freertos/task.h`, `freertos/semphr.h`, `freertos/queue.h`), `esp_timer`, `esp_task_wdt`, `esp_http_server`, `cJSON`, існуючі компоненти `board_hal`, `config_store`, `wifi_manager`, `geo_search`, `weather_time`, `hdc1080`, `web_server`, `app_core`

**Storage**: Оперативна пам'ять (RAM) — статичний DMA-сумісний буфер кадру `DMA_ATTR static uint8_t s_fb[15000]` + статичні знімки стану/відображення та копії прогнозу `s_weather_snap` (`~4.1 КБ`, поза стеком `display_task`), захищені FreeRTOS-м'ютексом і чергою команд; растрові українські шрифти й іконки WMO у Flash `.rodata` (`~25–35 КБ`); без змін схеми NVS (`config_store`, `schema_ver = 2`)

**Testing**: Unity Test Framework — новий набір модульних тестів `test/unit/test_display.c` для апаратно-незалежного ядра (`st7305_core`, `display_gfx`, `display_fonts`, `ft3269_core`, `display_ui`) + розширення `test/unit/test_http_validation.c` тестами парсера `web_server_parse_display_action_json()`

**Target Platform**: Waveshare ESP32-C6-DEV-KIT-N8 (32-bit RISC-V одноядерний @ 160 MHz, 512KB SRAM, 8MB Quad SPI Flash, 2.4 GHz Wi-Fi 6) + дисплейний модуль Osptek YDP420HT004-V3 (4.2″ RLCD 300×400, ST7305 SPI + FT3269 I²C)

**Project Type**: Embedded Firmware (ESP-IDF CMake project із модульною архітектурою компонентів)

**Performance Goals**: Старт та чисте відображення Екрана 1 `< 3 с` (`SC-001`); повний рендеринг + SPI DMA `flush` `< 20 мс` при ліміті `< 500 мс` (`SC-002`); відображення змін хвилини/датчика/погоди/Wi-Fi `< 2 с` (`SC-003`, інтервал перевірки `500 мс`); відгук дотику FT3269 `< 80 мс` при ліміті `<= 300 мс` (`SC-004`, опитування `30 мс`); нульове блокування `esp_http_server` (затримка `<= 100 мс`) та інших підсистем (`FR-008`)

**Constraints**: 512KB SRAM (додаткове споживання `~23.4 КБ` статичної SRAM, нуль динамічних алокацій у циклі рендерингу й опитування дотику; стек `display_task` `4096` Б із моніторингом `uxTaskGetStackHighWaterMark`; TWDT підписаний і скидається кожні `30 мс`), фіксована альбомна орієнтація `400×300` зі світлим фоном (`FR-004`), штатний режим LPM (`0x39`, 1 Гц AC) для 24/7 роботи без ghosting (`FR-009`, `SC-007`), нуль попереджень компілятора при `-Wall -Wextra`, повна автономність без Wi-Fi/Інтернету (`FR-012`)

**Scale/Scope**: Розширення `components/board_hal/` (`hal_spi.h/.c`), новий компонент `components/display_rlcd/` (`Kconfig`, публічний заголовок, 5 чистих модулів ядра/графіки/UI + 3 драйверно-сервісні модулі), точкові інтеграції в `components/web_server/` (`GET /api/status`, `POST /api/display/action`, картка «Дисплей та сенсор (YDP420HT004-V3)»), `components/app_core/` та тести в `test/unit/`

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

- [x] **I. Modular Architecture & HAL**: Низькорівнева шина SPI і керувальні лінії LCD ізольовані в `components/board_hal/hal_spi.c` (`hal_spi.h`), шина I²C для FT3269 перевикористовує існуючий `components/board_hal/hal_i2c.c`. Уся доменна логіка (2×4 пакування ST7305, 1-бітна графіка, UTF-8 шрифти, іконки WMO, рендеринг 3 екранів і 6 тестів, трансформація координат та автомат жестів/помилок FT3269) винесена в чисті апаратно-незалежні модулі `components/display_rlcd/*_core.c`, `display_gfx.c`, `display_fonts.c`, `display_ui.c` і повністю тестується в Unity без фізичної панелі.
- [x] **II. Resilient Network & FSM**: Відображення локального годинника, кімнатного клімату HDC1080, статусу SoftAP, сенсорне перемикання екранів і тестові шаблони працюють повністю автономно без Wi-Fi/Інтернету (`FR-012`); відсутність чи збій ST7305 або FT3269 взаємно ізольовані й ніколи не блокують мережевий FSM або веб-сервер (`FR-008`, `FR-011`).
- [x] **III. Memory & Concurrency Safety (NON-NEGOTIABLE)**: Буфер кадру `15 000 Б` виділений статично (`DMA_ATTR static uint8_t s_fb[15000]`), нуль динамічних алокацій у циклі рендерингу й дотику; єдина задача `display_task` володіє SPI/буфером (детермінований стек `4096` Б, контроль `uxTaskGetStackHighWaterMark`, активна підписка на TWDT кожні `30 мс`); публічний знімок захищений `SemaphoreHandle_t`, а веб-команди надходять неблокуючою чергою `xQueueSend(..., 0)`; усі `cJSON`-об'єкти в `web_server.c` звільняються на кожному шляху виконання.
- [x] **IV. Safe Config & NVS Persistence**: Схема NVS (`config_store`, `schema_ver = 2`) залишається незмінною (фіксована орієнтація 400×300, світлий фон, без нічного розкладу); вхідний JSON `POST /api/display/action` обмежений `256` байтами і суворо валідується за білим списком команд і параметрів перед постановкою в чергу; Factory Reset не вимикає дисплей або тачскрин.
- [x] **V. Testability, Observability & Diagnostics**: Структуроване логування `ESP_LOGx` (`hal_spi`, `st7305`, `ft3269`, `display_rlcd`), експорт повної телеметрії дисплея й тачскрина в `GET /api/status` та Serial-діагностиці `app_core_log_diagnostics()` (включно з `disp_hwm`), покриття чистого ядра й HTTP-парсера модульними тестами Unity (`test/unit/test_display.c`, `test/unit/test_http_validation.c`).

## Project Structure

### Documentation (this feature)

```text
specs/006-osptek-ydp420-display/
├── plan.md              # Цей файл (план реалізації)
├── research.md          # Phase 0: дослідження ST7305, FT3269, GPIO ESP32-C6, графіки та FreeRTOS
├── data-model.md        # Phase 1: константи пакування, структури в RAM, FSM дисплея/екранів/жестів і бюджет SRAM
├── quickstart.md        # Phase 1: таблиця підключення, команди збірки/тестів і сценарії верифікації SC-001..SC-007
├── contracts/           # Phase 1: контракти інтерфейсів
│   └── display-api.md   # HAL SPI API, C API display_rlcd, GET /api/status, POST /api/display/action, Web UI, Serial
└── tasks.md             # Phase 2: декомпозиція задач (створюється командою /speckit-tasks)
```

### Source Code (repository root)

```text
CMakeLists.txt
sdkconfig.defaults                      # Без обов'язкових змін (дефолти SPI/Touch задаються в components/display_rlcd/Kconfig)
main/
├── CMakeLists.txt
└── main.c
components/
├── board_hal/
│   ├── CMakeLists.txt                  # Додавання hal_spi.c та залежності esp_driver_spi
│   ├── include/
│   │   ├── hal_button.h                # Без змін
│   │   ├── hal_i2c.h                   # Без змін (перевикористовується для FT3269 @ 0x38)
│   │   └── hal_spi.h                   # НОВИЙ: HAL-інтерфейс SPI LCD (esp_driver_spi + DC/RST GPIO)
│   ├── hal_button.c                    # Без змін
│   ├── hal_i2c.c                       # Без змін
│   └── hal_spi.c                       # НОВИЙ: Реалізація SPI2 master із GDMA-фрагментацією <= 4096 Б
├── display_rlcd/                       # НОВИЙ компонент: драйвер Osptek YDP420HT004-V3 (ST7305 + FT3269) та UI
│   ├── CMakeLists.txt                  # Реєстрація всіх модулів, залежності board_hal, weather_time, hdc1080, wifi_manager, config_store, geo_search, esp_timer
│   ├── Kconfig                         # Піни SPI (GPIO18..22), SPI clock (20 МГц), TOUCH_RST (GPIO23), TOUCH_INT (-1), інтервали (30 мс / 15 с / 30 с / 60 с)
│   ├── include/
│   │   └── display_rlcd.h              # Публічний C API сервісу + чисті функції ядра/графіки/жестів/UI для Unity
│   ├── st7305_core.c                   # Чисте ядро: 400×300 2×4 пакування пікселів, кліпінг, заливка/інверсія
│   ├── display_gfx.c                   # Чиста 1-бітна графіка: лінії, прямокутники, текст UTF-8 з обрізанням, іконки WMO
│   ├── display_fonts.c                 # Вбудовані у Flash растрові шрифти (великі цифри, кирилиця UA Є/І/Ї/Ґ, латиниця) + 1-бітні іконки WMO
│   ├── ft3269_core.c                   # Чисте ядро тачскрина: валідація ID, мапінг координат 400×300, автомат жестів (tap / long press >= 1.5с / wake) і FSM помилок
│   ├── display_ui.c                    # Чиста верстка 3 екранів (Головний / Прогноз / Система), 6 тестових шаблонів та FNV-1a dirty-сигнатура
│   ├── st7305_driver.c                 # Низькорівневий драйвер ST7305 поверх hal_spi (init sequence Osptek, HPM/LPM 0x38/0x39, Sleep/Wake, flush)
│   ├── ft3269_driver.c                 # Низькорівневий драйвер FT3269 поверх hal_i2c (RST, probe 0xA3, читання точок 0x02/0x03)
│   └── display_rlcd.c                  # Фонова FreeRTOS-задача display_task (30 мс, TWDT, черга команд, м'ютекс, агрегація знімків, Serial status)
├── config_store/                       # Без змін (schema_ver = 2)
├── geo_search/                         # Без змін
├── hdc1080/                            # Без змін (ділиться I2C_NUM_0 через hal_i2c)
├── weather_time/                       # Без змін (читається через потокобезпечні знімки)
├── wifi_manager/                       # Без змін
├── web_server/
│   ├── CMakeLists.txt                  # Додавання залежності на display_rlcd
│   ├── include/web_server.h            # Експорт web_server_parse_display_action_json() для Unity
│   ├── web_server.c                    # Розширення GET /api/status ("display"), новий POST /api/display/action, max_uri_handlers = 24
│   └── assets/
│       ├── index.html                  # Нова окрема картка «Дисплей та сенсор (YDP420HT004-V3)»
│       ├── style.css                   # Стилі картки дисплея, кнопок керування та панелі тестів
│       └── app.js                      # Рендеринг status.display / status.display.touch і виклики POST /api/display/action
└── app_core/
    ├── CMakeLists.txt                  # Додавання залежності на display_rlcd
    └── app_core.c                      # Неблокуючий виклик display_rlcd_init(), додавання disp_hwm і display_rlcd_log_status() у діагностику
test/
└── unit/
    ├── CMakeLists.txt                  # Додавання test_display.c та залежності display_rlcd
    ├── test_display.c                  # НОВІ модульні тести Unity (пакування ST7305, UTF-8/кліпінг, координати й жести FT3269, FSM, dirty-сигнатура, 3 екрани й 6 тестів)
    └── test_http_validation.c          # Доповнення тестами парсера web_server_parse_display_action_json()
```

**Structure Decision**: Обрано розширення `components/board_hal/` модулем `hal_spi` (поруч із `hal_i2c`, яку FT3269 спільно використовує з HDC1080) та створення нового самодостатнього компонента `components/display_rlcd/` із суворим поділом на чисті апаратно-незалежні файли (`*_core.c`, `display_gfx.c`, `display_fonts.c`, `display_ui.c`) і рантайм ESP-IDF/FreeRTOS (`st7305_driver.c`, `ft3269_driver.c`, `display_rlcd.c`). Така архітектура гарантує ~23.4 КБ SRAM без heap-алокацій, `< 20 мс` оновлення екрана, нуль попереджень компілятора та повне покриття модулями Unity без фізичного обладнання.

## Complexity Tracking

> Порушень Конституції проєкту немає. Таблиця обґрунтування ускладнень не потрібна.
