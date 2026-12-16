idf_component_register(
    SRCS
        "src/raf_app.c"
        "src/raf_app_isr.c"
        "src/raf_app_runner.c"
    INCLUDE_DIRS
        "include"
    REQUIRES
        raf_core raf_hal raf_com raf_modules
    PRIV_REQUIRES
        log
)
