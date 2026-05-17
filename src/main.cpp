#include "command.h"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char *argv[]) {
    std::vector<std::string> arguments;
    arguments.reserve(static_cast<std::size_t>(argc));

    for (int index = 0; index < argc; ++index) {
        arguments.emplace_back(argv[index]);
    }

    apfs_poc::CommandResult result = apfs_poc::handle_command(arguments);
    apfs_poc::finalize_command_result(result);
    apfs_poc::RenderedCommandOutput rendered = apfs_poc::render_command_output(result);
    if (!rendered.stdout_text.empty()) {
        std::cout << rendered.stdout_text << '\n';
    }
    if (!rendered.stderr_text.empty()) {
        std::cerr << rendered.stderr_text << '\n';
    }
    return result.exit_code;
}
