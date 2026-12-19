idf_component_register(SRCS "whatsapp_mgr.c" INCLUDE_DIRS "include"
    REQUIRES monitoring sensors wifi_mgr esp_http_client esp-tls notification_sync)
