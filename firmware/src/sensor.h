#pragma once

#include "esp_err.h"
#include <stdbool.h>

typedef struct {
    float temperature_c;
    float humidity_pct;
} sensor_reading_t;

esp_err_t sensor_init(void);
esp_err_t sensor_read(sensor_reading_t *out);
bool sensor_is_available(void);
