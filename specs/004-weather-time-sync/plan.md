# Implementation Plan: Синхронізація поточного часу та погодинного прогнозу погоди з автономним режимом

**Branch**: `004-weather-time-sync` | **Date**: 2026-12-04 | **Spec**: [spec.md](file:///d:/Pets/esp-rlcd-clock/specs/004-weather-time-sync/spec.md)

**Input**: Feature specification from `/specs/004-weather-time-sync/spec.md`

## Summary

Реалізація підсистеми синхронізації поточного часу та отримання 3-денного погодинного прогнозу погоди (поточний + наступні 2 календарні дні, 72 години) на платі **Waveshare ESP32-C6-DEV-KIT-N8** із безперервним автономним відліком часу та контролем актуальності прогнозу при втраті Інтернету. Додається новий ізольований компонент `components/weather_time/`, який складається з апаратно-незалежного ядра (`weather_time_core.c` — парсер Open-Meteo Forecast API JSON, парсер HTTP `Date`, правило DST `Europe/Kyiv`, монотонний розрахунок часу та обчислення актуальності прогнозу) та фонового ESP-IDF рантайму (`weather_time.c` — SNTP + HTTPS клієнт до `api.open-meteo.com/v1/forecast` зі статичним буфером `16 КБ`, серіалізованим TLS-замком із `geo_search`, оновленням погоди раз на 60 хв і корекцією часу раз на 6 год). Діагностичний Debug-інтерфейс реалізується через два канали: структурований вивід у послідовну консоль (Serial/UART) та діагностичну панель у вбудованому веб-інтерфейсі (`GET /api/status`, потоковий `GET /api/debug/weather`, `POST /api/debug/weather/sync`).

## Technical Context

**Language/Version**: C11 (ESP-IDF v6.1)

**Primary Dependencies**: `esp_netif_sntp` (`lwip` SNTP), `esp_http_client`, `esp-tls` / `mbedtls` (`esp_crt_bundle`), `esp_http_server`, `cJSON`, `esp_timer`, `FreeRTOS`, існуючі компоненти `config_store`, `geo_search`, `wifi_manager`, `web_server`, `app_core`

**Storage**: Оперативна пам'ять (RAM) — компактний статичний знімок прогнозу `72 × 24 Б ≈ 1.7 КБ` та стан годинника, захищені м'ютексом; без змін схеми NVS (`config_store`, `schema_ver = 2`)

**Testing**: Unity Test Framework — новий набір модульних тестів `test/unit/test_weather_time.c` для парсера Open-Meteo Forecast JSON (10 розширених метрик + валідація помилок), парсера HTTP `Date`, правила DST `Europe/Kyiv`, монотонного відліку часу (перехід через північ, високосний рік, 72+ год офлайн), точної межі актуальності (`<= valid_until_utc` vs `> valid_until_utc`) та пошуку індексу поточної години

**Target Platform**: Waveshare ESP32-C6-DEV-KIT-N8 (32-bit RISC-V одноядерний @ 160 MHz, 512KB SRAM, 8MB Quad SPI Flash, 2.4 GHz Wi-Fi 6)

**Project Type**: Embedded Firmware (ESP-IDF CMake project із модульною архітектурою компонентів)

**Performance Goals**: Автоматична синхронізація часу та завантаження 72-годинного прогнозу `< 30 с` після появи Інтернету або зміни локації (`SC-001`, таймаут SNTP `5 с`, таймаут HTTPS `6 с`), автономний відлік часу `≥ 72 год` без скидання (`SC-002`), нульове блокування Wi-Fi FSM та веб-сервера (`FR-012`)

**Constraints**: 512KB SRAM (статичний буфер прийому `16 КБ`, компактний кеш прогнозу `1.7 КБ`, серіалізація TLS із `geo_search` щоб не відкривати два mbedTLS-сеанси одночасно, потокова віддача `/api/debug/weather` через `httpd_resp_send_chunk`, стек `weather_sync_task` `8192` байтів), нуль попереджень компілятора при `-Wall -Wextra`, збереження попереднього валідного кешу та часу при мережевих збоях (`FR-009`, `SC-006`)

**Scale/Scope**: Новий компонент `components/weather_time/`, точкові інтеграції в `components/geo_search/` (callback зміни стану Інтернету + TLS lock), `components/web_server/` (`GET /api/status`, `GET /api/debug/weather`, `POST /api/debug/weather/sync`, `POST /api/location` hook + веб-панель Debug), `components/wifi_manager/` (hook на Factory Reset), `components/app_core/` (ініціалізація, зв'язування callback та діагностика) та `test/unit/test_weather_time.c`

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

- [x] **I. Modular Architecture & HAL**: Уся доменна логіка (парсинг Open-Meteo Forecast JSON, HTTP Date, правило DST `Europe/Kyiv`, автономний відлік часу, оцінка актуальності прогнозу та WMO-описи) виділена в апаратно-незалежний файл `components/weather_time/weather_time_core.c` із чистим публічним заголовком `weather_time.h`, що дозволяє автономне модульне тестування в Unity без ESP-IDF/Wi-Fi.
- [x] **II. Resilient Network & FSM**: Усі мережеві операції (SNTP та HTTPS Open-Meteo) виконуються асинхронно у фоновій FreeRTOS-задачі `weather_sync_task` за подіями від `geo_search` / `web_server` / таймера; відсутність Інтернету, таймаути або збої Open-Meteo не блокують Wi-Fi FSM, не зупиняють відлік часу та не псують чинний кеш (`FR-005`, `FR-009`, `FR-012`).
- [x] **III. Memory & Concurrency Safety (NON-NEGOTIABLE)**: Статичний HTTP-буфер `16 КБ` і компактний статичний масив прогнозу `1.7 КБ`; усі `cJSON`/`esp_http_client` ресурси звільняються на кожній гілці; потокова генерація `/api/debug/weather` через `httpd_resp_send_chunk` виключає великі алокації в heap; спільний стан захищений FreeRTOS-м'ютексом `s_state_mutex`; TLS серіалізується через спільний м'ютекс із `geo_search`; детермінований стек `weather_sync_task` (`8192` Б) контролюється через `uxTaskGetStackHighWaterMark`; TWDT активний.
- [x] **IV. Safe Config & NVS Persistence**: Схема NVS (`config_store`, `schema_ver = 2`) не змінюється; дані локації читаються через існуючий потокобезпечний `config_store_get_location()`; зовнішні дані Open-Meteo проходять сувору валідацію довжини масивів, діапазонів значень та монотонності часових міток до оновлення кешу.
- [x] **V. Testability, Observability & Diagnostics**: Усі події та періодичний статус логуються через `ESP_LOGx` з тегом `"weather_time"`; розширено `GET /api/status` та додано `GET /api/debug/weather` + веб-панель Debug; додано модульні тести Unity у `test/unit/test_weather_time.c`.

## Project Structure

### Documentation (this feature)

```text
specs/004-weather-time-sync/
├── plan.md              # Цей файл (план реалізації)
├── research.md          # Результати технічного дослідження Phase 0
├── data-model.md        # Сутності, 24-байтова погодинна структура, машина станів актуальності (Phase 1)
├── quickstart.md        # Інструкція зі збірки, Unity-тестів та верифікації на платі (Phase 1)
├── contracts/           # Контракти інтерфейсів (Phase 1)
│   └── http-api.md      # REST API, Open-Meteo Forecast, SNTP, Serial та Web Debug контракти
└── tasks.md             # Декомпозиція задач Phase 2 (створюється командою /speckit-tasks)
```

### Source Code (repository root)

```text
CMakeLists.txt
sdkconfig.defaults                      # Без змін (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y вже активний)
main/
├── CMakeLists.txt
└── main.c
components/
├── board_hal/                          # Без змін
├── config_store/                       # Без змін (schema_ver = 2)
├── geo_search/
│   ├── include/geo_search.h            # Додавання geo_search_register_internet_cb() та TLS lock API
│   └── geo_search.c                    # Виклик callback при зміні стану Інтернету, експорт TLS lock
├── weather_time/                       # НОВИЙ компонент: синхронізація часу + 3-денний прогноз + Debug
│   ├── CMakeLists.txt
│   ├── include/
│   │   └── weather_time.h              # Публічний C API, структури даних, чисті функції для Unity
│   ├── weather_time_core.c             # Чисті функції: Open-Meteo parser, HTTP Date parser, Kyiv DST, clock math, validity
│   └── weather_time.c                  # Фонова задача weather_sync_task (SNTP + HTTPS), м'ютекси, Serial debug dump
├── wifi_manager/
│   ├── CMakeLists.txt                  # Додавання залежності на weather_time (для сповіщення при Factory Reset)
│   └── wifi_manager.c                  # Виклик weather_time_notify_location_changed() при Factory Reset
├── web_server/
│   ├── CMakeLists.txt                  # Додавання залежності на weather_time
│   ├── web_server.c                    # Розширення GET /api/status, нові GET /api/debug/weather, POST /api/debug/weather/sync, hook у POST /api/location
│   └── assets/
│       ├── index.html                  # Діагностична картка «Debug: Час та прогноз погоди (3 дні)»
│       ├── style.css                   # Стилі годинника, бейджів актуальності, картки поточної години та 3-денної таблиці
│       └── app.js                      # Живий годинник, завантаження /api/debug/weather, перемикач днів, кнопка синхронізації
└── app_core/
    ├── CMakeLists.txt                  # Додавання залежності на weather_time
    └── app_core.c                      # Ініціалізація weather_time_init(), підписка на geo_search callback, діагностика стеку та Serial status
test/
└── unit/
    ├── CMakeLists.txt                  # Додавання test_weather_time.c та залежності weather_time
    └── test_weather_time.c             # НОВІ модульні тести Unity для weather_time_core.c
```

**Structure Decision**: Додається окремий компонент `components/weather_time/` з розділенням на чисте тестоване ядро (`weather_time_core.c`) та ESP-IDF рантайм (`weather_time.c`). Така структура строго відповідає Принципу I Конституції, перевикористовує перевірені патерни `geo_search` (TLS bundle, статичний RX-буфер, фонова задача) та гарантує відсутність одночасних TLS-сеансів на ESP32-C6.

## Complexity Tracking

> Порушень Конституції проєкту немає. Таблиця обґрунтування ускладнень не потрібна.
