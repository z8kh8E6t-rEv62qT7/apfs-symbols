#include "slurp_service.h"

#include "artifact_writer.h"
#include "probe_internal.h"
#include "probe_util.h"

#include <filesystem>

namespace apfs_poc {
namespace { using namespace probe_internal; }

namespace {

auto set_cli_identity(JsonValue &payload, std::string const &command, std::string const &subcommand) -> void {
    auto &root = payload.as_object();
    root["command"] = command;
    root["subcommand"] = subcommand;
}

auto promote_legacy_scenario(JsonValue &payload) -> std::string {
    auto &root = payload.as_object();
    auto scenario_it = root.find("scenario");
    if (scenario_it == root.end()) {
        return {};
    }
    std::string const scenario_name = scenario_it->second.string_or();
    if (!scenario_name.empty()) {
        root["legacy_scenario"] = scenario_name;
    }
    root.erase(scenario_it);
    return scenario_name;
}

auto apfs_api_artifact_file_name(std::string const &api_name,
                                 std::string const &device_name,
                                 std::string const &scenario_name) -> std::string {
    return "apfs-api-" +
           sanitize_file_component(api_name) + "-" +
           sanitize_file_component(device_name) + "-" +
           sanitize_file_component(scenario_name) + ".json";
}

auto stamp_with_legacy_scenario_artifact(JsonValue &payload,
                                         std::string const &artifact_directory,
                                         std::string const &device_name,
                                         std::string const &legacy_scenario) -> void {
    if (legacy_scenario.empty()) {
        return;
    }
    (void)stamp_and_write_json_artifact(payload,
                                        artifact_directory,
                                        apfs_api_artifact_file_name(
                                            "APFSVolumeUnlockUnlockRecordWithOptions",
                                            device_name,
                                            legacy_scenario));
}

auto unsupported_source_task_payload(std::string const &artifact_directory,
                                     std::string const &device_name,
                                     SlurpAnalyzeSource source,
                                     SlurpAnalyzeTask task,
                                     std::optional<std::chrono::seconds> timeout,
                                     SlurpCurrentViewLimits limits,
                                     bool checkpoint_enabled) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = "slurp";
    root["subcommand"] = "analyze";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["source"] = slurp_analyze_source_name(source);
    root["task"] = slurp_analyze_task_name(task);
    root["status"] = "error";
    root["blocked"] = false;
    root["error"] = "unsupported_source_task_combination";
    root["blocked_reasons"] = JsonValue::array();
    root["timeout_enabled"] = timeout.has_value();
    root["checkpoint_enabled"] = checkpoint_enabled;
    if (timeout.has_value()) {
        root["timeout_seconds"] = static_cast<long long>(timeout->count());
    }
    root["max_current_view_reachable_nodes_enabled"] = limits.max_reachable_nodes.has_value();
    root["max_current_view_reachable_nodes"] =
        limits.max_reachable_nodes.has_value()
            ? JsonValue(static_cast<long long>(*limits.max_reachable_nodes))
            : JsonValue();
    root["max_live_supplement_lookups_enabled"] = limits.max_live_supplement_lookups.has_value();
    root["max_live_supplement_lookups"] =
        limits.max_live_supplement_lookups.has_value()
            ? JsonValue(static_cast<long long>(*limits.max_live_supplement_lookups))
            : JsonValue();
    return payload;
}

auto unsupported_api_migration_payload(std::string const &artifact_directory,
                                       std::string const &device_name,
                                       std::string const &subcommand,
                                       std::string const &message) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = "helper";
    root["subcommand"] = subcommand;
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["status"] = "error";
    root["blocked"] = false;
    root["error"] = message;
    root["blocked_reasons"] = JsonValue::array();
    return payload;
}

