idf_component_register(
    SRCS
        "main.c"
    INCLUDE_DIRS
        "."
        "../../../sdk/common"
    EMBED_TXTFILES
        "webui_bundle.html"
    REQUIRES
        esp_wifi
        esp_event
        esp_netif
        esp_timer
        esp_http_server
        app_update
        nvs_flash
        driver
        esp_driver_sdio
        espressif__mdns
)

if(DEFINED ENV{P4_WIFI_SSID} AND NOT "$ENV{P4_WIFI_SSID}" STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        P4_DEFAULT_WIFI_SSID="$ENV{P4_WIFI_SSID}"
        P4_DEFAULT_WIFI_PASS="$ENV{P4_WIFI_PASS}"
    )
endif()
