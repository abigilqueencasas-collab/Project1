#include "telegram_mgr.h"
#include "../../config.h"
#include "notification_sync.h"
#include "../wifi_mgr/include/wifi_mgr.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "telegram_mgr";
typedef struct { plant_event_t event; sensor_reading_t reading; } message_t;
typedef struct { char body[128]; size_t used; } telegram_response_t;
static QueueHandle_t queue;

static esp_err_t telegram_http_event(esp_http_client_event_t *event)
{
    if (event != NULL && event->event_id == HTTP_EVENT_ON_DATA &&
        event->data != NULL && event->user_data != NULL && event->data_len > 0) {
        telegram_response_t *response = event->user_data;
        size_t remaining = sizeof(response->body) - response->used - 1;
        size_t copy = (size_t)event->data_len < remaining
                    ? (size_t)event->data_len : remaining;
        memcpy(response->body + response->used, event->data, copy);
        response->used += copy;
        response->body[response->used] = '\0';
    }
    return ESP_OK;
}

static bool telegram_send(const message_t *message)
{
    if (!notification_sync_acquire(pdMS_TO_TICKS(60000))) {
        ESP_LOGW(TAG, "Telegram connection lock timed out");
        return false;
    }

    char url[256], body[512], moisture[32];
    char temperature[24], humidity[24], timestamp[64] = "Time unavailable";
    struct tm local_time;
    time_t now = message->reading.timestamp;
    if (now > 1700000000 && localtime_r(&now, &local_time) != NULL) {
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S PHT", &local_time);
    }
    if (message->reading.dht_valid) {
        snprintf(temperature, sizeof(temperature), "%.1f C", message->reading.temp_c);
        snprintf(humidity, sizeof(humidity), "%.1f%%", message->reading.rh_pct);
    } else {
        snprintf(temperature, sizeof(temperature), "unavailable");
        snprintf(humidity, sizeof(humidity), "unavailable");
    }
    const char *moisture_value = sensors_moisture_text(&message->reading, moisture);
    if (message->reading.soil_valid) {
        snprintf(moisture, sizeof(moisture), "%.1f%%", message->reading.moisture_pct);
        moisture_value = moisture;
    }
    int u = snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/sendMessage", SECRET_TG_BOT_TOKEN);
    int n = snprintf(body, sizeof(body),
        "{\"chat_id\":\"%s\",\"text\":\"Plant monitor: %s\\n"
        "Temperature: %s\\nHumidity: %s\\nSoil moisture: %s\\n"
        "Device: ESP32 Plant Monitor\\nTime: %s\"}",
        SECRET_TG_CHAT_ID, message->event.message_reason,
        temperature,
        humidity,
        moisture_value,
        timestamp);
    bool sent = false;
    if (u > 0 && u < sizeof(url) && n > 0 && n < sizeof(body)) {
        telegram_response_t response = {0};
        esp_http_client_config_t config = {.url = url, .method = HTTP_METHOD_POST,
            .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 15000,
            .event_handler = telegram_http_event, .user_data = &response};
        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (client) {
            esp_http_client_set_header(client, "Content-Type", "application/json");
            esp_http_client_set_post_field(client, body, n);
            esp_err_t err = esp_http_client_perform(client);
            int status = esp_http_client_get_status_code(client);
            ESP_LOGI(TAG, "Telegram result: %s, HTTP %d", esp_err_to_name(err), status);
            sent = err == ESP_OK && status == 200 && strstr(response.body, "\"ok\":true") != NULL;
            if (!sent) {
                ESP_LOGW(TAG, "Telegram API response: %s", response.used ? response.body : "<empty>");
            }
            esp_http_client_cleanup(client);
        }
    }
    notification_sync_release();
    return sent;
}

static void telegram_task(void *arg)
{
    (void)arg;
    message_t message;
    while (xQueueReceive(queue, &message, portMAX_DELAY) == pdTRUE) {
        if (!wifi_mgr_is_connected()) {
            ESP_LOGW(TAG, "Wi-Fi is offline; holding Telegram notification until reconnect.");
            while (!wifi_mgr_is_connected()) vTaskDelay(pdMS_TO_TICKS(1000));
        }
        bool sent = false;
        for (int attempt = 0; attempt < 3 && !sent; ++attempt) {
            if (attempt > 0) vTaskDelay(pdMS_TO_TICKS(2000U << (attempt - 1)));
            sent = telegram_send(&message);
        }
        if (!sent) ESP_LOGE(TAG, "Telegram delivery failed after 3 attempts");
    }
    vTaskDelete(NULL);
}

esp_err_t telegram_mgr_init(void)
{
    if (queue) return ESP_OK;
    queue = xQueueCreate(5, sizeof(message_t));
    if (!queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(telegram_task, "telegram", 8192, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(queue);
        queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool telegram_mgr_send_event(const plant_event_t *event, const sensor_reading_t *reading)
{
    if (!queue || !event || !reading) return false;
    message_t message = {.event = *event, .reading = *reading};
    return xQueueSend(queue, &message, 0) == pdTRUE;
}
