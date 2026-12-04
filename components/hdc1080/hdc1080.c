#include "hdc1080.h"

#include <string.h>
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal_i2c.h"
#include "sdkconfig.h"
#include "weather_time.h"

static const char *TAG = "hdc1080";

#define HDC1080_I2C_TIMEOUT_MS          100U
#define HDC1080_STARTUP_DELAY_MS        20U   /* SNAS672A tSTART <= 15 ms */
#define HDC1080_CONVERSION_DELAY_MS     20U   /* 6.35 ms (14b T) + 6.50 ms (14b RH) = 12.85 ms */
#define HDC1080_TASK_STACK_BYTES        3072U
#define HDC1080_TASK_PRIORITY           4U
#define HDC1080_WDT_SLICE_MS            1000U

static SemaphoreHandle_t s_mutex = NULL;
static TaskHandle_t s_task_handle = NULL;
static hal_i2c_dev_handle_t s_i2c_dev = NULL;
static hdc1080_snapshot_t s_snapshot;
static bool s_sensor_configured = false;
static uint16_t s_cached_manuf_id = 0U;
static uint16_t s_cached_device_id = 0U;
static bool s_prev_low_voltage = false;

static void task_sleep_with_wdt(uint32_t total_ms)
{
    uint32_t remaining = total_ms;
    while (remaining > 0U) {
        uint32_t slice = (remaining > HDC1080_WDT_SLICE_MS) ? HDC1080_WDT_SLICE_MS : remaining;
        vTaskDelay(pdMS_TO_TICKS(slice));
        (void)esp_task_wdt_reset();
        remaining -= slice;
    }
}

static esp_err_t read_u16_reg(uint8_t reg_addr, uint16_t *out_val)
{
    uint8_t rx[2] = {0};
    esp_err_t err = hal_i2c_write_read(s_i2c_dev, &reg_addr, 1U, rx, sizeof(rx), HDC1080_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    *out_val = (uint16_t)(((uint16_t)rx[0] << 8U) | (uint16_t)rx[1]);
    return ESP_OK;
}

static esp_err_t write_u16_reg(uint8_t reg_addr, uint16_t val)
{
    uint8_t tx[3] = {
        reg_addr,
        (uint8_t)((val >> 8U) & 0xFFU),
        (uint8_t)(val & 0xFFU),
    };
    return hal_i2c_write(s_i2c_dev, tx, sizeof(tx), HDC1080_I2C_TIMEOUT_MS);
}

static bool probe_and_configure_sensor(void)
{
    esp_err_t err = hal_i2c_bus_probe(HDC1080_I2C_ADDR, HDC1080_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            hdc1080_state_t prev = s_snapshot.state;
            hdc1080_core_fsm_on_probe_not_found(&s_snapshot);
            if (prev != s_snapshot.state) {
                ESP_LOGW(TAG, "HDC1080 not found at 0x%02X (retry in %d ms)",
                         HDC1080_I2C_ADDR, CONFIG_HDC1080_RECOVERY_INTERVAL_MS);
            }
            xSemaphoreGive(s_mutex);
        }
        s_sensor_configured = false;
        return false;
    }

    uint16_t manuf_id = 0U;
    uint16_t device_id = 0U;
    if (read_u16_reg(HDC1080_REG_MANUF_ID, &manuf_id) != ESP_OK ||
        read_u16_reg(HDC1080_REG_DEVICE_ID, &device_id) != ESP_OK) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            hdc1080_core_fsm_on_read_failure(&s_snapshot);
            xSemaphoreGive(s_mutex);
        }
        s_sensor_configured = false;
        return false;
    }

    if (!hdc1080_core_validate_ids(manuf_id, device_id)) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            hdc1080_state_t prev = s_snapshot.state;
            hdc1080_core_fsm_on_wrong_device(&s_snapshot, manuf_id, device_id);
            if (prev != HDC1080_STATE_WRONG_DEVICE) {
                ESP_LOGW(TAG, "Unexpected I2C device at 0x%02X: manuf=0x%04X, dev=0x%04X (expected 0x%04X/0x%04X)",
                         HDC1080_I2C_ADDR, manuf_id, device_id,
                         HDC1080_EXPECTED_MANUF_ID, HDC1080_EXPECTED_DEVICE_ID);
            }
            xSemaphoreGive(s_mutex);
        }
        s_sensor_configured = false;
        return false;
    }

    uint16_t cfg_val = hdc1080_core_build_config();
    uint16_t readback = 0U;
    bool low_v = false;
    if (write_u16_reg(HDC1080_REG_CONFIG, cfg_val) != ESP_OK ||
        read_u16_reg(HDC1080_REG_CONFIG, &readback) != ESP_OK ||
        !hdc1080_core_verify_config(readback, &low_v)) {
        ESP_LOGW(TAG, "HDC1080 config verify failed (wrote 0x%04X, read 0x%04X)", cfg_val, readback);
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            hdc1080_core_fsm_on_read_failure(&s_snapshot);
            xSemaphoreGive(s_mutex);
        }
        s_sensor_configured = false;
        return false;
    }

    s_cached_manuf_id = manuf_id;
    s_cached_device_id = device_id;
    s_sensor_configured = true;
    ESP_LOGI(TAG, "HDC1080 detected: manuf=0x%04X, dev=0x%04X, cfg=0x%04X, low_v=%d",
             manuf_id, device_id, readback, (int)low_v);
    return true;
}

