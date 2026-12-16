# raf_com — komunikasi (WiFi / MQTT / buffer / command)
#
# SRCS ditulis EKSPLISIT. SRC_DIRS memang bisa, tetapi glob-nya hanya
# dievaluasi saat CMake configure: menambah file baru tanpa reconfigure
# menghasilkan undefined reference saat link. Daftar eksplisit selalu
# deterministik dan gagal jelas kalau file hilang.
#
# Saat menambah file baru di src/, tambahkan juga di sini.

idf_component_register(
    SRCS
        "src/raf_com.c"
        "src/raf_com_event.c"
        "src/raf_com_wifi.c"
        "src/raf_com_netmgr.c"
        "src/raf_com_buffer.c"
        "src/raf_com_cmd.c"
        "src/raf_com_mqtt.c"
        "src/raf_com_health.c"
        "src/raf_com_uart.c"
        "src/raf_com_can.c"
        "src/raf_com_link.c"
    INCLUDE_DIRS "include"
    REQUIRES raf_core raf_utils raf_hal
    PRIV_REQUIRES esp_wifi esp_event esp_netif mqtt nvs_flash esp_timer
)
