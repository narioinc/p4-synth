set(NOVA_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../firmware/p4-base/main")

idf_component_register(
    SRCS
        "${NOVA_SRC_DIR}/main.c"
        "${NOVA_SRC_DIR}/nova_engine.c"
        "${NOVA_SRC_DIR}/nova_presets.c"
        "${NOVA_SRC_DIR}/nova_ui.c"
    INCLUDE_DIRS
        "${NOVA_SRC_DIR}"
    REQUIRES
        layer1
        layer2-fm1
        esp_driver_uart
        nvs_flash
)
