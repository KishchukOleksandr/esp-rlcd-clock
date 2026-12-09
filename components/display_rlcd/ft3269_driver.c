#include "display_drivers_priv.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_i2c.h"
#include "sdkconfig.h"

static const char *TAG = "ft3269";

#define FT3269_REG_TOUCH_POINTS     0x02U
#define FT3269_REG_TOUCH1_XH        0x03U
#define FT3269_REG_CHIP_ID          0xA3U
#define FT3269_REG_POWER_MODE       0xA5U
#define FT3269_POWER_ACTIVE         0x00U
#define FT3269_I2C_TIMEOUT_MS       100U
#define FT3269_I2C_FREQ_HZ          100000U

static hal_i2c_dev_handle_t s_i2c_dev = NULL;
static bool s_gpio_configured = false;

static void configure_touch_gpios(void)
{
    if (s_gpio_configured) {
        return;
    }

#if CONFIG_DISPLAY_TOUCH_RST_GPIO >= 0
    {
        gpio_config_t rst_cfg = {
            .pin_bit_mask = 1ULL << (uint32_t)CONFIG_DISPLAY_TOUCH_RST_GPIO,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        (void)gpio_config(&rst_cfg);
        (void)gpio_set_level((gpio_num_t)CONFIG_DISPLAY_TOUCH_RST_GPIO, 1);
    }
#endif

#if CONFIG_DISPLAY_TOUCH_INT_GPIO >= 0
    {
        gpio_config_t int_cfg = {
            .pin_bit_mask = 1ULL << (uint32_t)CONFIG_DISPLAY_TOUCH_INT_GPIO,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        (void)gpio_config(&int_cfg);
    }
#endif

    s_gpio_configured = true;
}

static void pulse_touch_reset(void)
{
#if CONFIG_DISPLAY_TOUCH_RST_GPIO >= 0
    (void)gpio_set_level((gpio_num_t)CONFIG_DISPLAY_TOUCH_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    (void)gpio_set_level((gpio_num_t)CONFIG_DISPLAY_TOUCH_RST_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    (void)gpio_set_level((gpio_num_t)CONFIG_DISPLAY_TOUCH_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(300));
#endif
}

static esp_err_t ensure_i2c_attached(void)
{
    /* Shared idempotent I2C_NUM_0 bus with HDC1080 (0x40) — FT3269 is at 0x38 */
    hal_i2c_bus_config_t bus_cfg = {
        .port_num = CONFIG_HDC1080_I2C_PORT,
        .sda_gpio = CONFIG_HDC1080_I2C_SDA_GPIO,
        .scl_gpio = CONFIG_HDC1080_I2C_SCL_GPIO,
        .enable_pullup = true,
    };
    esp_err_t err = hal_i2c_bus_init(&bus_cfg);
    if (err != ESP_OK) {
        return err;
    }

    if (s_i2c_dev == NULL) {
        err = hal_i2c_add_device(FT3269_I2C_ADDR, FT3269_I2C_FREQ_HZ, &s_i2c_dev);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t ft3269_driver_probe(uint8_t *out_chip_id)
{
    if (out_chip_id == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = ensure_i2c_attached();
    if (err != ESP_OK) {
        return err;
    }

    err = hal_i2c_bus_probe(FT3269_I2C_ADDR, FT3269_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t reg = FT3269_REG_CHIP_ID;
    uint8_t chip_id = 0U;
    err = hal_i2c_write_read(s_i2c_dev, &reg, 1U, &chip_id, 1U, FT3269_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    if (!ft3269_core_validate_chip_id(chip_id)) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    uint8_t pwr[2] = { FT3269_REG_POWER_MODE, FT3269_POWER_ACTIVE };
    (void)hal_i2c_write(s_i2c_dev, pwr, sizeof(pwr), FT3269_I2C_TIMEOUT_MS);

    *out_chip_id = chip_id;
    return ESP_OK;
}

esp_err_t ft3269_driver_init(uint8_t *out_chip_id)
{
    configure_touch_gpios();
    pulse_touch_reset();

    uint8_t chip_id = 0U;
    esp_err_t err = ft3269_driver_probe(&chip_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "FT3269 not found at 0x%02X (%s)", FT3269_I2C_ADDR, esp_err_to_name(err));
        return err;
    }

    if (out_chip_id != NULL) {
        *out_chip_id = chip_id;
    }
    ESP_LOGI(TAG, "FT3269 touch initialized at 0x%02X (chip_id=0x%02X, rst=%d, int=%d)",
             FT3269_I2C_ADDR, chip_id, CONFIG_DISPLAY_TOUCH_RST_GPIO, CONFIG_DISPLAY_TOUCH_INT_GPIO);
    return ESP_OK;
}

bool ft3269_driver_can_skip_poll(void)
{
#if CONFIG_DISPLAY_TOUCH_INT_GPIO >= 0
    /* Active-LOW INT line: HIGH means no touch interrupt pending */
    return gpio_get_level((gpio_num_t)CONFIG_DISPLAY_TOUCH_INT_GPIO) != 0;
#else
    return false;
#endif
}

esp_err_t ft3269_driver_read_point(bool *out_pressed, uint16_t *out_raw_x, uint16_t *out_raw_y)
{
    if (out_pressed == NULL || out_raw_x == NULL || out_raw_y == NULL || s_i2c_dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t reg_cnt = FT3269_REG_TOUCH_POINTS;
    uint8_t raw_cnt = 0U;
    esp_err_t err = hal_i2c_write_read(s_i2c_dev, &reg_cnt, 1U, &raw_cnt, 1U, FT3269_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t count = raw_cnt & 0x0FU;
    if (count == 0U) {
        *out_pressed = false;
        return ESP_OK;
    }
    if (count > 5U) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    uint8_t reg_pt = FT3269_REG_TOUCH1_XH;
    uint8_t rec[6] = {0};
    err = hal_i2c_write_read(s_i2c_dev, &reg_pt, 1U, rec, sizeof(rec), FT3269_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    *out_raw_x = (uint16_t)(((uint16_t)(rec[0] & 0x0FU) << 8U) | rec[1]);
    *out_raw_y = (uint16_t)(((uint16_t)(rec[2] & 0x0FU) << 8U) | rec[3]);
    *out_pressed = true;
    return ESP_OK;
}