auto run_acquire_mode(SlurpAcquireRequest const &request) -> JsonValue {
    auto const *descriptor = find_slurp_acquire_descriptor(request.mode);
    if (descriptor == nullptr) {
        return JsonValue::object();
    }
    switch (descriptor->legacy_scenario) {
        case ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe:
            return run_encrypted_root_tree_slurp_v_helper_probe(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe:
            return run_encrypted_root_tree_slurp_t_helper_probe(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe:
            return run_encrypted_root_tree_slurp_lower_t_helper_probe(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown:
            return run_encrypted_root_tree_slurp_upper_t_helper_probe_allow_unknown(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown:
            return run_encrypted_root_tree_slurp_t_helper_probe_allow_unknown(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon:
            return run_encrypted_root_tree_slurp_stdout_recon(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon:
            return run_encrypted_root_tree_slurp_stdout_upper_t_recon(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon:
            return run_encrypted_root_tree_slurp_stdout_lower_t_recon(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe:
            return run_encrypted_root_tree_slurp_upper_g_helper_probe(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe:
            return run_encrypted_root_tree_slurp_g_helper_probe(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown:
            return run_encrypted_root_tree_slurp_upper_g_helper_probe_allow_unknown(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown:
            return run_encrypted_root_tree_slurp_g_helper_probe_allow_unknown(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        case ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon:
            return run_encrypted_root_tree_slurp_raw_output_recon(
                request.device_name,
                request.password_literal,
                request.artifact_directory,
                request.timeout,
                request.slurp_output_parent_directory,
                request.checkpoint_enabled);
        default:
            return JsonValue::object();
    }
}

auto annotate_source_fields(JsonValue &payload,
                            SlurpAnalyzeSource requested_source,
                            SlurpAnalyzeSource effective_source) -> void {
    auto &root = payload.as_object();
    root["source"] = slurp_analyze_source_name(requested_source);
    if (requested_source != effective_source) {
        root["source_effective"] = slurp_analyze_source_name(effective_source);
    }
}

}  // namespace

auto run_helper_survey_command(std::string const &device_name, std::string const &artifact_directory) -> JsonValue {
    JsonValue payload = run_encrypted_helper_path_survey(device_name, "", false);
    std::string const legacy_scenario = promote_legacy_scenario(payload);
    set_cli_identity(payload, "helper", "survey");
    stamp_with_legacy_scenario_artifact(payload, artifact_directory, device_name, legacy_scenario);
    return payload;
}

auto run_helper_fsck_oracle_command(std::string const &device_name,
                                    std::string const &artifact_directory,
                                    std::string const &password_literal,
                                    bool password_literal_provided) -> JsonValue {
    if (!password_literal_provided) {
        return unsupported_api_migration_payload(
            artifact_directory,
            device_name,
            "fsck-oracle",
            "password_literal_required");
    }
    JsonValue payload = run_encrypted_root_tree_fsck_oracle(device_name, password_literal);
    std::string const legacy_scenario = promote_legacy_scenario(payload);
    set_cli_identity(payload, "helper", "fsck-oracle");
    stamp_with_legacy_scenario_artifact(payload, artifact_directory, device_name, legacy_scenario);
    return payload;
}

auto run_slurp_acquire_command(SlurpAcquireRequest const &request) -> JsonValue {
    if (!request.password_literal_provided) {
        JsonValue payload = JsonValue::object();
        auto &root = payload.as_object();
        root["command"] = "slurp";
        root["subcommand"] = "acquire";
        root["device"] = request.device_name;
        root["artifact_directory"] = request.artifact_directory;
        root["mode"] = slurp_acquire_mode_name(request.mode);
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "password_literal_required";
        root["blocked_reasons"] = JsonValue::array();
        root["timeout_enabled"] = request.timeout.has_value();
        root["checkpoint_enabled"] = request.checkpoint_enabled;
        if (request.timeout.has_value()) {
            root["timeout_seconds"] = static_cast<long long>(request.timeout->count());
        }
        root["slurp_output_parent_directory_explicit"] =
            request.slurp_output_parent_directory.has_value();
        if (request.slurp_output_parent_directory.has_value()) {
            root["slurp_output_parent_directory"] =
                *request.slurp_output_parent_directory;
        } else {
            root["slurp_output_parent_directory"] = "/private/tmp";
        }
        return payload;
    }

    JsonValue payload = run_acquire_mode(request);
    std::string const legacy_scenario = promote_legacy_scenario(payload);
    set_cli_identity(payload, "slurp", "acquire");
    payload.as_object()["mode"] = slurp_acquire_mode_name(request.mode);
    payload.as_object()["timeout_enabled"] = request.timeout.has_value();
    payload.as_object()["checkpoint_enabled"] = request.checkpoint_enabled;
    if (request.timeout.has_value()) {
        payload.as_object()["timeout_seconds"] = static_cast<long long>(request.timeout->count());
    }
    payload.as_object()["slurp_output_parent_directory_explicit"] =
        request.slurp_output_parent_directory.has_value();
    if (request.slurp_output_parent_directory.has_value()) {
        payload.as_object()["slurp_output_parent_directory"] =
            *request.slurp_output_parent_directory;
    } else if (payload.as_object().find("slurp_output_parent_directory") == payload.as_object().end()) {
        payload.as_object()["slurp_output_parent_directory"] = "/private/tmp";
    }
    stamp_with_legacy_scenario_artifact(payload,
                                        request.artifact_directory,
                                        request.device_name,
                                        legacy_scenario);
    return payload;
}

auto run_slurp_analyze_command(SlurpAnalyzeRequest const &request) -> JsonValue {
    JsonValue payload = JsonValue::object();
    ::apfs_poc::SlurpCurrentViewLimits const current_view_limits {
        .max_reachable_nodes = request.max_current_view_reachable_nodes,
        .max_live_supplement_lookups = request.max_live_supplement_lookups,
    };
    std::optional<SlurpAnalyzeSource> const effective_source_value =
        slurp_analyze_effective_source(request.source, request.task);
    if (!effective_source_value.has_value()) {
        return unsupported_source_task_payload(
            request.artifact_directory,
            request.device_name,
            request.source,
            request.task,
            request.timeout,
            current_view_limits,
            request.checkpoint_enabled);
    }
    SlurpAnalyzeSource const effective_source = *effective_source_value;

    switch (request.task) {
        case SlurpAnalyzeTask::CrossSource:
            payload = run_encrypted_root_tree_slurp_fsroot_cross_source_study(
                request.device_name,
                request.artifact_directory,
                request.timeout,
                current_view_limits);
            break;
        case SlurpAnalyzeTask::AcquisitionCrossSource:
            payload = run_encrypted_root_tree_slurp_acquisition_cross_source_study(
                request.device_name,
                request.artifact_directory,
                request.timeout,
                current_view_limits);
            break;
        case SlurpAnalyzeTask::DirectoryStructure: {
            std::optional<DirectoryStructureSourcePreference> preference =
                slurp_directory_structure_source_preference(effective_source);
            if (!preference.has_value()) {
                return unsupported_source_task_payload(
                    request.artifact_directory,
                    request.device_name,
                    request.source,
                    request.task,
                    request.timeout,
                    current_view_limits,
                    request.checkpoint_enabled);
            }
            payload = run_encrypted_volume_directory_structure(request.device_name,
                                                               "",
                                                               false,
                                                               request.artifact_directory,
                                                               *preference,
                                                               false,
                                                               request.timeout,
                                                               current_view_limits,
                                                               request.checkpoint_enabled);
            break;
        }
        case SlurpAnalyzeTask::AddressStudy:
            if (effective_source != SlurpAnalyzeSource::UpperT) {
                return unsupported_source_task_payload(
                    request.artifact_directory,
                    request.device_name,
                    request.source,
                    request.task,
                    request.timeout,
                    current_view_limits,
                    request.checkpoint_enabled);
            }
            payload = run_encrypted_root_tree_slurp_t_address_study(
                request.device_name,
                request.artifact_directory);
            break;
        case SlurpAnalyzeTask::IndexBuild:
            switch (effective_source) {
                case SlurpAnalyzeSource::UpperT:
                    payload = run_encrypted_root_tree_slurp_t_fsroot_index_build(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerT:
                    payload = run_encrypted_root_tree_slurp_lower_t_fsroot_index_build(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::UpperTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_index_build(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_t_unknown_fsroot_index_build(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::V:
                case SlurpAnalyzeSource::Auto:
                    return unsupported_source_task_payload(
                        request.artifact_directory,
                        request.device_name,
                        request.source,
                        request.task,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
            }
            break;
        case SlurpAnalyzeTask::LeafHarvest:
            switch (effective_source) {
                case SlurpAnalyzeSource::UpperT:
                    payload = run_encrypted_root_tree_slurp_t_fsroot_leaf_harvest(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerT:
                    payload = run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_harvest(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::V:
                case SlurpAnalyzeSource::UpperTAllowUnknown:
                case SlurpAnalyzeSource::LowerTAllowUnknown:
                case SlurpAnalyzeSource::Auto:
                    return unsupported_source_task_payload(
                        request.artifact_directory,
                        request.device_name,
                        request.source,
                        request.task,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
            }
            break;
        case SlurpAnalyzeTask::Provenance:
            switch (effective_source) {
                case SlurpAnalyzeSource::UpperT:
                    payload = run_encrypted_root_tree_slurp_t_fsroot_leaf_provenance(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerT:
                    payload = run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_provenance(
                        request.device_name,
                        request.artifact_directory,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::V:
                case SlurpAnalyzeSource::UpperTAllowUnknown:
                case SlurpAnalyzeSource::LowerTAllowUnknown:
                case SlurpAnalyzeSource::Auto:
                    return unsupported_source_task_payload(
                        request.artifact_directory,
                        request.device_name,
                        request.source,
                        request.task,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
            }
            break;
        case SlurpAnalyzeTask::CurrentView:
            switch (effective_source) {
                case SlurpAnalyzeSource::UpperT:
                    payload = run_encrypted_root_tree_slurp_t_fsroot_current_view(
                        request.device_name,
                        request.artifact_directory,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerT:
                    payload = run_encrypted_root_tree_slurp_lower_t_fsroot_current_view(
                        request.device_name,
                        request.artifact_directory,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::UpperTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_current_view(
                        request.device_name,
                        request.artifact_directory,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_t_unknown_fsroot_current_view(
                        request.device_name,
                        request.artifact_directory,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::V:
                case SlurpAnalyzeSource::Auto:
                    return unsupported_source_task_payload(
                        request.artifact_directory,
                        request.device_name,
                        request.source,
                        request.task,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
            }
            break;
        case SlurpAnalyzeTask::PrivateNamespace:
            switch (effective_source) {
                case SlurpAnalyzeSource::UpperT:
                    payload = run_encrypted_root_tree_slurp_t_fsroot_private_namespace_study(
                        request.device_name,
                        request.artifact_directory,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerT:
                    payload = run_encrypted_root_tree_slurp_lower_t_fsroot_private_namespace_study(
                        request.device_name,
                        request.artifact_directory,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::UpperTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_private_namespace_study(
                        request.device_name,
                        request.artifact_directory,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::LowerTAllowUnknown:
                    payload = run_encrypted_root_tree_slurp_t_unknown_fsroot_private_namespace_study(
                        request.device_name,
                        request.artifact_directory,
                        current_view_limits,
                        request.checkpoint_enabled);
                    break;
                case SlurpAnalyzeSource::V:
                case SlurpAnalyzeSource::Auto:
                    return unsupported_source_task_payload(
                        request.artifact_directory,
                        request.device_name,
                        request.source,
                        request.task,
                        request.timeout,
                        current_view_limits,
                        request.checkpoint_enabled);
            }
            break;
    }

    std::string const legacy_scenario = promote_legacy_scenario(payload);
    set_cli_identity(payload, "slurp", "analyze");
    annotate_source_fields(payload, request.source, effective_source);
    payload.as_object()["task"] = slurp_analyze_task_name(request.task);
    payload.as_object()["timeout_enabled"] = request.timeout.has_value();
    payload.as_object()["checkpoint_enabled"] = request.checkpoint_enabled;
    if (request.timeout.has_value()) {
        payload.as_object()["timeout_seconds"] = static_cast<long long>(request.timeout->count());
    }
    payload.as_object()["max_current_view_reachable_nodes_enabled"] =
        request.max_current_view_reachable_nodes.has_value();
    payload.as_object()["max_current_view_reachable_nodes"] =
        request.max_current_view_reachable_nodes.has_value()
            ? JsonValue(static_cast<long long>(*request.max_current_view_reachable_nodes))
            : JsonValue();
    payload.as_object()["max_live_supplement_lookups_enabled"] =
        request.max_live_supplement_lookups.has_value();
    payload.as_object()["max_live_supplement_lookups"] =
        request.max_live_supplement_lookups.has_value()
            ? JsonValue(static_cast<long long>(*request.max_live_supplement_lookups))
            : JsonValue();
    stamp_with_legacy_scenario_artifact(payload,
                                        request.artifact_directory,
                                        request.device_name,
                                        legacy_scenario);
    return payload;
}

}  // namespace apfs_poc
