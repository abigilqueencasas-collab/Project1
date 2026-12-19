
idf_component_register(
    SRCS
        "main.c"
        "sensor_task.c"
        "system_time.c"

    INCLUDE_DIRS
        "."

    REQUIRES
        sensors
        monitoring
        wifi_mgr
        discord_mgr
        telegram_mgr
        email_mgr
        whatsapp_mgr
        notification_sync
)
