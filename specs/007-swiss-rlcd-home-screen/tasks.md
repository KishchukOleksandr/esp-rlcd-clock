# Tasks: Оновлення вигляду першої сторінки екрану у стилі «Swiss RLCD»

**Input**: Design documents from `/specs/007-swiss-rlcd-home-screen/`  
**Prerequisites**: `plan.md`, `spec.md`, `research.md`, `data-model.md`, `contracts/ui-home-contract.md`, `quickstart.md`

**Tests**: Увімкнено відповідно до Конституції (Принцип V — Unity-тести для чистої графічної логіки) та `plan.md`.

**Organization**: Завдання згруповані за користувацькими історіями (`US1`, `US2`, `US3`) для незалежної реалізації та перевірки.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Можна виконувати паралельно (різні файли, без залежностей від незавершених завдань)
- **[Story]**: Належність до користувацької історії (`US1`, `US2`, `US3`)
- У кожному завданні вказано точний шлях до файлу

## Path Conventions

- **Embedded ESP-IDF**: `components/display_rlcd/`, `test/unit/`, `tools/` від кореня репозиторію

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Створення токенів стилю та допоміжного генератора 1-бітних шрифтів

- [X] T001 Create Swiss RLCD 400×300 geometry and color tokens header in `components/display_rlcd/include/ui_style.h` matching `specs/007-swiss-rlcd-home-screen/contracts/ui-home-contract.md`
- [X] T002 [P] Create deterministic 1-bit monochrome font rasterizer script in `tools/gen_swiss_fonts.py` covering `FONT_CLOCK_HERO` (112 px), `FONT_SENSOR_LG` (46 px), `FONT_DATE_MD` (18 px Cyrillic UPPERCASE), and `FONT_STATUS_SM` (15 px Cyrillic/Latin UPPERCASE)

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Базова інфраструктура 1-бітних шрифтів, іконок та графічних примітивів у `display_rlcd`

**⚠️ CRITICAL**: Жодна користувацька історія не може бути реалізована до завершення цієї фази

- [X] T003 Extend `display_font_id_t` (`DISPLAY_FONT_SWISS_STATUS`, `DISPLAY_FONT_SWISS_DATE`, `DISPLAY_FONT_SWISS_SENSOR`, `DISPLAY_FONT_SWISS_CLOCK`) and declare `display_utf8_to_upper_cp()`, `display_gfx_fill_round_rect()`, `display_gfx_draw_bitmap_1bpp()`, and `display_gfx_draw_text_upper_clipped()` in `components/display_rlcd/include/display_rlcd.h`
- [X] T004 [P] Add `display_bitmap_glyph_t`, `display_icon_1bpp_t`, and Swiss font/icon lookup prototypes in `components/display_rlcd/display_fonts_priv.h`
- [X] T005 Generate and add 1-bit Flash-only Swiss font tables (`112/46/18/15 px`) and pixel-perfect icons (`icon_wifi_ok` 18×14, `icon_wifi_off` 18×14, `icon_thermometer` 22×42 2 px outline, `icon_droplet` 26×36 2 px outline) in `components/display_rlcd/display_fonts_swiss.c` and register the source in `components/display_rlcd/CMakeLists.txt`
- [X] T006 Implement `display_utf8_to_upper_cp()`, `display_gfx_fill_round_rect()`, `display_gfx_draw_bitmap_1bpp()`, `display_gfx_draw_text_upper_clipped()`, and Swiss bitmap font measurement/rendering (including rounded-square `14×14 px` colon with `r=2` and `24 px` vertical gap for `DISPLAY_FONT_SWISS_CLOCK`) in `components/display_rlcd/display_gfx.c`

**Checkpoint**: Базові шрифти, іконки та графічні примітиви «Swiss RLCD» готові — можна переходити до реалізації користувацьких історій.

---

## Phase 3: User Story 1 - Мінімалістичний головний екран годинника «Swiss RLCD» (Priority: P1) 🎯 MVP

