#include "whatsapp_mgr.h"
#include "../../config.h"
#include "notification_sync.h"
#include "../wifi_mgr/include/wifi_mgr.h"

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define WHATSAPP_QUEUE_LENGTH 5
#define WHATSAPP_TASK_STACK_SIZE 8192
#define WHATSAPP_TASK_PRIORITY 3
#define WHATSAPP_HTTP_TIMEOUT_MS 20000

static const char *TAG = "whatsapp_mgr";

typedef struct {
    plant_event_t event;
    sensor_reading_t reading;
} whatsapp_message_t;

typedef struct {
    char body[512];
    size_t used;
} whatsapp_response_t;

static QueueHandle_t whatsapp_queue;

#if CONFIG_WHATSAPP_ENABLED
static esp_err_t whatsapp_http_event(esp_http_client_event_t *event)
{
    if (event != NULL && event->event_id == HTTP_EVENT_ON_DATA &&
        event->data != NULL && event->user_data != NULL && event->data_len > 0) {
        whatsapp_response_t *response = event->user_data;
        size_t remaining = sizeof(response->body) - response->used - 1;
        size_t copy = (size_t)event->data_len < remaining
                    ? (size_t)event->data_len : remaining;
        memcpy(response->body + response->used, event->data, copy);
        response->used += copy;
        response->body[response->used] = '\0';
    }
    return ESP_OK;
}

/* Escape content for a JSON string, including quotes, backslashes and newlines. */
static bool json_escape(const char *input, char *output, size_t output_size)
{
    if (input == NULL || output == NULL || output_size == 0) return false;

    size_t used = 0;
    for (const unsigned char *p = (const unsigned char *)input; *p != '\0'; ++p) {
        const char *escaped = NULL;
        char unicode_escape[7];
        size_t length = 1;
        char value = (char)*p;

        switch (*p) {
            case '"': escaped = "\\\""; length = 2; break;
            case '\\': escaped = "\\\\"; length = 2; break;
            case '\n': escaped = "\\n"; length = 2; break;
            case '\r': escaped = "\\r"; length = 2; break;
            case '\t': escaped = "\\t"; length = 2; break;
            default:
                if (*p < 0x20) {
                    snprintf(unicode_escape, sizeof(unicode_escape), "\\u%04x", *p);
                    escaped = unicode_escape;
                    length = 6;
                }
                break;
        }

        if (used + length >= output_size) return false;
        if (escaped != NULL) {
            memcpy(output + used, escaped, length);
        } else {
            output[used] = value;
        }
        used += length;
    }

    output[used] = '\0';
    return true;
}

static bool build_message(const whatsapp_message_t *message, char *text, size_t size)
{
    char timestamp[40] = "Time unavailable";
    char temperature[24] = "unavailable";
    char humidity[24] = "unavailable";
    char moisture[24] = "unavailable";
    time_t now = message->reading.timestamp;
    struct tm local_time;

    if (now > 1700000000 && localtime_r(&now, &local_time) != NULL) {
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S PHT", &local_time);
    }
    if (message->reading.dht_valid) {
        snprintf(temperature, sizeof(temperature), "%.1f C", message->reading.temp_c);
        snprintf(humidity, sizeof(humidity), "%.1f%%", message->reading.rh_pct);
    }
    if (message->reading.soil_valid) {
        snprintf(moisture, sizeof(moisture), "%.1f%%", message->reading.moisture_pct);
    }

    int written = snprintf(text, size,
        "Plant monitor: %s\nTemperature: %s\nHumidity: %s\n"
        "Soil moisture: %s\nDevice: ESP32 Plant Monitor\nTime: %s",
        message->event.message_reason, temperature, humidity, moisture, timestamp);
    return written > 0 && (size_t)written < size;
}

