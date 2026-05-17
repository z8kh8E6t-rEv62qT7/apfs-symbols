#include "probe_internal.h"

#include "artifact_writer.h"

namespace apfs_poc {
namespace { using namespace probe_internal; }

auto run_probe(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["status"] = "ok";
    root["blocked"] = false;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;
    root["framework_probe"] = framework_probe_json();
    root["sandbox_probe"] = sandbox_probe_json();

    JsonValue tools = JsonValue::object();
    tools.as_object()["slurpAPFSMeta"] =
        tool_status_json("/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta");
    tools.as_object()["apfs_stats"] =
        tool_status_json("/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_stats");
    root["apple_tool_reference"] = std::move(tools);

    JsonValue blocked = JsonValue::array();
    JsonValue const &framework = root["framework_probe"];
    for (auto const &value : framework.as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(value);
    }
    JsonValue const &sandbox = root["sandbox_probe"];
    for (auto const &value : sandbox.as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(value);
    }

    if (!blocked.as_array().empty()) {
        root["status"] = "blocked";
        root["blocked"] = true;
        root["blocked_reasons"] = blocked;
    } else {
        root["blocked_reasons"] = JsonValue::array();
    }

    (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "probe-latest.json");
    return payload;
}

auto run_inspect(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    if (context.device_name.empty()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device name is empty";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "inspect-empty-device.json");
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();

    JsonValue blocked = JsonValue::array();
    if (!std::filesystem::exists(std::filesystem::path("/dev") / context.device_name)) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device does not exist";
        blocked.as_array().emplace_back("Requested device node was not found");
        root["blocked_reasons"] = std::move(blocked);
        (void)stamp_and_write_json_artifact(
            payload,
            context.artifact_directory,
            "inspect-" + context.device_name + ".json");
        return payload;
    }

    bool const permission_blocked = (access((std::filesystem::path("/dev") / context.device_name).c_str(), R_OK) != 0);
    if (permission_blocked) {
        blocked.as_array().emplace_back("Device node is not readable in the current execution context");
    }

    root["readonly_private_api"] = readonly_api_probe_json(context.device_name, permission_blocked);

    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    if (blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else {
        root["status"] = "blocked";
        root["blocked"] = true;
    }

    root["blocked_reasons"] = blocked;
    (void)stamp_and_write_json_artifact(
        payload,
        context.artifact_directory,
        "inspect-" + context.device_name + ".json");
    return payload;
}

auto run_stats(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    if (context.device_name.empty()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device name is empty";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "stats-empty-device.json");
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();
    root["apfs_statistics_process_container"] = apfs_statistics_process_container_json(context.device_name);

    JsonValue blocked = JsonValue::array();
    if (!std::filesystem::exists(std::filesystem::path("/dev") / context.device_name)) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device does not exist";
        blocked.as_array().emplace_back("Requested device node was not found");
        root["blocked_reasons"] = std::move(blocked);
        (void)stamp_and_write_json_artifact(
            payload,
            context.artifact_directory,
            "stats-" + context.device_name + ".json");
        return payload;
    }

    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    std::string const stats_status =
        root["apfs_statistics_process_container"].as_object().at("status").string_or("blocked");
    if (stats_status == "ok" && blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else if (stats_status == "error") {
        root["status"] = "error";
        root["blocked"] = false;
    } else {
        root["status"] = "blocked";
        root["blocked"] = true;
    }

    root["blocked_reasons"] = blocked;
    (void)stamp_and_write_json_artifact(
        payload,
        context.artifact_directory,
        "stats-" + context.device_name + ".json");
    return payload;
}

auto run_apfs_api(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    if (!context.mode_name.empty()) {
        root["mode"] = context.mode_name;
    }
    if (!context.source_name.empty()) {
        root["source"] = context.source_name;
    }
    if (!context.task_name.empty()) {
        root["task"] = context.task_name;
    }
    if (context.password_literal_provided) {
        root["password_literal"] = context.password_literal;
        root["password_literal_provided"] = true;
    }
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    std::optional<ApfsApiScenario> const scenario = parse_apfs_api_scenario(context.scenario_name);
    if (!scenario.has_value()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "unsupported apfs-api scenario";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "apfs-api-invalid-scenario.json");
        return payload;
    }
    if (apfs_api_scenario_requires_password_literal(*scenario) &&
        !context.password_literal_provided) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = std::string(apfs_api_scenario_name(*scenario)) + " requires --password-literal";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(
            payload,
            context.artifact_directory,
            "apfs-api-" + context.scenario_name + "-missing-password.json");
        return payload;
    }

    std::optional<StreamApiKind> const stream_api_kind = parse_stream_api_kind(context.api_name);
    std::optional<VolumeCreateApiKind> const volume_create_api_kind = parse_volume_create_api_kind(context.api_name);
    std::optional<VolumeInfoApiKind> const volume_info_api_kind = parse_volume_info_api_kind(context.api_name);
    std::optional<PayloadApiKind> const payload_api_kind = parse_payload_api_kind(context.api_name);
    std::optional<VekStateApiKind> const vek_state_api_kind = parse_vek_state_api_kind(context.api_name);
    std::optional<UnlockApiKind> const unlock_api_kind = parse_unlock_api_kind(context.api_name);
    std::optional<FirmlinkApiKind> const firmlink_api_kind = parse_firmlink_api_kind(context.api_name);
    if (!stream_api_kind.has_value() && !volume_create_api_kind.has_value() && !volume_info_api_kind.has_value() &&
        !payload_api_kind.has_value() && !vek_state_api_kind.has_value() && !unlock_api_kind.has_value() &&
        !firmlink_api_kind.has_value()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "unsupported apfs-api symbol";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "apfs-api-invalid-symbol.json");
        return payload;
    }

