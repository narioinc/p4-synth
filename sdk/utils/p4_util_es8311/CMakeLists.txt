idf_component_register(
    SRCS "p4_util_es8311.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c esp_driver_gpio
)
