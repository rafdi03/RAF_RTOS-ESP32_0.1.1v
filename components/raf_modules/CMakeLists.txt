file(GLOB _RAF_MOD_SRCS "${CMAKE_CURRENT_LIST_DIR}/src/*.c")

idf_component_register(
    SRCS ${_RAF_MOD_SRCS}
    INCLUDE_DIRS "include"
    REQUIRES raf_core raf_utils raf_com
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2c
)
