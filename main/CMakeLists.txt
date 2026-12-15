idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES raf_core raf_utils raf_app raf_com raf_modules
    PRIV_REQUIRES esp_driver_i2c
)
