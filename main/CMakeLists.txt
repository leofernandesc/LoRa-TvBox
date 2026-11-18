idf_component_register(SRCS "app_main.c"
    PRIV_REQUIRES ra02_radio link_packet link_transport esp_system freertos esp_driver_uart
                  esp_driver_spi esp_driver_gpio esp_timer esp_hw_support)

if(CONFIG_LTV_MANUAL_RF_PING)
    if(CONFIG_LTV_MANUAL_PING_PONG_SESSION OR CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
        target_sources(${COMPONENT_LIB} PRIVATE "manual_ping_session.c")
    else()
        target_sources(${COMPONENT_LIB} PRIVATE "manual_ping.c")
    endif()
endif()

if(CONFIG_LTV_SPI_DIAGNOSTIC)
    target_sources(${COMPONENT_LIB} PRIVATE "spi_diagnostic.c")
endif()
