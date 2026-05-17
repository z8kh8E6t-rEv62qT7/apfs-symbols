#include "command.h"

#include "ondisk.h"
#include "probe.h"
#include "slurp_service.h"

#include <sysexits.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace apfs_poc {

namespace {

struct ParsedApfsApiArguments {
    std::string api_name;
    std::string device_name;
    std::string scenario_name;
    std::string password_literal;
    bool password_literal_provided = false;
};

struct ParsedAbiMatrixArguments {
    std::string api_name;
    std::string device_name;
    std::string first_argument_kind;
    std::string first_argument_value;
    std::string second_argument_kind;
};

auto top_level_usage() -> std::string {
    return "apfs-poc host probe | "
           "apfs-poc ondisk parse --device <disk-or-image> | "
           "apfs-poc device inspect --device <disk> | "
           "apfs-poc device stats --device <disk> | "
           "apfs-poc api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>] | "
           "apfs-poc api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind> | "
           "apfs-poc helper survey --device <disk> | "
           "apfs-poc helper fsck-oracle --device <disk> --password-literal <string> | "
           "apfs-poc slurp acquire --device <disk> --mode <mode> [--password-literal <string>] | "
           "apfs-poc slurp analyze --device <disk> --source <source> --task <task> | "
           "apfs-poc internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]";
}

auto artifact_directory() -> std::string {
    return (std::filesystem::current_path() / "data" / "apfs-research").string();
}

auto make_error_payload(std::string const &command,
                        std::string const &message,
                        std::string const &usage,
                        std::string const &subcommand = {}) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = command;
    if (!subcommand.empty()) {
        root["subcommand"] = subcommand;
    }
    root["status"] = "error";
    root["blocked"] = false;
    root["error"] = message;
    root["usage"] = usage;
    root["artifact_directory"] = artifact_directory();
    return payload;
}

auto make_moved_scenario_payload(std::string const &command,
                                 std::string const &subcommand,
                                 std::string const &device_name,
                                 std::string const &scenario_name,
                                 std::string const &replacement_command) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = command;
    root["subcommand"] = subcommand;
    root["device"] = device_name;
    root["scenario"] = scenario_name;
    root["status"] = "error";
    root["blocked"] = false;
    root["error"] = "scenario_moved_to_another_command";
    root["replacement_command"] = replacement_command;
    root["artifact_directory"] = artifact_directory();
    root["usage"] = top_level_usage();
    return payload;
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

auto parse_apfs_api_arguments(std::vector<std::string> const &arguments,
                              std::size_t start_index,
                              char const *symbol_option_name) -> std::optional<ParsedApfsApiArguments> {
    ParsedApfsApiArguments parsed;
    std::size_t index = start_index;
    while (index < arguments.size()) {
        if (require_option(arguments, index, symbol_option_name, parsed.api_name)) {
            continue;
        }
        if (require_option(arguments, index, "--device", parsed.device_name)) {
            continue;
        }
        if (require_option(arguments, index, "--scenario", parsed.scenario_name)) {
            continue;
        }
        if (require_option(arguments, index, "--password-literal", parsed.password_literal)) {
            parsed.password_literal_provided = true;
            continue;
        }
        return std::nullopt;
    }
    if (parsed.api_name.empty() || parsed.device_name.empty() || parsed.scenario_name.empty()) {
        return std::nullopt;
    }
    return parsed;
}

auto parse_abi_matrix_arguments(std::vector<std::string> const &arguments,
                                std::size_t start_index,
                                char const *symbol_option_name) -> std::optional<ParsedAbiMatrixArguments> {
    ParsedAbiMatrixArguments parsed;
    std::size_t index = start_index;
    while (index < arguments.size()) {
        if (require_option(arguments, index, symbol_option_name, parsed.api_name)) {
            continue;
        }
        if (require_option(arguments, index, "--device", parsed.device_name)) {
            continue;
        }
        if (require_option(arguments, index, "--arg1-kind", parsed.first_argument_kind)) {
            continue;
        }
        if (require_option(arguments, index, "--arg1-value", parsed.first_argument_value)) {
            continue;
        }
        if (require_option(arguments, index, "--arg2-kind", parsed.second_argument_kind)) {
            continue;
        }
        return std::nullopt;
    }
    if (parsed.api_name.empty() || parsed.device_name.empty() || parsed.first_argument_kind.empty() ||
        parsed.first_argument_value.empty() || parsed.second_argument_kind.empty()) {
        return std::nullopt;
    }
    return parsed;
}