static bool perform_measurement_cycle(void)
{
    /* Step 1: Trigger sequential Temp + RH measurement by writing pointer 0x00 (SNAS672A Figure 12) */
    uint8_t ptr = HDC1080_REG_TEMP;
    if (hal_i2c_write(s_i2c_dev, &ptr, 1U, HDC1080_I2C_TIMEOUT_MS) != ESP_OK) {
        return false;
    }

    /* Step 2: Wait for 14-bit Temp + 14-bit RH conversion to finish (12.85 ms typ -> 20 ms margin) */
    vTaskDelay(pdMS_TO_TICKS(HDC1080_CONVERSION_DELAY_MS));

    /* Step 3: Read 4 bytes [Temp_MSB, Temp_LSB, RH_MSB, RH_LSB] in one transaction (Figure 14) */
    uint8_t rx[4] = {0};
    if (hal_i2c_read(s_i2c_dev, rx, sizeof(rx), HDC1080_I2C_TIMEOUT_MS) != ESP_OK) {
        return false;
    }

    uint16_t raw_temp = (uint16_t)(((uint16_t)rx[0] << 8U) | (uint16_t)rx[1]);
    uint16_t raw_rh = (uint16_t)(((uint16_t)rx[2] << 8U) | (uint16_t)rx[3]);

    hdc1080_reading_t reading = {0};
    if (!hdc1080_core_decode_raw(raw_temp, raw_rh, &reading)) {
        ESP_LOGW(TAG, "HDC1080 rejected corrupted raw sample: raw_t=0x%04X, raw_rh=0x%04X",
                 raw_temp, raw_rh);
        return false;
    }

    /* Step 4: Re-read config register 0x02 to update BTST (< 2.8V) per SNAS672A Section 8.3.2 */
    uint16_t cfg_readback = 0U;
    bool low_voltage = false;
    if (read_u16_reg(HDC1080_REG_CONFIG, &cfg_readback) != ESP_OK ||
        !hdc1080_core_verify_config(cfg_readback, &low_voltage)) {
        ESP_LOGW(TAG, "HDC1080 config readback mismatch: 0x%04X", cfg_readback);
        return false;
    }

    if (low_voltage && !s_prev_low_voltage) {
        ESP_LOGW(TAG, "HDC1080 low supply voltage detected (BTST=1, VDD < 2.8V)");
    } else if (!low_voltage && s_prev_low_voltage) {
        ESP_LOGI(TAG, "HDC1080 supply voltage restored (BTST=0, VDD > 2.8V)");
    }
    s_prev_low_voltage = low_voltage;

    int64_t uptime_sec = esp_timer_get_time() / 1000000LL;
    int64_t utc_epoch = 0;
    weather_clock_state_t clk = {0};
    int64_t now_utc = 0;
    int32_t eff_off = 0;
    weather_time_get_clock_snapshot(&clk, &now_utc, &eff_off);
    if (clk.synced) {
        utc_epoch = now_utc;
    }

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        hdc1080_state_t prev = s_snapshot.state;
        hdc1080_core_fsm_on_read_success(&s_snapshot, &reading, low_voltage,
                                         s_cached_manuf_id, s_cached_device_id,
                                         uptime_sec, utc_epoch);
        if (prev != HDC1080_STATE_OK) {
            int t_int = reading.temp_x10 / 10;
            int t_frac = reading.temp_x10 % 10;
            if (t_frac < 0) {
                t_frac = -t_frac;
            }
            ESP_LOGI(TAG, "HDC1080 active: T=%s%d.%d C, RH=%u.%u %%",
                     (reading.temp_x10 < 0 && t_int == 0) ? "-" : "",
                     t_int, t_frac,
                     (unsigned)(reading.humidity_x10 / 10U),
                     (unsigned)(reading.humidity_x10 % 10U));
        }
        xSemaphoreGive(s_mutex);
    }

    return true;
}

