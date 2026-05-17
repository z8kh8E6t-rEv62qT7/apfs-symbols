cmake_minimum_required(VERSION 3.20)

project(apfs_poc LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig QUIET)
if(NOT PkgConfig_FOUND)
    message(FATAL_ERROR "pkg-config not found; install pkg-config and yyjson with brew install pkg-config yyjson")
endif()
pkg_check_modules(YYJSON REQUIRED yyjson)

add_executable(apfs-poc
    src/apfs_api_scenario.cpp
    src/artifact_writer.cpp
    src/main.cpp
    src/command.cpp
    src/command_output.cpp
    src/directory_structure.cpp
    src/external_command.cpp
    src/json.cpp
    src/ondisk.cpp
    src/ondisk_util.cpp
    src/ondisk_mounted_volume.cpp
    src/ondisk_object_core.cpp
    src/ondisk_object_parse.cpp
    src/ondisk_tree_fsroot.cpp
    src/ondisk_slurp_index_codec.cpp
    src/ondisk_slurp_leaf_harvest.cpp
    src/ondisk_slurp_current_view.cpp
    src/ondisk_container_resolve.cpp
    src/ondisk_checkpoint_select.cpp
    src/ondisk_parse_command.cpp
    src/ondisk_live_volume_probe.cpp
    src/probe.cpp
    src/probe_framework_hypotheses.cpp
    src/probe_unlock_hypotheses.cpp
    src/probe_cf_binary_util.cpp
    src/probe_unlock_record_der.cpp
    src/probe_apfs_argument_variants.cpp
    src/probe_iokit_volume_create.cpp
    src/probe_volume_info_vek_unlock_list.cpp
    src/probe_unlock_record_read.cpp
    src/probe_encrypted_bridge.cpp
    src/probe_slurp_output_analysis.cpp
    src/probe_slurp_helper_runner.cpp
    src/probe_slurp_artifacts.cpp
    src/probe_slurp_cross_source.cpp
    src/slurp_registry.cpp
    src/probe_slurp_fsroot_upper_t.cpp
    src/probe_slurp_fsroot_variants.cpp
    src/probe_unlock_live_bridge.cpp
    src/probe_unlock_live_probe.cpp
    src/probe_payload_firmlink_stream.cpp
    src/probe_apfs_api_dispatch.cpp
    src/probe_inspect_abi.cpp
    src/probe_encrypted_directory_structure.cpp
    src/slurp_service.cpp
    src/probe_util.cpp
)

target_compile_options(apfs-poc PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(apfs-poc PRIVATE
    "-framework CoreFoundation"
    "-framework IOKit"
)

add_executable(apfs-parse-flatlist
    tools/apfs_parse_flatlist.c
)

target_include_directories(apfs-parse-flatlist PRIVATE
    ${YYJSON_INCLUDE_DIRS}
)

target_compile_options(apfs-parse-flatlist PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(apfs-parse-flatlist PRIVATE
    ${YYJSON_LINK_LIBRARIES}
)
