#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto directory_structure_target_volume_json(std::string const &device_name,
                                            SlurpTSourceArtifact const &source) -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &root = json.as_object();
    root["input_device"] = device_name;
    root["mounted_device"] = source.mounted_device;
    root["mount_path"] = source.mount_path;
    root["container_device"] = source.container_device;
    root["container_path"] = source.container_path;
    root["source_artifact_path"] = source.artifact_path;
    root["volume_uuid"] = source.volume_uuid;
    root["volume_name"] = source.volume_name;
    root["selected_volume_oid"] = static_cast<long long>(source.selected_volume_oid);
    root["volume_xid"] = static_cast<long long>(source.volume_xid);
    root["block_size"] = static_cast<long long>(source.block_size);
    root["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(source.root_tree_paddr);
    return json;
}

auto current_view_metric(JsonValue const &current_view,
                         char const *field,
                         long long fallback) -> long long{
    try {
        auto const &root = current_view.as_object();
        if (auto filtering_it = root.find("filtering_diagnostics"); filtering_it != root.end()) {
            auto const &filtering = filtering_it->second.as_object();
            if (auto field_it = filtering.find(field); field_it != filtering.end()) {
                return field_it->second.int_or(fallback);
            }
        }
        if (auto selected_it = root.find("selected_root"); selected_it != root.end()) {
            auto const &selected = selected_it->second.as_object();
            if (auto field_it = selected.find(field); field_it != selected.end()) {
                return field_it->second.int_or(fallback);
            }
        }
    } catch (...) {
    }
    return fallback;
}

auto current_view_bool_metric(JsonValue const &current_view,
                              char const *field,
                              bool fallback) -> bool{
    try {
        auto const &root = current_view.as_object();
        if (auto field_it = root.find(field); field_it != root.end()) {
            return field_it->second.bool_or(fallback);
        }
        if (auto filtering_it = root.find("filtering_diagnostics"); filtering_it != root.end()) {
            auto const &filtering = filtering_it->second.as_object();
            if (auto field_it = filtering.find(field); field_it != filtering.end()) {
                return field_it->second.bool_or(fallback);
            }
        }
        if (auto selected_it = root.find("selected_root"); selected_it != root.end()) {
            auto const &selected = selected_it->second.as_object();
            if (auto field_it = selected.find(field); field_it != selected.end()) {
                return field_it->second.bool_or(fallback);
            }
        }
    } catch (...) {
    }
    return fallback;
}

auto directory_structure_current_view_diagnostics(std::string const &device_name,
                                                  SlurpTSourceArtifact const &source,
                                                  DirectoryStructureIndexState const &index_state,
                                                  JsonValue const &current_view,
                                                  std::string const &source_mode) -> JsonValue{
    JsonValue diagnostics = JsonValue::object();
    auto &root = diagnostics.as_object();
    root["source_mode"] = source_mode;
    root["target_volume"] = directory_structure_target_volume_json(device_name, source);
    root["source_artifact_path"] = source.artifact_path;
    root["source_output_directory"] = source.output_directory;
    root["index_reuse_mode"] = index_state.reuse_mode;
    root["index_artifact_path"] = index_state.index.artifact_path;
    root["fsroot_index_reuse"] = index_state.index.summary;

    JsonValue current = JsonValue::object();
    auto &current_root = current.as_object();
    try {
        auto const &view_root = current_view.as_object();
        current_root["status"] = json_string_field(current_view, "status", "blocked");
        if (auto it = view_root.find("candidate_root_count"); it != view_root.end()) {
            current_root["candidate_root_count"] = it->second;
        }
        if (auto it = view_root.find("current_view_selection_timed_out"); it != view_root.end()) {
            current_root["current_view_selection_timed_out"] = it->second;
        }
        if (auto it = view_root.find("selected_root"); it != view_root.end()) {
            current_root["selected_root"] = compact_selected_root_summary(it->second);
        }
        if (auto it = view_root.find("filtering_diagnostics"); it != view_root.end()) {
            auto const &filtering = it->second.as_object();
            JsonValue filtering_summary = JsonValue::object();
            auto &summary_root = filtering_summary.as_object();
            char const *fields[] = {
                "reachable_leaf_paddr_count",
                "reachable_node_count",
                "unresolved_child_reference_count",
                "missing_from_index_child_reference_count",
                "same_oid_branch_overlay_count",
                "alternate_child_resolution_count",
                "relaxed_future_version_reference_count",
                "selection_timed_out",
                "partial_reason",
            };
            for (char const *field : fields) {
                if (auto field_it = filtering.find(field); field_it != filtering.end()) {
                    summary_root[field] = field_it->second;
                }
            }
            current_root["filtering_diagnostics"] = std::move(filtering_summary);
        }
        auto flat_paths_it = view_root.find("filtered_flat_paths");
        if (flat_paths_it == view_root.end()) {
            flat_paths_it = view_root.find("flat_paths");
        }
        if (flat_paths_it != view_root.end()) {
            auto const &flat_paths = flat_paths_it->second.as_object();
            current_root["flat_paths_status"] = json_string_field(flat_paths_it->second, "status", "blocked");
            if (auto count_it = flat_paths.find("item_count"); count_it != flat_paths.end()) {
                current_root["flat_path_item_count"] = count_it->second;
            } else if (auto items_it = flat_paths.find("items"); items_it != flat_paths.end()) {
                current_root["flat_path_item_count"] =
                    static_cast<long long>(items_it->second.as_array().size());
            }
        }
    } catch (std::exception const &exception) {
        current_root["status"] = "blocked";
        current_root["error"] =
            std::string("current-view diagnostics shape is incomplete: ") + exception.what();
    }
    root["current_view"] = std::move(current);

    JsonValue provenance = JsonValue::object();
    auto &provenance_root = provenance.as_object();
    provenance_root["record_source"] = "slurp_fsroot_index_current_view";
    provenance_root["selected_version_policy"] = "root_reachable_current_view_then_max_source_xid";
    provenance_root["flat_path_item_source"] =
        "APFS fs_tree inode and directory records decoded from helper-produced metadata blocks";
    provenance_root["file_content_reading"] = false;
    root["provenance"] = std::move(provenance);
    return diagnostics;
}

