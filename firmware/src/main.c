#include "config.h"
#include "esp_log.h"
#include "http_server.h"
#include "sensor.h"
#include "wifi.h"
#include "x402.h"

void app_main(void)
{
    if (sensor_init() != ESP_OK) {
        ESP_LOGW("main", "sensor init failed — /sensor returns 503");
    }

    ESP_ERROR_CHECK(wifi_init_sta());
    ESP_ERROR_CHECK(x402_init(wifi_get_resource_url()));
    ESP_ERROR_CHECK(http_server_start());

    ESP_LOGI("main", "ready at %s", wifi_get_resource_url());
}
