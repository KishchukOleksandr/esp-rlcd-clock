#include "unity.h"
#include "hdc1080.h"

#include <string.h>

TEST_CASE("hdc1080: factory ID validation accepts TI HDC1080 and rejects others", "[hdc1080]")
{
    TEST_ASSERT_TRUE(hdc1080_core_validate_ids(0x5449U, 0x1050U));
    TEST_ASSERT_FALSE(hdc1080_core_validate_ids(0x0000U, 0x1050U));
    TEST_ASSERT_FALSE(hdc1080_core_validate_ids(0x5449U, 0x0000U));
    TEST_ASSERT_FALSE(hdc1080_core_validate_ids(0xFFFFU, 0xFFFFU));
    TEST_ASSERT_FALSE(hdc1080_core_validate_ids(0x5449U, 0x1000U));
}

TEST_CASE("hdc1080: config register builder and BTST low-voltage verification", "[hdc1080]")
{
    uint16_t cfg = hdc1080_core_build_config();
    /* MODE=1 (bit 12), HEAT=0 (bit 13), TRES=0 (14-bit), HRES=00 (14-bit) => 0x1000 */
    TEST_ASSERT_EQUAL_HEX16(0x1000U, cfg);

    bool low_v = true;
    TEST_ASSERT_TRUE(hdc1080_core_verify_config(0x1000U, &low_v));
    TEST_ASSERT_FALSE(low_v);

    /* BTST bit[11] = 1 (VDD < 2.8 V) => 0x1800 must pass and report low_v = true */
    TEST_ASSERT_TRUE(hdc1080_core_verify_config(0x1800U, &low_v));
    TEST_ASSERT_TRUE(low_v);

    /* Heater enabled (0x3000) or wrong resolution (0x1400 / 0x1100) must fail */
    TEST_ASSERT_FALSE(hdc1080_core_verify_config(0x3000U, &low_v));
    TEST_ASSERT_FALSE(hdc1080_core_verify_config(0x1400U, &low_v));
    TEST_ASSERT_FALSE(hdc1080_core_verify_config(0x1100U, &low_v));
    TEST_ASSERT_FALSE(hdc1080_core_verify_config(0x0000U, &low_v));
}

