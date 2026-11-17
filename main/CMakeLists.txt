idf_component_register(SRCS "app_main.c"
    PRIV_REQUIRES ra02_radio link_packet link_transport esp_system freertos esp_driver_uart)

if(CONFIG_LTV_MANUAL_RF_PING)
    target_sources(${COMPONENT_LIB} PRIVATE "manual_ping.c")
endif()
