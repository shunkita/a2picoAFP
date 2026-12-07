add_library(a2pico_afp_core INTERFACE)

target_sources(a2pico_afp_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_core.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_fifo.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_dispatch.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_volume.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_prefix.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_pfi_time_access.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_pfi_session.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_atalk_pfi.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_file_mgmt.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_path_utils.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_time_utils.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_file.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_file_ext.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mli_dir_block.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/asp_atp.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/asp_transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dsi_transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_srvr_info.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_session.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_volume.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_fork.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_file_ops.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_file_parms.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_access.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/afp_dir_meta.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mdns_afp.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mdns_afp_compat.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config_ui.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config_ui_discovery.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config_ui_render.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config_ui_stage1_render.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config_ui_input.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/boot_atinit.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/unit_alloc.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/volume_match.c
)

target_include_directories(a2pico_afp_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../infra/net
    ${CMAKE_CURRENT_SOURCE_DIR}/../infra/atalk
)
