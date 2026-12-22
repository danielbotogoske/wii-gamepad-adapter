idf_component_register(
    SRCS "main.c" "input_map.c" "adapter_status.c" "status_service.c"
    INCLUDE_DIRS "."
    REQUIRES wiimote-anything bluepad32 btstack nvs_flash
)
