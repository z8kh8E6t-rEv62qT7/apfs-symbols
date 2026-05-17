#pragma once

#include "json.h"

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>

namespace apfs_poc {

struct ProbeContext {
    std::string command_name;
    std::string subcommand_name;
    std::string device_name;
    std::string artifact_directory;
    std::string api_name;
    std::string scenario_name;
    std::string source_name;
    std::string mode_name;
    std::string task_name;
    std::string password_literal;
    bool password_literal_provided = false;
    std::optional<std::chrono::seconds> timeout;
    bool checkpoint_enabled = false;
    std::optional<std::size_t> max_traversal_nodes;
    std::optional<std::size_t> max_checkpoint_descriptor_blocks;
    std::size_t max_omap_depth = 256;
    std::string first_argument_kind;
    std::string first_argument_value;
    std::string second_argument_kind;
};

auto run_probe(ProbeContext const &context) -> JsonValue;
auto run_inspect(ProbeContext const &context) -> JsonValue;
auto run_stats(ProbeContext const &context) -> JsonValue;
auto run_apfs_api(ProbeContext const &context) -> JsonValue;
auto observe_volume_vek_state(std::string const &device_name) -> JsonValue;
auto run_experimental_abi_matrix_case(ProbeContext const &context) -> JsonValue;
auto run_experimental_apfs_api_case(ProbeContext const &context) -> JsonValue;

}  // namespace apfs_poc
