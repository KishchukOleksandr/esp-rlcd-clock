#ifndef HAL_I2C_H
#define HAL_I2C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief I2C master bus configuration parameters.
 */
typedef struct {
    int port_num;       /**< I2C port number (e.g., 0 for I2C_NUM_0) */
    int sda_gpio;       /**< GPIO pin number for SDA */
    int scl_gpio;       /**< GPIO pin number for SCL */
    bool enable_pullup; /**< Enable internal GPIO pull-ups on SDA/SCL */
} hal_i2c_bus_config_t;

/**
 * @brief Opaque handle for an I2C slave device attached to the HAL I2C bus.
 */
typedef struct hal_i2c_dev_ctx *hal_i2c_dev_handle_t;

/**
 * @brief Initialize the shared I2C master bus (idempotent).
 *
 * @param[in] cfg  Bus configuration parameters.
 * @return ESP_OK on success (or if already initialized), error code otherwise.
 */
esp_err_t hal_i2c_bus_init(const hal_i2c_bus_config_t *cfg);

/**
 * @brief Probe a 7-bit I2C slave address on the initialized bus.
 *
 * @param[in] addr_7bit   7-bit I2C device address (0x08..0x77).
 * @param[in] timeout_ms  Operation timeout in milliseconds.
 * @return ESP_OK if slave ACKs, ESP_ERR_NOT_FOUND / ESP_ERR_TIMEOUT otherwise.
 */
esp_err_t hal_i2c_bus_probe(uint8_t addr_7bit, uint32_t timeout_ms);

/**
 * @brief Attach a 7-bit I2C device to the initialized master bus.
 *
 * @param[in]  addr_7bit     7-bit I2C device address.
 * @param[in]  scl_speed_hz  Clock speed for this device in Hz (e.g., 100000).
 * @param[out] out_dev       Returned device handle.
 * @return ESP_OK on success.
 */
esp_err_t hal_i2c_add_device(uint8_t addr_7bit, uint32_t scl_speed_hz, hal_i2c_dev_handle_t *out_dev);

/**
 * @brief Detach and free a previously added I2C device handle.
 *
 * @param[in] dev  Device handle returned by hal_i2c_add_device().
 * @return ESP_OK on success.
 */
esp_err_t hal_i2c_remove_device(hal_i2c_dev_handle_t dev);

/**
 * @brief Transmit raw bytes to an I2C slave device.
 */
esp_err_t hal_i2c_write(hal_i2c_dev_handle_t dev, const uint8_t *tx_buf, size_t tx_len, uint32_t timeout_ms);

/**
 * @brief Receive raw bytes from an I2C slave device.
 */
esp_err_t hal_i2c_read(hal_i2c_dev_handle_t dev, uint8_t *rx_buf, size_t rx_len, uint32_t timeout_ms);

/**
 * @brief Perform a combined write-then-read (repeated START) transaction.
 */
esp_err_t hal_i2c_write_read(hal_i2c_dev_handle_t dev,
                             const uint8_t *tx_buf, size_t tx_len,
                             uint8_t *rx_buf, size_t rx_len,
                             uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* HAL_I2C_H */