    bool const matches_stream =
        stream_api_kind.has_value() && scenario_matches_stream_api(*scenario, *stream_api_kind);
    bool const matches_volume_create =
        volume_create_api_kind.has_value() && scenario_matches_volume_create_api(*scenario, *volume_create_api_kind);
    bool const matches_volume_info =
        volume_info_api_kind.has_value() && scenario_matches_volume_info_api(*scenario, *volume_info_api_kind);
    bool const matches_payload = payload_api_kind.has_value() && scenario_matches_payload_api(*scenario, *payload_api_kind);
    bool const matches_vek_state =
        vek_state_api_kind.has_value() && scenario_matches_vek_state_api(*scenario, *vek_state_api_kind);
    bool const matches_unlock = unlock_api_kind.has_value() && scenario_matches_unlock_api(*scenario, *unlock_api_kind);
    bool const matches_firmlink =
        firmlink_api_kind.has_value() && scenario_matches_firmlink_api(*scenario, *firmlink_api_kind);
    if (!matches_stream && !matches_volume_create && !matches_volume_info && !matches_payload &&
        !matches_vek_state && !matches_unlock && !matches_firmlink) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "symbol does not match the requested scenario";
        root["blocked_reasons"] = JsonValue::array();
        (void)stamp_and_write_json_artifact(payload, context.artifact_directory, "apfs-api-invalid-combination.json");
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();
    if (matches_volume_create) {
        root["abi_hypothesis"] = volume_create_fsindex_hypothesis_json(*volume_create_api_kind);
    } else if (matches_volume_info) {
        root["abi_hypothesis"] = volume_info_cfstring_hypothesis_json(*volume_info_api_kind);
    } else if (matches_payload) {
        root["abi_hypothesis"] = payload_get_hypothesis_json(*payload_api_kind);
    } else if (matches_vek_state) {
        root["abi_hypothesis"] = vek_state_hypothesis_json(*vek_state_api_kind);
    } else if (matches_unlock) {
        if (*scenario == ApfsApiScenario::VolumeUnlockLiveProbe) {
            root["abi_hypothesis"] = unlock_live_hypothesis_json(*unlock_api_kind);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeLiveBridge) {
            root["abi_hypothesis"] = encrypted_root_tree_bridge_hypothesis_json(*unlock_api_kind);
        } else if (apfs_api_scenario_uses_encrypted_helper_hypothesis(*scenario)) {
            root["abi_hypothesis"] = encrypted_helper_path_hypothesis_json(*unlock_api_kind, *scenario);
        } else if (*scenario == ApfsApiScenario::VolumeUnlockRecordReadonly) {
            root["abi_hypothesis"] = unlock_record_hypothesis_json(*unlock_api_kind);
        } else if (*scenario == ApfsApiScenario::VolumeUnlockRecordStateReadonly) {
            root["abi_hypothesis"] = unlock_record_state_hypothesis_json(*unlock_api_kind);
        } else {
            root["abi_hypothesis"] = unlock_hypothesis_json(*unlock_api_kind);
        }
    } else if (matches_firmlink) {
        root["abi_hypothesis"] = firmlink_hypothesis_json(*firmlink_api_kind);
    } else {
        root["abi_hypothesis"] = stream_api_hypothesis_json(*stream_api_kind, *scenario);
    }
    root["runtime_case"] = run_apfs_api_subprocess(context);

