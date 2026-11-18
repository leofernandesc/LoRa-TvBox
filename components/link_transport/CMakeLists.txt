# host_link.c is deliberately excluded; no embedded configuration can add it.
idf_component_register(SRCS "tx_unavailable.c" "rx_ingress.c" "link_session.c"
                       INCLUDE_DIRS "include" REQUIRES link_packet)
