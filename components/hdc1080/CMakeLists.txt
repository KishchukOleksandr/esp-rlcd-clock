idf_component_register(
    SRCS "hdc1080_core.c" "hdc1080.c"
    INCLUDE_DIRS "include"
    REQUIRES board_hal weather_time esp_timer log
)
