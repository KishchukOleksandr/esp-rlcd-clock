# Tasks: Підтримка датчика температури та вологості GY-213V-HDC1080

**Input**: Design documents from `/specs/005-hdc1080-temp-humidity/`
**Prerequisites**: [plan.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/plan.md) (required), [spec.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/spec.md) (required), [research.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/research.md), [data-model.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/data-model.md), [sensor-api.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/contracts/sensor-api.md), [quickstart.md](file:///d:/Pets/esp-rlcd-clock/specs/005-hdc1080-temp-humidity/quickstart.md)

**Tests**: Модульні тести Unity включено відповідно до Принципу V Конституції та `plan.md` (`test/unit/test_hdc1080.c`).

**Organization**: Задачі згруповано за історіями користувачів (`US1`, `US2`, `US3`) для незалежної інкрементальної реалізації та тестування.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Може виконуватися паралельно (різні файли, без залежностей від незавершених задач)
- **[Story]**: До якої історії користувача належить задача (`US1`, `US2`, `US3`)
- У кожній задачі вказано точні шляхи до файлів у репозиторії

## Path Conventions

- **Embedded ESP-IDF**: `main/`, `components/<module>/`, `test/unit/` у корені репозиторію

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Створення структури нового компонента `hdc1080`, конфігурації Kconfig та підключення `esp_driver_i2c` у `board_hal`

- [X] T001 Створити меню конфігурації I²C-порту (`0`), пінів `SDA` (`GPIO6`) і `SCL` (`GPIO7`), частоти шини (`100000` Гц), інтервалу опитування (`5000` мс) та інтервалу відновлення (`15000` мс) у `components/hdc1080/Kconfig`
- [X] T002 [P] Створити реєстрацію компонента `hdc1080` (`hdc1080_core.c`, `hdc1080.c`, залежності `board_hal`, `weather_time`, `esp_timer`, `log`) у `components/hdc1080/CMakeLists.txt`
- [X] T003 [P] Оновити `components/board_hal/CMakeLists.txt` — додати `hal_i2c.c` до `SRCS` та `esp_driver_i2c` до `REQUIRES`

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Базова HAL-абстракція шини I²C на ESP-IDF v6.1 та публічний контракт компонента `hdc1080`

**⚠️ CRITICAL**: Жодна історія користувача не може починатися до завершення цієї фази

- [X] T004 Описати публічний HAL-контракт шини I²C (`hal_i2c_bus_config_t`, `hal_i2c_dev_handle_t`, `hal_i2c_bus_init`, `hal_i2c_bus_probe`, `hal_i2c_add_device`, `hal_i2c_remove_device`, `hal_i2c_write`, `hal_i2c_read`, `hal_i2c_write_read`) у `components/board_hal/include/hal_i2c.h`
- [X] T005 Реалізувати ідемпотентний драйвер шини I²C поверх `driver/i2c_master.h` з явними таймаутами транзакцій та перевіркою всіх `esp_err_t` у `components/board_hal/hal_i2c.c`
- [X] T006 Описати константи протоколу TI HDC1080 SNAS672A (`0x40`, регістри `0x00`/`0x01`/`0x02`/`0xFE`/`0xFF`, `0x5449`/`0x1050`, `0x1000`, `BTST 0x0800`), структури `hdc1080_state_t`, `hdc1080_reading_t`, `hdc1080_snapshot_t`, чисті функції ядра та рантайм API у `components/hdc1080/include/hdc1080.h`

**Checkpoint**: Фундамент шини I²C та контрактів `hdc1080` готовий — можна переходити до реалізації User Stories

---

## Phase 3: User Story 1 — Автоматичне виявлення датчика та періодичне вимірювання фактичної температури і вологості (Priority: P1) 🎯 MVP

**Goal**: Пристрій автоматично виявляє GY-213V-HDC1080 на `0x40`, перевіряє заводські ID (`0x5449`/`0x1050`), налаштовує 14-бітну точність із вимкненим нагрівачем (`0x1000`) та автономно зчитує фактичні температуру й вологість кожні 5 с у потокобезпечний знімок.

**Independent Test**: Увімкнути пристрій із підключеним GY-213V-HDC1080 (навіть без Wi-Fi) і перевірити через модульні тести Unity (`test_hdc1080.c`) та стан компонента/логи, що датчик ідентифіковано, а фактичні температура (°C) і вологість (% RH) регулярно оновлюються кожні 5 с.

### Implementation & Unit Tests for User Story 1

- [X] T007 [P] [US1] Реалізувати апаратно-незалежне ядро: перевірку заводських ID (`hdc1080_core_validate_ids`), формування й верифікацію регістра `0x02` (`hdc1080_core_build_config`, `hdc1080_core_verify_config` з витяганням `BTST`), декодування сирих 16-бітних значень із перевіркою резервних бітів `[1:0]`, формули перетворення SNAS672A, обмеження вологості `[0.0, 100.0] %` (`hdc1080_core_decode_raw`), базову ініціалізацію стану (`hdc1080_core_fsm_init`, `hdc1080_core_fsm_on_read_success`) та текстові мапери `hdc1080_state_to_str()` / `hdc1080_state_to_uk_str()` у `components/hdc1080/hdc1080_core.c`
- [X] T008 [US1] Реалізувати рантайм драйвера: затримку старту `20 мс`, перевірку `0xFE`/`0xFF`, запис і зворотне читання `0x02` (`0x1000`), тригер вимірювання `0x00` + очікування `20 мс` + 4-байтове читання, поциклову перевірку `BTST` (SNAS672A §8.3.2), м'ютекс-захищений знімок `hdc1080_get_snapshot()`, контроль стеку `hdc1080_get_task_stack_hwm_bytes()` та фонову задачу `hdc1080_task` (`3072` Б, інтервал `5 с`, підписка на TWDT) у `components/hdc1080/hdc1080.c`
- [X] T009 [US1] Додати залежність `hdc1080` у `components/app_core/CMakeLists.txt` та викликати неблокуючу ініціалізацію `hdc1080_init()` під час запуску в `components/app_core/app_core.c`
- [X] T010 [P] [US1] Додати `test_hdc1080.c` до `SRCS` і `hdc1080` до `REQUIRES` у `test/unit/CMakeLists.txt`
- [X] T011 [P] [US1] Написати модульні тести Unity для перевірки ID (`0x5449`/`0x1050` та хибних значень), конфігурації `0x02` (`HEAT=0`, `BTST`), формул перетворення SNAS672A (від'ємні температури, межі `0 %`/`100 %`, кімнатні значення) та відсікання пошкоджених кадрів із ненульовими бітами `[1:0]` (`0xFFFF`) у `test/unit/test_hdc1080.c`

**Checkpoint**: User Story 1 (MVP) повністю функціональна та протестована незалежно

---

## Phase 4: User Story 2 — Відображення фактичної температури та вологості користувачу (Priority: P1)

**Goal**: Користувач бачить фактичну температуру (°C, 0.1 °C), відносну вологість (% RH, 0.1 %), статус датчика та час останнього оновлення в окремій картці «Клімат у приміщенні (HDC1080)» на головній сторінці веб-інтерфейсу (відокремлено від онлайн-прогнозу погоди), а розробник отримує діагностику в `GET /api/status` та Serial-консолі.

**Independent Test**: Відкрити головну сторінку веб-інтерфейсу (`http://192.168.4.1/` або `http://weather-clock.local/`), `GET /api/status` та Serial-монітор — перевірити наявність окремої картки «Клімат у приміщенні (HDC1080)», коректність формату `0.1 °C` / `0.1 %` та автоматичне оновлення при зміні умов біля датчика без перезавантаження сторінки.

### Implementation for User Story 2

- [X] T012 [P] [US2] Додати залежність `hdc1080` у `components/web_server/CMakeLists.txt`
- [X] T013 [US2] Розширити обробник `handle_get_status()` (`GET /api/status`) об'єктом верхнього рівня `"sensor"` (`model`, `state`, `state_label`, `valid`, `temp_c`, `humidity_pct`, `low_voltage`, `last_ok_uptime_sec`, `last_ok_local_iso`, `consecutive_errors`, `ok_count`, `err_count`, `manufacturer_id`, `device_id`) згідно з контрактом `sensor-api.md` у `components/web_server/web_server.c`
- [X] T014 [P] [US2] Додати окрему картку «Клімат у приміщенні (HDC1080)» (фактична температура, вологість, бейдж статусу, попередження про низьку напругу `< 2.8 В`, діагностичний рядок часу оновлення та лічильників) на головній сторінці в `components/web_server/assets/index.html`
- [X] T015 [P] [US2] Додати стилі оформлення картки клімату в приміщенні, великих індикаторів T/RH, бейджів стану датчика та попередження живлення у `components/web_server/assets/style.css`
- [X] T016 [US2] Оновити логіку рендерингу періодичного опитування `/api/status` у `components/web_server/assets/app.js` для відображення `data.sensor` (`XX.X °C` / `XX.X %` при `valid === true`, `--.- °C` / `--.- %` при `valid === false`, часу оновлення та діагностики)
- [X] T017 [US2] Реалізувати `hdc1080_log_status()` у `components/hdc1080/hdc1080.c` та інтегрувати вивід статусу датчика і `hdc1080_get_task_stack_hwm_bytes()` у `app_core_log_diagnostics()` в `components/app_core/app_core.c`

**Checkpoint**: User Stories 1 та 2 працюють разом і відображають фактичні показники в Web UI, `/api/status` та Serial

---

## Phase 5: User Story 3 — Стійкість до відсутності датчика, тимчасових збоїв зв'язку та відновлення роботи (Priority: P2)

**Goal**: Відсутність датчика при старті, підміна несумісним пристроєм або раптова втрата зв'язку (після 3 послідовних помилок) не блокують пристрій, переводять датчик у чіткий стан помилки з прочерками `--.- °C` / `--.- %` (зберігаючи час останнього успішного зчитування в діагностиці), фіксують попередження про знижену напругу `< 2.8 В` та автоматично відновлюють вимірювання кожні 15 с без перезавантаження.

**Independent Test**: Запустити пристрій без датчика, потім підключити його (або від'єднати SDA/SCL під час роботи та підключити назад) і перевірити переходи `NOT_FOUND` → `OK` → `COMM_ERROR` (після 3 помилок із `--.-`) → `OK` (протягом ≤ 30 с), а також пройти всі FSM-тести в `test/unit/test_hdc1080.c`.

### Implementation & Unit Tests for User Story 3

- [X] T018 [US3] Додати функції переходів відмовостійкості автомата станів (`hdc1080_core_fsm_on_probe_not_found`, `hdc1080_core_fsm_on_wrong_device`, `hdc1080_core_fsm_on_read_failure` із порогом `3` помилки, скиданням `valid=false` та збереженням `last_ok_uptime_sec`/`last_ok_utc_epoch`) у `components/hdc1080/hdc1080_core.c`
- [X] T019 [US3] Інтегрувати FSM-переходи, крокове очікування `15 с` (по `1 с` зі скиданням TWDT) для автоматичного повторного зондування у станах `NOT_FOUND` / `WRONG_DEVICE` / `COMM_ERROR` та попередження `ESP_LOGW` при `low_voltage == true` у циклі `hdc1080_task` в `components/hdc1080/hdc1080.c`
- [X] T020 [P] [US3] Додати модульні тести Unity для повного циклу FSM (холодний `NOT_FOUND`, `WRONG_DEVICE`, 1–2 поодинокі помилки без виходу з `OK`, 3-тя послідовна помилка → `COMM_ERROR` із `valid=false` і збереженим `last_ok`, автоматичне відновлення → `OK`, встановлення й скидання `low_voltage`) у `test/unit/test_hdc1080.c`
- [X] T021 [US3] Забезпечити коректне відображення всіх станів помилок (`not_found`, `wrong_device`, `comm_error`), прочерків `--.- °C` / `--.- %`, збереженого часу останнього успішного зчитування та бейджа низької напруги `< 2.8 В` у `components/web_server/assets/app.js`

**Checkpoint**: Усі 3 історії користувачів реалізовані, стійкі до апаратних збоїв і незалежно верифіковані

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Фінальна верифікація збірки без попереджень, проходження всіх модульних тестів та перевірка сценаріїв `quickstart.md`

- [X] T022 Виконати повну збірку прошивки (`idf.py build`) та усунути будь-які попередження компілятора `-Wall -Wextra` у `components/board_hal/`, `components/hdc1080/`, `components/web_server/`, `components/app_core/` і `test/unit/`
- [X] T023 Запустити набір модульних тестів Unity (`test/unit/test_hdc1080.c` та всі існуючі тести проєкту) і підтвердити 100% проходження без регресій
- [ ] T024 Виконати наскрізну перевірку сценаріїв A–E (штатний старт, автономність без Wi-Fi, відсутній датчик + гаряче підключення, обрив лінії + відновлення, незмінність роботи після Factory Reset, контроль `stack_hwm` і `free_heap`) за `specs/005-hdc1080-temp-humidity/quickstart.md`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: Без залежностей — можна починати негайно (`T001`, `T002`, `T003`)
- **Foundational (Phase 2)**: Залежить від Phase 1 — **БЛОКУЄ** усі User Stories (`T004` → `T005`, `T006` паралельно з `T004`–`T005`)
- **User Story 1 (Phase 3 — P1 MVP)**: Залежить від Phase 2 (`T007` → `T008` → `T009`; `T010`–`T011` паралельно після `T006`/`T007`)
- **User Story 2 (Phase 4 — P1)**: Залежить від Phase 2 та API з `US1` (`T012` → `T013`; `T014` і `T015` паралельно; `T016` після `T013`–`T015`; `T017` після `T008`–`T009`)
- **User Story 3 (Phase 5 — P2)**: Залежить від `US1` (`T018` → `T019`; `T020` паралельно після `T018`; `T021` після `T016`)
- **Polish (Phase 6)**: Залежить від завершення всіх попередніх фаз (`T022` → `T023` → `T024`)

### Parallel Opportunities

- **Phase 1**: `T001`, `T002`, `T003` — різні файли, можуть виконуватися паралельно
- **Phase 3 (US1)**: `T007` (ядро), `T010` (CMake тестів) та `T011` (Unit-тести) — паралельні до інтеграції рантайму
- **Phase 4 (US2)**: `T012`, `T014` (`index.html`), `T015` (`style.css`) — різні файли, можуть виконуватися паралельно

---

## Parallel Example: User Story 2

```text
# Паралельно оновити HTML, CSS та CMakeLists веб-сервера:
Task T012: "Add hdc1080 dependency to components/web_server/CMakeLists.txt"
Task T014: "Add indoor climate card markup in components/web_server/assets/index.html"
Task T015: "Add indoor climate card styles in components/web_server/assets/style.css"

# Послідовно підключити JSON-серіалізацію та JS-рендеринг:
Task T013: "Extend GET /api/status with sensor object in components/web_server/web_server.c"
Task T016: "Render data.sensor in components/web_server/assets/app.js"
```

---

## Implementation Strategy

### MVP First (User Story 1 + User Story 2)

1. Завершити Phase 1 (Setup) + Phase 2 (Foundational: `hal_i2c` і `hdc1080.h`)
2. Завершити Phase 3 (User Story 1: `hdc1080_core.c`, `hdc1080.c`, `app_core.c`, базові Unity-тести) — **Перевірити на платі та в Unity**
3. Завершити Phase 4 (User Story 2: `GET /api/status`, картка Web UI, Serial-діагностика) — **Перевірити відображення в браузері та Serial**
4. Завершити Phase 5 (User Story 3: повний FSM помилок `COMM_ERROR`, автопоновлення `15 с`, `low_voltage`, розширені Unity-тести)
5. Завершити Phase 6 (Polish: чиста збірка `-Wall -Wextra`, повний прогін Unity та `quickstart.md`)
