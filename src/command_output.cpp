#include "command.h"

#include "artifact_writer.h"
#include "probe_util.h"

#include <filesystem>
#include <optional>
#include <sstream>
#include <string_view>
#include <variant>

namespace apfs_poc {

namespace {

auto object_ptr(JsonValue const &value) -> JsonValue::Object const * {
    try {
        return &value.as_object();
    } catch (std::bad_variant_access const &) {
        return nullptr;
    }
}

auto array_ptr(JsonValue const &value) -> JsonValue::Array const * {
    try {
        return &value.as_array();
    } catch (std::bad_variant_access const &) {
        return nullptr;
    }
}

auto find_field(JsonValue const &value, std::string_view field) -> JsonValue const * {
    auto const *object = object_ptr(value);
    if (object == nullptr) {
        return nullptr;
    }
    auto it = object->find(std::string(field));
    return it == object->end() ? nullptr : &it->second;
}

auto string_field(JsonValue const &value, std::string_view field, std::string fallback = {}) -> std::string {
    JsonValue const *child = find_field(value, field);
    return child == nullptr ? fallback : child->string_or(fallback);
}

auto int_field(JsonValue const &value, std::string_view field, long long fallback = 0) -> long long {
    JsonValue const *child = find_field(value, field);
    return child == nullptr ? fallback : child->int_or(fallback);
}

auto bool_field(JsonValue const &value, std::string_view field, bool fallback = false) -> bool {
    JsonValue const *child = find_field(value, field);
    return child == nullptr ? fallback : child->bool_or(fallback);
}

auto first_array_string(JsonValue const &value, std::string_view field) -> std::optional<std::string> {
    JsonValue const *child = find_field(value, field);
    auto const *array = child == nullptr ? nullptr : array_ptr(*child);
    if (array == nullptr) {
        return std::nullopt;
    }
    for (JsonValue const &item : *array) {
        std::string text = item.string_or();
        if (!text.empty()) {
            return text;
        }
    }
    return std::nullopt;
}

auto follow_path(JsonValue const &value, std::initializer_list<std::string_view> path) -> JsonValue const * {
    JsonValue const *current = &value;
    for (std::string_view key : path) {
        current = find_field(*current, key);
        if (current == nullptr) {
            return nullptr;
        }
    }
    return current;
}

auto string_at(JsonValue const &value,
               std::initializer_list<std::string_view> path,
               std::string fallback = {}) -> std::string {
    JsonValue const *field = follow_path(value, path);
    return field == nullptr ? fallback : field->string_or(fallback);
}

auto first_nonempty_string_at_paths(
    JsonValue const &value,
    std::initializer_list<std::initializer_list<std::string_view>> paths) -> std::optional<std::string> {
    for (auto const &path : paths) {
        std::string text = string_at(value, path);
        if (!text.empty()) {
            return text;
        }
    }
    return std::nullopt;
}

auto best_item_count(JsonValue const &value) -> std::optional<long long> {
    static constexpr std::initializer_list<std::initializer_list<std::string_view>> kPaths = {
        {"directory_structure", "flat_paths", "item_count"},
        {"flat_paths", "item_count"},
        {"filtered_flat_paths", "item_count"},
        {"fsroot_leaf_harvest", "flat_paths", "item_count"},
    };
    for (auto const &path : kPaths) {
        if (JsonValue const *field = follow_path(value, path); field != nullptr) {
            return field->int_or();
        }
    }
    if (JsonValue const *field = find_field(value, "item_count"); field != nullptr) {
        return field->int_or();
    }
    return std::nullopt;
}

auto first_ondisk_flat_paths(JsonValue const &payload) -> JsonValue const * {
    if (string_field(payload, "command") != "ondisk" || string_field(payload, "subcommand") != "parse") {
        return nullptr;
    }
    JsonValue const *volumes_value = find_field(payload, "volumes");
    auto const *volumes = volumes_value == nullptr ? nullptr : array_ptr(*volumes_value);
    if (volumes == nullptr) {
        return nullptr;
    }
    for (JsonValue const &volume : *volumes) {
        if (JsonValue const *flat_paths = follow_path(volume, {"root_tree", "flat_paths"}); flat_paths != nullptr) {
            return flat_paths;
        }
    }
    return nullptr;
}

auto direct_helper_timeout_count(JsonValue const &value) -> long long {
    JsonValue const *attempts_value = find_field(value, "helper_attempts");
    auto const *attempts = attempts_value == nullptr ? nullptr : array_ptr(*attempts_value);
    if (attempts == nullptr) {
        return 0;
    }
    long long count = 0;
    for (JsonValue const &attempt : *attempts) {
        if (bool_field(attempt, "timed_out")) {
            ++count;
        }
    }
    return count;
}

auto apfs_api_runtime_root(JsonValue const &payload) -> JsonValue const & {
    JsonValue const *runtime_case = find_field(payload, "runtime_case");
    JsonValue const *parsed_child = runtime_case == nullptr ? nullptr : find_field(*runtime_case, "parsed_child_result");
    return parsed_child == nullptr ? payload : *parsed_child;
}

auto known_error(JsonValue const &payload) -> std::optional<std::string> {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    if (auto error = first_nonempty_string_at_paths(payload, {
            {"error"},
            {"flat_paths", "error"},
            {"directory_structure", "flat_paths", "error"},
        });
        error.has_value()) {
        return error;
    }
    if (&runtime != &payload) {
        if (auto error = first_nonempty_string_at_paths(runtime, {
                {"error"},
                {"flat_paths", "error"},
                {"directory_structure", "flat_paths", "error"},
            });
            error.has_value()) {
            return error;
        }
    }
    if (JsonValue const *flat_paths = first_ondisk_flat_paths(payload); flat_paths != nullptr) {
        std::string error = string_field(*flat_paths, "error");
        if (!error.empty()) {
            return error;
        }
    }
    return std::nullopt;
}

auto known_blocked_reason(JsonValue const &payload) -> std::optional<std::string> {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    if (auto reason = first_nonempty_string_at_paths(payload, {
            {"blocked_reason"},
            {"flat_paths", "blocked_reason"},
            {"directory_structure", "flat_paths", "blocked_reason"},
        });
        reason.has_value()) {
        return reason;
    }
    if (&runtime != &payload) {
        if (auto reason = first_nonempty_string_at_paths(runtime, {
                {"blocked_reason"},
                {"flat_paths", "blocked_reason"},
                {"directory_structure", "flat_paths", "blocked_reason"},
            });
            reason.has_value()) {
            return reason;
        }
    }
    if (auto reason = first_array_string(payload, "blocked_reasons"); reason.has_value()) {
        return reason;
    }
    if (&runtime != &payload) {
        if (auto reason = first_array_string(runtime, "blocked_reasons"); reason.has_value()) {
            return reason;
        }
    }
    return std::nullopt;
}

auto known_partial_reason(JsonValue const &payload) -> std::optional<std::string> {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    if (auto reason = first_nonempty_string_at_paths(payload, {
            {"partial_reason"},
            {"current_view_selection_partial_reason"},
            {"flat_paths", "partial_reason"},
            {"directory_structure", "flat_paths", "partial_reason"},
        });
        reason.has_value()) {
        return reason;
    }
    if (&runtime != &payload) {
        if (auto reason = first_nonempty_string_at_paths(runtime, {
                {"partial_reason"},
                {"current_view_selection_partial_reason"},
                {"flat_paths", "partial_reason"},
                {"directory_structure", "flat_paths", "partial_reason"},
            });
            reason.has_value()) {
            return reason;
        }
    }
    if (JsonValue const *flat_paths = first_ondisk_flat_paths(payload); flat_paths != nullptr) {
        std::string reason = string_field(*flat_paths, "partial_reason");
        if (!reason.empty()) {
            return reason;
        }
    }
    return std::nullopt;
}

auto nonempty_or(std::string value, std::string fallback) -> std::string {
    return value.empty() ? fallback : value;
}

auto summary_for_probe(JsonValue const &payload) -> std::string {
    JsonValue const *framework = find_field(payload, "framework_probe");
    JsonValue const *sandbox = find_field(payload, "sandbox_probe");
    JsonValue const *tools = find_field(payload, "apple_tool_reference");

    bool framework_ok = framework != nullptr &&
                        !first_array_string(*framework, "blocked_reasons").has_value();
    bool sandbox_ok = sandbox != nullptr &&
                      !first_array_string(*sandbox, "blocked_reasons").has_value();

    auto tool_state = [&](char const *name) -> std::string {
        JsonValue const *tool = tools == nullptr ? nullptr : find_field(*tools, name);
        if (tool == nullptr) {
            return "unknown";
        }
        return bool_field(*tool, "exists") && bool_field(*tool, "executable") ? "ok" : "blocked";
    };

    std::ostringstream stream;
    stream << "framework=" << (framework_ok ? "ok" : "blocked")
           << " sandbox=" << (sandbox_ok ? "ok" : "blocked")
           << " slurpAPFSMeta=" << tool_state("slurpAPFSMeta")
           << " apfs_stats=" << tool_state("apfs_stats");
    return stream.str();
}

auto summary_for_parse_ondisk(JsonValue const &payload) -> std::string {
    std::ostringstream stream;
    stream << "parser_mode=" << nonempty_or(string_field(payload, "parser_mode"), "unknown");

    long long volume_count = 0;
    std::string flat_paths_status = "unavailable";
    long long flat_paths_item_count = 0;
    if (JsonValue const *volumes_value = find_field(payload, "volumes"); volumes_value != nullptr) {
        if (auto const *volumes = array_ptr(*volumes_value); volumes != nullptr) {
            volume_count = static_cast<long long>(volumes->size());
            for (JsonValue const &volume : *volumes) {
                JsonValue const *flat_paths = follow_path(volume, {"root_tree", "flat_paths"});
                if (flat_paths == nullptr) {
                    continue;
                }
                flat_paths_status = nonempty_or(string_field(*flat_paths, "status"), "unknown");
                flat_paths_item_count = int_field(*flat_paths, "item_count");
                break;
            }
        }
    }
    stream << " volumes=" << volume_count
           << " flat_paths=" << flat_paths_status;
    if (flat_paths_status != "unavailable") {
        stream << " item_count=" << flat_paths_item_count;
    }
    if (auto error = known_error(payload); error.has_value()) {
        stream << " error=" << *error;
    }
    return stream.str();
}

auto summary_for_inspect(JsonValue const &payload) -> std::string {
    JsonValue const *device_probe = find_field(payload, "device_probe");
    JsonValue const *mount_context = find_field(payload, "mount_context");
    JsonValue const *readonly = find_field(payload, "readonly_private_api");

    std::string device_state = "unknown";
    if (device_probe != nullptr) {
        if (!bool_field(*device_probe, "exists")) {
            device_state = "missing";
        } else if (!bool_field(*device_probe, "readable")) {
            device_state = "unreadable";
        } else {
            device_state = "ok";
        }
    }

    long long mount_count = 0;
    if (mount_context != nullptr) {
        if (auto const *mounts = array_ptr(*mount_context); mounts != nullptr) {
            mount_count = static_cast<long long>(mounts->size());
        }
    }

    std::ostringstream stream;
    stream << "device_probe=" << device_state
           << " mounts=" << mount_count
           << " readonly_private_api=" << (readonly == nullptr ? "unknown" : nonempty_or(string_field(*readonly, "status"), "unknown"));
    return stream.str();
}

auto summary_for_stats(JsonValue const &payload) -> std::string {
    JsonValue const *stats = find_field(payload, "apfs_statistics_process_container");
    std::string container_resolution = "unresolved";
    std::string stats_status = "unknown";
    std::string container_name;
    if (stats != nullptr) {
        stats_status = nonempty_or(string_field(*stats, "status"), "unknown");
        container_name = string_field(*stats, "container_bsd_name");
        if (!container_name.empty()) {
            container_resolution = "ok";
        } else if (find_field(*stats, "container_resolution") != nullptr) {
            container_resolution = "attempted";
        }
    }

    std::ostringstream stream;
    stream << "container_resolution=" << container_resolution
           << " stats=" << stats_status;
    if (!container_name.empty()) {
        stream << " container=" << container_name;
    }
    return stream.str();
}

auto summary_for_apfs_api(JsonValue const &payload) -> std::string {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    std::ostringstream stream;
    stream << "runtime=" << nonempty_or(string_field(runtime, "status"), nonempty_or(string_field(payload, "status"), "unknown"));
    std::string phase = string_field(runtime, "phase");
    if (phase.empty()) {
        phase = string_field(payload, "phase");
    }
    if (!phase.empty()) {
        stream << " phase=" << phase;
    }
    if (auto item_count = best_item_count(runtime); item_count.has_value()) {
        stream << " item_count=" << *item_count;
    } else if (auto item_count = best_item_count(payload); item_count.has_value()) {
        stream << " item_count=" << *item_count;
    }
    if (auto blocked_reason = known_blocked_reason(payload); blocked_reason.has_value()) {
        stream << " blocked_reason=" << *blocked_reason;
    } else if (auto error = known_error(payload); error.has_value()) {
        stream << " error=" << *error;
    } else {
        std::string runtime_summary = string_field(runtime, "summary");
        if (!runtime_summary.empty()) {
            stream << " summary=" << runtime_summary;
        }
    }
    return stream.str();
}

auto summary_for_experimental_abi_matrix(JsonValue const &payload) -> std::string {
    std::ostringstream stream;
    stream << "symbol_found=" << (bool_field(payload, "symbol_found") ? "true" : "false")
           << " arg1_kind=" << nonempty_or(string_field(payload, "arg1_kind"), "unknown")
           << " arg2_kind=" << nonempty_or(string_field(payload, "arg2_kind"), "unknown")
           << " runtime=" << nonempty_or(string_field(payload, "status"), "unknown");
    if (auto error = known_error(payload); error.has_value()) {
        stream << " error=" << *error;
    }
    return stream.str();
}

auto generic_summary(JsonValue const &payload) -> std::string {
    if (string_field(payload, "error") == "scenario_moved_to_another_command") {
        std::string replacement = string_field(payload, "replacement_command");
        if (!replacement.empty()) {
            return "replacement=" + replacement;
        }
    }
    if (auto error = known_error(payload); error.has_value()) {
        return "error=" + *error;
    }
    if (auto blocked_reason = known_blocked_reason(payload); blocked_reason.has_value()) {
        return "blocked_reason=" + *blocked_reason;
    }
    std::string summary = string_field(payload, "summary");
    if (!summary.empty()) {
        return "summary=" + summary;
    }
    return "no additional summary available";
}

auto command_summary(JsonValue const &payload) -> std::string {
    if (find_field(payload, "usage") != nullptr) {
        return generic_summary(payload);
    }
    std::string const command = string_field(payload, "command", "unknown");
    std::string const subcommand = string_field(payload, "subcommand");
    if (command == "host" && subcommand == "probe") {
        return summary_for_probe(payload);
    }
    if (command == "ondisk" && subcommand == "parse") {
        return summary_for_parse_ondisk(payload);
    }
    if (command == "device" && subcommand == "inspect") {
        return summary_for_inspect(payload);
    }
    if (command == "device" && subcommand == "stats") {
        return summary_for_stats(payload);
    }
    if ((command == "api" && subcommand == "run") ||
        command == "slurp" ||
        command == "helper" ||
        (command == "internal" && subcommand == "api-case")) {
        return summary_for_apfs_api(payload);
    }
    if (command == "api" && subcommand == "abi-matrix") {
        return summary_for_experimental_abi_matrix(payload);
    }
    return generic_summary(payload);
}

auto is_usage_error(JsonValue const &payload) -> bool {
    return find_field(payload, "usage") != nullptr;
}

auto default_artifact_directory() -> std::string {
    return (std::filesystem::current_path() / "data" / "apfs-research").string();
}

auto fallback_artifact_filename(JsonValue const &payload) -> std::string {
    std::string const command = nonempty_or(string_field(payload, "command"), "unknown");
    std::string const subcommand = string_field(payload, "subcommand");
    if (command == "internal" && subcommand == "api-case") {
        return "apfs-api-experimental-" +
               sanitize_file_component(nonempty_or(string_field(payload, "api"), "unknown")) + "-" +
               sanitize_file_component(nonempty_or(string_field(payload, "device"), "unknown")) + "-" +
               sanitize_file_component(nonempty_or(string_field(payload, "scenario"), "unknown")) + ".json";
    }
    if (command == "api" && subcommand == "abi-matrix") {
        return "abi-matrix-experimental-" +
               sanitize_file_component(nonempty_or(string_field(payload, "api"), "unknown")) + "-" +
               sanitize_file_component(nonempty_or(string_field(payload, "device"), "unknown")) + "-" +
               sanitize_file_component(nonempty_or(string_field(payload, "arg1_kind"), "unknown")) + "-" +
               sanitize_file_component(nonempty_or(string_field(payload, "arg2_kind"), "unknown")) + ".json";
    }
    std::string identity = sanitize_file_component(command);
    if (!subcommand.empty()) {
        identity += "-" + sanitize_file_component(subcommand);
    }
    return identity + "-cli-output.json";
}

auto has_partial(JsonValue const &payload) -> bool {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    if (bool_field(payload, "partial")) {
        return true;
    }
    if (JsonValue const *flat_paths = find_field(payload, "flat_paths");
        flat_paths != nullptr && bool_field(*flat_paths, "partial")) {
        return true;
    }
    if (JsonValue const *flat_paths = follow_path(payload, {"directory_structure", "flat_paths"});
        flat_paths != nullptr && bool_field(*flat_paths, "partial")) {
        return true;
    }
    if (JsonValue const *flat_paths = first_ondisk_flat_paths(payload);
        flat_paths != nullptr && bool_field(*flat_paths, "partial")) {
        return true;
    }
    if (&runtime != &payload) {
        if (bool_field(runtime, "partial")) {
            return true;
        }
        if (JsonValue const *flat_paths = find_field(runtime, "flat_paths");
            flat_paths != nullptr && bool_field(*flat_paths, "partial")) {
            return true;
        }
        if (JsonValue const *flat_paths = follow_path(runtime, {"directory_structure", "flat_paths"});
            flat_paths != nullptr && bool_field(*flat_paths, "partial")) {
            return true;
        }
    }
    return bool_field(payload, "current_view_selection_timed_out") ||
           bool_field(payload, "selection_timed_out") ||
           bool_field(payload, "timeout_exceeded") ||
           (&runtime != &payload &&
            (bool_field(runtime, "current_view_selection_timed_out") ||
             bool_field(runtime, "selection_timed_out") ||
             bool_field(runtime, "timeout_exceeded")));
}

auto timeout_reason(JsonValue const &payload) -> std::optional<std::string> {
    JsonValue const &runtime = apfs_api_runtime_root(payload);
    long long timed_out_helper_attempts = direct_helper_timeout_count(payload);
    if (&runtime != &payload) {
        timed_out_helper_attempts += direct_helper_timeout_count(runtime);
    }
    if (timed_out_helper_attempts > 0) {
        return "helper_timeout count=" + std::to_string(timed_out_helper_attempts);
    }
    bool const selection_timed_out =
        bool_field(payload, "current_view_selection_timed_out") ||
        bool_field(payload, "selection_timed_out") ||
        (&runtime != &payload &&
         (bool_field(runtime, "current_view_selection_timed_out") ||
          bool_field(runtime, "selection_timed_out")));
    if (selection_timed_out) {
        if (auto reason = known_partial_reason(payload); reason.has_value()) {
            return reason;
        }
        return "current_view_selection_timeout_exceeded";
    }
    if (bool_field(payload, "timeout_exceeded") ||
        (&runtime != &payload && bool_field(runtime, "timeout_exceeded"))) {
        return "timeout_exceeded";
    }
    return std::nullopt;
}

auto warning_or_error_reason(JsonValue const &payload) -> std::string {
    std::string const status = string_field(payload, "status", "error");
    std::string const error_kind = string_field(payload, "error");
    if (error_kind == "scenario_moved_to_another_command") {
        std::string replacement = string_field(payload, "replacement_command");
        if (!replacement.empty()) {
            return replacement;
        }
    }
    if (status == "error") {
        if (auto error = known_error(payload); error.has_value()) {
            return *error;
        }
    }
    if (auto timeout = timeout_reason(payload); timeout.has_value()) {
        return *timeout;
    }
    if (status == "blocked") {
        if (auto blocked_reason = known_blocked_reason(payload); blocked_reason.has_value()) {
            return *blocked_reason;
        }
        if (auto error = known_error(payload); error.has_value()) {
            return *error;
        }
        return "blocked";
    }
    if (has_partial(payload)) {
        if (auto partial_reason = known_partial_reason(payload); partial_reason.has_value()) {
            return *partial_reason;
        }
        return "partial result";
    }
    if (auto error = known_error(payload); error.has_value()) {
        return *error;
    }
    std::string summary = string_field(payload, "summary");
    if (!summary.empty()) {
        return summary;
    }
    return "non-normal result";
}

auto should_write_stderr(JsonValue const &payload) -> bool {
    std::string const status = string_field(payload, "status", "error");
    return status == "blocked" || status == "error" || has_partial(payload) || timeout_reason(payload).has_value();
}

auto stderr_severity(JsonValue const &payload) -> std::string {
    return string_field(payload, "status", "error") == "error" ? "error" : "warning";
}

}  // namespace

auto finalize_command_result(CommandResult &result) -> void {
    auto &root = result.payload.as_object();
    if (root.find("artifact_path") != root.end() && !root.at("artifact_path").string_or().empty()) {
        return;
    }
    if (is_usage_error(result.payload)) {
        return;
    }
    std::string artifact_directory = string_field(result.payload, "artifact_directory");
    if (artifact_directory.empty()) {
        artifact_directory = default_artifact_directory();
        root["artifact_directory"] = artifact_directory;
    }
    std::string const artifact_file_name = fallback_artifact_filename(result.payload);
    (void)stamp_and_write_json_artifact(result.payload, artifact_directory, artifact_file_name);
}

auto render_command_output(CommandResult const &result) -> RenderedCommandOutput {
    RenderedCommandOutput rendered;
    if (is_usage_error(result.payload)) {
        std::ostringstream stdout_stream;
        stdout_stream << "error: " << nonempty_or(string_field(result.payload, "error"), "usage error")
                      << '\n'
                      << "usage: " << nonempty_or(string_field(result.payload, "usage"), "unavailable");
        rendered.stdout_text = stdout_stream.str();
        return rendered;
    }

    std::string const command = nonempty_or(string_field(result.payload, "command"), "unknown");
    std::string const subcommand = string_field(result.payload, "subcommand");
    std::string const status = nonempty_or(string_field(result.payload, "status"), "error");
    std::string const artifact_path = nonempty_or(string_field(result.payload, "artifact_path"), "unavailable");
    std::string const command_display =
        subcommand.empty() ? command : command + " " + subcommand;

    std::ostringstream stdout_stream;
    stdout_stream << "command: " << command_display << '\n'
                  << "status: " << status << '\n'
                  << "artifact_path: " << artifact_path << '\n'
                  << "summary: " << command_summary(result.payload);

    std::string const device = string_field(result.payload, "device");
    if (!device.empty()) {
        stdout_stream << '\n' << "device: " << device;
    }
    std::string const api = string_field(result.payload, "api");
    if (!api.empty()) {
        stdout_stream << '\n' << "api: " << api;
    }
    std::string const mode = string_field(result.payload, "mode");
    if (!mode.empty()) {
        stdout_stream << '\n' << "mode: " << mode;
    }
    std::string const source = string_field(result.payload, "source");
    if (!source.empty()) {
        stdout_stream << '\n' << "source: " << source;
    }
    std::string const task = string_field(result.payload, "task");
    if (!task.empty()) {
        stdout_stream << '\n' << "task: " << task;
    }
    std::string const scenario = string_field(result.payload, "scenario");
    if (!scenario.empty()) {
        stdout_stream << '\n' << "scenario: " << scenario;
    }
    rendered.stdout_text = stdout_stream.str();

    if (should_write_stderr(result.payload)) {
        std::ostringstream stderr_stream;
        stderr_stream << "severity: " << stderr_severity(result.payload) << '\n'
                      << "command: " << command_display << '\n'
                      << "status: " << status << '\n'
                      << "artifact_path: " << artifact_path << '\n'
                      << "reason: " << warning_or_error_reason(result.payload);
        rendered.stderr_text = stderr_stream.str();
    }

    return rendered;
}

}  // namespace apfs_poc