static esp_err_t whatsapp_send(const whatsapp_message_t *message)
{
    char url[160];
    char auth[320];
    char text[320];
    char escaped_text[640];
    char body[900];

    int url_len = snprintf(url, sizeof(url),
        "https://graph.facebook.com/%s/%s/messages",
        CONFIG_WA_GRAPH_API_VERSION, SECRET_WA_PHONE_NUMBER_ID);
    int auth_len = snprintf(auth, sizeof(auth), "Bearer %s", SECRET_WA_ACCESS_TOKEN);
    if (url_len <= 0 || (size_t)url_len >= sizeof(url) ||
        auth_len <= 0 || (size_t)auth_len >= sizeof(auth) ||
        !build_message(message, text, sizeof(text)) ||
        !json_escape(text, escaped_text, sizeof(escaped_text))) {
        ESP_LOGE(TAG, "WhatsApp configuration or message is invalid.");
        return ESP_ERR_INVALID_ARG;
    }

    int body_len = snprintf(body, sizeof(body),
        "{\"messaging_product\":\"whatsapp\",\"recipient_type\":\"individual\","
        "\"to\":\"%s\",\"type\":\"text\",\"text\":{\"preview_url\":false,\"body\":\"%s\"}}",
        SECRET_WA_RECIPIENT_PHONE, escaped_text);
    if (body_len <= 0 || (size_t)body_len >= sizeof(body)) {
        ESP_LOGE(TAG, "WhatsApp notification is too long.");
        return ESP_ERR_INVALID_SIZE;
    }

    if (!notification_sync_acquire(pdMS_TO_TICKS(60000))) return ESP_ERR_TIMEOUT;

    whatsapp_response_t response = {0};
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = WHATSAPP_HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = whatsapp_http_event,
        .user_data = &response
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        notification_sync_release();
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_http_client_set_header(client, "Authorization", auth);
    if (err == ESP_OK) err = esp_http_client_set_header(client, "Content-Type", "application/json");
    if (err == ESP_OK) err = esp_http_client_set_post_field(client, body, body_len);
    if (err == ESP_OK) err = esp_http_client_perform(client);

    int status = esp_http_client_get_status_code(client);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ESP_LOGI(TAG, "WhatsApp notification accepted by Meta (HTTP %d).", status);
    } else {
        ESP_LOGE(TAG, "WhatsApp request failed: %s, HTTP %d", esp_err_to_name(err), status);
        if (status == 401) ESP_LOGE(TAG, "Meta access token is invalid or expired.");
        if (status == 400) ESP_LOGE(TAG, "Check recipient, test number, and WhatsApp messaging window/template rules.");
        if (response.used > 0) ESP_LOGE(TAG, "Meta API response: %s", response.body);
        if (err == ESP_OK) err = ESP_FAIL;
    }

    esp_http_client_cleanup(client);
    notification_sync_release();
    return err;
}

static void whatsapp_task(void *arg)
{
    (void)arg;
    whatsapp_message_t message;
    while (xQueueReceive(whatsapp_queue, &message, portMAX_DELAY) == pdTRUE) {
        while (!wifi_mgr_is_connected()) vTaskDelay(pdMS_TO_TICKS(1000));
        esp_err_t err = ESP_FAIL;
        for (int attempt = 0; attempt < 3 && err != ESP_OK; ++attempt) {
            if (attempt > 0) vTaskDelay(pdMS_TO_TICKS(2000U << (attempt - 1)));
            err = whatsapp_send(&message);
        }
        if (err != ESP_OK) ESP_LOGE(TAG, "WhatsApp notification failed after 3 attempts.");
    }
}
#endif

esp_err_t whatsapp_mgr_init(void)
{
#if !CONFIG_WHATSAPP_ENABLED
    ESP_LOGI(TAG, "WhatsApp notifications are disabled in config.h.");
    return ESP_OK;
#else
    if (SECRET_WA_ACCESS_TOKEN[0] == '\0' || SECRET_WA_PHONE_NUMBER_ID[0] == '\0' ||
        SECRET_WA_RECIPIENT_PHONE[0] == '\0') {
        ESP_LOGE(TAG, "Fill in the WhatsApp credentials in local config.h.");
        return ESP_ERR_INVALID_ARG;
    }
    if (whatsapp_queue != NULL) return ESP_OK;

    whatsapp_queue = xQueueCreate(WHATSAPP_QUEUE_LENGTH, sizeof(whatsapp_message_t));
    if (whatsapp_queue == NULL) return ESP_ERR_NO_MEM;
    if (xTaskCreate(whatsapp_task, "whatsapp_notify", WHATSAPP_TASK_STACK_SIZE,
                    NULL, WHATSAPP_TASK_PRIORITY, NULL) != pdPASS) {
        vQueueDelete(whatsapp_queue);
        whatsapp_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "WhatsApp notification manager initialized.");
    return ESP_OK;
#endif
}

bool whatsapp_mgr_send_event(const plant_event_t *event, const sensor_reading_t *reading)
{
    if (whatsapp_queue == NULL || event == NULL || reading == NULL) return false;
    whatsapp_message_t message = {.event = *event, .reading = *reading};
    return xQueueSend(whatsapp_queue, &message, 0) == pdTRUE;
}
