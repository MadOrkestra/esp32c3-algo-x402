#include "sensor.h"

#include "config.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2cdev.h"
#include "si7021.h"

#ifndef I2C_FREQ_HZ
#define I2C_FREQ_HZ 100000
#endif

static const char *TAG = "htu21";

static i2c_dev_t s_dev;
static bool s_ready;

esp_err_t sensor_init(void)
{
    s_ready = false;

    ESP_RETURN_ON_ERROR(i2cdev_init(), TAG, "i2cdev");
    ESP_RETURN_ON_ERROR(
        si7021_init_desc(&s_dev, I2C_PORT, I2C_SDA_GPIO, I2C_SCL_GPIO),
        TAG,
        "init");

    s_dev.cfg.sda_pullup_en = GPIO_PULLUP_ENABLE;
    s_dev.cfg.scl_pullup_en = GPIO_PULLUP_ENABLE;
    s_dev.cfg.master.clk_speed = I2C_FREQ_HZ;

    ESP_RETURN_ON_ERROR(si7021_reset(&s_dev), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(1000));

    sensor_reading_t sample = {0};
    ESP_RETURN_ON_ERROR(sensor_read(&sample), TAG, "sample");

    s_ready = true;
    ESP_LOGI(TAG, "ready on I2C port %d SDA=%d SCL=%d", I2C_PORT, I2C_SDA_GPIO, I2C_SCL_GPIO);
    ESP_LOGI(TAG, "sample: %.1f C %.1f %%", sample.temperature_c, sample.humidity_pct);
    return ESP_OK;
}

esp_err_t sensor_read(sensor_reading_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(si7021_measure_temperature(&s_dev, &out->temperature_c), TAG, "temp");
    ESP_RETURN_ON_ERROR(si7021_measure_humidity(&s_dev, &out->humidity_pct), TAG, "humidity");
    return ESP_OK;
}

bool sensor_is_available(void)
{
    return s_ready;
}