static void hdc1080_task(void *arg)
{
    (void)arg;
    esp_err_t wdt_err = esp_task_wdt_add(NULL);
    if (wdt_err != ESP_OK) {
        ESP_LOGW(TAG, "TWDT subscribe warning: %s", esp_err_to_name(wdt_err));
    }

    /* Datasheet SNAS672A Section 7.7: wait >= 15 ms after VDD >= 2.7 V before first I2C access */
    vTaskDelay(pdMS_TO_TICKS(HDC1080_STARTUP_DELAY_MS));
    (void)esp_task_wdt_reset();

    for (;;) {
        if (!s_sensor_configured) {
            if (!probe_and_configure_sensor()) {
                task_sleep_with_wdt((uint32_t)CONFIG_HDC1080_RECOVERY_INTERVAL_MS);
                continue;
            }
        }

        if (!perform_measurement_cycle()) {
            bool entered_comm_error = false;
            if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                hdc1080_state_t prev = s_snapshot.state;
                hdc1080_core_fsm_on_read_failure(&s_snapshot);
                if (s_snapshot.state == HDC1080_STATE_COMM_ERROR) {
                    entered_comm_error = true;
                    if (prev != HDC1080_STATE_COMM_ERROR) {
                        ESP_LOGW(TAG, "HDC1080 communication lost after %lu consecutive errors (retry in %d ms)",
                                 (unsigned long)s_snapshot.consecutive_errors,
                                 CONFIG_HDC1080_RECOVERY_INTERVAL_MS);
                    }
                }
                xSemaphoreGive(s_mutex);
            }

            if (entered_comm_error) {
                s_sensor_configured = false;
                task_sleep_with_wdt((uint32_t)CONFIG_HDC1080_RECOVERY_INTERVAL_MS);
                continue;
            }
        }

        task_sleep_with_wdt((uint32_t)CONFIG_HDC1080_POLL_INTERVAL_MS);
    }
}

