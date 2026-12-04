# Tasks: Синхронізація поточного часу та погодинного прогнозу погоди з автономним режимом

**Input**: Design documents from `/specs/004-weather-time-sync/`
**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md), [contracts/http-api.md](contracts/http-api.md), [quickstart.md](quickstart.md)

**Tests**: Модульні тести Unity (`test/unit/test_weather_time.c`) включено згідно з Принципом V Конституції проєкту та планом реалізації.

**Organization**: Задачі згруповані за історіями користувача (User Stories) у порядку пріоритету (P1 → P1 → P2), щоб кожен інкремент можна було реалізувати та протестувати незалежно.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Може виконуватися паралельно (різні файли, без залежностей від незавершених задач)
- **[Story]**: До якої User Story належить задача (`[US1]`, `[US2]`, `[US3]`)
- У кожній задачі вказано точні шляхи до файлів у репозиторії (`components/`, `test/unit/`, `specs/`).

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Створення каркасу нового компонента `weather_time`, підключення залежностей CMake та розширення `geo_search` спільним TLS-замком і callback-ом зміни стану Інтернету.

- [X] T001 Create component build file `components/weather_time/CMakeLists.txt` and public header `components/weather_time/include/weather_time.h` defining all constants (`WEATHER_MAX_HOURS=72`, refresh intervals), enums (`weather_time_source_t`, `weather_validity_t`), structs (`weather_clock_state_t`, `weather_hourly_point_t`, `weather_forecast_snapshot_t`, `weather_sync_diagnostics_t`), runtime API, and pure testable function declarations per `specs/004-weather-time-sync/data-model.md` and `specs/004-weather-time-sync/contracts/http-api.md`
- [X] T002 [P] Register `weather_time` dependency in `components/app_core/CMakeLists.txt`, `components/web_server/CMakeLists.txt`, `components/wifi_manager/CMakeLists.txt`, and `test/unit/CMakeLists.txt` (including `test_weather_time.c`)
- [X] T003 [P] Add internet-change callback registration (`geo_search_register_internet_cb()`) and shared TLS lock helpers (`geo_search_acquire_tls_lock()`, `geo_search_release_tls_lock()` wrapping `s_search_mutex`) in `components/geo_search/include/geo_search.h` and `components/geo_search/geo_search.c`

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Апаратно-незалежне доменне ядро `weather_time_core.c`, потокобезпечне сховище стану `weather_time.c` та базові модульні тести Unity, від яких залежать усі User Stories.

**⚠️ CRITICAL**: Жодна User Story не може розпочатися до завершення цієї фази.

- [X] T004 Implement pure clock, timezone, and formatting helpers (`weather_time_kyiv_utc_offset()` with Ukraine DST rule, `weather_time_compute_utc()`, `weather_time_format_local_iso()`, `weather_time_wmo_to_uk_str()`) in `components/weather_time/weather_time_core.c`
- [X] T005 Implement pure Open-Meteo Forecast JSON parser `weather_time_parse_open_meteo_json()` (all 10 extended hourly metrics + strict array-length, monotonicity, and physical-range validation) and RFC 7231 HTTP `Date` parser `weather_time_parse_http_date()` in `components/weather_time/weather_time_core.c`
- [X] T006 Implement pure forecast validity evaluator `weather_time_evaluate_validity()` (`NO_LOCATION`, `UNAVAILABLE`, `LOCATION_MISMATCH`, `VALID`, `EXPIRED`) and current-hour index finder `weather_time_find_hour_index()` in `components/weather_time/weather_time_core.c`
- [X] T007 Implement `weather_time_init()` mutexes, static state (`s_clock`, `s_forecast`, `s_diag`, static 16KB `s_rx_buf`), and thread-safe snapshot/getter APIs (`weather_time_get_clock_snapshot()`, `weather_time_get_forecast_summary()`, `weather_time_copy_forecast_snapshot()`, `weather_time_get_sync_stack_hwm_bytes()`) in `components/weather_time/weather_time.c`
- [X] T008 [P] Create foundational Unity unit test suite in `test/unit/test_weather_time.c` covering Open-Meteo 72h JSON parsing (valid 10-metric payload, malformed JSON, mismatched array lengths, null values), HTTP `Date` parsing, `Europe/Kyiv` winter/summer DST offsets, and `weather_time_find_hour_index()`

