#include "command.h"

#include "ondisk.h"
#include "probe.h"
#include "slurp_service.h"

#include <sysexits.h>

#include <chrono>
#include <filesystem>
#include <limits>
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

struct ParsedGlobalArguments {
    std::vector<std::string> command_arguments;
    std::string artifact_directory;
    std::optional<std::string> error;
};

auto top_level_usage() -> std::string {
    return "apfs-poc [--artifact-dir <dir>] <command> [options]; commands: "
           "host probe | "
           "ondisk parse --device <disk-or-image> [--timeout <seconds>] | "
           "device inspect --device <disk> | "
           "device stats --device <disk> | "
           "api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>] | "
           "api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind> | "
           "helper survey --device <disk> | "
           "helper fsck-oracle --device <disk> --password-literal <string> | "
           "slurp acquire --device <disk> --mode <mode> [--password-literal <string>] [--timeout <seconds>] [--slurp-output-dir <dir>] | "
           "slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>] | "
           "internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]";
}

auto artifact_directory() -> std::string {
    return (std::filesystem::current_path() / "data" / "apfs-research").string();
}

auto resolve_artifact_directory(std::string const &directory) -> std::string {
    std::filesystem::path path(directory);
    if (path.is_relative()) {
        path = std::filesystem::current_path() / path;
    }
    return path.lexically_normal().string();
}

