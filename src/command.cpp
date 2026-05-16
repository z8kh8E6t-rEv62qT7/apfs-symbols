#include "command.h"

#include "ondisk.h"
#include "probe.h"

#include <sysexits.h>

#include <filesystem>

namespace apfs_poc {

namespace {

auto make_error_payload(std::string const &command,
                        std::string const &message,
                        std::string const &usage) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = command;
    root["status"] = "error";
    root["blocked"] = false;
    root["error"] = message;
    root["usage"] = usage;
    return payload;
}

auto artifact_directory() -> std::string {
    return (std::filesystem::current_path() / "data" / "apfs-research").string();
}

auto require_option(std::vector<std::string> const &arguments,
                    std::size_t &index,
                    char const *option_name,
                    std::string &destination) -> bool {
    if (index + 1 >= arguments.size() || arguments[index] != option_name) {
        return false;
    }
    destination = arguments[index + 1];
    index += 2;
    return true;
}

}  // namespace

auto handle_command(std::vector<std::string> const &arguments) -> CommandResult {
    if (arguments.size() < 2) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("unknown",
                                          "missing command",
                                          "apfs-poc probe | apfs-poc parse-ondisk --device <disk-or-image> | "
                                          "apfs-poc inspect --device <disk> | apfs-poc stats --device <disk> | "
                                          "apfs-poc apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                                          "[--password-literal <string>]")
        };
    }

    std::string const &command = arguments[1];
    ProbeContext context {
        .command_name = command,
        .device_name = "",
        .artifact_directory = artifact_directory(),
        .api_name = "",
        .scenario_name = "",
        .password_literal = "",
        .password_literal_provided = false,
        .first_argument_kind = "",
        .first_argument_value = "",
        .second_argument_kind = "",
    };

    if (command == "probe") {
        if (arguments.size() != 2) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("probe", "probe does not accept positional arguments", "apfs-poc probe")
            };
        }

        return CommandResult {.exit_code = 0, .payload = run_probe(context)};
    }

    if (command == "parse-ondisk") {
        if (arguments.size() != 4 || arguments[2] != "--device") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("parse-ondisk",
                                              "parse-ondisk requires --device <disk-or-image>",
                                              "apfs-poc parse-ondisk --device <disk-or-image>")
            };
        }

        context.device_name = arguments[3];
        JsonValue payload = run_parse_ondisk(context);
        std::string const status = payload.as_object().at("status").string_or("error");
        int exit_code = 0;
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_NOINPUT;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    if (command == "inspect") {
        if (arguments.size() != 4 || arguments[2] != "--device") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("inspect",
                                              "inspect requires --device <disk>",
                                              "apfs-poc inspect --device <disk>")
            };
        }

        context.device_name = arguments[3];
        JsonValue payload = run_inspect(context);
        std::string const status = payload.as_object().at("status").string_or("error");
        int exit_code = 0;
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_NOINPUT;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    if (command == "stats") {
        if (arguments.size() != 4 || arguments[2] != "--device") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("stats",
                                              "stats requires --device <disk>",
                                              "apfs-poc stats --device <disk>")
            };
        }

        context.device_name = arguments[3];
        JsonValue payload = run_stats(context);
        std::string const status = payload.as_object().at("status").string_or("error");
        int exit_code = 0;
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_NOINPUT;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    if (command == "apfs-api") {
        std::string api_name;
        std::string device_name;
        std::string scenario_name;
        std::string password_literal;
        bool password_literal_provided = false;

        std::size_t index = 2;
        while (index < arguments.size()) {
            if (require_option(arguments, index, "--name", api_name)) {
                continue;
            }
            if (require_option(arguments, index, "--device", device_name)) {
                continue;
            }
            if (require_option(arguments, index, "--scenario", scenario_name)) {
                continue;
            }
            if (require_option(arguments, index, "--password-literal", password_literal)) {
                password_literal_provided = true;
                continue;
            }

            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "apfs-api",
                    "unexpected or incomplete apfs-api option",
                    "apfs-poc apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                    "[--password-literal <string>]")
            };
        }

        if (api_name.empty() || device_name.empty() || scenario_name.empty()) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "apfs-api",
                    "apfs-api requires --name, --device, and --scenario",
                    "apfs-poc apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                    "[--password-literal <string>]")
            };
        }

        context.api_name = api_name;
        context.device_name = device_name;
        context.scenario_name = scenario_name;
        context.password_literal = password_literal;
        context.password_literal_provided = password_literal_provided;
        JsonValue payload = run_apfs_api(context);
        std::string const status = payload.as_object().at("status").string_or("error");
        int exit_code = 0;
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_NOINPUT;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    if (command == "__experimental-abi-matrix") {
        std::string api_name;
        std::string device_name;
        std::string first_argument_kind;
        std::string first_argument_value;
        std::string second_argument_kind;

        std::size_t index = 2;
        while (index < arguments.size()) {
            if (require_option(arguments, index, "--api", api_name)) {
                continue;
            }
            if (require_option(arguments, index, "--device", device_name)) {
                continue;
            }
            if (require_option(arguments, index, "--arg1-kind", first_argument_kind)) {
                continue;
            }
            if (require_option(arguments, index, "--arg1-value", first_argument_value)) {
                continue;
            }
            if (require_option(arguments, index, "--arg2-kind", second_argument_kind)) {
                continue;
            }

            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "__experimental-abi-matrix",
                    "unexpected or incomplete abi matrix option",
                    "apfs-poc __experimental-abi-matrix --api <symbol> --device <disk> "
                    "--arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>")
            };
        }

        if (api_name.empty() || device_name.empty() || first_argument_kind.empty() || first_argument_value.empty() ||
            second_argument_kind.empty()) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "__experimental-abi-matrix",
                    "__experimental-abi-matrix requires --api, --device, --arg1-kind, --arg1-value, and --arg2-kind",
                    "apfs-poc __experimental-abi-matrix --api <symbol> --device <disk> "
                    "--arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>")
            };
        }

        context.device_name = device_name;
        context.api_name = api_name;
        context.first_argument_kind = first_argument_kind;
        context.first_argument_value = first_argument_value;
        context.second_argument_kind = second_argument_kind;
        JsonValue payload = run_experimental_abi_matrix_case(context);
        int exit_code = 0;
        std::string const status = payload.as_object().at("status").string_or("error");
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_SOFTWARE;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    if (command == "__experimental-apfs-api") {
        std::string api_name;
        std::string device_name;
        std::string scenario_name;
        std::string password_literal;
        bool password_literal_provided = false;

        std::size_t index = 2;
        while (index < arguments.size()) {
            if (require_option(arguments, index, "--name", api_name)) {
                continue;
            }
            if (require_option(arguments, index, "--device", device_name)) {
                continue;
            }
            if (require_option(arguments, index, "--scenario", scenario_name)) {
                continue;
            }
            if (require_option(arguments, index, "--password-literal", password_literal)) {
                password_literal_provided = true;
                continue;
            }

            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "__experimental-apfs-api",
                    "unexpected or incomplete apfs-api option",
                    "apfs-poc __experimental-apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                    "[--password-literal <string>]")
            };
        }

        if (api_name.empty() || device_name.empty() || scenario_name.empty()) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload(
                    "__experimental-apfs-api",
                    "__experimental-apfs-api requires --name, --device, and --scenario",
                    "apfs-poc __experimental-apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                    "[--password-literal <string>]")
            };
        }

        context.api_name = api_name;
        context.device_name = device_name;
        context.scenario_name = scenario_name;
        context.password_literal = password_literal;
        context.password_literal_provided = password_literal_provided;
        JsonValue payload = run_experimental_apfs_api_case(context);
        int exit_code = 0;
        std::string const status = payload.as_object().at("status").string_or("error");
        if (status == "blocked") {
            exit_code = 1;
        } else if (status == "error") {
            exit_code = EX_SOFTWARE;
        }
        return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
    }

    return CommandResult {
        .exit_code = EX_USAGE,
        .payload = make_error_payload(command,
                                      "unknown command",
                                      "apfs-poc probe | apfs-poc parse-ondisk --device <disk-or-image> | "
                                      "apfs-poc inspect --device <disk> | apfs-poc stats --device <disk> | "
                                      "apfs-poc apfs-api --name <symbol> --device <disk> --scenario <scenario> "
                                      "[--password-literal <string>]")
    };
}

}  // namespace apfs_poc
