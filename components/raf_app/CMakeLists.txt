idf_component_register(
    SRCS
        "src/raf_app.c"
        "src/raf_app_isr.c"
        "src/raf_app_runner.c"
        "src/raf_services.c"
    INCLUDE_DIRS
        "include"
    REQUIRES
        raf_core raf_hal raf_com raf_logger raf_ble raf_ota
    PRIV_REQUIRES
        log
)
