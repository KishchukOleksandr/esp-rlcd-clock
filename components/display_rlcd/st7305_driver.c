#include "display_drivers_priv.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_spi.h"
#include "sdkconfig.h"

static const char *TAG = "st7305";

/* Osptek YDP420HT004-V3 4.2" landscape 400x300 window & register constants */
#define ST7305_COL_START    0x12U
#define ST7305_COL_END      0x2AU
#define ST7305_ROW_START    0x00U
#define ST7305_ROW_END      0xC7U
#define ST7305_B0_PARAM     0x64U
#define ST7305_MADCTL       0x48U

static hal_spi_lcd_handle_t s_lcd = NULL;
static display_power_mode_t s_pwr_mode = DISPLAY_POWER_HPM;

static esp_err_t send_cmd_params(uint8_t cmd, const uint8_t *params, size_t len)
{
    esp_err_t err = hal_spi_lcd_write_cmd(s_lcd, cmd);
    if (err != ESP_OK) {
        return err;
    }
    if (params != NULL && len > 0U) {
        err = hal_spi_lcd_write_data(s_lcd, params, len);
    }
    return err;
}

static esp_err_t send_cmd_1(uint8_t cmd, uint8_t p0)
{
    return send_cmd_params(cmd, &p0, 1U);
}

static esp_err_t panel_hw_reset(void)
{
    esp_err_t err = hal_spi_lcd_set_rst(s_lcd, 1);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    err = hal_spi_lcd_set_rst(s_lcd, 0);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    err = hal_spi_lcd_set_rst(s_lcd, 1);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    return ESP_OK;
}

static esp_err_t panel_set_window(void)
{
    const uint8_t col[2] = { ST7305_COL_START, ST7305_COL_END };
    const uint8_t row[2] = { ST7305_ROW_START, ST7305_ROW_END };
    esp_err_t err = send_cmd_params(0x2AU, col, sizeof(col));
    if (err != ESP_OK) {
        return err;
    }
    err = send_cmd_params(0x2BU, row, sizeof(row));
    if (err != ESP_OK) {
        return err;
    }
    return hal_spi_lcd_write_cmd(s_lcd, 0x2CU);
}

static esp_err_t panel_init_sequence(void)
{
    static const uint8_t p_d6[] = { 0x13U, 0x02U };
    static const uint8_t p_c0[] = { 0x12U, 0x0AU };
    static const uint8_t p_c1[] = { 115U, 0x3EU, 0x3CU, 0x3CU };
    static const uint8_t p_c2[] = { 0x00U, 0x21U, 0x23U, 0x23U };
    static const uint8_t p_c4[] = { 50U, 0x5CU, 0x5AU, 0x5AU };
    static const uint8_t p_c5[] = { 50U, 0x35U, 0x37U, 0x37U };
    static const uint8_t p_d8[] = { 0x80U, 0xE9U };
    static const uint8_t p_b3[] = { 0xE5U, 0xF6U, 0x17U, 0x77U, 0x77U, 0x77U, 0x77U, 0x77U, 0x77U, 0x71U };
    static const uint8_t p_b4[] = { 0x05U, 0x46U, 0x77U, 0x77U, 0x77U, 0x77U, 0x76U, 0x45U };
    static const uint8_t p_62[] = { 0x32U, 0x03U, 0x1FU };
    static const uint8_t p_col[] = { ST7305_COL_START, ST7305_COL_END };
    static const uint8_t p_row[] = { ST7305_ROW_START, ST7305_ROW_END };

    esp_err_t err = panel_hw_reset();
    if (err != ESP_OK) return err;

    if ((err = send_cmd_params(0xD6U, p_d6, sizeof(p_d6))) != ESP_OK) return err;
    if ((err = send_cmd_1(0xD1U, 0x01U)) != ESP_OK) return err;

    if ((err = send_cmd_params(0xC0U, p_c0, sizeof(p_c0))) != ESP_OK) return err;
    if ((err = send_cmd_params(0xC1U, p_c1, sizeof(p_c1))) != ESP_OK) return err;
    if ((err = send_cmd_params(0xC2U, p_c2, sizeof(p_c2))) != ESP_OK) return err;
    if ((err = send_cmd_params(0xC4U, p_c4, sizeof(p_c4))) != ESP_OK) return err;
    if ((err = send_cmd_params(0xC5U, p_c5, sizeof(p_c5))) != ESP_OK) return err;

    if ((err = send_cmd_params(0xD8U, p_d8, sizeof(p_d8))) != ESP_OK) return err;
    if ((err = send_cmd_1(0xB2U, 0x12U)) != ESP_OK) return err; /* HPM=16Hz, LPM=1Hz */
    if ((err = send_cmd_params(0xB3U, p_b3, sizeof(p_b3))) != ESP_OK) return err;
    if ((err = send_cmd_params(0xB4U, p_b4, sizeof(p_b4))) != ESP_OK) return err;
    if ((err = send_cmd_params(0x62U, p_62, sizeof(p_62))) != ESP_OK) return err;

    if ((err = send_cmd_1(0xB7U, 0x13U)) != ESP_OK) return err;
    if ((err = send_cmd_1(0xB0U, ST7305_B0_PARAM)) != ESP_OK) return err;

    /* Sleep Out */
    if ((err = hal_spi_lcd_write_cmd(s_lcd, 0x11U)) != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(120));

    if ((err = send_cmd_1(0xC9U, 0x00U)) != ESP_OK) return err;
    if ((err = send_cmd_1(0x36U, ST7305_MADCTL)) != ESP_OK) return err;
    if ((err = send_cmd_1(0x3AU, 0x11U)) != ESP_OK) return err;
    if ((err = send_cmd_1(0xB9U, 0x20U)) != ESP_OK) return err;
    if ((err = send_cmd_1(0xB8U, 0x29U)) != ESP_OK) return err;

    if ((err = send_cmd_params(0x2AU, p_col, sizeof(p_col))) != ESP_OK) return err;
    if ((err = send_cmd_params(0x2BU, p_row, sizeof(p_row))) != ESP_OK) return err;

    if ((err = send_cmd_1(0x35U, 0x00U)) != ESP_OK) return err;
    if ((err = send_cmd_1(0xD0U, 0xFFU)) != ESP_OK) return err;

    /* Start in High Power Mode (0x38) for crisp initial clear & first frame */
    if ((err = hal_spi_lcd_write_cmd(s_lcd, 0x38U)) != ESP_OK) return err;
    if ((err = hal_spi_lcd_write_cmd(s_lcd, 0x20U)) != ESP_OK) return err; /* Inversion OFF */
    if ((err = send_cmd_1(0xBBU, 0x4FU)) != ESP_OK) return err;

    s_pwr_mode = DISPLAY_POWER_HPM;
    return ESP_OK;
}