**Checkpoint**: Чисте доменне ядро та потокобезпечний каркас компонента готові й покриті тестами — можна переходити до реалізації User Stories.

---

## Phase 3: User Story 1 — Автоматичне отримання погодинного прогнозу погоди на 3 дні та синхронізація поточного часу (Priority: P1) 🎯 MVP

**Goal**: За наявності активного Інтернету пристрій автоматично синхронізує поточний час (з поясом `Europe/Kyiv` за замовчуванням або поясом обраної локації) та завантажує 3-денний (72 год) погодинний прогноз із Open-Meteo, оновлюючи прогноз щогодини, час раз на 6 годин, а також негайно при старті, відновленні Інтернету чи зміні локації.

**Independent Test**: На платі з активним Інтернетом та збереженою локацією протягом ≤30 с після старту або зміни локації синхронізується локальний час і завантажується повний 72-годинний прогноз; без локації синхронізується лише час (`Europe/Kyiv`), а запит прогнозу не виконується до її збереження.

### Implementation for User Story 1

- [X] T009 [US1] Implement SNTP time synchronization (`esp_netif_sntp` with `pool.ntp.org` / `time.google.com`, 5s timeout) and HTTP `Date` fallback sync with `settimeofday()` and default `Europe/Kyiv` offset when location is unset (`FR-002`, `FR-011`) in `components/weather_time/weather_time.c`
- [X] T010 [US1] Implement TLS-serialized HTTPS fetch to Open-Meteo Forecast API (`forecast_days=3`, `timezone=auto`, `timeformat=unixtime`, 10 extended hourly metrics, `esp_crt_bundle_attach`, 6s timeout, 16KB static RX buffer, acquiring `geo_search_acquire_tls_lock()` — if lock acquisition times out due to active city search, reschedule a short 5–10s retry without incrementing `consecutive_failures`) in `components/weather_time/weather_time.c`
- [X] T011 [US1] Implement event-driven background FreeRTOS task `weather_sync_task` (stack `8192` B, `ulTaskNotifyTake` wait loop, non-TWDT blocking wait) scheduling hourly weather refresh (`3600s`), 6-hour time resync (`21600s`), immediate sync on boot/internet-up/location-change, and controlled retry backoff (`30s → 60s → 300s`) in `components/weather_time/weather_time.c`
- [X] T012 [P] [US1] Initialize `weather_time_init()` and wire `geo_search_register_internet_cb()` to `weather_time_notify_internet_changed()` in `components/app_core/app_core.c`
- [X] T013 [P] [US1] Trigger `weather_time_notify_location_changed()` after successful location save in `handle_post_location()` in `components/web_server/web_server.c`
- [X] T014 [P] [US1] Trigger `weather_time_notify_location_changed()` during factory reset in `components/wifi_manager/wifi_manager.c`

**Checkpoint**: User Story 1 (MVP) повністю функціональна — пристрій автоматично синхронізує час і 3-денний прогноз погоди онлайн та реагує на зміну локації.

---

## Phase 4: User Story 2 — Автономний відлік часу та контроль актуальності прогнозу при втраті Інтернету (Priority: P1)

**Goal**: Після синхронізації пристрій безперервно веде локальний відлік часу через монотонний `esp_timer` навіть при втраті Інтернету; кешований 3-денний прогноз залишається у статусі `VALID` до `valid_until_utc` включно (`23:59:59` 3-го дня), переходить у `EXPIRED` після перевищення цієї межі, зберігається при мережевих помилках та автоматично оновлюється після відновлення Інтернету.

**Independent Test**: Після онлайн-синхронізації та відключення Інтернету годинник продовжує йти без скидання, кеш прогнозу залишається `VALID` у межах 3 діб, переходить у `EXPIRED` за межею `valid_until_utc`, не псується при таймаутах і автоматично оновлюється при поверненні Інтернету.

### Implementation for User Story 2

