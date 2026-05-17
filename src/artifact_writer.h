#pragma once

#include "json.h"

#include <string>

namespace apfs_poc {

auto ensure_artifact_directory(std::string const &directory) -> void;
auto artifact_path_for(std::string const &directory, std::string const &file_name) -> std::string;
auto write_json_artifact(std::string const &directory,
                         std::string const &file_name,
                         JsonValue const &payload) -> std::string;
auto stamp_and_write_json_artifact(JsonValue &payload,
                                   std::string const &directory,
                                   std::string const &file_name) -> std::string;

}  // namespace apfs_poc