auto public_api_run_supports_scenario(ApfsApiScenario scenario) -> bool {
    switch (scenario) {
        case ApfsApiScenario::StreamCreate:
        case ApfsApiScenario::StreamRestore:
        case ApfsApiScenario::VolumeCreateFsIndexDryRun:
        case ApfsApiScenario::VolumeInfoCfStringReadonly:
        case ApfsApiScenario::VolumePayloadGetCapture:
        case ApfsApiScenario::VolumeVekStateReadonly:
        case ApfsApiScenario::VolumeUnlockDryRun:
        case ApfsApiScenario::VolumeUnlockRecordReadonly:
        case ApfsApiScenario::VolumeUnlockRecordStateReadonly:
        case ApfsApiScenario::VolumeUnlockLiveProbe:
        case ApfsApiScenario::EncryptedRootTreeLiveBridge:
        case ApfsApiScenario::FirmlinkReadonlyDryRun:
            return true;
        default:
            return false;
    }
}

auto handle_host_probe(std::vector<std::string> const &arguments,
                       ProbeContext const &base_context) -> CommandResult {
    if (arguments.size() != 3) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("host", "host probe does not accept extra options", "apfs-poc host probe", "probe"),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "host";
    context.subcommand_name = "probe";
    return CommandResult {.exit_code = 0, .payload = run_probe(context)};
}