**Goal**: Реалізувати 5-зонну композицію першої сторінки (400×300 px) із ≥75% світлої рефлективної площі, інверсним статус-баром, рядком дати в UPPERCASE, єдиним 2 px розділювачем, монолітним годинником 112 px зі статичною двокрапкою та нижньою зоною кімнатних сенсорів (`22.5°`, `48%`) із контурними 2 px іконками.

**Independent Test**: Візуальна та піксельна перевірка `render_screen_main()` на полотні 400×300 px із синхронізованим часом, локацією, Wi-Fi та валідним HDC1080 — усі 5 зон відповідають `ui_style.h`, частка світлих пікселів ≥ 75%.

### Implementation for User Story 1

- [X] T007 [US1] Add full Ukrainian UPPERCASE weekday (`НЕДІЛЯ..СУБОТА`), full genitive month (`СІЧНЯ..ГРУДНЯ`), no-`C` temperature (`22.5°`), and rounded integer humidity (`48%`) formatting helpers in `components/display_rlcd/display_ui.c`
- [X] T008 [US1] Rewrite `render_screen_main()` in `components/display_rlcd/display_ui.c` using `ui_style.h` tokens for all 5 Swiss RLCD zones (inverted 24 px status bar, 32 px date row, single 2 px divider at `y=56`, centered 112 px hero clock with static colon, and bottom 84 px indoor sensor zone with 2 px outline thermometer/droplet icons)
- [X] T009 [P] [US1] Add Unity tests verifying 5-zone coordinates, inverted status bar, divider margins (`x=0..15` and `x=384..399` white), colon geometry, sensor formatting (`22.5°`, `48%`), Ukrainian UTF-8 uppercase conversion, and ≥75% light pixel ratio (`SC-002`) in `test/unit/test_display.c`

**Checkpoint**: User Story 1 (MVP) повністю функціональна та перевіряється автономно.

---

## Phase 4: User Story 2 - Чітке відображення станів без даних або без Wi-Fi (Priority: P2)

**Goal**: Забезпечити стабільний вигляд сітки «Swiss RLCD» і зрозумілу індикацію за відсутності Wi-Fi, у режимі SoftAP, без налаштованої локації, без синхронізації часу, без датчика HDC1080 та на граничних значеннях (`-10.5°`, `100%`, довгі назви міст).

**Independent Test**: Послідовний рендеринг `DISPLAY_SCREEN_MAIN` у станах SoftAP, offline, без локації, без часу, без HDC1080 та з граничними значеннями — без накладання тексту на іконки й без зміщення базових ліній.

### Implementation for User Story 2

- [X] T010 [US2] Implement fallback and boundary states in `render_screen_main()` in `components/display_rlcd/display_ui.c` (crossed-out `icon_wifi_off` when disconnected, `AP: НАЛАШТУВАННЯ` in SoftAP mode, `ЛОКАЦІЯ НЕ ЗАДАНА` when unconfigured, ellipsis clipping before `UI_STATUS_WIFI_X - 8`, unsynced `--:--` / `ЧАС НЕ СИНХРОНІЗОВАНО` / `-- --- ----`, and missing-sensor `--.-°` / `--%` preserving outline icons)
- [X] T011 [P] [US2] Add Unity tests for disconnected Wi-Fi icon, SoftAP status bar, unconfigured location, long Ukrainian city clipping before Wi-Fi icon, unsynced time/date, missing sensor (`--.-°`, `--%`), negative temperature (`-10.5°`), and `100%` humidity non-overlap in `test/unit/test_display.c`

**Checkpoint**: User Stories 1 і 2 коректно покривають штатні та граничні стани першої сторінки.

---

## Phase 5: User Story 3 - Інтеграція оновленої першої сторінки у наявну систему екранів (Priority: P2)

**Goal**: Оптимізувати dirty-сигнатуру першої сторінки для виключення зайвих оновлень від секунд і зовнішньої погоди та гарантувати повну сумісність із Екраном 2 (`Прогноз`), Екраном 3 (`Система`) і тестовими шаблонами.

