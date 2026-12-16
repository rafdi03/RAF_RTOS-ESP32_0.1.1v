idf_component_register(
    SRCS "main.c" "user_app.c"
    INCLUDE_DIRS "."
    REQUIRES raf_core raf_utils raf_app raf_com raf_modules raf_hal
)
