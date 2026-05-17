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

struct RenderedCommandOutput {
    std::string stdout_text;
    std::string stderr_text;
};

auto finalize_command_result(CommandResult &result) -> void;
auto render_command_output(CommandResult const &result) -> RenderedCommandOutput;

}  // namespace apfs_poc