auto slurp_acquire_usage() -> char const * {
    return "apfs-poc slurp acquire --device <disk> --mode <mode> "
           "[--password-literal <string>] [--timeout <seconds>] [--slurp-output-dir <dir>]";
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

auto parse_global_arguments(std::vector<std::string> const &arguments) -> ParsedGlobalArguments {
    ParsedGlobalArguments parsed;
    parsed.artifact_directory = artifact_directory();
    if (arguments.empty()) {
        parsed.command_arguments = arguments;
        return parsed;
    }

    parsed.command_arguments.push_back(arguments.front());
    bool artifact_directory_seen = false;
    std::size_t index = 1;
    while (index < arguments.size() && arguments[index] == "--artifact-dir") {
        if (artifact_directory_seen) {
            parsed.error = "--artifact-dir may only be specified once";
            return parsed;
        }
        artifact_directory_seen = true;
        if (index + 1 >= arguments.size() || arguments[index + 1].empty()) {
            parsed.error = "--artifact-dir requires a non-empty directory";
            return parsed;
        }
        parsed.artifact_directory = resolve_artifact_directory(arguments[index + 1]);
        index += 2;
    }

    parsed.command_arguments.insert(parsed.command_arguments.end(),
                                    arguments.begin() + static_cast<std::ptrdiff_t>(index),
                                    arguments.end());
    return parsed;
}

auto with_artifact_directory(CommandResult result, std::string const &artifact_directory_value) -> CommandResult {
    auto &root = result.payload.as_object();
    if (root.find("artifact_path") == root.end() || root.at("artifact_path").string_or().empty()) {
        root["artifact_directory"] = artifact_directory_value;
    }
    return result;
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

auto parse_timeout_option(std::vector<std::string> const &arguments,
                          std::size_t &index,
                          std::optional<std::chrono::seconds> &timeout,
                          std::string &error) -> bool {
    if (arguments[index] != "--timeout") {
        return false;
    }
    if (timeout.has_value()) {
        error = "--timeout may only be specified once";
        return false;
    }
    if (index + 1 >= arguments.size()) {
        error = "--timeout requires a positive integer number of seconds";
        return false;
    }
    std::string const &raw_value = arguments[index + 1];
    if (raw_value.empty()) {
        error = "--timeout requires a positive integer number of seconds";
        return false;
    }
    long long seconds = 0;
    for (char const character : raw_value) {
        if (character < '0' || character > '9') {
            error = "--timeout requires a positive integer number of seconds";
            return false;
        }
        long long const digit = static_cast<long long>(character - '0');
        if (seconds > (std::numeric_limits<long long>::max() - digit) / 10) {
            error = "--timeout value is too large";
            return false;
        }
        seconds = seconds * 10 + digit;
    }
    if (seconds <= 0) {
        error = "--timeout requires a positive integer number of seconds";
        return false;
    }
    timeout = std::chrono::seconds(seconds);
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
    std::string device_name;
    std::optional<std::chrono::seconds> timeout;
    std::size_t index = 3;
    while (index < arguments.size()) {
        if (require_option(arguments, index, "--device", device_name)) {
            continue;
        }
        std::string timeout_error;
        if (arguments[index] == "--timeout") {
            if (!parse_timeout_option(arguments, index, timeout, timeout_error)) {
                return CommandResult {
                    .exit_code = EX_USAGE,
                    .payload = make_error_payload("ondisk",
                                                  timeout_error,
                                                  "apfs-poc ondisk parse --device <disk-or-image> [--timeout <seconds>]",
                                                  "parse"),
                };
            }
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("ondisk",
                                          "unexpected or incomplete ondisk parse option",
                                          "apfs-poc ondisk parse --device <disk-or-image> [--timeout <seconds>]",
                                          "parse"),
        };
    }
    if (device_name.empty()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("ondisk",
                                          "ondisk parse requires --device <disk-or-image>",
                                          "apfs-poc ondisk parse --device <disk-or-image> [--timeout <seconds>]",
                                          "parse"),
        };
    }
    ProbeContext context = base_context;
    context.command_name = "ondisk";
    context.subcommand_name = "parse";
    context.device_name = device_name;
    context.timeout = timeout;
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

auto handle_helper_survey(std::vector<std::string> const &arguments,
                          std::string const &artifact_directory_value) -> CommandResult {
    if (arguments.size() != 5 || arguments[3] != "--device") {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("helper",
                                          "helper survey requires --device <disk>",
                                          "apfs-poc helper survey --device <disk>",
                                          "survey"),
        };
    }
    JsonValue payload = run_helper_survey_command(arguments[4], artifact_directory_value);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_helper_fsck_oracle(std::vector<std::string> const &arguments,
                               std::string const &artifact_directory_value) -> CommandResult {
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
                                                       artifact_directory_value,
                                                       password_literal,
                                                       password_literal_provided);
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_slurp_acquire(std::vector<std::string> const &arguments,
                          std::string const &artifact_directory_value) -> CommandResult {
    std::string device_name;
    std::string mode_name;
    std::string password_literal;
    bool password_literal_provided = false;
    std::optional<std::chrono::seconds> timeout;
    std::optional<std::string> slurp_output_parent_directory;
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
        std::string timeout_error;
        if (arguments[index] == "--timeout") {
            if (!parse_timeout_option(arguments, index, timeout, timeout_error)) {
                return CommandResult {
                    .exit_code = EX_USAGE,
                    .payload = make_error_payload("slurp",
                                                  timeout_error,
                                                  slurp_acquire_usage(),
                                                  "acquire"),
                };
            }
            continue;
        }
        if (arguments[index] == "--slurp-output-dir") {
            if (slurp_output_parent_directory.has_value()) {
                return CommandResult {
                    .exit_code = EX_USAGE,
                    .payload = make_error_payload("slurp",
                                                  "--slurp-output-dir may only be specified once",
                                                  slurp_acquire_usage(),
                                                  "acquire"),
                };
            }
            if (index + 1 >= arguments.size() || arguments[index + 1].empty()) {
                return CommandResult {
                    .exit_code = EX_USAGE,
                    .payload = make_error_payload("slurp",
                                                  "--slurp-output-dir requires a non-empty directory",
                                                  slurp_acquire_usage(),
                                                  "acquire"),
                };
            }
            slurp_output_parent_directory = resolve_artifact_directory(arguments[index + 1]);
            index += 2;
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "unexpected or incomplete slurp acquire option",
                                          slurp_acquire_usage(),
                                          "acquire"),
        };
    }
    std::optional<SlurpAcquireMode> mode = parse_slurp_acquire_mode(mode_name);
    if (device_name.empty() || !mode.has_value()) {
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "slurp acquire requires --device <disk> and a supported --mode",
                                          slurp_acquire_usage(),
                                          "acquire"),
        };
    }
    JsonValue payload = run_slurp_acquire_command(SlurpAcquireRequest {
        .device_name = device_name,
        .artifact_directory = artifact_directory_value,
        .password_literal = password_literal,
        .password_literal_provided = password_literal_provided,
        .mode = *mode,
        .timeout = timeout,
        .slurp_output_parent_directory = slurp_output_parent_directory,
    });
    std::string const status = payload.as_object().at("status").string_or("error");
    int exit_code = status == "error" ? EX_NOINPUT : (status == "blocked" ? 1 : 0);
    return CommandResult {.exit_code = exit_code, .payload = std::move(payload)};
}