    JsonValue blocked = JsonValue::array();
    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    std::string runtime_status = root["runtime_case"].as_object().at("status").string_or("error");
    if (runtime_status == "ok") {
        auto const parsed_it = root["runtime_case"].as_object().find("parsed_child_result");
        if (parsed_it != root["runtime_case"].as_object().end()) {
            runtime_status = parsed_it->second.as_object().at("status").string_or("error");
        }
    }

    if (runtime_status == "ok" && blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else if (runtime_status == "blocked") {
        root["status"] = "blocked";
        root["blocked"] = true;
    } else {
        root["status"] = "error";
        root["blocked"] = false;
    }

    root["blocked_reasons"] = blocked;
    (void)stamp_and_write_json_artifact(
        payload,
        context.artifact_directory,
        "apfs-api-" + context.api_name + "-" + context.device_name + "-" + context.scenario_name + ".json");
    return payload;
}

auto observe_volume_vek_state(std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["device"] = device_name;
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeVekStateReadonly);
    root["target_api"] = vek_state_api_name(VekStateApiKind::VolumeGetVEKState);

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = session.error;
        return result;
    }

    JsonValue payload = run_vek_state_readonly_case(session, VekStateApiKind::VolumeGetVEKState, device_name);
    dlclose(session.handle);
    return payload;
}

auto run_experimental_abi_matrix_case(ProbeContext const &context) -> JsonValue {
    JsonValue payload = run_abi_matrix_case_inner(context);
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["arg1_kind"] = context.first_argument_kind;
    root["arg1_value"] = context.first_argument_value;
    root["arg2_kind"] = context.second_argument_kind;
    root["artifact_directory"] = context.artifact_directory;
    std::string const file_name =
        "abi-matrix-experimental-" +
        sanitize_file_component(context.api_name) + "-" +
        sanitize_file_component(context.device_name) + "-" +
        sanitize_file_component(context.first_argument_kind) + "-" +
        sanitize_file_component(context.second_argument_kind) + ".json";
    (void)stamp_and_write_json_artifact(payload, context.artifact_directory, file_name);
    return payload;
}

auto run_experimental_apfs_api_case(ProbeContext const &context) -> JsonValue {
    JsonValue payload = run_apfs_api_case_inner(context);
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    if (context.password_literal_provided) {
        root["password_literal"] = context.password_literal;
        root["password_literal_provided"] = true;
    }
    root["artifact_directory"] = context.artifact_directory;
    std::string const file_name =
        "apfs-api-experimental-" +
        sanitize_file_component(context.api_name) + "-" +
        sanitize_file_component(context.device_name) + "-" +
        sanitize_file_component(context.scenario_name) + ".json";
    (void)stamp_and_write_json_artifact(payload, context.artifact_directory, file_name);
    return payload;
}

}  // namespace apfs_poc
