idf_component_register(
    SRCS
        "tvbox_bridge.c"
        "tvbox_persistence.c"
    REQUIRES dtn_protocol
    INCLUDE_DIRS
        "include"
)
