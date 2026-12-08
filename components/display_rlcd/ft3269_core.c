#include "display_rlcd.h"

#include <string.h>

bool ft3269_core_validate_chip_id(uint8_t chip_id)
{
    return (chip_id != 0x00U && chip_id != 0xFFU);
}

void ft3269_core_map_landscape(uint16_t raw_x, uint16_t raw_y, uint16_t *out_x, uint16_t *out_y)
{
    /* Verified Osptek YDP420HT004-V3 landscape 400x300 transform (board_touch_demo.c):
     * raw_x in [0..299] -> inverted Y (299 - raw_x)
     * raw_y in [0..399] -> landscape X (raw_y) */
    uint16_t clamped_rx = (raw_x >= DISPLAY_HEIGHT) ? (uint16_t)(DISPLAY_HEIGHT - 1U) : raw_x;
    uint16_t clamped_ry = (raw_y >= DISPLAY_WIDTH) ? (uint16_t)(DISPLAY_WIDTH - 1U) : raw_y;

    if (out_x != NULL) {
        *out_x = clamped_ry;
    }
    if (out_y != NULL) {
        *out_y = (uint16_t)((DISPLAY_HEIGHT - 1U) - clamped_rx);
    }
}

void ft3269_core_gesture_reset(ft3269_gesture_fsm_t *fsm)
{
    if (fsm == NULL) {
        return;
    }
    memset(fsm, 0, sizeof(*fsm));
    fsm->state = FT3269_GFSM_IDLE;
}

ft3269_gesture_t ft3269_core_gesture_step(ft3269_gesture_fsm_t *fsm,
                                          bool pressed, uint16_t x, uint16_t y,
                                          int64_t now_ms, bool display_sleeping)
{
    if (fsm == NULL) {
        return FT3269_GESTURE_NONE;
    }

    switch (fsm->state) {
    case FT3269_GFSM_IDLE:
        if (pressed) {
            fsm->state = FT3269_GFSM_DEBOUNCE_DOWN;
            fsm->press_start_ms = now_ms;
            fsm->last_x = x;
            fsm->last_y = y;
            fsm->pending_short_tap = false;
        }
        return FT3269_GESTURE_NONE;

    case FT3269_GFSM_DEBOUNCE_DOWN:
        if (!pressed) {
            fsm->state = FT3269_GFSM_IDLE;
            return FT3269_GESTURE_NONE;
        }
        fsm->last_x = x;
        fsm->last_y = y;
        if ((now_ms - fsm->press_start_ms) >= FT3269_DEBOUNCE_DOWN_MS) {
            if (display_sleeping) {
                /* First touch in sleep mode wakes the display and absorbs release (FR-006, FR-009) */
                fsm->state = FT3269_GFSM_LONG_FIRED;
                fsm->last_event_ms = now_ms;
                return FT3269_GESTURE_WAKE;
            }
            fsm->state = FT3269_GFSM_PRESSED;
        }
        return FT3269_GESTURE_NONE;

    case FT3269_GFSM_PRESSED:
        if (pressed) {
            fsm->last_x = x;
            fsm->last_y = y;
            if ((now_ms - fsm->press_start_ms) >= FT3269_LONG_PRESS_MS) {
                fsm->state = FT3269_GFSM_LONG_FIRED;
                fsm->last_event_ms = now_ms;
                return FT3269_GESTURE_LONG_PRESS;
            }
            return FT3269_GESTURE_NONE;
        }
        /* Finger lifted before 1500 ms -> debounce release */
        fsm->state = FT3269_GFSM_DEBOUNCE_UP;
        fsm->release_start_ms = now_ms;
        fsm->pending_short_tap = true;
        return FT3269_GESTURE_NONE;

    case FT3269_GFSM_LONG_FIRED:
        if (!pressed) {
            fsm->state = FT3269_GFSM_DEBOUNCE_UP;
            fsm->release_start_ms = now_ms;
            fsm->pending_short_tap = false;
        }
        return FT3269_GESTURE_NONE;

    case FT3269_GFSM_DEBOUNCE_UP:
        if (pressed) {
            /* Brief contact bounce during release -> return to previous pressed state */
            fsm->state = fsm->pending_short_tap ? FT3269_GFSM_PRESSED : FT3269_GFSM_LONG_FIRED;
            return FT3269_GESTURE_NONE;
        }
        if ((now_ms - fsm->release_start_ms) >= FT3269_DEBOUNCE_UP_MS) {
            bool emit_tap = fsm->pending_short_tap &&
                            ((fsm->last_event_ms == 0) || ((now_ms - fsm->last_event_ms) >= FT3269_COOLDOWN_MS));
            fsm->pending_short_tap = false;
            fsm->state = FT3269_GFSM_COOLDOWN;
            fsm->release_start_ms = now_ms;
            if (emit_tap) {
                fsm->last_event_ms = now_ms;
                return FT3269_GESTURE_SHORT_TAP;
            }
        }
        return FT3269_GESTURE_NONE;

    case FT3269_GFSM_COOLDOWN:
        if (!pressed && (now_ms - fsm->release_start_ms) >= FT3269_COOLDOWN_MS) {
            fsm->state = FT3269_GFSM_IDLE;
        }
        return FT3269_GESTURE_NONE;

    default:
        fsm->state = FT3269_GFSM_IDLE;
        return FT3269_GESTURE_NONE;
    }
}

void ft3269_core_health_on_not_found(display_status_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    if (snap->touch_state != FT3269_STATE_COMM_ERROR) {
        snap->touch_state = FT3269_STATE_NOT_FOUND;
    }
    snap->touch_err_count++;
}

void ft3269_core_health_on_success(display_status_snapshot_t *snap, uint8_t chip_id)
{
    if (snap == NULL) {
        return;
    }
    snap->touch_state = FT3269_STATE_OK;
    snap->touch_chip_id = chip_id;
    snap->touch_consecutive_errors = 0U;
}

void ft3269_core_health_on_error(display_status_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    snap->touch_err_count++;
    snap->touch_consecutive_errors++;
    if (snap->touch_consecutive_errors >= FT3269_ERROR_THRESHOLD) {
        snap->touch_state = FT3269_STATE_COMM_ERROR;
    }
}