- [X] T015 [US2] Ensure monotonic offline clock continuation (`esp_timer_get_time()` delta from `synced_uptime_sec`) and non-destructive error handling (preserving valid `s_clock` and valid `s_forecast` on internet loss, timeout, HTTP error, or parse failure per `FR-005`, `FR-009`) in `components/weather_time/weather_time.c`
- [X] T016 [US2] Implement dynamic validity transition tracking (`VALID` → `EXPIRED` when `current_utc > valid_until_utc` offline, `LOCATION_MISMATCH` on offline location change, and automatic re-sync upon internet restoration per `FR-006`, `FR-007`, `FR-011`) in `components/weather_time/weather_time.c`
- [X] T017 [P] [US2] Add Unity unit tests for offline clock continuation (midnight rollover, leap year Feb 28→29→Mar 1, 72h+ offline elapsed time), exact `valid_until_utc` boundary (`<=` vs `>`), offline location mismatch invalidation, and cache preservation on parse failure in `test/unit/test_weather_time.c`

**Checkpoint**: User Stories 1 та 2 працюють разом — пристрій надійно синхронізується онлайн і безперебійно працює офлайн із коректним життєвим циклом актуальності прогнозу.

---

## Phase 5: User Story 3 — Відображення поточного часу та прогнозу погоди в Debug-інтерфейсі (Priority: P2)

**Goal**: Забезпечити прозорий вивід поточного часу, статусу синхронізації, межі актуальності та повного 3-денного погодинного прогнозу в обидва канали Debug-інтерфейсу — у послідовну консоль (Serial/UART) та на діагностичну панель вбудованого веб-інтерфейсу.

**Independent Test**: Розробник бачить читабельний стан часу й 72-годинну таблицю прогнозу в Serial-моніторі (`ESP_LOGI("weather_time", ...)`) та на веб-сторінці налаштувань (живий годинник, бейдж актуальності, картка поточної години, 3 вкладки днів і кнопка ручної синхронізації/дампу).

### Implementation for User Story 3

- [X] T018 [US3] Implement Serial/UART Debug output `weather_time_log_debug_status(bool include_hourly_table)` (`[CLOCK]` + `[WEATHER]` summary lines and paced 72h table dump with 5ms `vTaskDelay` every 12 lines — MUST only be invoked with `include_hourly_table=true` from `weather_sync_task`, never from `httpd` handlers or event callbacks per Constitution Quality Gates) in `components/weather_time/weather_time.c` and integrate periodic non-blocking summary (`include_hourly_table=false`) + `weather_time_get_sync_stack_hwm_bytes()` into `app_core_log_diagnostics()` in `components/app_core/app_core.c`
- [X] T019 [US3] Extend `GET /api/status` (and `GET /api/health`) JSON response with `clock` and `weather_summary` (including `current_hour` extended metrics) per `specs/004-weather-time-sync/contracts/http-api.md` in `components/web_server/web_server.c`
- [X] T020 [US3] Implement chunked streaming endpoint `GET /api/debug/weather` (`httpd_resp_send_chunk` with fixed 512B buffer, zero large heap allocation) and diagnostic trigger `POST /api/debug/weather/sync` (`weather_time_request_sync_and_dump()`) in `components/web_server/web_server.c`
- [X] T021 [P] [US3] Add «Debug: Час та прогноз погоди (3 дні)» diagnostic panel markup (live clock, sync & validity badges, current-hour 10-metric grid, Day 1/2/3 tabs, scrollable hourly table, refresh & sync/dump buttons) in `components/web_server/assets/index.html`
- [X] T022 [P] [US3] Add styles for the Debug clock, validity status badges (`valid`, `expired`, `location_mismatch`, `no_location`, `unavailable`), current-hour card, day switcher tabs, and scrollable 3-day table in `components/web_server/assets/style.css`
- [X] T023 [US3] Implement client-side 1-second live clock ticker synced from `/api/status`, `/api/debug/weather` fetch & renderer, Day 1/2/3 tab switcher with current-hour highlight, and `POST /api/debug/weather/sync` action handler in `components/web_server/assets/app.js`

