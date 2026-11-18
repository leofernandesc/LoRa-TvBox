idf_component_register(SRCS "dtn_queue_nvs.c"
                       INCLUDE_DIRS "include"
                       REQUIRES dtn_queue_persistence nvs_flash)
