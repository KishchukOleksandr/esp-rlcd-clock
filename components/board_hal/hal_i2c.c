#include "hal_i2c.h"

#include <stdlib.h>
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "hal_i2c";

struct hal_i2c_dev_ctx {
    i2c_master_dev_handle_t dev_handle;
};

static i2c_master_bus_handle_t s_bus_handle = NULL;

esp_err_t hal_i2c_bus_init(const hal_i2c_bus_config_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_bus_handle != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = (i2c_port_num_t)cfg->port_num,
        .sda_io_num = (gpio_num_t)cfg->sda_gpio,
        .scl_io_num = (gpio_num_t)cfg->scl_gpio,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = cfg->enable_pullup ? 1U : 0U,
            .allow_pd = 0U,
        },
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus(port=%d, sda=%d, scl=%d) failed: %s",
                 cfg->port_num, cfg->sda_gpio, cfg->scl_gpio, esp_err_to_name(err));
        s_bus_handle = NULL;
        return err;
    }

    ESP_LOGI(TAG, "I2C master bus initialized: port=%d, SDA=GPIO%d, SCL=GPIO%d, pullup=%d",
             cfg->port_num, cfg->sda_gpio, cfg->scl_gpio, (int)cfg->enable_pullup);
    return ESP_OK;
}

esp_err_t hal_i2c_bus_probe(uint8_t addr_7bit, uint32_t timeout_ms)
{
    if (s_bus_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    return i2c_master_probe(s_bus_handle, addr_7bit, (int)timeout_ms);
}

esp_err_t hal_i2c_add_device(uint8_t addr_7bit, uint32_t scl_speed_hz, hal_i2c_dev_handle_t *out_dev)
{
    if (s_bus_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (out_dev == NULL || scl_speed_hz == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    struct hal_i2c_dev_ctx *ctx = calloc(1U, sizeof(*ctx));
    if (ctx == NULL) {
        return ESP_ERR_NO_MEM;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr_7bit,
        .scl_speed_hz = scl_speed_hz,
        .scl_wait_us = 0,
        .flags = {
            .disable_ack_check = 0U,
        },
    };

    esp_err_t err = i2c_master_bus_add_device(s_bus_handle, &dev_cfg, &ctx->dev_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_master_bus_add_device(0x%02X) failed: %s", addr_7bit, esp_err_to_name(err));
        free(ctx);
        return err;
    }

    *out_dev = ctx;
    return ESP_OK;
}

esp_err_t hal_i2c_remove_device(hal_i2c_dev_handle_t dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = i2c_master_bus_rm_device(dev->dev_handle);
    free(dev);
    return err;
}

esp_err_t hal_i2c_write(hal_i2c_dev_handle_t dev, const uint8_t *tx_buf, size_t tx_len, uint32_t timeout_ms)
{
    if (dev == NULL || tx_buf == NULL || tx_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    return i2c_master_transmit(dev->dev_handle, tx_buf, tx_len, (int)timeout_ms);
}

esp_err_t hal_i2c_read(hal_i2c_dev_handle_t dev, uint8_t *rx_buf, size_t rx_len, uint32_t timeout_ms)
{
    if (dev == NULL || rx_buf == NULL || rx_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    return i2c_master_receive(dev->dev_handle, rx_buf, rx_len, (int)timeout_ms);
}

esp_err_t hal_i2c_write_read(hal_i2c_dev_handle_t dev,
                             const uint8_t *tx_buf, size_t tx_len,
                             uint8_t *rx_buf, size_t rx_len,
                             uint32_t timeout_ms)
{
    if (dev == NULL || tx_buf == NULL || tx_len == 0U || rx_buf == NULL || rx_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    return i2c_master_transmit_receive(dev->dev_handle, tx_buf, tx_len, rx_buf, rx_len, (int)timeout_ms);
}
