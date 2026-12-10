cmake_minimum_required(VERSION 3.16)
project(lora_tvbox_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

add_executable(test_lora_dtn_host
    test_all.c
    test_auth_wire_v4.c
    test_auth_handshake_v4.c
    test_auth_fragment_v4.c
    test_auth_burst_v4.c
    test_auth_radio_v4.c
    test_auth_radio_faults_v4.c
    test_auth_peers_v4.c
    test_auth_auto_v4.c
    test_auth_network_v4.c
    test_auth_auto_faults_v4.c
    "${REPO_ROOT}/components/dtn_protocol/dtn_auth.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_wire_v4.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_handshake_v4.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_fragment_v4.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_burst_v4.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_fsm_v4.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_peers_v4.c"
    "${REPO_ROOT}/components/lora_hal/lora_common.c"
    "${REPO_ROOT}/components/lora_hal/sx126x_driver.c"
    "${REPO_ROOT}/components/lora_hal/sx127x_driver.c"
    "${REPO_ROOT}/components/lora_hal/mock_air_driver.c"
    "${REPO_ROOT}/components/telemetry_codec/telemetry_codec.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_wire.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_bundle_store.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_session_fsm.c"
    "${REPO_ROOT}/components/tvbox_bridge/tvbox_bridge.c"
    "${REPO_ROOT}/components/tvbox_bridge/tvbox_persistence.c"
)

target_include_directories(test_lora_dtn_host PRIVATE
    "${REPO_ROOT}/components/lora_hal/include"
    "${REPO_ROOT}/components/telemetry_codec/include"
    "${REPO_ROOT}/components/dtn_protocol/include"
    "${REPO_ROOT}/components/tvbox_bridge/include"
)

target_link_libraries(test_lora_dtn_host PRIVATE OpenSSL::Crypto)

if(UNIX)
    target_link_libraries(test_lora_dtn_host PRIVATE m)
endif()

add_library(lora_dtn_cosim SHARED
    "${REPO_ROOT}/sim/native_c_bridge.c"
    "${REPO_ROOT}/components/lora_hal/lora_common.c"
    "${REPO_ROOT}/components/lora_hal/mock_air_driver.c"
    "${REPO_ROOT}/components/telemetry_codec/telemetry_codec.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_wire.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_bundle_store.c"
    "${REPO_ROOT}/components/dtn_protocol/dtn_session_fsm.c"
)

target_include_directories(lora_dtn_cosim PRIVATE
    "${REPO_ROOT}/components/lora_hal/include"
    "${REPO_ROOT}/components/telemetry_codec/include"
    "${REPO_ROOT}/components/dtn_protocol/include"
)

if(UNIX)
    target_link_libraries(lora_dtn_cosim PRIVATE m)
endif()
