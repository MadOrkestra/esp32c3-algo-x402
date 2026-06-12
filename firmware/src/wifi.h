#pragma once

#include "esp_err.h"

/** Connect to WiFi STA and start mDNS. Blocks until connected or timeout. */
esp_err_t wifi_init_sta(void);

/** Full resource URL for x402 PaymentRequired, e.g. http://esp32-x402.local/sensor */
const char *wifi_get_resource_url(void);
