idf_component_register(
    SRCS "app_core.c"
    INCLUDE_DIRS "include"
    REQUIRES board_hal config_store wifi_manager web_server geo_search weather_time esp_timer log
)