auto normalized_directory_structure_from_current_view(JsonValue const &current_view,
                                                      std::string const &source_mode,
                                                      bool used_lower_t_fallback) -> JsonValue{
    JsonValue normalized = normalize_apfs_tree_current_view_flat_paths(current_view, source_mode);
    auto &root = normalized.as_object();
    if (root["status"].string_or() != "ok") {
        return normalized;
    }

    long long const skipped_entry_count = root["skipped_entry_count"].int_or();
    long long const unresolved_child_reference_count =
        current_view_metric(current_view, "unresolved_child_reference_count");
    long long const missing_from_index_child_reference_count =
        current_view_metric(current_view, "missing_from_index_child_reference_count");
    bool const selection_timed_out =
        current_view_bool_metric(current_view, "current_view_selection_timed_out") ||
        current_view_bool_metric(current_view, "selection_timed_out");

    bool const partial = selection_timed_out ||
                         used_lower_t_fallback ||
                         skipped_entry_count > 0 ||
                         unresolved_child_reference_count > 0 ||
                         missing_from_index_child_reference_count > 0;
    root["partial"] = partial;
    if (selection_timed_out) {
        root["partial_reason"] = "current_view_selection_timeout_exceeded";
    } else if (used_lower_t_fallback) {
        root["partial_reason"] = "apfs_tree_fell_back_to_lower_t";
    } else if (skipped_entry_count > 0) {
        root["partial_reason"] = "apfs_tree_item_normalization_skipped_entries";
    } else if (unresolved_child_reference_count > 0 || missing_from_index_child_reference_count > 0) {
        root["partial_reason"] = "apfs_tree_current_view_has_unresolved_children";
    } else {
        root["partial_reason"] = JsonValue();
    }
    return normalized;
}

