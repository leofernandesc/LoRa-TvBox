set(ltv_main_srcs "app_main.c")
set(ltv_main_private "")
if(IDF_TARGET STREQUAL "esp32s3")
    list(APPEND ltv_main_srcs "manual_rf_bench.c" "bench_security_v4.c" "auth_rf_bench.c")
    list(APPEND ltv_main_private esp_driver_usb_serial_jtag bootloader_support esp_hw_support)
endif()
idf_component_register(
    SRCS ${ltv_main_srcs}
    INCLUDE_DIRS "."
    REQUIRES lora_hal telemetry_codec dtn_protocol tvbox_bridge driver esp_timer nvs_flash
    PRIV_REQUIRES ${ltv_main_private}
)
