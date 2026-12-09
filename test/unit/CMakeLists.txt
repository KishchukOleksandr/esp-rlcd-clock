idf_component_register(
    SRCS "test_config_store.c" "test_wifi_fsm.c" "test_http_validation.c" "test_geo_search.c" "test_weather_time.c" "test_hdc1080.c" "test_display.c"
    INCLUDE_DIRS "."
    REQUIRES unity config_store wifi_manager web_server geo_search weather_time hdc1080 display_rlcd
)
