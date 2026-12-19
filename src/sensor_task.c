#include "sensor_task.h"

#include "sensors.h"
#include "monitoring.h"
#include "discord_mgr.h"
#include "telegram_mgr.h"
#include "email_mgr.h"
#include "whatsapp_mgr.h"
#include "../config.h"

#include "esp_log.h"
#include "esp_err.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sensor_task";

void sensor_monitor_task(void *pvParameters)
{
    (void)pvParameters;

    ESP_LOGI(TAG, "Sensor monitoring task started on Core 1.");

    ESP_LOGI(TAG, "DHT11: GPIO13");
    ESP_LOGI(TAG, "Potentiometer: GPIO34");
    ESP_LOGI(TAG, "Moisture input: potentiometer on GPIO34");

    vTaskDelay(pdMS_TO_TICKS(2000));
    TickType_t last_log = xTaskGetTickCount();
    TickType_t next_sample = last_log;

    while (1)
    {
        sensor_reading_t reading;

        esp_err_t err = sensors_read(&reading);

        if (err == ESP_OK)
        {
            if (reading.soil_valid) {
                ESP_LOGI(TAG, "ADC: %d | Soil moisture: %.1f%%", reading.raw_adc, reading.moisture_pct);
            }
            if (reading.valid && xTaskGetTickCount() - last_log >= pdMS_TO_TICKS(2000))
            {
                last_log = xTaskGetTickCount();
                ESP_LOGI(
                    TAG,
                    "DHT11: %.1f C | RH: %.1f %% | Pot ADC: %d | Soil moisture: %.1f%%",
                    reading.temp_c,
                    reading.rh_pct,
                    reading.raw_adc,
                    reading.moisture_pct
                );
            }
            else if (!reading.valid)
            {
                ESP_LOGW(
                    TAG,
                    "Reading INVALID (DHT11=%d | Potentiometer=%d)",
                    reading.dht_valid,
                    reading.soil_valid
                );
            }

            plant_event_t event;

            if (monitor_evaluate(&reading, &event))
            {
                char moisture[16];
                ESP_LOGI(
                    TAG,
                    "PLANT EVENT: Type=%d | Moisture=%s",
                    event.type,
                    sensors_moisture_text(&reading, moisture)
                );

                #if CONFIG_DISCORD_ENABLED
                if (!discord_mgr_send_event(&event, &reading))
                {
                    ESP_LOGW(TAG, "Discord event could not be queued.");
                }
                #endif

                #if CONFIG_TELEGRAM_ENABLED
                if (!telegram_mgr_send_event(&event, &reading)) {
                    ESP_LOGW(TAG, "Telegram event could not be queued.");
                }
                #endif

                #if CONFIG_GMAIL_ENABLED
                if (!email_mgr_send_event(&event, &reading))
                {
                    ESP_LOGW(TAG, "Gmail event could not be queued.");
                }
                #endif

                #if CONFIG_WHATSAPP_ENABLED
                if (!whatsapp_mgr_send_event(&event, &reading)) {
                    ESP_LOGW(TAG, "WhatsApp event could not be queued.");
                }
                #endif

            }
        }
        else
        {
            ESP_LOGE(
                TAG,
                "Sensor reading failed: %s",
                esp_err_to_name(err)
            );
        }

        vTaskDelayUntil(&next_sample, pdMS_TO_TICKS(5000));
    }
}