TEST_CASE("hdc1080: SNAS672A raw conversion formulas and bounds", "[hdc1080]")
{
    hdc1080_reading_t r = {0};

    /* Lower boundary: raw 0x0000 => -40.0 C, 0.0 % RH */
    TEST_ASSERT_TRUE(hdc1080_core_decode_raw(0x0000U, 0x0000U, &r));
    TEST_ASSERT_EQUAL_INT16(-400, r.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(0U, r.humidity_x10);

    /* Midpoint: raw 0x8000 => (0.5 * 165) - 40 = 42.5 C; RH = 50.0 % */
    TEST_ASSERT_TRUE(hdc1080_core_decode_raw(0x8000U, 0x8000U, &r));
    TEST_ASSERT_EQUAL_INT16(425, r.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(500U, r.humidity_x10);

    /* Typical room condition: ~25.0 C => raw = ((65/165)*65536) = 25817 -> 0x64D8 (25816 -> 24.997 C -> 25.0 C)
     * ~45.0 % RH => raw = (0.45 * 65536) = 29491 -> 0x7330 (29488 -> 44.995 % -> 45.0 %) */
    TEST_ASSERT_TRUE(hdc1080_core_decode_raw(0x64D8U, 0x7330U, &r));
    TEST_ASSERT_EQUAL_INT16(250, r.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(450U, r.humidity_x10);

    /* Negative winter temperature: -10.0 C => ((30/165)*65536) = 11915 -> 0x2E8C (11916 -> -10.0 C) */
    TEST_ASSERT_TRUE(hdc1080_core_decode_raw(0x2E8CU, 0xCCC0U, &r));
    TEST_ASSERT_EQUAL_INT16(-100, r.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(800U, r.humidity_x10);

    /* Upper valid 14-bit boundary: 0xFFFC => 124.99 C -> 125.0 C, 99.99 % -> 100.0 % */
    TEST_ASSERT_TRUE(hdc1080_core_decode_raw(0xFFFCU, 0xFFFCU, &r));
    TEST_ASSERT_EQUAL_INT16(1250, r.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(1000U, r.humidity_x10);
}

TEST_CASE("hdc1080: corrupted raw samples with non-zero reserved LSBs are rejected", "[hdc1080]")
{
    hdc1080_reading_t r = {0};

    /* Stuck-high I2C SDA bus reads 0xFFFF */
    TEST_ASSERT_FALSE(hdc1080_core_decode_raw(0xFFFFU, 0xFFFFU, &r));
    /* Single corrupted LSB in temp or humidity */
    TEST_ASSERT_FALSE(hdc1080_core_decode_raw(0x64D9U, 0x7330U, &r));
    TEST_ASSERT_FALSE(hdc1080_core_decode_raw(0x64D8U, 0x7332U, &r));
    /* NULL output pointer */
    TEST_ASSERT_FALSE(hdc1080_core_decode_raw(0x64D8U, 0x7330U, NULL));
}

TEST_CASE("hdc1080: health FSM handles NOT_FOUND, WRONG_DEVICE, 3-error threshold, and recovery", "[hdc1080]")
{
    hdc1080_snapshot_t snap;
    hdc1080_core_fsm_init(&snap);

    TEST_ASSERT_EQUAL(HDC1080_STATE_UNINITIALIZED, snap.state);
    TEST_ASSERT_FALSE(snap.valid);
    TEST_ASSERT_EQUAL_STRING("uninitialized", hdc1080_state_to_str(snap.state));

    /* Cold boot without sensor */
    hdc1080_core_fsm_on_probe_not_found(&snap);
    TEST_ASSERT_EQUAL(HDC1080_STATE_NOT_FOUND, snap.state);
    TEST_ASSERT_FALSE(snap.valid);
    TEST_ASSERT_EQUAL_UINT32(1U, snap.err_count);

    /* Incompatible I2C device at 0x40 */
    hdc1080_core_fsm_on_wrong_device(&snap, 0x1234U, 0x5678U);
    TEST_ASSERT_EQUAL(HDC1080_STATE_WRONG_DEVICE, snap.state);
    TEST_ASSERT_FALSE(snap.valid);
    TEST_ASSERT_EQUAL_HEX16(0x1234U, snap.manufacturer_id);
    TEST_ASSERT_EQUAL_HEX16(0x5678U, snap.device_id);

    /* Sensor hot-plugged and first reading succeeds with low_voltage = true */
    hdc1080_reading_t sample = { .temp_x10 = 234, .humidity_x10 = 486, .raw_temp = 0x6200U, .raw_humidity = 0x7C68U };
    hdc1080_core_fsm_on_read_success(&snap, &sample, true, 0x5449U, 0x1050U, 120, 1764855000LL);
    TEST_ASSERT_EQUAL(HDC1080_STATE_OK, snap.state);
    TEST_ASSERT_TRUE(snap.valid);
    TEST_ASSERT_TRUE(snap.low_voltage);
    TEST_ASSERT_EQUAL_INT16(234, snap.reading.temp_x10);
    TEST_ASSERT_EQUAL_UINT16(486U, snap.reading.humidity_x10);
    TEST_ASSERT_EQUAL_UINT32(0U, snap.consecutive_errors);
    TEST_ASSERT_EQUAL_UINT32(1U, snap.ok_count);

    /* 1st and 2nd transient errors must NOT flicker out of OK */
    hdc1080_core_fsm_on_read_failure(&snap);
    TEST_ASSERT_EQUAL(HDC1080_STATE_OK, snap.state);
    TEST_ASSERT_TRUE(snap.valid);
    TEST_ASSERT_EQUAL_UINT32(1U, snap.consecutive_errors);

    hdc1080_core_fsm_on_read_failure(&snap);
    TEST_ASSERT_EQUAL(HDC1080_STATE_OK, snap.state);
    TEST_ASSERT_TRUE(snap.valid);
    TEST_ASSERT_EQUAL_UINT32(2U, snap.consecutive_errors);

    /* 3rd consecutive error transitions to COMM_ERROR, invalidates reading, preserves last_ok timestamps */
    hdc1080_core_fsm_on_read_failure(&snap);
    TEST_ASSERT_EQUAL(HDC1080_STATE_COMM_ERROR, snap.state);
    TEST_ASSERT_FALSE(snap.valid);
    TEST_ASSERT_EQUAL_INT64(120, snap.last_ok_uptime_sec);
    TEST_ASSERT_EQUAL_INT64(1764855000LL, snap.last_ok_utc_epoch);
    TEST_ASSERT_EQUAL_STRING("comm_error", hdc1080_state_to_str(snap.state));

    /* Failed re-probe during COMM_ERROR stays in COMM_ERROR */
    hdc1080_core_fsm_on_probe_not_found(&snap);
    TEST_ASSERT_EQUAL(HDC1080_STATE_COMM_ERROR, snap.state);
    TEST_ASSERT_FALSE(snap.valid);
    TEST_ASSERT_EQUAL_INT64(120, snap.last_ok_uptime_sec);

    /* Recovery after re-connection restores OK and clears low_voltage */
    hdc1080_reading_t sample2 = { .temp_x10 = 241, .humidity_x10 = 512, .raw_temp = 0x6360U, .raw_humidity = 0x8310U };
    hdc1080_core_fsm_on_read_success(&snap, &sample2, false, 0x5449U, 0x1050U, 150, 1764855030LL);
    TEST_ASSERT_EQUAL(HDC1080_STATE_OK, snap.state);
    TEST_ASSERT_TRUE(snap.valid);
    TEST_ASSERT_FALSE(snap.low_voltage);
    TEST_ASSERT_EQUAL_UINT32(0U, snap.consecutive_errors);
    TEST_ASSERT_EQUAL_UINT32(2U, snap.ok_count);
}