auto handle_ondisk_parse(std::vector<std::string> const &arguments,
                         ProbeContext const &base_context) -> CommandResult {
    if (arguments.size() != 5 || arguments[3] != "--device") {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("ondisk",
                                          "ondisk parse requires --device <disk-or-image>",
                                          "apfs-poc ondisk parse --device <disk-or-image>",
                                          "parse"),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "ondisk";
    context.subcommand_name = "parse";
    context.device_name = arguments[4];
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

auto handle_device_command(std::vector<std::string> const &arguments,
                           ProbeContext const &base_context,
                           bool inspect_mode) -> CommandResult {
    std::string const subcommand = inspect_mode ? "inspect" : "stats";
    if (arguments.size() != 5 || arguments[3] != "--device") {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("device",
                                          "device " + subcommand + " requires --device <disk>",
                                          "apfs-poc device " + subcommand + " --device <disk>",
                                          subcommand),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "device";
    context.subcommand_name = subcommand;
    context.device_name = arguments[4];
    JsonValue payload = inspect_mode ? run_inspect(context) : run_stats(context);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = 0;
    if (status == "blocked") {
        exit_code = 1;
    } else if (status == "error") {
        exit_code = EX_NOINPUT;
    }
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_api_run(std::vector<std::string> const &arguments,
                    ProbeContext const &base_context) -> CommandResult {
    std::optional<ParsedApfsApiArguments> parsed = parse_apfs_api_arguments(arguments, 3, "--symbol");
    if (!parsed.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("api",
                                          "api run requires --symbol, --device, and --scenario",
                                          "apfs-poc api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]",
                                          "run"),
        };
    }

    if (std::optional<ApfsApiScenario> scenario = parse_apfs_api_scenario(parsed->scenario_name);
        scenario.has_value() && !public_api_run_supports_scenario(*scenario)) {
        std::string replacement = slurp_public_replacement_command(parsed->api_name,
                                                                   parsed->device_name,
                                                                   *scenario)
            .value_or("apfs-poc api run --symbol " + parsed->api_name +
                      " --device " + parsed->device_name +
                      " --scenario " + parsed->scenario_name);
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_moved_scenario_payload("api",
                                                   "run",
                                                   parsed->device_name,
                                                   parsed->scenario_name,
                                                   replacement),
        };
    }

    ProbeContext context = base_context;
    context.command_name = "api";
    context.subcommand_name = "run";
    context.api_name = parsed->api_name;
    context.device_name = parsed->device_name;
    context.scenario_name = parsed->scenario_name;
    context.password_literal = parsed->password_literal;
    context.password_literal_provided = parsed->password_literal_provided;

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

auto handle_api_abi_matrix(std::vector<std::string> const &arguments,
                           ProbeContext const &base_context) -> CommandResult {
    std::optional<ParsedAbiMatrixArguments> parsed = parse_abi_matrix_arguments(arguments, 3, "--symbol");
    if (!parsed.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("api",
                                          "api abi-matrix requires --symbol, --device, --arg1-kind, --arg1-value, and --arg2-kind",
                                          "apfs-poc api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>",
                                          "abi-matrix"),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "api";
    context.subcommand_name = "abi-matrix";
    context.api_name = parsed->api_name;
    context.device_name = parsed->device_name;
    context.first_argument_kind = parsed->first_argument_kind;
    context.first_argument_value = parsed->first_argument_value;
    context.second_argument_kind = parsed->second_argument_kind;
    JsonValue payload = run_experimental_abi_matrix_case(context);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_SOFTWARE : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_helper_survey(std::vector<std::string> const &arguments) -> CommandResult {
    if (arguments.size() != 5 || arguments[3] != "--device") {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("helper",
                                          "helper survey requires --device <disk>",
                                          "apfs-poc helper survey --device <disk>",
                                          "survey"),
        };
    }
    JsonValue payload = run_helper_survey_command(arguments[4], artifact_directory());
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_helper_fsck_oracle(std::vector<std::string> const &arguments) -> CommandResult {
    std::string device_name;
    std::string password_literal;
    bool password_literal_provided = false;
    std::size_t index = 3;
    while (index < arguments.size()) {
        if (require_option(arguments, index, "--device", device_name)) {
            continue;
        }
        if (require_option(arguments, index, "--password-literal", password_literal)) {
            password_literal_provided = true;
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("helper",
                                          "unexpected or incomplete helper fsck-oracle option",
                                          "apfs-poc helper fsck-oracle --device <disk> --password-literal <string>",
                                          "fsck-oracle"),
        };
    }
    if (device_name.empty()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("helper",
                                          "helper fsck-oracle requires --device <disk>",
                                          "apfs-poc helper fsck-oracle --device <disk> --password-literal <string>",
                                          "fsck-oracle"),
        };
    }
    JsonValue payload = run_helper_fsck_oracle_command(device_name,
                                                       artifact_directory(),
                                                       password_literal,
                                                       password_literal_provided);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_slurp_acquire(std::vector<std::string> const &arguments) -> CommandResult {
    std::string device_name;
    std::string mode_name;
    std::string password_literal;
    bool password_literal_provided = false;
    std::size_t index = 3;
    while (index < arguments.size()) {
        if (require_option(arguments, index, "--device", device_name)) {
            continue;
        }
        if (require_option(arguments, index, "--mode", mode_name)) {
            continue;
        }
        if (require_option(arguments, index, "--password-literal", password_literal)) {
            password_literal_provided = true;
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "unexpected or incomplete slurp acquire option",
                                          "apfs-poc slurp acquire --device <disk> --mode <mode> [--password-literal <string>]",
                                          "acquire"),
        };
    }
    std::optional<SlurpAcquireMode> mode = parse_slurp_acquire_mode(mode_name);
    if (device_name.empty() || !mode.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "slurp acquire requires --device <disk> and a supported --mode",
                                          "apfs-poc slurp acquire --device <disk> --mode <mode> [--password-literal <string>]",
                                          "acquire"),
        };
    }
    JsonValue payload = run_slurp_acquire_command(SlurpAcquireRequest {
        .device_name = device_name,
        .artifact_directory = artifact_directory(),
        .password_literal = password_literal,
        .password_literal_provided = password_literal_provided,
        .mode = *mode,
    });
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_slurp_analyze(std::vector<std::string> const &arguments) -> CommandResult {
    std::string device_name;
    std::string source_name;
    std::string task_name;
    std::size_t index = 3;
    while (index < arguments.size()) {
        if (require_option(arguments, index, "--device", device_name)) {
            continue;
        }
        if (require_option(arguments, index, "--source", source_name)) {
            continue;
        }
        if (require_option(arguments, index, "--task", task_name)) {
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "unexpected or incomplete slurp analyze option",
                                          "apfs-poc slurp analyze --device <disk> --source <source> --task <task>",
                                          "analyze"),
        };
    }
    std::optional<SlurpAnalyzeSource> source = parse_slurp_analyze_source(source_name);
    std::optional<SlurpAnalyzeTask> task = parse_slurp_analyze_task(task_name);
    if (device_name.empty() || !source.has_value() || !task.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "slurp analyze requires --device <disk>, --source <source>, and --task <task>",
                                          "apfs-poc slurp analyze --device <disk> --source <source> --task <task>",
                                          "analyze"),
        };
    }
    JsonValue payload = run_slurp_analyze_command(SlurpAnalyzeRequest {
        .device_name = device_name,
        .artifact_directory = artifact_directory(),
        .source = *source,
        .task = *task,
    });
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_internal_api_case(std::vector<std::string> const &arguments,
                              ProbeContext const &base_context) -> CommandResult {
    std::optional<ParsedApfsApiArguments> parsed = parse_apfs_api_arguments(arguments, 3, "--symbol");
    if (!parsed.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("internal",
                                          "internal api-case requires --symbol, --device, and --scenario",
                                          "apfs-poc internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]",
                                          "api-case"),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "internal";
    context.subcommand_name = "api-case";
    context.api_name = parsed->api_name;
    context.device_name = parsed->device_name;
    context.scenario_name = parsed->scenario_name;
    context.password_literal = parsed->password_literal;
    context.password_literal_provided = parsed->password_literal_provided;
    JsonValue payload = run_experimental_apfs_api_case(context);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_SOFTWARE : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

}  // namespace

auto handle_command(std::vector<std::string> const &arguments) -> CommandResult {
    if (arguments.size() < 2) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("unknown", "missing command", top_level_usage()),
        };
    }

    std::string const &command = arguments[1];
    ProbeContext base_context {
        .command_name = command,
        .subcommand_name = "",
        .device_name = "",
        .artifact_directory = artifact_directory(),
        .api_name = "",
        .scenario_name = "",
        .source_name = "",
        .mode_name = "",
        .task_name = "",
        .password_literal = "",
        .password_literal_provided = false,
        .first_argument_kind = "",
        .first_argument_value = "",
        .second_argument_kind = "",
    };

    if (command == "host") {
        if (arguments.size() < 3 || arguments[2] != "probe") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("host", "host requires the probe subcommand", "apfs-poc host probe"),
            };
        }
        return handle_host_probe(arguments, base_context);
    }

    if (command == "ondisk") {
        if (arguments.size() < 3 || arguments[2] != "parse") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("ondisk",
                                              "ondisk requires the parse subcommand",
                                              "apfs-poc ondisk parse --device <disk-or-image>"),
            };
        }
        return handle_ondisk_parse(arguments, base_context);
    }

    if (command == "device") {
        if (arguments.size() < 3 || (arguments[2] != "inspect" && arguments[2] != "stats")) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("device",
                                              "device requires the inspect or stats subcommand",
                                              "apfs-poc device inspect --device <disk> | apfs-poc device stats --device <disk>"),
            };
        }
        return handle_device_command(arguments, base_context, arguments[2] == "inspect");
    }

    if (command == "api") {
        if (arguments.size() < 3 || (arguments[2] != "run" && arguments[2] != "abi-matrix")) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("api",
                                              "api requires the run or abi-matrix subcommand",
                                              "apfs-poc api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>] | "
                                              "apfs-poc api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>"),
            };
        }
        return arguments[2] == "run"
            ? handle_api_run(arguments, base_context)
            : handle_api_abi_matrix(arguments, base_context);
    }

    if (command == "helper") {
        if (arguments.size() < 3 || (arguments[2] != "survey" && arguments[2] != "fsck-oracle")) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("helper",
                                              "helper requires the survey or fsck-oracle subcommand",
                                              "apfs-poc helper survey --device <disk> | apfs-poc helper fsck-oracle --device <disk> --password-literal <string>"),
            };
        }
        return arguments[2] == "survey"
            ? handle_helper_survey(arguments)
            : handle_helper_fsck_oracle(arguments);
    }

    if (command == "slurp") {
        if (arguments.size() < 3 || (arguments[2] != "acquire" && arguments[2] != "analyze")) {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("slurp",
                                              "slurp requires the acquire or analyze subcommand",
                                              "apfs-poc slurp acquire --device <disk> --mode <mode> [--password-literal <string>] | "
                                              "apfs-poc slurp analyze --device <disk> --source <source> --task <task>"),
            };
        }
        return arguments[2] == "acquire"
            ? handle_slurp_acquire(arguments)
            : handle_slurp_analyze(arguments);
    }

    if (command == "internal") {
        if (arguments.size() < 3 || arguments[2] != "api-case") {
            return CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("internal",
                                              "internal requires the api-case subcommand",
                                              "apfs-poc internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]"),
            };
        }
        return handle_internal_api_case(arguments, base_context);
    }

    return CommandResult {
        .exit_code = EX_USAGE,
        .payload = make_error_payload(command, "unknown command", top_level_usage()),
    };
}

}  // namespace apfs_poc
