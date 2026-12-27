idf_component_register(
    SRCS "main.c" "button_map.c" "gamepad_search.c" "input_map.c" "light_color.c" "log_ring.c" "session_log.c" "profile.c" "settings_store.c" "adapter_status.c" "status_service.c"
    INCLUDE_DIRS "."
    REQUIRES wiimote-anything bluepad32 btstack nvs_flash
)
