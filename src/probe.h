#pragma once

#include "json.h"

#include <string>

namespace apfs_poc {

struct ProbeContext {
    std::string command_name;
    std::string device_name;
    std::string artifact_directory;
    std::string api_name;
    std::string scenario_name;
    std::string first_argument_kind;
    std::string first_argument_value;
    std::string second_argument_kind;
};

auto run_probe(ProbeContext const &context) -> JsonValue;
auto run_inspect(ProbeContext const &context) -> JsonValue;
auto run_stats(ProbeContext const &context) -> JsonValue;
auto run_apfs_api(ProbeContext const &context) -> JsonValue;
auto run_experimental_abi_matrix_case(ProbeContext const &context) -> JsonValue;
auto run_experimental_apfs_api_case(ProbeContext const &context) -> JsonValue;

}  // namespace apfs_poc
