#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_analysis(
    std::string const &device_name,
    std::string const &artifact_directory,
    ApfsApiScenario scenario,
    LowerTFsrootLeafAnalysisKind kind,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(scenario);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        kind == LowerTFsrootLeafAnalysisKind::Harvest
            ? "read-only best-effort fs_tree leaf harvest from the latest slurpAPFSMeta -t output; no helper subprocess is executed"
            : "read-only fs_tree provenance analysis from the latest slurpAPFSMeta -t output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = scenario,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };
    auto attach_analysis_result = [&](JsonValue analysis) {
        if (kind == LowerTFsrootLeafAnalysisKind::Harvest) {
            root["fsroot_leaf_harvest"] = std::move(analysis);
            root["status"] = root["fsroot_leaf_harvest"].as_object().at("status").string_or("error");
            if (root["status"].string_or() != "ok") {
                if (auto error_it = root["fsroot_leaf_harvest"].as_object().find("error");
                    error_it != root["fsroot_leaf_harvest"].as_object().end()) {
                    root["error"] = error_it->second;
                }
            }
        } else {
            root["fsroot_leaf_provenance"] = std::move(analysis);
            root["status"] = root["fsroot_leaf_provenance"].as_object().at("status").string_or("error");
            if (root["status"].string_or() != "ok") {
                if (auto error_it = root["fsroot_leaf_provenance"].as_object().find("error");
                    error_it != root["fsroot_leaf_provenance"].as_object().end()) {
                    root["error"] = error_it->second;
                }
            }
        }
    };

    char const *analysis_name = kind == LowerTFsrootLeafAnalysisKind::Harvest ? "harvest" : "provenance";
    SlurpTSourceArtifact source = load_slurp_lower_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_lower_t_probe"] = source.summary;
    if (!source.ready) {
        SlurpFsrootIndexArtifact index = load_slurp_fsroot_index_artifact_without_source(
            device_name,
            artifact_directory,
            ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
            "slurp -t");
        attach_fsroot_index_reuse_summary(root, index);
        append_matching_fsroot_index_phase(
            result,
            checkpoint,
            index,
            std::string("reusing slurp -t fsroot index without source artifact for ") + analysis_name,
            "source slurp -t artifact is missing and reusable fsroot index is not available");
        if (!index.matches_source) {
            root["status"] = "blocked";
            root["error"] = source.error.empty()
                ? "source slurp -t artifact is missing and reusable fsroot index is not available"
                : source.error + "; reusable fsroot index is not available";
            checkpoint.flush(result);
            return result;
        }
        JsonValue analysis = kind == LowerTFsrootLeafAnalysisKind::Harvest
            ? run_slurp_fsroot_leaf_harvest_from_index(index.index, &progress_callback)
            : run_slurp_fsroot_leaf_provenance_from_index(index.index, &progress_callback);
        attach_analysis_result(std::move(analysis));
        checkpoint.flush(result);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -t artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootIndexArtifact index = load_slurp_lower_t_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(
        result,
        checkpoint,
        index,
        std::string("reusing matching fsroot index for ") + analysis_name,
        "matching fsroot index not available; falling back to full sparsebundle scan");

    JsonValue analysis = kind == LowerTFsrootLeafAnalysisKind::Harvest
        ? (index.matches_source
               ? run_slurp_fsroot_leaf_harvest_from_index(index.index, &progress_callback)
               : run_slurp_fsroot_leaf_harvest(input, &progress_callback))
        : (index.matches_source
               ? run_slurp_fsroot_leaf_provenance_from_index(index.index, &progress_callback)
               : run_slurp_fsroot_leaf_provenance(input, &progress_callback));

    attach_analysis_result(std::move(analysis));

    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_harvest(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_analysis(
        device_name,
        artifact_directory,
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest,
        LowerTFsrootLeafAnalysisKind::Harvest,
        checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_provenance(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_analysis(
        device_name,
        artifact_directory,
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance,
        LowerTFsrootLeafAnalysisKind::Provenance,
        checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_lower_t_fsroot_current_view(std::string const &device_name,
                                                               std::string const &artifact_directory,
                                                               std::optional<std::chrono::seconds> timeout,
                                                               ::apfs_poc::SlurpCurrentViewLimits limits,
                                                               bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only current-view reconstruction from the latest slurpAPFSMeta -t output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";
    root["timeout_enabled"] = timeout.has_value();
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

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_lower_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_lower_t_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -t artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_lower_t_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for current-view",
                                       "matching fsroot index not available; falling back to full sparsebundle scan");
    JsonValue current_view = index.matches_source
        ? run_slurp_fsroot_current_view_from_index(index.index, &progress_callback, timeout, limits)
        : run_slurp_fsroot_current_view(input, &progress_callback, timeout, limits);
    root["fsroot_current_view"] = current_view;
    root["status"] = current_view.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto reason_it = current_view.as_object().find("blocked_reason");
            reason_it != current_view.as_object().end()) {
            root["blocked_reason"] = reason_it->second;
        }
        if (auto error_it = current_view.as_object().find("error"); error_it != current_view.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_index_build(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fsroot index build from the latest slurpAPFSMeta -T -U output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_upper_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_upper_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -T + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    JsonValue index = run_slurp_fsroot_index_build(
        input,
        &progress_callback,
        slurp_fsroot_index_artifact_path(device_name,
                                         artifact_directory,
                                         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild).string());
    root["fsroot_index"] = index;
    root["status"] = index.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = index.as_object().find("error"); error_it != index.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_current_view(
    std::string const &device_name,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    ::apfs_poc::SlurpCurrentViewLimits limits,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only current-view reconstruction from the latest slurpAPFSMeta -T -U output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";
    root["timeout_enabled"] = timeout.has_value();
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

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_upper_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_upper_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -T + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index =
        load_slurp_upper_t_unknown_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for current-view",
                                       "matching fsroot index not available; falling back to full sparsebundle scan");
    JsonValue current_view = index.matches_source
        ? run_slurp_fsroot_current_view_from_index(index.index, &progress_callback, timeout, limits)
        : run_slurp_fsroot_current_view(input, &progress_callback, timeout, limits);
    root["fsroot_current_view"] = current_view;
    root["status"] = current_view.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = current_view.as_object().find("error"); error_it != current_view.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only private namespace diagnosis from the matching slurpAPFSMeta -T -U fsroot index; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_upper_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_upper_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -T + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index =
        load_slurp_upper_t_unknown_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for private namespace study",
                                       "matching fsroot index is required for private namespace study");
    if (!index.matches_source) {
        root["status"] = "blocked";
        root["error"] =
            "matching fsroot index not available; run encrypted-root-tree-slurp-upper-t-fsroot-index-build-allow-unknown first";
        checkpoint.flush(result);
        return result;
    }

    JsonValue study = run_slurp_fsroot_private_namespace_study_from_index(index.index, &progress_callback, limits);
    root["fsroot_private_namespace_study"] = study;
    root["status"] = study.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = study.as_object().find("error"); error_it != study.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_t_unknown_fsroot_index_build(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fsroot index build from the latest slurpAPFSMeta -t -U output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_lower_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -t + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    JsonValue index = run_slurp_fsroot_index_build(
        input,
        &progress_callback,
        slurp_fsroot_index_artifact_path(device_name,
                                         artifact_directory,
                                         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild).string());
    root["fsroot_index"] = index;
    root["status"] = index.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = index.as_object().find("error"); error_it != index.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_t_unknown_fsroot_current_view(
    std::string const &device_name,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    ::apfs_poc::SlurpCurrentViewLimits limits,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only current-view reconstruction from the latest slurpAPFSMeta -t -U output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";
    root["timeout_enabled"] = timeout.has_value();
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

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_lower_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -t + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index =
        load_slurp_t_unknown_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for current-view",
                                       "matching fsroot index not available; falling back to full sparsebundle scan");
    JsonValue current_view = index.matches_source
        ? run_slurp_fsroot_current_view_from_index(index.index, &progress_callback, timeout, limits)
        : run_slurp_fsroot_current_view(input, &progress_callback, timeout, limits);
    root["fsroot_current_view"] = current_view;
    root["status"] = current_view.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = current_view.as_object().find("error"); error_it != current_view.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_t_unknown_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only private namespace diagnosis from the matching slurpAPFSMeta -t -U fsroot index; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_lower_t_unknown_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_unknown_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        checkpoint.append_phase(result, "load_source_artifact_finished", "blocked", source.error);
        return result;
    }

    JsonValue source_details = JsonValue::object();
    source_details.as_object()["output_directory"] = source.output_directory;
    source_details.as_object()["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    source_details.as_object()["volume_xid"] = static_cast<long long>(source.volume_xid);
    checkpoint.append_phase(result,
                            "load_source_artifact_ok",
                            "running",
                            "loaded source slurp -t + -U artifact",
                            source_details);

    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index =
        load_slurp_t_unknown_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for private namespace study",
                                       "matching fsroot index is required for private namespace study");
    if (!index.matches_source) {
        root["status"] = "blocked";
        root["error"] =
            "matching fsroot index not available; run encrypted-root-tree-slurp-t-fsroot-index-build-allow-unknown first";
        checkpoint.flush(result);
        return result;
    }

    JsonValue study = run_slurp_fsroot_private_namespace_study_from_index(index.index, &progress_callback, limits);
    root["fsroot_private_namespace_study"] = study;
    root["status"] = study.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = study.as_object().find("error"); error_it != study.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto helper_container_raw_device_path(std::string const &device_name) -> std::string{
    std::string basename = device_name;
    if (basename.rfind("/dev/", 0) == 0) {
        basename = basename.substr(5);
    }
    if (basename.rfind("rdisk", 0) == 0) {
        basename = "disk" + basename.substr(5);
    }
    std::vector<std::string> const candidates = container_device_candidates(basename);
    if (candidates.size() >= 2) {
        return helper_raw_device_path(candidates.back());
    }
    return helper_raw_device_path(basename);
}

auto interpret_fsck_oracle_output(std::string const &output,
                                  bool primary_requested_live_mode,
                                  ExternalCommandResult const &selected_helper) -> JsonValue{
    JsonValue interpretation = JsonValue::object();
    auto &object = interpretation.as_object();
    bool const mentions_privilege_violation =
        text_contains_case_insensitive(output, "privilege violation") ||
        text_contains_case_insensitive(output, "operation not permitted") ||
        text_contains_case_insensitive(output, "permission denied") ||
        text_contains_case_insensitive(output, "not permitted");
    bool const mentions_encryption_key_check =
        text_contains_case_insensitive(output, "Checking the encryption key structures");
    bool const mentions_crypto_io_failed =
        text_contains_case_insensitive(output, "crypto I/O failed") ||
        text_contains_case_insensitive(output, "crypto io failed");
    bool const mentions_password_failure =
        text_contains_case_insensitive(output, "password") &&
        (text_contains_case_insensitive(output, "failed") ||
         text_contains_case_insensitive(output, "incorrect") ||
         text_contains_case_insensitive(output, "invalid"));
    bool const mentions_keybag_invalid =
        text_contains_case_insensitive(output, "keybag") &&
        (text_contains_case_insensitive(output, "invalid") ||
         text_contains_case_insensitive(output, "isn't a valid keybag") ||
         text_contains_case_insensitive(output, "not a valid keybag"));
    bool const could_not_verify_completely =
        text_contains_case_insensitive(output, "could not be verified completely");
    bool const mentions_fsroot_check =
        text_contains_case_insensitive(output, "Checking the fsroot tree") ||
        text_contains_case_insensitive(output, "fsroot tree");
    bool const mentions_container_ok =
        text_contains_case_insensitive(output, "appears to be OK");
    bool const metadata_verified =
        selected_helper.exited &&
        selected_helper.exit_code == 0 &&
        (mentions_fsroot_check || mentions_container_ok);
    bool const entitlement_path_reached =
        mentions_encryption_key_check && !mentions_privilege_violation;

    object["primary_requested_live_mode"] = primary_requested_live_mode;
    object["mentions_encryption_key_check"] = mentions_encryption_key_check;
    object["entitlement_path_reached"] = entitlement_path_reached;
    object["metadata_verified"] = metadata_verified;
    object["mentions_crypto_io_failed"] = mentions_crypto_io_failed;
    object["crypto_io_entitlement_blocked"] =
        mentions_privilege_violation || (mentions_crypto_io_failed && !entitlement_path_reached);
    object["mentions_privilege_violation"] = mentions_privilege_violation;
    object["mentions_password_failure"] = mentions_password_failure;
    object["mentions_keybag_invalid"] = mentions_keybag_invalid;
    object["could_not_verify_completely"] = could_not_verify_completely;
    object["mentions_fsroot_check"] = mentions_fsroot_check;
    object["mentions_container_ok"] = mentions_container_ok;
    if (metadata_verified) {
        object["classification"] = "metadata_verified";
    } else if (entitlement_path_reached && mentions_keybag_invalid) {
        object["classification"] = "entitlement_path_reached_keybag_invalid";
    } else if (entitlement_path_reached) {
        object["classification"] = "entitlement_path_reached_without_full_metadata_verification";
    } else if (object["crypto_io_entitlement_blocked"].bool_or(false)) {
        object["classification"] = "crypto_io_entitlement_blocked";
    } else if (mentions_password_failure) {
        object["classification"] = "password_or_key_failure";
    } else {
        object["classification"] = "no_positive_oracle_signal";
    }
    object["interesting_lines"] = matching_lines_json(
        output,
        {"encrypted",
         "encryption key structures",
         "keybag",
         "crypto",
         "privilege",
         "permission",
         "password",
         "fsroot",
         "appears to be OK",
         "could not be verified",
         "failed",
         "invalid",
         "Checking"});
    return interpretation;
}

auto run_fsck_oracle_target(std::string const &target_kind,
                            std::string const &raw_device,
                            std::string const &password_literal) -> JsonValue{
    JsonValue target = JsonValue::object();
    auto &root = target.as_object();
    root["target_kind"] = target_kind;
    root["raw_device"] = raw_device;

    std::vector<std::string> primary_args = {
        "-n",
        "-F",
        "-r",
        "{password_fd}",
        raw_device,
    };
    ExternalCommandResult primary =
        run_external_command(std::string(kFsckApfsPath), primary_args, std::nullopt, password_literal);
    root["helper_run"] = helper_command_json(std::string(kFsckApfsPath), primary_args, primary);

    std::string output = combined_command_output(primary);
    bool const requested_live_mode = text_contains_case_insensitive(output, "please re-run with -l");
    std::optional<ExternalCommandResult> live_fallback;
    std::vector<std::string> live_args = {
        "-n",
        "-l",
        "-F",
        "-r",
        "{password_fd}",
        raw_device,
    };
    if (requested_live_mode) {
        live_fallback = run_external_command(std::string(kFsckApfsPath), live_args, std::nullopt, password_literal);
        root["live_helper_run"] = helper_command_json(std::string(kFsckApfsPath), live_args, *live_fallback);
        output = combined_command_output(*live_fallback);
    }
    root["live_fallback_used"] = live_fallback.has_value();

    ExternalCommandResult const &selected_helper = live_fallback.has_value() ? *live_fallback : primary;
    JsonValue interpretation = interpret_fsck_oracle_output(output, requested_live_mode, selected_helper);
    root["oracle_interpretation"] = interpretation;

    auto const &interpretation_object = interpretation.as_object();
    bool const entitlement_path_reached = interpretation_object.at("entitlement_path_reached").bool_or(false);
    bool const metadata_verified = interpretation_object.at("metadata_verified").bool_or(false);
    bool const crypto_blocked = interpretation_object.at("crypto_io_entitlement_blocked").bool_or(false);
    bool const password_failed = interpretation_object.at("mentions_password_failure").bool_or(false);
    if (metadata_verified || entitlement_path_reached) {
        root["status"] = "ok";
    } else {
        root["status"] = "blocked";
        if (crypto_blocked) {
            root["error"] = "fsck_apfs did not reach the Apple-signed encrypted metadata path";
        } else if (password_failed) {
            root["error"] = "fsck_apfs reported password or key failure before metadata verification";
        } else {
            root["error"] = "fsck_apfs did not provide a positive encrypted-volume oracle signal";
        }
    }
    return target;
}


}  // namespace apfs_poc::probe_internal