auto ensure_directory_structure_source(std::string const &device_name,
                                       std::string const &password_literal,
                                       bool password_literal_provided,
                                       std::string const &artifact_directory,
                                       bool upper_t,
                                       bool allow_live_generation,
                                       SlurpProbeCheckpointWriter &checkpoint,
                                       JsonValue &result,
                                       std::optional<std::chrono::seconds> timeout) -> DirectoryStructureSourceState{
    DirectoryStructureSourceState state;
    state.label = upper_t ? "slurp -T" : "slurp -t";

    auto load_source = [&]() -> SlurpTSourceArtifact {
        return upper_t ? load_slurp_t_source_artifact(device_name, artifact_directory)
                       : load_slurp_lower_t_source_artifact(device_name, artifact_directory);
    };

    state.source = load_source();
    if (state.source.ready) {
        JsonValue details = JsonValue::object();
        details.as_object()["source_label"] = state.label;
        details.as_object()["reuse_mode"] = "existing_artifact";
        details.as_object()["artifact_path"] = state.source.artifact_path;
        details.as_object()["output_directory"] = state.source.output_directory;
        checkpoint.append_phase(result,
                                upper_t ? "slurp_t_source_reused" : "slurp_lower_t_source_reused",
                                "running",
                                std::string("reusing existing ") + state.label + " source artifact",
                                details);
        return state;
    }

    if (!allow_live_generation || !password_literal_provided) {
        JsonValue details = JsonValue::object();
        details.as_object()["source_label"] = state.label;
        details.as_object()["error"] = state.source.error;
        checkpoint.append_phase(result,
                                upper_t ? "slurp_t_source_missing" : "slurp_lower_t_source_missing",
                                "running",
                                std::string("no reusable ") + state.label + " source artifact is available",
                                details);
        return state;
    }

    checkpoint.append_phase(result,
                            upper_t ? "slurp_t_live_generation_started" : "slurp_lower_t_live_generation_started",
                            "running",
                            std::string("generating live ") + state.label + " source artifact",
                            JsonValue::object());
    JsonValue helper_result = upper_t
        ? run_encrypted_root_tree_slurp_t_helper_probe(
              device_name,
              password_literal,
              artifact_directory,
              timeout,
              std::nullopt,
              checkpoint.checkpoint_enabled)
        : run_encrypted_root_tree_slurp_lower_t_helper_probe(
              device_name,
              password_literal,
              artifact_directory,
              timeout,
              std::nullopt,
              checkpoint.checkpoint_enabled);

    state.source = load_source();
    if (state.source.ready) {
        state.live_generated = true;
        JsonValue details = JsonValue::object();
        details.as_object()["source_label"] = state.label;
        details.as_object()["artifact_path"] = state.source.artifact_path;
        details.as_object()["output_directory"] = state.source.output_directory;
        checkpoint.append_phase(result,
                                upper_t ? "slurp_t_live_generation_finished" : "slurp_lower_t_live_generation_finished",
                                "running",
                                std::string("generated live ") + state.label + " source artifact",
                                details);
        return state;
    }

    JsonValue details = JsonValue::object();
    details.as_object()["source_label"] = state.label;
    details.as_object()["source_error"] = state.source.error;
    if (auto helper_error_it = helper_result.as_object().find("error"); helper_error_it != helper_result.as_object().end()) {
        details.as_object()["helper_error"] = helper_error_it->second;
    }
    checkpoint.append_phase(result,
                            upper_t ? "slurp_t_live_generation_finished" : "slurp_lower_t_live_generation_finished",
                            "running",
                            std::string("live ") + state.label + " source artifact generation did not yield a reusable source",
                            details);
    return state;
}

auto load_directory_structure_fsroot_index(std::string const &device_name,
                                           std::string const &artifact_directory,
                                           SlurpTSourceArtifact const &source,
                                           bool upper_t) -> SlurpFsrootIndexArtifact{
    return upper_t
        ? load_slurp_t_fsroot_index_artifact(device_name, artifact_directory, source)
        : load_slurp_lower_t_fsroot_index_artifact(device_name, artifact_directory, source);
}

auto build_directory_structure_fsroot_index(std::string const &device_name,
                                            std::string const &artifact_directory,
                                            bool upper_t,
                                            bool checkpoint_enabled) -> JsonValue{
    return upper_t
        ? run_encrypted_root_tree_slurp_t_fsroot_index_build(device_name, artifact_directory, checkpoint_enabled)
        : run_encrypted_root_tree_slurp_lower_t_fsroot_index_build(device_name, artifact_directory, checkpoint_enabled);
}

auto index_reuse_details(DirectoryStructureIndexState const &state,
                         SlurpTSourceArtifact const &source,
                         std::string const &label) -> JsonValue{
    JsonValue details = JsonValue::object();
    auto &root = details.as_object();
    root["source_label"] = label;
    root["index_reuse_mode"] = state.reuse_mode;
    root["index_artifact_path"] = state.index.artifact_path;
    root["source_output_directory"] = source.output_directory;
    root["fsroot_index_reuse"] = state.index.summary;
    return details;
}

