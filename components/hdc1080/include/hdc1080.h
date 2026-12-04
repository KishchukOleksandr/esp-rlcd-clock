#ifndef HDC1080_H
#define HDC1080_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* TI HDC1080 Datasheet (SNAS672A) protocol constants */
#define HDC1080_I2C_ADDR                 0x40U
#define HDC1080_REG_TEMP                 0x00U
#define HDC1080_REG_HUMIDITY             0x01U
#define HDC1080_REG_CONFIG               0x02U
#define HDC1080_REG_MANUF_ID             0xFEU
#define HDC1080_REG_DEVICE_ID            0xFFU

#define HDC1080_EXPECTED_MANUF_ID        0x5449U /* Texas Instruments ("TI") */
#define HDC1080_EXPECTED_DEVICE_ID       0x1050U /* HDC1080 */

/* Configuration register 0x02 bits (SNAS672A Table 4):
 * Bit 15: RST=0, Bit 13: HEAT=0 (heater disabled), Bit 12: MODE=1 (Temp+RH sequential),
 * Bit 11: BTST (read-only: 0 => VDD > 2.8V, 1 => VDD < 2.8V),
 * Bit 10: TRES=0 (14-bit), Bits 9:8: HRES=00 (14-bit), Reserved=0. */
#define HDC1080_CONFIG_DEFAULT_14BIT     0x1000U
#define HDC1080_CONFIG_BTST_MASK         0x0800U

/* Reserved LSB bits [1:0] in temperature and humidity registers are always 0 (Tables 2 & 3) */
#define HDC1080_RAW_RESERVED_LSB_MASK    0x0003U

/* Physical limits in tenths (x10) */
#define HDC1080_TEMP_MIN_X10             (-400)
#define HDC1080_TEMP_MAX_X10             (1250)
#define HDC1080_RH_MIN_X10               (0U)
#define HDC1080_RH_MAX_X10               (1000U)

/* Consecutive read errors before transitioning from OK to COMM_ERROR (FR-009) */
#define HDC1080_ERROR_THRESHOLD          3U

/**
 * @brief Operational health state of the GY-213V-HDC1080 sensor.
 */
typedef enum {
    HDC1080_STATE_UNINITIALIZED = 0,
    HDC1080_STATE_NOT_FOUND,
    HDC1080_STATE_WRONG_DEVICE,
    HDC1080_STATE_OK,
    HDC1080_STATE_COMM_ERROR,
} hdc1080_state_t;

/**
 * @brief Single decoded temperature & humidity measurement in fixed-point tenths.
 */
typedef struct {
    int16_t temp_x10;      /**< Temperature in 0.1 C (e.g., 234 => 23.4 C, -52 => -5.2 C) */
    uint16_t humidity_x10; /**< Relative humidity in 0.1 % RH (0..1000 => 0.0..100.0 %) */
    uint16_t raw_temp;     /**< Raw 16-bit temperature register 0x00 */
    uint16_t raw_humidity; /**< Raw 16-bit humidity register 0x01 */
} hdc1080_reading_t;

/**
 * @brief Thread-safe snapshot of sensor health and latest measurement.
 */
typedef struct {
    hdc1080_state_t state;
    bool valid;                 /**< true only when state == HDC1080_STATE_OK with valid reading */
    hdc1080_reading_t reading;
    bool low_voltage;           /**< true when BTST bit[11] == 1 (VDD < 2.8 V) */
    uint16_t manufacturer_id;
    uint16_t device_id;
    int64_t last_ok_uptime_sec; /**< Monotonic uptime (s) of last valid reading (0 if never) */
    int64_t last_ok_utc_epoch;  /**< UTC epoch (s) of last valid reading (0 if clock unsynced/never) */
    uint32_t consecutive_errors;
    uint32_t ok_count;
    uint32_t err_count;
} hdc1080_snapshot_t;

/* -------------------------------------------------------------------------
 * Pure hardware-independent core functions (hdc1080_core.c, unit-testable)
 * ------------------------------------------------------------------------- */

bool hdc1080_core_validate_ids(uint16_t manuf_id, uint16_t device_id);
uint16_t hdc1080_core_build_config(void);
bool hdc1080_core_verify_config(uint16_t readback, bool *out_low_voltage);
bool hdc1080_core_decode_raw(uint16_t raw_temp, uint16_t raw_humidity, hdc1080_reading_t *out);

void hdc1080_core_fsm_init(hdc1080_snapshot_t *snap);
void hdc1080_core_fsm_on_probe_not_found(hdc1080_snapshot_t *snap);
void hdc1080_core_fsm_on_wrong_device(hdc1080_snapshot_t *snap, uint16_t manuf_id, uint16_t device_id);
void hdc1080_core_fsm_on_read_success(hdc1080_snapshot_t *snap,
                                      const hdc1080_reading_t *reading,
                                      bool low_voltage,
                                      uint16_t manuf_id,
                                      uint16_t device_id,
                                      int64_t uptime_sec,
                                      int64_t utc_epoch);
void hdc1080_core_fsm_on_read_failure(hdc1080_snapshot_t *snap);

const char *hdc1080_state_to_str(hdc1080_state_t state);
const char *hdc1080_state_to_uk_str(hdc1080_state_t state);

/* -------------------------------------------------------------------------
 * ESP-IDF runtime service API (hdc1080.c)
 * ------------------------------------------------------------------------- */

/**
 * @brief Initialize I2C bus, mutex, and background HDC1080 polling task.
 *
 * Non-fatal when sensor is physically disconnected: starts background recovery loop.
 *
 * @return ESP_OK on successful service startup.
 */
esp_err_t hdc1080_init(void);

/**
 * @brief Copy the latest thread-safe sensor snapshot.
 */
void hdc1080_get_snapshot(hdc1080_snapshot_t *out_snap);

/**
 * @brief Return remaining stack high-water mark of hdc1080_task in bytes.
 */
uint32_t hdc1080_get_task_stack_hwm_bytes(void);

/**
 * @brief Emit structured diagnostic summary of HDC1080 state to Serial log.
 */
void hdc1080_log_status(void);

#ifdef __cplusplus
}
#endif

#endif /* HDC1080_H */
