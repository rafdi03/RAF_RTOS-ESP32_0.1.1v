file(GLOB _RAF_MOD_SRCS "${CMAKE_CURRENT_LIST_DIR}/src/*.c")

idf_component_register(
    SRCS ${_RAF_MOD_SRCS}
    INCLUDE_DIRS "include"
    REQUIRES raf_hal raf_utils
    PRIV_REQUIRES freertos log
)
