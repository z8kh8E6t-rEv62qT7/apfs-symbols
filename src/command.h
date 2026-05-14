#pragma once

#include "json.h"

#include <string>
#include <vector>

namespace apfs_poc {

struct CommandResult {
    int exit_code = 0;
    JsonValue payload;
};

auto handle_command(std::vector<std::string> const &arguments) -> CommandResult;

}  // namespace apfs_poc
