#ifndef DISPLAY_DRIVERS_PRIV_H
#define DISPLAY_DRIVERS_PRIV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "display_rlcd.h"
#include "esp_err.h"

/* ST7305 SPI driver (st7305_driver.c) */
esp_err_t st7305_driver_init(void);
esp_err_t st7305_driver_reinit(void);
esp_err_t st7305_driver_flush(const uint8_t *fb, size_t len);
esp_err_t st7305_driver_set_power_mode(display_power_mode_t mode);
esp_err_t st7305_driver_sleep(void);
esp_err_t st7305_driver_wake(void);

/* FT3269 I2C touch driver (ft3269_driver.c) */
esp_err_t ft3269_driver_init(uint8_t *out_chip_id);
esp_err_t ft3269_driver_probe(uint8_t *out_chip_id);
esp_err_t ft3269_driver_read_point(bool *out_pressed, uint16_t *out_raw_x, uint16_t *out_raw_y);
bool ft3269_driver_can_skip_poll(void);

#endif /* DISPLAY_DRIVERS_PRIV_H */
