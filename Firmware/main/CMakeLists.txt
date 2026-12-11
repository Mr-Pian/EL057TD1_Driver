idf_component_register(SRCS "touch_demo.c" "main.c" INCLUDE_DIRS "." EMBED_FILES "inkpad.mono"
    PRIV_REQUIRES el057td1_selftest esp_driver_i2c esp_timer)
