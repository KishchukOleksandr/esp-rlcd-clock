#include "hdc1080.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

bool hdc1080_core_validate_ids(uint16_t manuf_id, uint16_t device_id)
{
    return (manuf_id == HDC1080_EXPECTED_MANUF_ID) &&
           (device_id == HDC1080_EXPECTED_DEVICE_ID);
}

uint16_t hdc1080_core_build_config(void)
{
    /* MODE=1 (Temp+RH sequential), HEAT=0 (heater disabled), TRES=0 (14-bit), HRES=00 (14-bit) */
    return HDC1080_CONFIG_DEFAULT_14BIT;
}

bool hdc1080_core_verify_config(uint16_t readback, bool *out_low_voltage)
{
    /* Mask out read-only BTST bit[11] before verifying writable configuration bits */
    uint16_t masked = (uint16_t)(readback & (uint16_t)(~HDC1080_CONFIG_BTST_MASK));
    if (masked != HDC1080_CONFIG_DEFAULT_14BIT) {
        return false;
    }

    if (out_low_voltage != NULL) {
        *out_low_voltage = ((readback & HDC1080_CONFIG_BTST_MASK) != 0U);
    }
    return true;
}

bool hdc1080_core_decode_raw(uint16_t raw_temp, uint16_t raw_humidity, hdc1080_reading_t *out)
{
    if (out == NULL) {
        return false;
    }

    /* Per TI SNAS672A Tables 2 & 3, reserved LSB bits [1:0] are always 0.
     * Non-zero [1:0] (including 0xFFFF from a stuck-high SDA line) indicates corrupted data. */
    if (((raw_temp & HDC1080_RAW_RESERVED_LSB_MASK) != 0U) ||
        ((raw_humidity & HDC1080_RAW_RESERVED_LSB_MASK) != 0U)) {
        return false;
    }

    /* TI SNAS672A Section 8.6.1 & 8.6.2 conversion formulas */
    double temp_c = (((double)raw_temp) / 65536.0) * 165.0 - 40.0;
    long long temp_x10 = llround(temp_c * 10.0);
    if (temp_x10 < HDC1080_TEMP_MIN_X10 || temp_x10 > HDC1080_TEMP_MAX_X10) {
        return false;
    }

    double rh_pct = (((double)raw_humidity) / 65536.0) * 100.0;
    if (rh_pct < 0.0) {
        rh_pct = 0.0;
    } else if (rh_pct > 100.0) {
        rh_pct = 100.0;
    }

    long long rh_x10 = llround(rh_pct * 10.0);
    if (rh_x10 < (long long)HDC1080_RH_MIN_X10) {
        rh_x10 = (long long)HDC1080_RH_MIN_X10;
    } else if (rh_x10 > (long long)HDC1080_RH_MAX_X10) {
        rh_x10 = (long long)HDC1080_RH_MAX_X10;
    }

    out->temp_x10 = (int16_t)temp_x10;
    out->humidity_x10 = (uint16_t)rh_x10;
    out->raw_temp = raw_temp;
    out->raw_humidity = raw_humidity;
    return true;
}

void hdc1080_core_fsm_init(hdc1080_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    snap->state = HDC1080_STATE_UNINITIALIZED;
    snap->valid = false;
}

void hdc1080_core_fsm_on_probe_not_found(hdc1080_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    snap->valid = false;
    snap->low_voltage = false;
    snap->manufacturer_id = 0U;
    snap->device_id = 0U;
    snap->consecutive_errors++;
    snap->err_count++;

    if (snap->state != HDC1080_STATE_COMM_ERROR) {
        snap->state = HDC1080_STATE_NOT_FOUND;
    }
}

void hdc1080_core_fsm_on_wrong_device(hdc1080_snapshot_t *snap, uint16_t manuf_id, uint16_t device_id)
{
    if (snap == NULL) {
        return;
    }
    snap->state = HDC1080_STATE_WRONG_DEVICE;
    snap->valid = false;
    snap->low_voltage = false;
    snap->manufacturer_id = manuf_id;
    snap->device_id = device_id;
    snap->consecutive_errors++;
    snap->err_count++;
}

void hdc1080_core_fsm_on_read_success(hdc1080_snapshot_t *snap,
                                      const hdc1080_reading_t *reading,
                                      bool low_voltage,
                                      uint16_t manuf_id,
                                      uint16_t device_id,
                                      int64_t uptime_sec,
                                      int64_t utc_epoch)
{
    if (snap == NULL || reading == NULL) {
        return;
    }
    snap->state = HDC1080_STATE_OK;
    snap->valid = true;
    snap->reading = *reading;
    snap->low_voltage = low_voltage;
    snap->manufacturer_id = manuf_id;
    snap->device_id = device_id;
    snap->last_ok_uptime_sec = uptime_sec;
    snap->last_ok_utc_epoch = utc_epoch;
    snap->consecutive_errors = 0U;
    snap->ok_count++;
}

void hdc1080_core_fsm_on_read_failure(hdc1080_snapshot_t *snap)
{
    if (snap == NULL) {
        return;
    }
    snap->consecutive_errors++;
    snap->err_count++;

    if (snap->state == HDC1080_STATE_OK) {
        if (snap->consecutive_errors >= HDC1080_ERROR_THRESHOLD) {
            snap->state = HDC1080_STATE_COMM_ERROR;
            snap->valid = false;
        }
    } else {
        snap->valid = false;
        if (snap->state == HDC1080_STATE_UNINITIALIZED) {
            snap->state = HDC1080_STATE_COMM_ERROR;
        }
    }
}

const char *hdc1080_state_to_str(hdc1080_state_t state)
{
    switch (state) {
        case HDC1080_STATE_UNINITIALIZED:
            return "uninitialized";
        case HDC1080_STATE_NOT_FOUND:
            return "not_found";
        case HDC1080_STATE_WRONG_DEVICE:
            return "wrong_device";
        case HDC1080_STATE_OK:
            return "ok";
        case HDC1080_STATE_COMM_ERROR:
            return "comm_error";
        default:
            return "unknown";
    }
}

const char *hdc1080_state_to_uk_str(hdc1080_state_t state)
{
    switch (state) {
        case HDC1080_STATE_UNINITIALIZED:
            return "Ініціалізація…";
        case HDC1080_STATE_NOT_FOUND:
            return "Датчик не виявлено";
        case HDC1080_STATE_WRONG_DEVICE:
            return "Несумісний пристрій";
        case HDC1080_STATE_OK:
            return "Активний";
        case HDC1080_STATE_COMM_ERROR:
            return "Помилка зв'язку";
        default:
            return "Невідомо";
    }
}
