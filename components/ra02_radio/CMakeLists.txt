idf_component_register(
    SRCS "ra02_radio.c" "ra02_wire.c" "ra02_rx_profile.c" "ra02_rx_frame.c" "ra02_tx_stage.c" "ra02_rx_adapter.c" "ra02_manual_tx.c"
    INCLUDE_DIRS "include"
    REQUIRES link_transport
    PRIV_REQUIRES esp_driver_spi esp_driver_gpio freertos log
)
