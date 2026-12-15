idf_component_register(
    SRCS "main.c"
         "mod_relay.c"
         "mod_imu.c"
         "mod_lcd.c"
         "mod_uart.c"
    INCLUDE_DIRS "."
    REQUIRES raf_core raf_utils raf_app raf_com
             esp_driver_gpio esp_driver_i2c esp_driver_uart esp_timer
)
