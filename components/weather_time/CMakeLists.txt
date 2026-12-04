idf_component_register(
    SRCS "weather_time.c" "weather_time_core.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_http_client esp-tls mbedtls esp_netif cjson esp_timer lwip log config_store geo_search
)
