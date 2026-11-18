set(LTV_MAIN_PRIV_REQUIRES
    ra02_radio link_packet link_transport dtn_queue
    dtn_queue_persistence dtn_queue_nvs esp_system freertos
    esp_driver_uart esp_driver_spi esp_driver_gpio esp_timer esp_hw_support)

idf_component_register(SRCS "app_main.c"
    PRIV_REQUIRES ${LTV_MAIN_PRIV_REQUIRES})

if(CONFIG_LTV_MANUAL_RF_PING)
    if(CONFIG_LTV_MANUAL_DTN_QUEUE_SESSION)
        target_sources(${COMPONENT_LIB} PRIVATE "manual_dtn_queue.c" "manual_session_tx.c")
    elseif(CONFIG_LTV_MANUAL_PING_PONG_SESSION OR CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
        target_sources(${COMPONENT_LIB} PRIVATE "manual_ping_session.c" "manual_session_tx.c")
    else()
        target_sources(${COMPONENT_LIB} PRIVATE "manual_ping.c")
    endif()
endif()

if(CONFIG_LTV_SPI_DIAGNOSTIC)
    target_sources(${COMPONENT_LIB} PRIVATE "spi_diagnostic.c")
endif()
