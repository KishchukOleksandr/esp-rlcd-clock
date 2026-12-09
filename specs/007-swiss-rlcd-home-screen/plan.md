# Implementation Plan: Оновлення вигляду першої сторінки екрану у стилі «Swiss RLCD»

**Branch**: `007-swiss-rlcd-home-screen` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/007-swiss-rlcd-home-screen/spec.md`

## Summary

Оновити вигляд першої (головної) сторінки дисплея (`DISPLAY_SCREEN_MAIN`, 400×300 px) відповідно до дизайн-системи **«Swiss RLCD»** (`res/design/swiss_rlcd_400_300_px.md`): 5 фіксованих зон (інверсний статус-бар 24 px, рядок дати 32 px в UPPERCASE, єдина 2 px лінія-розділювач із полями по 16 px, центральний монолітний годинник висотою 112 px зі статичною двокрапкою 14×14 px та нижня зона кімнатних сенсорів `22.5°` / `48%` із 2 px контурними іконками термометра й краплі). Реалізація базується на 1-бітних попередньо растеризованих шрифтах та іконках у Flash (0 байт додаткової SRAM), новому заголовку токенів `ui_style.h`, оптимізованій dirty-сигнатурі без зайвих оновлень від зовнішньої погоди й секунд, при повному збереженні Екрана 2 (`Прогноз`), Екрана 3 (`Система`) та сенсорної навігації.

## Technical Context

**Language/Version**: C (C11, ESP-IDF v6.1, `-Wall -Wextra`)  
**Primary Dependencies**: ESP-IDF v6.1, наявний компонент `display_rlcd` (`st7305_core`, `display_gfx`, `display_fonts`, `display_ui`), `hdc1080`, `weather_time`, `wifi_manager`, `config_store`  
**Storage**: Flash (`const` 1-бітні таблиці шрифтів та іконок ~18–22 КБ); без змін NVS та без нових динамічних буферів у SRAM  
**Testing**: Unity (`test/unit/test_display.c`, off-target/target pure canvas rendering tests)  
**Target Platform**: ESP32-C6-DEV-KIT-N8 (RISC-V 160 MHz, 8MB Flash, 512KB SRAM) + дисплей Osptek YDP420HT004-V3 (ST7305, 400×300 1-bit RLCD)  
**Project Type**: Embedded ESP-IDF firmware (модульна компонентна архітектура)  
**Performance Goals**: Рендеринг кадру першої сторінки у 15 КБ фреймбуфер < 15 мс; оновлення екрана лише за реальною зміною хвилини, температури, цілої вологості, локації або стану Wi-Fi (без 1 Гц перемальовувань)  
**Constraints**: Строго 1-бітний рендеринг без anti-aliasing; ≥ 75% світлої (рефлективної) площі екрана; 0 байт додаткових heap-алокацій; збереження повної сумісності Екранів 2/3/Тест  
**Scale/Scope**: 1 компонент (`components/display_rlcd`), 1 файл юніт-тестів (`test/unit/test_display.c`), опціональний допоміжний скрипт генерації 1-бітних шрифтів у `tools/`

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

- [x] **I. Modular Architecture & HAL**: Уся логіка рендерингу першої сторінки, шрифтів, іконок і UTF-8 верхнього регістру залишається чистою (`display_ui.c`, `display_gfx.c`, `display_fonts_swiss.c`), без прямих викликів ESP-IDF/SPI/I2C, повністю тестованою off-target на `display_canvas_t`.
- [x] **II. Resilient Network & FSM**: Відображення статус-бару коректно читає `wifi_state` (`WIFI_FSM_AP_PROVISIONING_MODE` → `AP: НАЛАШТУВАННЯ`) та `sta_connected` (іконка Wi-Fi / перекреслена іконка) без блокування й без втручання в FSM.
- [x] **III. Memory & Concurrency Safety (NON-NEGOTIABLE)**: Усі шрифти, іконки та рядкові таблиці розміщені в `const` Flash; 0 динамічних алокацій (`malloc`/`calloc`); використовується наявний статичний фреймбуфер і потокобезпечний `display_view_data_t`.
- [x] **IV. Safe Config & NVS Persistence**: NVS-схема не змінюється; рядки локації з NVS безпечно обрізаються по ширині (`display_gfx_draw_text_upper_clipped`) без ризику переповнення буфера чи накладання на іконку Wi-Fi.
- [x] **V. Testability, Observability & Diagnostics**: Додаються детерміновані Unity-тести в `test/unit/test_display.c` для геометрії 5 зон, частки світлих пікселів ≥ 75%, станів без даних/Wi-Fi, UTF-8 UPPERCASE та dirty-сигнатури.

*Post-Design Re-check*: Усі 5 принципів Конституції виконано без жодних відхилень.

## Project Structure

### Documentation (this feature)

```text
specs/007-swiss-rlcd-home-screen/
├── plan.md                          # This file (/speckit-plan command output)
├── research.md                      # Phase 0 output
├── data-model.md                    # Phase 1 output
├── quickstart.md                    # Phase 1 output
├── contracts/
│   └── ui-home-contract.md          # Phase 1 UI & style tokens contract
└── tasks.md                         # Phase 2 output (/speckit-tasks command)
```

### Source Code (repository root)

```text
components/
└── display_rlcd/
    ├── CMakeLists.txt               # Додати display_fonts_swiss.c до SRCS
    ├── include/
    │   ├── display_rlcd.h           # Нові DISPLAY_FONT_SWISS_* та чисті GFX API
    │   └── ui_style.h               # NEW: Токени геометрії «Swiss RLCD» (400×300)
    ├── display_fonts_priv.h         # Дескриптори 1-бітних шрифтів та іконок
    ├── display_fonts.c              # Існуючий 8×12 шрифт і WMO-іконки (без змін для Екранів 2/3)
    ├── display_fonts_swiss.c        # NEW: 1-бітні шрифти (112/46/18/15 px) та іконки (Wi-Fi, термометр, крапля)
    ├── display_gfx.c                # Додати 1bpp blit, fill_round_rect, UTF-8 upper, Swiss font dispatch
    └── display_ui.c                 # Новий render_screen_main() + оптимізована сигнатура + повні укр. місяці
test/
└── unit/
    └── test_display.c               # Розширені Unity-тести для «Swiss RLCD» першої сторінки
tools/
└── gen_swiss_fonts.py               # NEW (dev tool): детермінований генератор 1-бітних C-таблиць шрифтів
```

**Structure Decision**: Усі зміни локалізовано в існуючому модулі `components/display_rlcd/` та його юніт-тестах `test/unit/test_display.c`, без створення зайвих компонентів і без модифікації драйверів `st7305_driver.c`, `ft3269_driver.c` або `web_server`.

## Complexity Tracking

Порушень Конституції немає — таблиця відхилень не потрібна.
