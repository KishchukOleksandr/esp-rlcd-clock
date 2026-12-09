#ifndef HAL_SPI_H
#define HAL_SPI_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Default maximum SPI DMA chunk size for ST7305 frame flush.
 */
#define HAL_SPI_LCD_DEFAULT_CHUNK_SZ    4096U

/**
 * @brief SPI LCD bus & control pin configuration.
 */
typedef struct {
    int host_id;          /**< SPI host ID (e.g., SPI2_HOST = 1) */
    int sclk_gpio;        /**< GPIO pin for SPI SCLK */
    int mosi_gpio;        /**< GPIO pin for SPI MOSI */
    int cs_gpio;          /**< GPIO pin for SPI CS (-1 if tied low externally) */
    int dc_gpio;          /**< GPIO pin for LCD Data/Command (RS) */
    int rst_gpio;         /**< GPIO pin for LCD Reset (-1 if not wired) */
    int clock_hz;         /**< SPI clock frequency in Hz (e.g., 20000000) */
    size_t max_chunk_sz;  /**< Max bytes per SPI transaction (0 => default 4096) */
} hal_spi_lcd_config_t;

/**
 * @brief Opaque handle for an SPI LCD device.
 */
typedef struct hal_spi_lcd_ctx *hal_spi_lcd_handle_t;

/**
 * @brief Initialize SPI master bus (idempotent on host), LCD device, and DC/RST GPIOs.
 */
esp_err_t hal_spi_lcd_init(const hal_spi_lcd_config_t *cfg, hal_spi_lcd_handle_t *out_dev);

/**
 * @brief Remove SPI LCD device handle and free HAL context.
 */
esp_err_t hal_spi_lcd_deinit(hal_spi_lcd_handle_t dev);

/**
 * @brief Drive the LCD hardware Reset line (no-op if rst_gpio < 0).
 */
esp_err_t hal_spi_lcd_set_rst(hal_spi_lcd_handle_t dev, int level);

/**
 * @brief Transmit a single 8-bit command byte (DC = 0).
 */
esp_err_t hal_spi_lcd_write_cmd(hal_spi_lcd_handle_t dev, uint8_t cmd);

/**
 * @brief Transmit raw data bytes (DC = 1), automatically chunked to max_chunk_sz.
 */
esp_err_t hal_spi_lcd_write_data(hal_spi_lcd_handle_t dev, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* HAL_SPI_H */