esp_err_t st7305_driver_init(void)
{
    if (s_lcd == NULL) {
        hal_spi_lcd_config_t cfg = {
            .host_id = CONFIG_DISPLAY_SPI_HOST,
            .sclk_gpio = CONFIG_DISPLAY_SPI_SCLK_GPIO,
            .mosi_gpio = CONFIG_DISPLAY_SPI_MOSI_GPIO,
            .cs_gpio = CONFIG_DISPLAY_SPI_CS_GPIO,
            .dc_gpio = CONFIG_DISPLAY_LCD_DC_GPIO,
            .rst_gpio = CONFIG_DISPLAY_LCD_RST_GPIO,
            .clock_hz = CONFIG_DISPLAY_SPI_CLOCK_HZ,
            .max_chunk_sz = HAL_SPI_LCD_DEFAULT_CHUNK_SZ,
        };
        esp_err_t err = hal_spi_lcd_init(&cfg, &s_lcd);
        if (err != ESP_OK) {
            return err;
        }
    }

    esp_err_t err = panel_init_sequence();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ST7305 init sequence failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Clear panel RAM to clean WHITE before enabling display output (0x29) to avoid power-on noise (FR-002) */
    static const uint8_t white_chunk[500] = {0};
    err = panel_set_window();
    if (err == ESP_OK) {
        for (size_t sent = 0U; sent < DISPLAY_FB_SIZE; sent += sizeof(white_chunk)) {
            err = hal_spi_lcd_write_data(s_lcd, white_chunk, sizeof(white_chunk));
            if (err != ESP_OK) {
                break;
            }
        }
    }
    if (err != ESP_OK) {
        return err;
    }

    err = hal_spi_lcd_write_cmd(s_lcd, 0x29U); /* Display ON */
    if (err != ESP_OK) {
        return err;
    }

    ESP_LOGI(TAG, "ST7305 initialized: %ux%u landscape, buf=%u B, SPI=%d Hz",
             DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_FB_SIZE, CONFIG_DISPLAY_SPI_CLOCK_HZ);
    return ESP_OK;
}

esp_err_t st7305_driver_reinit(void)
{
    return st7305_driver_init();
}

esp_err_t st7305_driver_flush(const uint8_t *fb, size_t len)
{
    if (s_lcd == NULL || fb == NULL || len != DISPLAY_FB_SIZE) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = panel_set_window();
    if (err != ESP_OK) {
        return err;
    }
    return hal_spi_lcd_write_data(s_lcd, fb, len);
}

esp_err_t st7305_driver_set_power_mode(display_power_mode_t mode)
{
    if (s_lcd == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (mode == s_pwr_mode) {
        return ESP_OK;
    }
    if (mode == DISPLAY_POWER_SLEEP) {
        return st7305_driver_sleep();
    }

    uint8_t cmd = (mode == DISPLAY_POWER_HPM) ? 0x38U : 0x39U;
    esp_err_t err = hal_spi_lcd_write_cmd(s_lcd, cmd);
    if (err == ESP_OK) {
        s_pwr_mode = mode;
    }
    return err;
}

esp_err_t st7305_driver_sleep(void)
{
    if (s_lcd == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = hal_spi_lcd_write_cmd(s_lcd, 0x28U); /* Display OFF */
    if (err != ESP_OK) {
        return err;
    }
    err = hal_spi_lcd_write_cmd(s_lcd, 0x10U); /* Sleep In */
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(120));
    s_pwr_mode = DISPLAY_POWER_SLEEP;
    return ESP_OK;
}

esp_err_t st7305_driver_wake(void)
{
    if (s_lcd == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = hal_spi_lcd_write_cmd(s_lcd, 0x11U); /* Sleep Out */
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(120));
    err = hal_spi_lcd_write_cmd(s_lcd, 0x38U); /* HPM for immediate redraw */
    if (err != ESP_OK) {
        return err;
    }
    err = hal_spi_lcd_write_cmd(s_lcd, 0x20U); /* Inversion OFF */
    if (err != ESP_OK) {
        return err;
    }
    err = hal_spi_lcd_write_cmd(s_lcd, 0x29U); /* Display ON */
    if (err == ESP_OK) {
        s_pwr_mode = DISPLAY_POWER_HPM;
    }
    return err;
}
