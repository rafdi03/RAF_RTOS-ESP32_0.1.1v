# raf_com - communication (WiFi / MQTT / buffer / command)
#
# SRCS is listed EXPLICITLY. SRC_DIRS would work, but its glob is only
# evaluated during CMake configure: adding a new file without reconfiguring
# causes undefined reference errors at link time. An explicit list is always
# deterministic and fails clearly if a file is missing.
#
# When adding a new file in src/, also add it here.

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
