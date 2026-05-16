#pragma once

#include "json.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace apfs_poc {

auto now_epoch_seconds() -> long long;
auto ensure_artifact_directory(std::string const &path) -> void;
auto write_artifact(std::string const &directory,
                    std::string const &file_name,
                    JsonValue const &payload) -> std::string;

auto path_status_json(std::string const &path) -> JsonValue;
auto tool_status_json(std::string const &path) -> JsonValue;
auto current_executable_path() -> std::string;

auto hex_address(std::uintptr_t value) -> std::string;
auto pointer_json(void const *pointer) -> JsonValue;
auto signal_name(int signal_number) -> std::string;

auto read_text_file(std::filesystem::path const &path,
                    std::string &error) -> std::optional<std::string>;
auto json_string_field(JsonValue const &value,
                       char const *field,
                       std::string fallback = {}) -> std::string;
auto json_int_field(JsonValue const &value,
                    char const *field,
                    long long fallback = 0) -> long long;

}  // namespace apfs_poc