auto ensure_matching_directory_structure_fsroot_index(std::string const &device_name,
                                                      std::string const &artifact_directory,
                                                      SlurpTSourceArtifact const &source,
                                                      bool upper_t,
                                                      SlurpProbeCheckpointWriter &checkpoint,
                                                      JsonValue &result) -> DirectoryStructureIndexState{
    DirectoryStructureIndexState state;
    std::string const label = upper_t ? "slurp -T" : "slurp -t";

    state.index = load_directory_structure_fsroot_index(device_name, artifact_directory, source, upper_t);
    state.reuse_mode = state.index.matches_source ? "reused" : "unavailable";
    checkpoint.append_phase(result,
                            "fsroot_index_reuse_started",
                            "running",
                            std::string("checking matching fsroot index for ") + label,
                            index_reuse_details(state, source, label));
    if (state.index.matches_source) {
        checkpoint.append_phase(result,
                                "fsroot_index_reused",
                                "running",
                                std::string("reusing matching fsroot index for ") + label,
                                index_reuse_details(state, source, label));
        return state;
    }

    state.reuse_mode = "unavailable";
    checkpoint.append_phase(result,
                            "fsroot_index_build_started",
                            "running",
                            std::string("building matching fsroot index for ") + label,
                            index_reuse_details(state, source, label));
    state.build_result = build_directory_structure_fsroot_index(
        device_name,
        artifact_directory,
        upper_t,
        checkpoint.checkpoint_enabled);
    state.index = load_directory_structure_fsroot_index(device_name, artifact_directory, source, upper_t);
    if (state.index.matches_source) {
        state.reuse_mode = "built_live";
        checkpoint.append_phase(result,
                                "fsroot_index_build_finished",
                                "running",
                                std::string("built matching fsroot index for ") + label,
                                index_reuse_details(state, source, label));
        return state;
    }

    JsonValue details = index_reuse_details(state, source, label);
    auto &details_root = details.as_object();
    details_root["build_status"] = state.build_result.as_object().find("status") == state.build_result.as_object().end()
        ? JsonValue("unknown")
        : state.build_result.as_object().at("status");
    if (auto error_it = state.build_result.as_object().find("error"); error_it != state.build_result.as_object().end()) {
        details_root["build_error"] = error_it->second;
    }
    if (!state.index.error.empty()) {
        details_root["index_error"] = state.index.error;
    }
    checkpoint.append_phase(result,
                            "fsroot_index_build_finished",
                            "blocked",
                            std::string("failed to build a matching fsroot index for ") + label,
                            details);
    return state;
}