**Independent Test**: Перевірка `display_ui_compute_signature()` на ігнорування секунд, десятих вологості та погодних змін на `DISPLAY_SCREEN_MAIN`, а також рендеринг усіх 4 режимів екрана без регресій.

### Implementation for User Story 3

- [X] T012 [US3] Update `display_ui_compute_signature()` for `DISPLAY_SCREEN_MAIN` in `components/display_rlcd/display_ui.c` to hash only Home screen fields (minute/date, `indoor_temp_x10`, rounded integer humidity, location, `wifi_state`, `sta_connected`) and ignore seconds, uptime, heap, and outdoor weather fields
- [X] T013 [P] [US3] Add Unity tests verifying optimized `DISPLAY_SCREEN_MAIN` dirty signature (ignores seconds, tenths-only humidity jitter, and outdoor weather; reacts to minute/temp/int-humidity/location/Wi-Fi changes) and regression checks for `DISPLAY_SCREEN_FORECAST`, `DISPLAY_SCREEN_SYSTEM`, and `DISPLAY_SCREEN_TEST` in `test/unit/test_display.c`

**Checkpoint**: Усі 3 користувацькі історії інтегровані й незалежно верифіковані.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Фінальна верифікація збірки, тестів і оновлення графа знань

- [X] T014 Build firmware with `idf.py build` and verify zero compiler warnings (`-Wall -Wextra`) in `components/display_rlcd/` and Flash/SRAM footprint per `specs/007-swiss-rlcd-home-screen/quickstart.md`
- [X] T015 [P] Run `test/unit/test_display.c` (via off-target host C compiler with Unity or ESP-IDF unit test app per `specs/007-swiss-rlcd-home-screen/quickstart.md`) and run `graphify update .` to refresh `graphify-out/`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Phase 1 (Setup)**: Без залежностей — стартує одразу (`T001` і `T002` паралельно).
- **Phase 2 (Foundational)**: Залежить від Phase 1 (`T003`, `T004` → `T005`, `T006`). Блокує `US1`, `US2`, `US3`.
- **Phase 3 (US1 - P1 MVP)**: Залежить від Phase 2 (`T007` → `T008`, паралельно `T009`).
- **Phase 4 (US2 - P2)**: Залежить від `T008` (`T010`, паралельно `T011`).
- **Phase 5 (US3 - P2)**: Залежить від Phase 2 (`T012`, паралельно `T013`).
- **Phase 6 (Polish)**: Залежить від завершення всіх попередніх фаз (`T014`, `T015`).

> **Примітка щодо `test/unit/test_display.c`**: завдання `T009`, `T011` та `T013` можуть виконуватися паралельно до `display_ui.c` у межах своїх фаз, але між собою редагують один файл і мають виконуватися послідовно (`T009 → T011 → T013`).

### Parallel Opportunities

- Phase 1: `T001` (`ui_style.h`) та `T002` (`tools/gen_swiss_fonts.py`) можуть виконуватися паралельно.
- Phase 2: `T003` (`display_rlcd.h`) та `T004` (`display_fonts_priv.h`) можуть виконуватися паралельно.
- У кожній User Story реалізація в `display_ui.c` і написання тестів у `test/unit/test_display.c` можуть вестися паралельно.

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Виконати Phase 1 (`T001–T002`) і Phase 2 (`T003–T006`).
2. Виконати Phase 3 (`T007–T009`) — повноцінний штатний вигляд першої сторінки «Swiss RLCD».
3. Перевірити збірку та піксельні інваріанти MVP.

### Incremental Delivery

1. Phase 1 + Phase 2 → готова 1-бітна типографіка й іконографіка «Swiss RLCD».
2. Phase 3 (`US1`) → новий мінімалістичний головний екран (MVP).
3. Phase 4 (`US2`) → надійні фолбеки без Wi-Fi / SoftAP / без датчика / без часу.
4. Phase 5 (`US3`) → оптимізована dirty-сигнатура та регресійна перевірка решти екранів.
5. Phase 6 → фінальна збірка `idf.py build`, перевірка тестів і `graphify update .`.