**Checkpoint**: Усі 3 User Stories повністю реалізовані та верифікуються через Serial/UART, REST API і веб-інтерфейс.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Перевірка якості збірки, проходження всіх Unity-тестів, верифікація сценаріїв із `quickstart.md` та контроль пам'яті/стеків згідно з Конституцією.

- [X] T024 Build firmware for `esp32c6` (`idf.py build`) and resolve any compiler warnings so all project components compile cleanly with zero warnings under `-Wall -Wextra`
- [X] T025 [P] Build and run the Unity unit test suite (`test/unit/test_weather_time.c` alongside existing tests in `test/unit/`) and verify 100% pass rate
- [ ] T026 Verify end-to-end scenarios A–D from `specs/004-weather-time-sync/quickstart.md` (time sync without location, 3-day forecast fetch, offline continuation & validity, reconnect resync, Serial + Web Debug output, and stable `free_heap` / `stack_hwm`)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: Без залежностей — старт негайно (`T001` → паралельно `T002`, `T003`).
- **Foundational (Phase 2)**: Залежить від завершення Phase 1 — **БЛОКУЄ** усі User Stories (`T004` → `T005` → `T006` → `T007`; `T008` паралельно після `T006`).
- **User Story 1 (Phase 3, P1)**: Залежить від Phase 2 (`T009` → `T010` → `T011`; `T012`, `T013`, `T014` паралельно після `T007`).
- **User Story 2 (Phase 4, P1)**: Залежить від Phase 2 та спирається на рантайм синхронізації з US1 (`T011`); тести `T017` можуть писатися паралельно.
- **User Story 3 (Phase 5, P2)**: Залежить від Phase 2 (може стартувати паралельно з US2 для фронтенду `T021`–`T022` і бекенду `T018`–`T020` після `T007`).
- **Polish (Phase 6)**: Залежить від завершення всіх потрібних User Stories.

### Parallel Opportunities

- **Phase 1**: `T002` (CMakeLists) та `T003` (`geo_search` callback + TLS lock) — паралельно після `T001`.
- **Phase 3 (US1)**: `T012` (`app_core.c`), `T013` (`web_server.c`), `T014` (`wifi_manager.c`) — паралельно.
- **Phase 5 (US3)**: `T021` (`index.html`) та `T022` (`style.css`) — паралельно з `T018`–`T020` (C-бекенд).
- **Phase 6**: `T025` (Unity тести) може виконуватися паралельно з перевіркою збірки.

### Parallel Example: User Story 3

```text
# Паралельна робота над бекендом та веб-інтерфейсом Debug-панелі:
Task T018: Serial/UART Debug output in components/weather_time/weather_time.c + app_core.c
Task T021: Debug panel HTML markup in components/web_server/assets/index.html
Task T022: Debug panel CSS styles in components/web_server/assets/style.css
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Виконати **Phase 1: Setup** (`T001`–`T003`).
2. Виконати **Phase 2: Foundational** (`T004`–`T008`) та перевірити проходження базових Unity-тестів.
3. Виконати **Phase 3: User Story 1** (`T009`–`T014`).
4. **STOP & VALIDATE**: Переконатися, що плата автоматично синхронізує час і 72-годинний прогноз з Open-Meteo та реагує на зміну локації.

### Incremental Delivery

1. **Setup + Foundational** → тестоване ядро `weather_time_core.c` готове.
2. **+ User Story 1 (MVP)** → онлайн-синхронізація часу й 3-денного прогнозу.
3. **+ User Story 2** → безперервний автономний відлік часу та контроль межі актуальності прогнозу офлайн.
4. **+ User Story 3** → повний двоканальний Debug-інтерфейс (Serial/UART + Веб-панель).
5. **+ Polish** → чиста збірка `-Wall -Wextra`, 100% Unity-тестів та наскрізна перевірка `quickstart.md`.

## Notes

- Усі задачі з позначкою `[P]` модифікують різні файли та не мають взаємних блокуючих залежностей.
- Кожна задача містить конкретний шлях до файлу та пряму прив'язку до вимог специфікації (`FR-001`–`FR-012`) і контрактів (`contracts/http-api.md`).
- Після змін у коді під час реалізації не забувати оновлювати граф кодової бази (`graphify update .`).
