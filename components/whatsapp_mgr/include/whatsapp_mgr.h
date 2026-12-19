#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "monitoring.h"
#include "sensors.h"

esp_err_t whatsapp_mgr_init(void);
bool whatsapp_mgr_send_event(const plant_event_t *event, const sensor_reading_t *reading);
