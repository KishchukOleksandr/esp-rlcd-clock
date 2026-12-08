# Tasks: Підтримка дисплея Osptek YDP420HT004-V3

**Input**: Design documents from `/specs/006-osptek-ydp420-display/`
**Prerequisites**: [plan.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/plan.md) (required), [spec.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/spec.md) (required), [research.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/research.md), [data-model.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/data-model.md), [display-api.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/contracts/display-api.md), [quickstart.md](file:///d:/Pets/esp-rlcd-clock/specs/006-osptek-ydp420-display/quickstart.md)

**Tests**: Модульні тести Unity включено відповідно до Принципу V Конституції та `plan.md` (`test/unit/test_display.c`, `test/unit/test_http_validation.c`).

**Organization**: Задачі згруповано за історіями користувачів (`US1`–`US5`) у порядку пріоритету для незалежної інкрементальної реалізації та тестування.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Може виконуватися паралельно (різні файли, без залежностей від незавершених задач)
- **[Story]**: До якої історії користувача належить задача (`US1`, `US2`, `US3`, `US4`, `US5`)
- У кожній задачі вказано точні шляхи до файлів у репозиторії

## Path Conventions

- **Embedded ESP-IDF**: `main/`, `components/<module>/`, `test/unit/` у корені репозиторію

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Створення структури нового компонента `display_rlcd`, конфігурації `Kconfig` та підключення `esp_driver_spi` у `board_hal`

- [X] T001 Створити меню конфігурації `Osptek YDP420HT004-V3 Display & Touch` (SPI2 піни за замовчуванням `SCLK=18`, `MOSI=19`, `CS=20`, `DC=21`, `RST=22`, частота SPI `20000000` Гц, піни тачскрина `TOUCH_RST=23`, `TOUCH_INT=-1`, інтервали: опитування дотику `30` мс, відновлення FT3269 `15000` мс, автоповернення екранів `30` с, автовихід із тесту `60` с, пауза HPM→LPM `2000` мс) у `components/display_rlcd/Kconfig`
- [X] T002 [P] Створити реєстрацію компонента `display_rlcd` (`st7305_core.c`, `display_gfx.c`, `display_fonts.c`, `ft3269_core.c`, `display_ui.c`, `st7305_driver.c`, `ft3269_driver.c`, `display_rlcd.c` із залежностями `board_hal`, `config_store`, `wifi_manager`, `geo_search`, `weather_time`, `hdc1080`, `esp_timer`, `log`) у `components/display_rlcd/CMakeLists.txt`
- [X] T003 [P] Оновити `components/board_hal/CMakeLists.txt` — додати `hal_spi.c` до `SRCS` та `esp_driver_spi` до `REQUIRES`

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Базова HAL-абстракція SPI LCD на ESP-IDF v6.1, публічний контракт `display_rlcd.h`, чисте ядро 2×4 пакування ST7305 та вбудовані українські шрифти/іконки WMO

**⚠️ CRITICAL**: Жодна історія користувача не може починатися до завершення цієї фази

- [X] T004 Описати публічний HAL-контракт SPI LCD (`hal_spi_lcd_config_t`, `hal_spi_lcd_handle_t`, `hal_spi_lcd_init`, `hal_spi_lcd_deinit`, `hal_spi_lcd_set_rst`, `hal_spi_lcd_write_cmd`, `hal_spi_lcd_write_data`) відповідно до `display-api.md` у `components/board_hal/include/hal_spi.h`
- [X] T005 Реалізувати драйвер SPI2 master (`SPI_DMA_CH_AUTO`, SPI Mode 0, налаштування `DC`/`RST` GPIO, автоматичне розбиття передачі даних на фрагменти `<= 4096` Б, явне повернення `esp_err_t` без фатальних перевірок у рантаймі) у `components/board_hal/hal_spi.c`
- [X] T006 [P] Описати константи геометрії `400×300` / `15000` Б, переліки `display_state_t`, `display_power_mode_t`, `display_screen_t`, `display_test_pattern_t`, `ft3269_state_t`, `ft3269_gesture_t`, структури `display_canvas_t`, `display_view_data_t`, `display_status_snapshot_t`, `display_cmd_t`, `ft3269_gesture_fsm_t` та всі публічні рантайм- і чисті тестовані API у `components/display_rlcd/include/display_rlcd.h`
- [X] T007 [P] Реалізувати апаратно-незалежне ядро 2×4 пакування пікселів ST7305 для альбомного полотна `400×300` (`st7305_canvas_init`, `st7305_canvas_clear`, `st7305_canvas_set_pixel`, `st7305_canvas_get_pixel`, `st7305_canvas_fill_rect`, `st7305_canvas_invert_rect` із суворим кліпінгом за межами `[0..399]×[0..299]`) у `components/display_rlcd/st7305_core.c` (після T006)
- [X] T008 [P] Створити вбудовані у Flash (`.rodata`) монохромні растрові шрифти (великий цифровий шрифт годинника `0–9`, `:`, `-`; середній і компактний шрифти з повною підтримкою ASCII та української кирилиці `А–Я`, `а–я`, `Є/є`, `І/і`, `Ї/ї`, `Ґ/ґ`, `°`, `%`, `…`, `—`) та 1-бітні погодні іконки WMO (`32×32` і `16×16`, день/ніч) у `components/display_rlcd/display_fonts.c` (після T006)

**Checkpoint**: Фундамент HAL SPI, контрактів `display_rlcd`, полотна 400×300 і шрифтів готовий — можна переходити до реалізації User Stories

---

## Phase 3: User Story 1 — Ініціалізація дисплея та відображення основного екрана годинника, мікроклімату й погоди (Priority: P1) 🎯 MVP

**Goal**: Дисплей Osptek YDP420HT004-V3 чисто ініціалізується протягом `< 3 с` у фіксованій альбомній орієнтації `400×300` зі світлим фоном і відображає повноцінний **Екран 1 (Головний)**: великий годинник `HH:MM`, українська дата, кімнатний мікроклімат HDC1080, поточна зовнішня погода + смужка прогнозу `+3/+6/+9/+12г`, назва локації та статус Wi-Fi (із прочерками `--:--`, `--.- °C`, `--.- %` за відсутності даних).

**Independent Test**: Подати живлення на плату з підключеним YDP420HT004-V3 (із Wi-Fi та автономно без Wi-Fi) і перевірити візуально та через Unity (`test_display.c`), що панель чисто ініціалізується без шуму і виводить коректний головний екран 400×300.

### Implementation & Unit Tests for User Story 1

- [X] T009 [P] [US1] Реалізувати чисті 1-бітні графічні примітиви (`display_utf8_next`, `display_gfx_draw_line`, `display_gfx_draw_rect`, `display_gfx_measure_text`, `display_gfx_draw_text_clipped` з акуратним обрізанням довгих рядків і трикрапкою `…`, `display_gfx_draw_wmo_icon`) у `components/display_rlcd/display_gfx.c`
- [X] T010 [P] [US1] Реалізувати низькорівневий драйвер ST7305 поверх `hal_spi` (`st7305_driver_init` з апаратним скиданням, еталонною послідовністю регістрів Osptek `0xD6..0xBB`, `0x2A=[0x12,0x2A]`, `0x2B=[0x00,0xC7]`, `0xB0=0x64`, `0x36=0x48`, `0x3A=0x11`, `0xB2=0x12`, очищенням білим фоном `0x00` перед `0x29` та повнокадровим `st7305_driver_flush`) у `components/display_rlcd/st7305_driver.c`
- [X] T011 [US1] Реалізувати верстку **Екрана 1 (Головний)** у `display_ui_render()` (великі цифри часу `HH:MM`, дата й день тижня українською, блок кімнатного клімату HDC1080, блок зовнішньої погоди з іконкою WMO, параметрами й смужкою `+3/+6/+9/+12г`, назва локації, індикатори Wi-Fi/синхронізації, коректні прочерки `--:--` / `--.- °C` / `--.- %` при недоступності джерел) та рядкові мапери станів у `components/display_rlcd/display_ui.c`
- [X] T012 [US1] Реалізувати `display_rlcd_init()`, статичний DMA-буфер `DMA_ATTR static uint8_t s_fb[15000]`, статичні буфери знімків (`s_view_data`, `s_weather_snap` — ніколи на стеку `display_task`) для агрегації з `weather_time`/`hdc1080`/`wifi_manager`/`config_store`/`geo_search`, стартовий чистий рендер і `flush` Екрана 1, м'ютекс-захищений `display_rlcd_get_status()` та базовий цикл FreeRTOS-задачі `display_task` (`4096` Б, TWDT) у `components/display_rlcd/display_rlcd.c`
- [X] T013 [US1] Додати залежність `display_rlcd` у `components/app_core/CMakeLists.txt` та викликати неблокуючу ініціалізацію `display_rlcd_init()` під час запуску в `components/app_core/app_core.c`
- [X] T014 [P] [US1] Додати `test_display.c` до `SRCS` і `display_rlcd` до `REQUIRES` у `test/unit/CMakeLists.txt`
- [X] T015 [P] [US1] Написати модульні тести Unity для 2×4 пакування ST7305 (кути `(0,0)`, `(399,0)`, `(0,299)`, `(399,299)`, кліпінг поза межами), декодера UTF-8 (`Є/І/Ї/Ґ/°`), обрізання довгих назв міст та рендерингу Екрана 1 (повні дані та fallback `--:--`/`--.-`) у `test/unit/test_display.c`

**Checkpoint**: User Story 1 (MVP) повністю функціональна — пристрій стартує й показує чистий настільний RLCD-годинник 400×300

---

## Phase 4: User Story 2 — Автоматичне оновлення екрана та енергоощадна безперервна робота RLCD (Priority: P1)

**Goal**: Дисплей автоматично й неблокуюче оновлює кадр при зміні хвилини, показників HDC1080, погоди або статусу Wi-Fi (уникаючи зайвих перемальовувань за незмінного контенту), утримує стабільний енергоощадний режим LPM (`0x39`, 1 Гц AC) для 24/7 роботи без ghosting та підтримує ручний режим `Sleep / Wake`.

**Independent Test**: Спостерігати зміну хвилини й температури HDC1080 при одночасному користуванні веб-інтерфейсом — перевірити оновлення за `< 2 с`, відсутність зайвих `flush` (`refresh_count` не зростає без змін), перехід у LPM (`0x39`), роботу `Sleep`/`Wake` і тести сигнатури в Unity.

### Implementation & Unit Tests for User Story 2

- [X] T016 [US2] Додати керування режимами живлення ST7305 (`st7305_driver_set_power_mode` для перемикання HPM `0x38` / LPM `0x39` 1 Гц AC, а також `st7305_driver_sleep` `0x28 + 0x10` і `st7305_driver_wake` `0x11 + 120 мс + 0x29 + 0x20`) у `components/display_rlcd/st7305_driver.c`
- [X] T017 [P] [US2] Реалізувати обчислення 32-бітної FNV-1a dirty-сигнатури `display_ui_compute_signature()` лише за полями, що фактично відображаються на активному екрані (виключаючи секунди на Екрані 1 для запобігання зайвим оновленням) у `components/display_rlcd/display_ui.c`
- [X] T018 [US2] Інтегрувати у `display_task` перевірку знімка кожні `500 мс` із порівнянням dirty-сигнатури й об'єднанням одночасних змін, перехід HPM→LPM після `2 с` спокою, неблокуючу чергу команд `display_rlcd_post_cmd()` (`REFRESH`, `SLEEP`, `WAKE`) і скидання TWDT кожні `30 мс` у `components/display_rlcd/display_rlcd.c`
- [X] T019 [P] [US2] Додати модульні тести Unity для `display_ui_compute_signature()` (незмінні дані → ідентичний хеш; зміна хвилини, HDC1080, погоди чи Wi-Fi → новий хеш; зміна лише секунд на Екрані 1 → хеш не змінюється) у `test/unit/test_display.c`

**Checkpoint**: User Stories 1 та 2 забезпечують повноцінну автономну 24/7 роботу RLCD-годинника в енергоощадному LPM-режимі

---

## Phase 5: User Story 3 — Базова сенсорна взаємодія через ємнісний тачскрин FT3269 (Priority: P2)

**Goal**: Короткий дотик до ємнісного екрана FT3269 циклічно перемикає 3 екрани (`Головний` → `Детальний прогноз погоди` → `Система` → `Головний`) із відгуком `<= 300 мс` та автоповерненням через `30 с`; довге натискання (`>= 1.5 с`) одноразово запускає ручне оновлення й синхронізацію; перший дотик у режимі сну пробуджує дисплей без перемикання екрана.

**Independent Test**: Виконати серію коротких тапів, довге утримання `>= 1.5 с`, пробудження зі сну та 30-секундне очікування на платі з YDP420HT004-V3, а також пройти тести трансформації координат і автомата жестів FT3269 у `test/unit/test_display.c`.

### Implementation & Unit Tests for User Story 3

- [X] T020 [P] [US3] Реалізувати чисте ядро тачскрина FT3269 (`ft3269_core_validate_chip_id`, `ft3269_core_map_landscape` для перетворення сирих координат у `400×300`, `ft3269_core_gesture_step` із дебаунсингом натискання `40 мс`, відпускання `60 мс`, cooldown `200 мс`, коротким тапом `< 1500 мс`, одноразовим довгим натисканням `>= 1500 мс` і поглинанням першого дотику для пробудження зі сну) у `components/display_rlcd/ft3269_core.c`
- [X] T021 [P] [US3] Реалізувати I²C-драйвер FT3269 поверх спільної шини `hal_i2c` (`ft3269_driver_init` з ідемпотентним викликом `hal_i2c_bus_init` із параметрами `CONFIG_HDC1080_I2C_PORT`/`SDA_GPIO`/`SCL_GPIO`, `hal_i2c_add_device(0x38, 100000)`, апаратним імпульсом `TOUCH_RST`, опційним налаштуванням входу `TOUCH_INT` із швидким пропуском читання в спокої при `>= 0` та `INT == HIGH`, читанням `CHIP_ID 0xA3`, активацією `0xA5=0x00` та `ft3269_driver_read_point` для `0x02`/`0x03..0x06`) у `components/display_rlcd/ft3269_driver.c`
- [X] T022 [P] [US3] Додати рендеринг **Екрана 2 (`DISPLAY_SCREEN_FORECAST`)** (погодинні слоти 12–24 год + зведення на 3 дні: мін/макс T, опади, іконка WMO), **Екрана 3 (`DISPLAY_SCREEN_SYSTEM`)** (Wi-Fi STA/SoftAP/IP/RSSI, час/погода, статуси HDC1080/ST7305/FT3269) та `display_ui_next_screen()` у `components/display_rlcd/display_ui.c`
- [X] T023 [US3] Інтегрувати 30-мс опитування FT3269 у `display_task`: циклічне перемикання 3 екранів за коротким тапом, запуск примусового оновлення + `weather_time_request_sync_and_dump()` за довгим натисканням `>= 1.5 с`, пробудження зі сну першим дотиком, короткий перехід у HPM при дотику та 30-секундний таймер автоповернення допоміжних екранів на `Головний` у `components/display_rlcd/display_rlcd.c`
- [X] T024 [P] [US3] Додати модульні тести Unity для мапінгу координат FT3269 (4 кути + клампінг), фільтрації брязкоту `< 40 мс`, короткого тапу vs одноразового довгого натискання `>= 1500 мс` без повторних спрацювань, пробудження зі сну та циклу `display_ui_next_screen()` у `test/unit/test_display.c`

**Checkpoint**: Усі 3 робочі екрани та сенсорне керування FT3269 повністю функціональні й верифіковані

---

## Phase 6: User Story 4 — Візуальна перевірка працездатності та діагностика дисплея і тачскрина (Priority: P2)

**Goal**: У веб-інтерфейсі (картка «Дисплей та сенсор (YDP420HT004-V3)»), `GET /api/status` та Serial-консолі доступна повна діагностика дисплея ST7305 і тачскрина FT3269, кнопки керування («Оновити», «Сон / Пробудження», «Повторна ініціалізація», перемикання екранів) та 6 вбудованих тестових шаблонів з автовиходом через `60 с`.

**Independent Test**: Відкрити веб-інтерфейс і Serial-консоль, перевірити JSON `GET /api/status`, протестувати `POST /api/display/action` для кожного з 6 шаблонів (включно з 1-піксельною рамкою `400×300`, тестом українського тексту та перехрестям дотику), виходом кнопкою / довгим тапом / через `60 с`, а також пройти тести Unity для шаблонів і HTTP-парсера.

### Implementation & Unit Tests for User Story 4

- [X] T025 [P] [US4] Реалізувати рендеринг усіх 6 вбудованих тестових шаблонів (`DISPLAY_TEST_WHITE`, `DISPLAY_TEST_BLACK`, `DISPLAY_TEST_BORDER` з 1-піксельною рамкою по межі `400×300` і кутовими мітками, `DISPLAY_TEST_CHECKER`, `DISPLAY_TEST_TEXT` зі зразком української кирилиці `Є/І/Ї/Ґ`, латиниці, цифр та іконок, `DISPLAY_TEST_TOUCH` з перехрестям і координатами `X,Y`) та `display_ui_next_test_pattern()` у `components/display_rlcd/display_ui.c`
- [X] T026 [US4] Інтегрувати життєвий цикл тестового режиму (`START_TEST`, `EXIT_TEST`, перемикання шаблону або оновлення маркера `TOUCH` коротким тапом, вихід довгим натисканням `>= 1.5 с`, автовихід через `60 с` бездіяльності), `display_rlcd_get_task_stack_hwm_bytes()` та структурований Serial-вивід `display_rlcd_log_status()` у `components/display_rlcd/display_rlcd.c`
- [X] T027 [US4] Додати `disp_hwm` (`display_rlcd_get_task_stack_hwm_bytes()`) і виклик `display_rlcd_log_status()` у `app_core_log_diagnostics()` в `components/app_core/app_core.c`
- [X] T028 [P] [US4] Додати залежність `display_rlcd` у `components/web_server/CMakeLists.txt` та оголосити `web_server_parse_display_action_json()` у `components/web_server/include/web_server.h`
- [X] T029 [US4] Розширити `handle_get_status()` об'єктом `"display"` (із вкладеним `"touch"` згідно з `display-api.md`), реалізувати парсер `web_server_parse_display_action_json()` і неблокуючий обробник `POST /api/display/action` (`refresh`, `sleep`, `wake`, `reinit`, `screen`, `test`, `exit_test`) та збільшити `config.max_uri_handlers` до `24` у `components/web_server/web_server.c`
- [X] T030 [P] [US4] Додати окрему картку **«Дисплей та сенсор (YDP420HT004-V3)»** (бейджи статусу, активний екран, координати дотику, кнопки «Оновити» / «Сон–Пробудження» / «Повторна ініціалізація» / вибору екрана, панель 6 тестових шаблонів + «Вийти з тесту» та блок `<details>` діагностики) у `components/web_server/assets/index.html`
- [X] T031 [P] [US4] Додати стилі оформлення картки дисплея й тачскрина, сітки кнопок керування та панелі тестових шаблонів у `components/web_server/assets/style.css`
- [X] T032 [US4] Реалізувати рендеринг `data.display` і `data.display.touch` у циклі `/api/status` та обробники кнопок через `POST /api/display/action` із повідомленнями зворотного зв'язку у `components/web_server/assets/app.js`
- [X] T033 [P] [US4] Додати модульні тести Unity для 6 тестових шаблонів (перевірка заповнення `WHITE`/`BLACK` та 4 кутових пікселів `BORDER` `(0,0)`, `(399,0)`, `(0,299)`, `(399,299)`) у `test/unit/test_display.c` та тести парсера `web_server_parse_display_action_json()` (валідні дії, невалідні `action`/`screen`/`pattern`, некоректний JSON) у `test/unit/test_http_validation.c`

**Checkpoint**: Веб-діагностика, Serial-метрики та всі 6 візуально-сенсорних тестів повністю працюють

---

## Phase 7: User Story 5 — Стійкість до відсутності або збоїв дисплея чи сенсора дотику (Priority: P2)

**Goal**: Відсутність або відмова ST7305 чи FT3269 взаємно ізольовані, не блокують інші підсистеми пристрою (Wi-Fi, веб-UI, годинник, HDC1080), коректно відображаються в діагностиці та підтримують автоматичне відновлення FT3269 кожні `15 с` і ручну повторну ініціалізацію дисплея без перезавантаження.

**Independent Test**: Запустити плату без дисплея, без FT3269, а також від'єднати й знову підключити FT3269 під час роботи — переконатися у відсутності зависань, перезавантажень і фантомних дотиків, автоматичному відновленні FT3269 за `<= 15 с`, роботі `reinit` і проходженні FSM-тестів помилок у Unity.

### Implementation & Unit Tests for User Story 5

- [X] T034 [P] [US5] Реалізувати переходи автомата працездатності FT3269 (`ft3269_core_health_on_not_found`, `ft3269_core_health_on_success`, `ft3269_core_health_on_error` із порогом `3` послідовних помилок I²C до `FT3269_STATE_COMM_ERROR` і лічильниками помилок) у `components/display_rlcd/ft3269_core.c`
- [X] T035 [US5] Інтегрувати взаємну ізоляцію відмов у `display_task`: помилка SPI-передачі переводить дисплей у `DISPLAY_STATE_ERROR` без впливу на тачскрин/веб/Wi-Fi та відновлюється через `DISPLAY_CMD_REINIT`; перехід FT3269 у `NOT_FOUND`/`COMM_ERROR` негайно скидає автомат жестів у `IDLE` (нуль фантомних дотиків) і запускає фонове повторне зондування раз на `15 с` у `components/display_rlcd/display_rlcd.c`
- [X] T036 [P] [US5] Додати модульні тести Unity для автомата працездатності FT3269 (холодний `NOT_FOUND`, 1–2 одиничні помилки без втрати `OK`, 3-тя послідовна помилка → `COMM_ERROR` зі скиданням жесту, автоматичне відновлення → `OK`) у `test/unit/test_display.c`
- [X] T037 [US5] Перевірити та допрацювати відображення аварійних станів дисплея (`error`, `sleep`) і тачскрина (`not_found`, `comm_error`) та роботу кнопки «Повторна ініціалізація» без перезавантаження пристрою у `components/web_server/assets/app.js`

**Checkpoint**: Усі 5 історій користувачів реалізовані, відмовостійкі та незалежно протестовані

---

## Phase 8: Polish & Cross-Cutting Concerns

**Purpose**: Фінальна верифікація чистої збірки без попереджень, проходження всіх тестів Unity та наскрізна перевірка `quickstart.md`

- [X] T038 Виконати повну збірку прошивки (`idf.py build`) та усунути будь-які попередження компілятора `-Wall -Wextra` у `components/board_hal/`, `components/display_rlcd/`, `components/web_server/`, `components/app_core/` та `test/unit/`
- [X] T039 Запустити повний набір модульних тестів Unity (`test/unit/test_display.c`, `test/unit/test_http_validation.c` та всі існуючі тести проєкту) і підтвердити 100% проходження без регресій
- [ ] T040 Виконати наскрізну перевірку всіх сценаріїв (запуск `< 3 с`, 3 екрани й сенсор FT3269, 6 тестових шаблонів, режим `Сон/Пробудження`, ізоляція відмов без дисплея/тачскрина, поведінка після Factory Reset, контроль `disp_hwm`/`free_heap` і 24-годинна стабільність LPM) за `specs/006-osptek-ydp420-display/quickstart.md`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: Без залежностей — можна починати негайно (`T001`, `T002`, `T003`)
- **Foundational (Phase 2)**: Залежить від Phase 1 — **БЛОКУЄ** усі User Stories (`T004` → `T005`; `T006`, `T007`, `T008` паралельно після `T001`–`T003`, при цьому `T007`/`T008` використовують типи з `T006`)
- **User Story 1 (Phase 3 — P1 MVP)**: Залежить від Phase 2 (`T009`, `T010` паралельно → `T011` → `T012` → `T013`; `T014`, `T015` паралельно після `T009`/`T011`)
- **User Story 2 (Phase 4 — P1)**: Залежить від `US1` (`T016`, `T017` паралельно → `T018`; `T019` паралельно після `T017`)
- **User Story 3 (Phase 5 — P2)**: Залежить від Phase 2 та базової задачі з `US1`/`US2` (`T020`, `T021`, `T022` паралельно → `T023`; `T024` паралельно після `T020`/`T022`)
- **User Story 4 (Phase 6 — P2)**: Залежить від `US1`–`US3` (`T025`, `T028`, `T030`, `T031` паралельно; `T026` → `T027`, `T029` → `T032`; `T033` після `T025`/`T029`)
- **User Story 5 (Phase 7 — P2)**: Залежить від `US3` і `US4` (`T034` → `T035`; `T036` паралельно після `T034`; `T037` після `T032`)
- **Polish (Phase 8)**: Залежить від завершення всіх попередніх фаз (`T038` → `T039` → `T040`)

### Parallel Opportunities

- **Phase 1**: `T001`, `T002`, `T003` — різні файли, виконуються паралельно
- **Phase 2**: `T004`–`T005` (HAL SPI) паралельно з `T006` → `T007` (`st7305_core.c`) та `T008` (`display_fonts.c`)
- **Phase 3 (US1)**: `T009` (`display_gfx.c`) і `T010` (`st7305_driver.c`) паралельно; `T014` і `T015` паралельно з `T012`–`T013`
- **Phase 5 (US3)**: `T020` (`ft3269_core.c`), `T021` (`ft3269_driver.c`) і `T022` (`display_ui.c` Екрани 2–3) — різні файли, виконуються паралельно
- **Phase 6 (US4)**: `T025`, `T028`, `T030` (`index.html`) і `T031` (`style.css`) — різні файли, виконуються паралельно

---

## Parallel Example: User Story 3

```text
# Паралельно реалізувати чисте ядро FT3269, I²C-драйвер FT3269 та Екрани 2–3:
Task T020: "Implement FT3269 coordinate mapping and gesture FSM in components/display_rlcd/ft3269_core.c"
Task T021: "Implement FT3269 I2C driver over hal_i2c in components/display_rlcd/ft3269_driver.c"
Task T022: "Implement Forecast (Screen 2) and System (Screen 3) layouts in components/display_rlcd/display_ui.c"

# Послідовно об'єднати в display_task і додати Unity-тести:
Task T023: "Integrate 30ms touch polling, gestures, wake, and 30s auto-return in components/display_rlcd/display_rlcd.c"
Task T024: "Add FT3269 coordinate and gesture FSM unit tests in test/unit/test_display.c"
```

---

## Implementation Strategy

### MVP First (User Story 1 + User Story 2)

1. Завершити **Phase 1 (Setup)** + **Phase 2 (Foundational)**: `hal_spi`, `display_rlcd.h`, `st7305_core.c`, `display_fonts.c`
2. Завершити **Phase 3 (User Story 1 — 🎯 MVP)**: `display_gfx.c`, `st7305_driver.c`, `display_ui.c` (Екран 1), `display_rlcd.c`, `app_core.c` + базові Unity-тести — **Перевірити запуск і зображення 400×300 на дисплеї**
3. Завершити **Phase 4 (User Story 2)**: режими HPM/LPM `0x38`/`0x39`, `Sleep`/`Wake`, FNV-1a dirty-сигнатура, об'єднання оновлень — **Перевірити безперервну 24/7 роботу без зайвих `flush`**
4. Завершити **Phase 5 (User Story 3)**: сенсор FT3269, Екран 2 (`Прогноз`) і Екран 3 (`Система`), короткий тап / довге натискання `>= 1.5 с`, автоповернення `30 с`
5. Завершити **Phase 6 (User Story 4)**: 6 тестових шаблонів, `GET /api/status` `"display"`, `POST /api/display/action`, картка Web UI та Serial-діагностика
6. Завершити **Phase 7 (User Story 5)**: взаємна ізоляція відмов ST7305/FT3269, автопоновлення FT3269 `15 с`, `reinit` без перезавантаження
7. Завершити **Phase 8 (Polish)**: чиста збірка `-Wall -Wextra`, 100% Unity-тести та наскрізна валідація за `quickstart.md`