esp_err_t hdc1080_init(void)
{
    if (s_task_handle != NULL) {
        return ESP_OK;
    }

    hdc1080_core_fsm_init(&s_snapshot);

    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) {
        ESP_LOGE(TAG, "Failed to create HDC1080 mutex");
        return ESP_ERR_NO_MEM;
    }

    hal_i2c_bus_config_t bus_cfg = {
        .port_num = CONFIG_HDC1080_I2C_PORT,
        .sda_gpio = CONFIG_HDC1080_I2C_SDA_GPIO,
        .scl_gpio = CONFIG_HDC1080_I2C_SCL_GPIO,
        .enable_pullup = true,
    };
    esp_err_t err = hal_i2c_bus_init(&bus_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = hal_i2c_add_device(HDC1080_I2C_ADDR, (uint32_t)CONFIG_HDC1080_I2C_FREQ_HZ, &s_i2c_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register HDC1080 I2C device: %s", esp_err_to_name(err));
        return err;
    }

    BaseType_t created = xTaskCreate(&hdc1080_task, "hdc1080_task",
                                     HDC1080_TASK_STACK_BYTES, NULL,
                                     HDC1080_TASK_PRIORITY, &s_task_handle);
    if (created != pdPASS) {
        ESP_LOGE(TAG, "Failed to create hdc1080_task");
        (void)hal_i2c_remove_device(s_i2c_dev);
        s_i2c_dev = NULL;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "HDC1080 service started (I2C%d SDA=GPIO%d SCL=GPIO%d @ %d Hz, poll=%d ms, recovery=%d ms)",
             CONFIG_HDC1080_I2C_PORT, CONFIG_HDC1080_I2C_SDA_GPIO, CONFIG_HDC1080_I2C_SCL_GPIO,
             CONFIG_HDC1080_I2C_FREQ_HZ, CONFIG_HDC1080_POLL_INTERVAL_MS, CONFIG_HDC1080_RECOVERY_INTERVAL_MS);
    return ESP_OK;
}

void hdc1080_get_snapshot(hdc1080_snapshot_t *out_snap)
{
    if (out_snap == NULL) {
        return;
    }
    if (s_mutex == NULL) {
        hdc1080_core_fsm_init(out_snap);
        return;
    }
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        *out_snap = s_snapshot;
        xSemaphoreGive(s_mutex);
    } else {
        hdc1080_core_fsm_init(out_snap);
    }
}

uint32_t hdc1080_get_task_stack_hwm_bytes(void)
{
    if (s_task_handle == NULL) {
        return 0U;
    }
    return (uint32_t)(uxTaskGetStackHighWaterMark(s_task_handle) * sizeof(StackType_t));
}

void hdc1080_log_status(void)
{
    hdc1080_snapshot_t snap = {0};
    hdc1080_get_snapshot(&snap);
    uint32_t hwm = hdc1080_get_task_stack_hwm_bytes();

    if (snap.valid) {
        int t_int = snap.reading.temp_x10 / 10;
        int t_frac = snap.reading.temp_x10 % 10;
        if (t_frac < 0) {
            t_frac = -t_frac;
        }
        ESP_LOGI(TAG, "HDC1080: state=%s, T=%s%d.%d C, RH=%u.%u %%, low_v=%d, ok=%lu, err=%lu, hwm=%lu B",
                 hdc1080_state_to_str(snap.state),
                 (snap.reading.temp_x10 < 0 && t_int == 0) ? "-" : "",
                 t_int, t_frac,
                 (unsigned)(snap.reading.humidity_x10 / 10U),
                 (unsigned)(snap.reading.humidity_x10 % 10U),
                 (int)snap.low_voltage,
                 (unsigned long)snap.ok_count,
                 (unsigned long)snap.err_count,
                 (unsigned long)hwm);
    } else {
        ESP_LOGI(TAG, "HDC1080: state=%s, T=--.- C, RH=--.- %%, low_v=%d, last_ok_up=%lld s, ok=%lu, err=%lu, hwm=%lu B",
                 hdc1080_state_to_str(snap.state),
                 (int)snap.low_voltage,
                 (long long)snap.last_ok_uptime_sec,
                 (unsigned long)snap.ok_count,
                 (unsigned long)snap.err_count,
                 (unsigned long)hwm);
    }
}
