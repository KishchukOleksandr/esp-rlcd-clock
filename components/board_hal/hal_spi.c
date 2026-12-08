#include "hal_spi.h"

#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"

static const char *TAG = "hal_spi";

struct hal_spi_lcd_ctx {
    spi_device_handle_t spi_dev;
    int dc_gpio;
    int rst_gpio;
    size_t max_chunk_sz;
};

esp_err_t hal_spi_lcd_init(const hal_spi_lcd_config_t *cfg, hal_spi_lcd_handle_t *out_dev)
{
    if (cfg == NULL || out_dev == NULL || cfg->sclk_gpio < 0 || cfg->mosi_gpio < 0 ||
        cfg->dc_gpio < 0 || cfg->clock_hz <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    size_t chunk_sz = (cfg->max_chunk_sz > 0U) ? cfg->max_chunk_sz : HAL_SPI_LCD_DEFAULT_CHUNK_SZ;

    /* Configure DC and optional RST output pins */
    uint64_t pin_mask = (1ULL << (uint32_t)cfg->dc_gpio);
    if (cfg->rst_gpio >= 0) {
        pin_mask |= (1ULL << (uint32_t)cfg->rst_gpio);
    }

    gpio_config_t io_cfg = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "LCD control GPIO config failed: %s", esp_err_to_name(err));
        return err;
    }

    (void)gpio_set_level((gpio_num_t)cfg->dc_gpio, 0);
    if (cfg->rst_gpio >= 0) {
        (void)gpio_set_level((gpio_num_t)cfg->rst_gpio, 1);
    }

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = cfg->mosi_gpio,
        .miso_io_num = -1,
        .sclk_io_num = cfg->sclk_gpio,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = (int)(chunk_sz + 16U),
    };

    err = spi_bus_initialize((spi_host_device_t)cfg->host_id, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "spi_bus_initialize(host=%d) failed: %s", cfg->host_id, esp_err_to_name(err));
        return err;
    }

    struct hal_spi_lcd_ctx *ctx = calloc(1U, sizeof(*ctx));
    if (ctx == NULL) {
        return ESP_ERR_NO_MEM;
    }

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = cfg->clock_hz,
        .mode = 0,
        .spics_io_num = cfg->cs_gpio,
        .queue_size = 4,
        .flags = SPI_DEVICE_NO_DUMMY,
    };

    err = spi_bus_add_device((spi_host_device_t)cfg->host_id, &dev_cfg, &ctx->spi_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device(host=%d) failed: %s", cfg->host_id, esp_err_to_name(err));
        free(ctx);
        return err;
    }

    ctx->dc_gpio = cfg->dc_gpio;
    ctx->rst_gpio = cfg->rst_gpio;
    ctx->max_chunk_sz = chunk_sz;
    *out_dev = ctx;

    ESP_LOGI(TAG, "SPI LCD initialized: host=%d, SCLK=GPIO%d, MOSI=GPIO%d, CS=GPIO%d, DC=GPIO%d, RST=GPIO%d, clk=%d Hz",
             cfg->host_id, cfg->sclk_gpio, cfg->mosi_gpio, cfg->cs_gpio,
             cfg->dc_gpio, cfg->rst_gpio, cfg->clock_hz);
    return ESP_OK;
}

esp_err_t hal_spi_lcd_deinit(hal_spi_lcd_handle_t dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = ESP_OK;
    if (dev->spi_dev != NULL) {
        err = spi_bus_remove_device(dev->spi_dev);
    }
    free(dev);
    return err;
}

esp_err_t hal_spi_lcd_set_rst(hal_spi_lcd_handle_t dev, int level)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->rst_gpio < 0) {
        return ESP_OK;
    }
    return gpio_set_level((gpio_num_t)dev->rst_gpio, level ? 1 : 0);
}

esp_err_t hal_spi_lcd_write_cmd(hal_spi_lcd_handle_t dev, uint8_t cmd)
{
    if (dev == NULL || dev->spi_dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = gpio_set_level((gpio_num_t)dev->dc_gpio, 0);
    if (err != ESP_OK) {
        return err;
    }

    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = 8U;
    t.tx_buffer = &cmd;
    return spi_device_polling_transmit(dev->spi_dev, &t);
}

esp_err_t hal_spi_lcd_write_data(hal_spi_lcd_handle_t dev, const uint8_t *data, size_t len)
{
    if (dev == NULL || dev->spi_dev == NULL || data == NULL || len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = gpio_set_level((gpio_num_t)dev->dc_gpio, 1);
    if (err != ESP_OK) {
        return err;
    }

    size_t sent = 0U;
    while (sent < len) {
        size_t chunk = len - sent;
        if (chunk > dev->max_chunk_sz) {
            chunk = dev->max_chunk_sz;
        }
        spi_transaction_t t;
        memset(&t, 0, sizeof(t));
        t.length = chunk * 8U;
        t.tx_buffer = data + sent;

        err = spi_device_polling_transmit(dev->spi_dev, &t);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "SPI data transmit failed at %u/%u bytes: %s",
                     (unsigned)sent, (unsigned)len, esp_err_to_name(err));
            return err;
        }
        sent += chunk;
    }

    return ESP_OK;
}
