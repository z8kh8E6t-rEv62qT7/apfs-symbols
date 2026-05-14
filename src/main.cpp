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
    std::cout << result.payload.to_string() << '\n';
    return result.exit_code;
}