auto run_encrypted_volume_directory_structure(std::string const &device_name,
                                              std::string const &password_literal,
                                              bool password_literal_provided,
                                              std::string const &artifact_directory,
                                              DirectoryStructureSourcePreference source_preference,
                                              bool allow_live_generation,
                                              std::optional<std::chrono::seconds> timeout,
                                              ::apfs_poc::SlurpCurrentViewLimits limits,
                                              bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedVolumeDirectoryStructure);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "directory structure is reconstructed only from APFS tree current-view data derived from slurpAPFSMeta outputs; mounted filesystem traversal is not used";
    root["status"] = "running";
    root["phase"] = "slurp_t_source_resolution_started";
    root["directory_structure"] = blocked_directory_structure_payload("directory structure is not available yet");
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

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = password_literal,
        .password_literal_provided = password_literal_provided,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedVolumeDirectoryStructure,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "slurp_t_source_resolution_started", "running");

    auto evaluate_source = [&](SlurpTSourceArtifact const &source,
                               std::string const &source_mode,
                               bool used_lower_t_fallback) -> JsonValue {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["item_count"] = 0LL;
        DirectoryStructureIndexState index_state =
            ensure_matching_directory_structure_fsroot_index(device_name,
                                                            artifact_directory,
                                                            source,
                                                            !used_lower_t_fallback,
                                                            checkpoint,
                                                            result);
        blocked.as_object()["fsroot_index_reuse"] = index_state.index.summary;
        blocked.as_object()["index_reuse_mode"] = index_state.reuse_mode;
        blocked.as_object()["index_artifact_path"] = index_state.index.artifact_path;
        blocked.as_object()["source_output_directory"] = source.output_directory;
        if (!index_state.index.matches_source) {
            blocked.as_object()["error"] = index_state.index.error.empty()
                ? "matching fsroot index is unavailable"
                : index_state.index.error;
            return blocked;
        }

        SlurpFsrootLeafHarvestProgressCallback progress_callback =
            [&](std::string const &phase,
                std::string const &status,
                std::string const &message,
                JsonValue const &details) {
                checkpoint.append_phase(result, phase, status, message, details);
            };
        JsonValue current_view = run_slurp_fsroot_current_view_from_index(index_state.index.index,
                                                                         &progress_callback,
                                                                         timeout,
                                                                         limits);
        if (current_view.as_object().at("status").string_or("blocked") != "ok") {
            if (auto error_it = current_view.as_object().find("error");
                error_it != current_view.as_object().end()) {
                blocked.as_object()["error"] = error_it->second;
            }
            return blocked;
        }
        JsonValue normalized = normalized_directory_structure_from_current_view(current_view,
                                                                                source_mode,
                                                                                used_lower_t_fallback);
        auto &normalized_root = normalized.as_object();
        normalized_root["apfs_tree_diagnostics"] =
            directory_structure_current_view_diagnostics(device_name,
                                                        source,
                                                        index_state,
                                                        current_view,
                                                        source_mode);
        normalized_root["fsroot_index_reuse"] = index_state.index.summary;
        normalized_root["index_reuse_mode"] = index_state.reuse_mode;
        normalized_root["index_artifact_path"] = index_state.index.artifact_path;
        normalized_root["source_output_directory"] = source.output_directory;
        return normalized;
    };

    DirectoryStructureSourceState upper_t_source;
    if (source_preference != DirectoryStructureSourcePreference::LowerT) {
        upper_t_source = ensure_directory_structure_source(device_name,
                                                           password_literal,
                                                           password_literal_provided,
                                                           artifact_directory,
                                                           true,
                                                           allow_live_generation,
                                                           checkpoint,
                                                           result,
                                                           timeout);
    } else {
        upper_t_source.label = "slurp -T";
    }
    JsonValue upper_t_flat_paths = JsonValue::object();
    if (source_preference != DirectoryStructureSourcePreference::LowerT &&
        upper_t_source.source.ready) {
        checkpoint.append_phase(result,
                                "slurp_t_current_view_started",
                                "running",
                                "building APFS tree current-view from slurp -T source",
                                JsonValue::object());
        std::string const source_mode = upper_t_source.live_generated
            ? "apfs_tree_slurp_t_live"
            : "apfs_tree_slurp_t_reused";
        upper_t_flat_paths = evaluate_source(upper_t_source.source, source_mode, false);
        JsonValue details = JsonValue::object();
        details.as_object()["source_mode"] = source_mode;
        details.as_object()["flat_paths_status"] = upper_t_flat_paths.as_object().at("status").string_or("blocked");
        details.as_object()["item_count"] = upper_t_flat_paths.as_object().at("item_count").int_or();
        checkpoint.append_phase(result,
                                "slurp_t_current_view_finished",
                                "running",
                                "slurp -T current-view evaluation finished",
                                details);
        if (upper_t_flat_paths.as_object().at("status").string_or() == "ok" &&
            upper_t_flat_paths.as_object().at("item_count").int_or() > 0) {
            JsonValue target_volume = directory_structure_target_volume_json(device_name, upper_t_source.source);
            root["target_volume"] = target_volume;
            root["source_mode"] = source_mode;
            root["fsroot_index_reuse"] = upper_t_flat_paths.as_object().at("fsroot_index_reuse");
            root["index_reuse_mode"] = upper_t_flat_paths.as_object().at("index_reuse_mode");
            root["index_artifact_path"] = upper_t_flat_paths.as_object().at("index_artifact_path");
            root["source_output_directory"] = upper_t_flat_paths.as_object().at("source_output_directory");
            root["flat_paths"] = directory_structure_flat_paths_payload(upper_t_flat_paths);
            root["directory_structure"] =
                directory_structure_payload_from_flat_paths(upper_t_flat_paths,
                                                            source_mode,
                                                            target_volume);
            root["status"] = "ok";
            root["phase"] = "done";
            checkpoint.flush(result);
            return result;
        }
    }

    JsonValue lower_t_flat_paths = JsonValue::object();
    bool const should_try_lower_t =
        source_preference != DirectoryStructureSourcePreference::UpperT &&
        (source_preference == DirectoryStructureSourcePreference::LowerT ||
         json_string_field(upper_t_flat_paths, "status", "blocked") != "ok" ||
         json_int_field(upper_t_flat_paths, "item_count", 0) <= 0);
    DirectoryStructureSourceState lower_t_source;
    if (should_try_lower_t) {
        lower_t_source = ensure_directory_structure_source(device_name,
                                                           password_literal,
                                                           password_literal_provided,
                                                           artifact_directory,
                                                           false,
                                                           allow_live_generation,
                                                           checkpoint,
                                                           result,
                                                           timeout);
    } else {
        lower_t_source.label = "slurp -t";
    }
    if (should_try_lower_t && lower_t_source.source.ready) {
        checkpoint.append_phase(result,
                                "slurp_lower_t_current_view_started",
                                "running",
                                "building APFS tree current-view from slurp -t source",
                                JsonValue::object());
        std::string const source_mode = lower_t_source.live_generated
            ? "apfs_tree_slurp_lower_t_live"
            : "apfs_tree_slurp_lower_t_reused";
        lower_t_flat_paths = evaluate_source(lower_t_source.source, source_mode, true);
        JsonValue details = JsonValue::object();
        details.as_object()["source_mode"] = source_mode;
        details.as_object()["flat_paths_status"] = lower_t_flat_paths.as_object().at("status").string_or("blocked");
        details.as_object()["item_count"] = lower_t_flat_paths.as_object().at("item_count").int_or();
        checkpoint.append_phase(result,
                                "slurp_lower_t_current_view_finished",
                                "running",
                                "slurp -t current-view evaluation finished",
                                details);
        if (lower_t_flat_paths.as_object().at("status").string_or() == "ok" &&
            lower_t_flat_paths.as_object().at("item_count").int_or() > 0) {
            JsonValue target_volume = directory_structure_target_volume_json(device_name, lower_t_source.source);
            root["target_volume"] = target_volume;
            root["source_mode"] = source_mode;
            root["fsroot_index_reuse"] = lower_t_flat_paths.as_object().at("fsroot_index_reuse");
            root["index_reuse_mode"] = lower_t_flat_paths.as_object().at("index_reuse_mode");
            root["index_artifact_path"] = lower_t_flat_paths.as_object().at("index_artifact_path");
            root["source_output_directory"] = lower_t_flat_paths.as_object().at("source_output_directory");
            root["flat_paths"] = directory_structure_flat_paths_payload(lower_t_flat_paths);
            root["directory_structure"] =
                directory_structure_payload_from_flat_paths(lower_t_flat_paths,
                                                            source_mode,
                                                            target_volume);
            root["status"] = "ok";
            root["phase"] = "done";
            checkpoint.flush(result);
            return result;
        }
    }

    root["status"] = "blocked";
    root["phase"] = "done";
    bool const requested_upper_t = source_preference == DirectoryStructureSourcePreference::UpperT;
    bool const requested_lower_t = source_preference == DirectoryStructureSourcePreference::LowerT;
    bool const no_reusable_requested_source =
        (requested_upper_t && !upper_t_source.source.ready) ||
        (requested_lower_t && !lower_t_source.source.ready) ||
        (source_preference == DirectoryStructureSourcePreference::Auto &&
         !upper_t_source.source.ready &&
         (!should_try_lower_t || !lower_t_source.source.ready));
    if (no_reusable_requested_source) {
        if (allow_live_generation && !password_literal_provided) {
            root["blocked_reason"] = "password_required_for_helper_source_generation";
            root["error"] =
                "no reusable slurp -T or -t source artifact is available and --password-literal was not provided";
        } else if (!allow_live_generation) {
            root["blocked_reason"] = "slurp_source_artifact_not_available";
            root["error"] =
                "no reusable slurp source artifact is available for directory reconstruction; run slurp acquire first";
        } else {
            root["blocked_reason"] = "helper_fallback_produced_no_directory_entries";
            root["error"] = "slurp helper source generation did not yield reusable APFS tree directory entries";
        }
    } else {
        root["blocked_reason"] = "helper_fallback_produced_no_directory_entries";
        std::string error = "slurp -T and slurp -t did not produce APFS tree directory entries";
        if (auto error_it = upper_t_flat_paths.as_object().find("error"); error_it != upper_t_flat_paths.as_object().end()) {
            error += "; slurp -T current-view: " + error_it->second.string_or();
        }
        if (!upper_t_source.source.error.empty()) {
            error += "; slurp -T source: " + upper_t_source.source.error;
        }
        if (auto error_it = lower_t_flat_paths.as_object().find("error"); error_it != lower_t_flat_paths.as_object().end()) {
            error += "; slurp -t current-view: " + error_it->second.string_or();
        }
        if (!lower_t_source.source.error.empty()) {
            error += "; slurp -t source: " + lower_t_source.source.error;
        }
        root["error"] = error;
    }
    root["directory_structure"] = blocked_directory_structure_payload(root["error"].string_or());
    checkpoint.flush(result);
    return result;
}


}  // namespace apfs_poc::probe_internal
