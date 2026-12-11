idf_component_register(SRCS "el057td1.c" "esp_idf_port.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private"
    EMBED_FILES "panel_a24.bin" REQUIRES esp_driver_spi esp_driver_gpio
    PRIV_REQUIRES esp_timer)