auto handle_slurp_analyze(std::vector<std::string> const &arguments,
                          std::string const &artifact_directory_value) -> CommandResult {
    std::string device_name;
    std::string source_name;
    std::string task_name;
    std::optional<std::chrono::seconds> timeout;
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
        std::string timeout_error;
        if (arguments[index] == "--timeout") {
            if (!parse_timeout_option(arguments, index, timeout, timeout_error)) {
                return CommandResult {
                    .exit_code = EX_USAGE,
                    .payload = make_error_payload("slurp",
                                                  timeout_error,
                                                  "apfs-poc slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>]",
                                                  "analyze"),
                };
            }
            continue;
        }
        return CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("slurp",
                                          "unexpected or incomplete slurp analyze option",
                                          "apfs-poc slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>]",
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
                                          "apfs-poc slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>]",
                                          "analyze"),
        };
    }
    JsonValue payload = run_slurp_analyze_command(SlurpAnalyzeRequest {
        .device_name = device_name,
        .artifact_directory = artifact_directory_value,
        .source = *source,
        .task = *task,
        .timeout = timeout,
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
    ParsedGlobalArguments const parsed_global = parse_global_arguments(arguments);
    auto finish = [&](CommandResult result) -> CommandResult {
        return with_artifact_directory(std::move(result), parsed_global.artifact_directory);
    };
    if (parsed_global.error.has_value()) {
        return finish(CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("unknown", *parsed_global.error, top_level_usage()),
        });
    }

    std::vector<std::string> const &command_arguments = parsed_global.command_arguments;
    if (command_arguments.size() < 2) {
        return finish(CommandResult {
            .exit_code = EX_USAGE,
            .payload = make_error_payload("unknown", "missing command", top_level_usage()),
        });
    }

    std::string const &command = command_arguments[1];
    ProbeContext base_context {
        .command_name = command,
        .subcommand_name = "",
        .device_name = "",
        .artifact_directory = parsed_global.artifact_directory,
        .api_name = "",
        .scenario_name = "",
        .source_name = "",
        .mode_name = "",
        .task_name = "",
        .password_literal = "",
        .password_literal_provided = false,
        .timeout = std::nullopt,
        .first_argument_kind = "",
        .first_argument_value = "",
        .second_argument_kind = "",
    };

    if (command == "host") {
        if (command_arguments.size() < 3 || command_arguments[2] != "probe") {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("host", "host requires the probe subcommand", "apfs-poc host probe"),
            });
        }
        return finish(handle_host_probe(command_arguments, base_context));
    }

    if (command == "ondisk") {
        if (command_arguments.size() < 3 || command_arguments[2] != "parse") {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("ondisk",
                                              "ondisk requires the parse subcommand",
                                              "apfs-poc ondisk parse --device <disk-or-image> [--timeout <seconds>]"),
            });
        }
        return finish(handle_ondisk_parse(command_arguments, base_context));
    }

    if (command == "device") {
        if (command_arguments.size() < 3 || (command_arguments[2] != "inspect" && command_arguments[2] != "stats")) {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("device",
                                              "device requires the inspect or stats subcommand",
                                              "apfs-poc device inspect --device <disk> | apfs-poc device stats --device <disk>"),
            });
        }
        return finish(handle_device_command(command_arguments, base_context, command_arguments[2] == "inspect"));
    }

    if (command == "api") {
        if (command_arguments.size() < 3 || (command_arguments[2] != "run" && command_arguments[2] != "abi-matrix")) {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("api",
                                              "api requires the run or abi-matrix subcommand",
                                              "apfs-poc api run --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>] | "
                                              "apfs-poc api abi-matrix --symbol <symbol> --device <disk> --arg1-kind <kind> --arg1-value <value> --arg2-kind <kind>"),
            });
        }
        return finish(command_arguments[2] == "run"
            ? handle_api_run(command_arguments, base_context)
            : handle_api_abi_matrix(command_arguments, base_context));
    }

    if (command == "helper") {
        if (command_arguments.size() < 3 ||
            (command_arguments[2] != "survey" && command_arguments[2] != "fsck-oracle")) {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("helper",
                                              "helper requires the survey or fsck-oracle subcommand",
                                              "apfs-poc helper survey --device <disk> | apfs-poc helper fsck-oracle --device <disk> --password-literal <string>"),
            });
        }
        return finish(command_arguments[2] == "survey"
            ? handle_helper_survey(command_arguments, parsed_global.artifact_directory)
            : handle_helper_fsck_oracle(command_arguments, parsed_global.artifact_directory));
    }

    if (command == "slurp") {
        if (command_arguments.size() < 3 ||
            (command_arguments[2] != "acquire" && command_arguments[2] != "analyze")) {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("slurp",
                                              "slurp requires the acquire or analyze subcommand",
                                              std::string(slurp_acquire_usage()) + " | "
                                              "apfs-poc slurp analyze --device <disk> --source <source> --task <task> [--timeout <seconds>]"),
            });
        }
        return finish(command_arguments[2] == "acquire"
            ? handle_slurp_acquire(command_arguments, parsed_global.artifact_directory)
            : handle_slurp_analyze(command_arguments, parsed_global.artifact_directory));
    }

    if (command == "internal") {
        if (command_arguments.size() < 3 || command_arguments[2] != "api-case") {
            return finish(CommandResult {
                .exit_code = EX_USAGE,
                .payload = make_error_payload("internal",
                                              "internal requires the api-case subcommand",
                                              "apfs-poc internal api-case --symbol <symbol> --device <disk> --scenario <scenario> [--password-literal <string>]"),
            });
        }
        return finish(handle_internal_api_case(command_arguments, base_context));
    }

    return finish(CommandResult {
        .exit_code = EX_USAGE,
        .payload = make_error_payload(command, "unknown command", top_level_usage()),
    });
}

}  // namespace apfs_poc
