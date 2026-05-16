#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_encrypted_root_tree_slurp_fsroot_cross_source_study(std::string const &device_name,
                                                             std::string const &artifact_directory) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only cross-source study; existing helper, fsroot index, current-view, and private namespace artifacts are summarized without executing helpers or scanning sparsebundles";
    root["status"] = "running";

    std::vector<SlurpSourceMode> const modes = {
        {"slurp_v",
         "slurp -v",
         "-v",
         ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
         std::nullopt,
         std::nullopt,
         std::nullopt},
        {"slurp_upper_t",
         "slurp -T",
         "-T",
         ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy},
        {"slurp_lower_t",
         "slurp -t",
         "-t",
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy},
        {"slurp_upper_t_unknown",
         "slurp -T + -U",
         "-T -U",
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy},
        {"slurp_lower_t_unknown",
         "slurp -t + -U",
         "-t -U",
         ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy},
    };

    JsonValue sources = JsonValue::array();
    struct ComparableSource {
        std::string key;
        std::string label;
        JsonValue source_summary;
        JsonValue index_summary;
        JsonValue current_view_summary;
        JsonValue private_namespace_summary;
    };
    std::vector<ComparableSource> comparable;
    JsonValue missing = JsonValue::array();

    for (SlurpSourceMode const &mode : modes) {
        SlurpTSourceArtifact source = load_source_for_mode(device_name, artifact_directory, mode);
        JsonValue source_summary = source_artifact_mode_summary(mode.label, mode.mode_flag.c_str(), source);
        JsonValue item = JsonValue::object();
        auto &item_root = item.as_object();
        item_root["key"] = mode.key;
        item_root["label"] = mode.label;
        item_root["mode_flag"] = mode.mode_flag;
        item_root["source"] = source_summary;
        item_root["ready"] = source.ready;

        JsonValue index_summary = JsonValue::object();
        index_summary.as_object()["status"] = "blocked";
        index_summary.as_object()["error"] = "source is not ready";
        if (source.ready && mode.index_scenario.has_value()) {
            SlurpFsrootIndexArtifact index = load_fsroot_index_for_mode(device_name, artifact_directory, source, mode);
            index_summary = index.summary;
            if (index.matches_source) {
                index_summary.as_object()["metrics"] = source_index_metrics(index.index);
            }
        } else if (source.ready) {
            index_summary.as_object()["error"] = "no fsroot index scenario is defined for this source mode";
        }
        item_root["fsroot_index"] = index_summary;

        JsonValue current_view_summary =
            read_analysis_artifact_summary(device_name,
                                           artifact_directory,
                                           mode.current_view_scenario,
                                           "current_view");
        JsonValue private_namespace_summary =
            read_analysis_artifact_summary(device_name,
                                           artifact_directory,
                                           mode.private_namespace_scenario,
                                           "private_namespace");
        item_root["fsroot_current_view"] = current_view_summary;
        item_root["fsroot_private_namespace"] = private_namespace_summary;

        bool const comparable_source =
            current_view_summary.as_object().at("status").string_or() == "ok" ||
            private_namespace_summary.as_object().at("status").string_or() == "ok" ||
            index_summary.as_object().at("status").string_or() == "ok";
        item_root["comparable"] = comparable_source;
        if (comparable_source) {
            comparable.push_back(ComparableSource {
                mode.key,
                mode.label,
                source_summary,
                index_summary,
                current_view_summary,
                private_namespace_summary,
            });
        } else {
            JsonValue missing_item = JsonValue::object();
            missing_item.as_object()["key"] = mode.key;
            missing_item.as_object()["label"] = mode.label;
            missing_item.as_object()["reason"] =
                source.ready || source.error.empty()
                    ? "matching downstream fsroot analysis artifact is unavailable"
                    : source.error;
            missing.as_array().push_back(std::move(missing_item));
        }
        sources.as_array().push_back(std::move(item));
    }

    root["sources"] = sources;
    root["missing_or_unavailable_sources"] = missing;
    root["comparable_source_count"] = static_cast<long long>(comparable.size());

    JsonValue deltas = JsonValue::object();
    auto &delta_root = deltas.as_object();
    delta_root["unresolved_child_count"] = JsonValue::array();
    delta_root["branch_child_only_unresolved"] = JsonValue::array();
    delta_root["flat_path_item_count"] = JsonValue::array();
    delta_root["candidate_root_count"] = JsonValue::array();
    delta_root["selected_root_oid_xid"] = JsonValue::array();
    delta_root["candidate_root_diversity"] = JsonValue::object();
    delta_root["selected_root_oid_xid_drift"] = JsonValue::object();

    auto find_comparable = [&](std::string const &key) -> ComparableSource const * {
        for (ComparableSource const &source : comparable) {
            if (source.key == key) {
                return &source;
            }
        }
        return nullptr;
    };
    auto add_pair = [&](std::string const &left_key, std::string const &right_key) {
        ComparableSource const *left = find_comparable(left_key);
        ComparableSource const *right = find_comparable(right_key);
        if (left == nullptr || right == nullptr) {
            return;
        }
        long long const left_unresolved =
            json_int_field(left->current_view_summary, "unresolved_child_reference_count");
        long long const right_unresolved =
            json_int_field(right->current_view_summary, "unresolved_child_reference_count");
        delta_root["unresolved_child_count"].as_array().push_back(
            make_delta_json(left->label, right->label, left_unresolved, right_unresolved));

        long long const left_branch_child =
            json_int_field(left->private_namespace_summary, "present_as_branch_child_value_count");
        long long const right_branch_child =
            json_int_field(right->private_namespace_summary, "present_as_branch_child_value_count");
        delta_root["branch_child_only_unresolved"].as_array().push_back(
            make_delta_json(left->label, right->label, left_branch_child, right_branch_child));

        long long const left_flat_paths =
            json_int_field(left->current_view_summary, "flat_path_item_count");
        long long const right_flat_paths =
            json_int_field(right->current_view_summary, "flat_path_item_count");
        delta_root["flat_path_item_count"].as_array().push_back(
            make_delta_json(left->label, right->label, left_flat_paths, right_flat_paths));

        long long const left_candidate_roots =
            json_int_field(left->current_view_summary, "candidate_root_count",
                           left->index_summary.as_object().find("metrics") == left->index_summary.as_object().end()
                               ? 0
                               : json_int_field(left->index_summary.as_object().at("metrics"),
                                                "candidate_root_count_from_index"));
        long long const right_candidate_roots =
            json_int_field(right->current_view_summary, "candidate_root_count",
                           right->index_summary.as_object().find("metrics") == right->index_summary.as_object().end()
                               ? 0
                               : json_int_field(right->index_summary.as_object().at("metrics"),
                                                "candidate_root_count_from_index"));
        delta_root["candidate_root_count"].as_array().push_back(
            make_delta_json(left->label, right->label, left_candidate_roots, right_candidate_roots));

        JsonValue drift = JsonValue::object();
        auto &drift_root = drift.as_object();
        drift_root["left"] = left->label;
        drift_root["right"] = right->label;
        drift_root["left_selected_root_oid"] = selected_root_field(left->current_view_summary, "root_oid");
        drift_root["right_selected_root_oid"] = selected_root_field(right->current_view_summary, "root_oid");
        drift_root["left_selected_root_xid"] = selected_root_field(left->current_view_summary, "root_xid");
        drift_root["right_selected_root_xid"] = selected_root_field(right->current_view_summary, "root_xid");
        drift_root["oid_changed"] =
            drift_root["left_selected_root_oid"].int_or() != drift_root["right_selected_root_oid"].int_or();
        drift_root["xid_changed"] =
            drift_root["left_selected_root_xid"].int_or() != drift_root["right_selected_root_xid"].int_or();
        delta_root["selected_root_oid_xid"].as_array().push_back(std::move(drift));
    };

    add_pair("slurp_upper_t", "slurp_lower_t");
    add_pair("slurp_upper_t", "slurp_upper_t_unknown");
    add_pair("slurp_lower_t", "slurp_lower_t_unknown");

    std::set<long long> candidate_root_counts;
    std::set<std::string> selected_root_pairs;
    for (ComparableSource const &source : comparable) {
        long long const candidate_count =
            json_int_field(source.current_view_summary, "candidate_root_count",
                           source.index_summary.as_object().find("metrics") == source.index_summary.as_object().end()
                               ? 0
                               : json_int_field(source.index_summary.as_object().at("metrics"),
                                                "candidate_root_count_from_index"));
        candidate_root_counts.insert(candidate_count);
        long long const root_oid = selected_root_field(source.current_view_summary, "root_oid");
        long long const root_xid = selected_root_field(source.current_view_summary, "root_xid");
        selected_root_pairs.insert(std::to_string(root_oid) + ":" + std::to_string(root_xid));
    }
    delta_root["candidate_root_diversity"].as_object()["distinct_candidate_root_counts"] =
        static_cast<long long>(candidate_root_counts.size());
    delta_root["selected_root_oid_xid_drift"].as_object()["distinct_selected_root_oid_xid_pairs"] =
        static_cast<long long>(selected_root_pairs.size());
    delta_root["selected_root_oid_xid_drift"].as_object()["drift_observed"] = selected_root_pairs.size() > 1;
    root["cross_source_deltas"] = std::move(deltas);

    if (comparable.size() >= 2) {
        root["status"] = "ok";
    } else {
        root["status"] = "blocked";
        root["error"] = "fewer than two comparable slurp fsroot sources are available";
    }
    return result;
}

auto helper_artifact_basic_summary(std::string const &device_name,
                                   std::string const &artifact_directory,
                                   SlurpAcquisitionSourceMode const &mode) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    std::filesystem::path const path =
        slurp_helper_artifact_path(device_name, artifact_directory, mode.helper_scenario);
    root["artifact_path"] = path.string();
    root["status"] = "blocked";
    root["label"] = mode.label;
    root["mode_flag"] = mode.mode_flag;
    if (!std::filesystem::exists(path)) {
        root["error"] = "helper artifact does not exist";
        return summary;
    }

    JsonValue child = JsonValue::object();
    std::string error;
    if (!load_json_child_result(path, child, error)) {
        root["error"] = error;
        return summary;
    }

    auto const &child_object = child.as_object();
    root["status"] = json_string_field(child, "status", "blocked");
    if (auto output_it = child_object.find("helper_output_mode"); output_it != child_object.end()) {
        root["helper_output_mode"] = output_it->second;
    }
    if (auto output_it = child_object.find("output_directory"); output_it != child_object.end()) {
        root["output_directory"] = output_it->second;
    }
    if (auto error_it = child_object.find("error"); error_it != child_object.end()) {
        root["error"] = error_it->second;
    }
    if (auto reason_it = child_object.find("blocked_reason"); reason_it != child_object.end()) {
        root["blocked_reason"] = reason_it->second;
    }

    if (auto attempts_it = child_object.find("helper_attempts"); attempts_it != child_object.end()) {
        root["helper_attempt_count"] = static_cast<long long>(attempts_it->second.as_array().size());
        root["generated_file_count_total"] = 0LL;
        root["timed_out_attempt_count"] = 0LL;
        for (JsonValue const &attempt : attempts_it->second.as_array()) {
            auto const &attempt_object = attempt.as_object();
            root["generated_file_count_total"] =
                root["generated_file_count_total"].int_or() + attempt_object.at("generated_file_count").int_or();
            if (attempt_object.at("timed_out").bool_or(false)) {
                root["timed_out_attempt_count"] = root["timed_out_attempt_count"].int_or() + 1;
            }
        }
    }
    if (auto metadata_it = child_object.find("metadata_scan"); metadata_it != child_object.end()) {
        auto const &metadata = metadata_it->second.as_object();
        root["metadata_scan_status"] = json_string_field(metadata_it->second, "status", "blocked");
        if (auto reason_it = metadata.find("blocked_reason"); reason_it != metadata.end()) {
            root["metadata_scan_blocked_reason"] = reason_it->second;
        }
        if (auto presence_it = metadata.find("metadata_presence_signal"); presence_it != metadata.end()) {
            root["metadata_presence_signal"] = presence_it->second;
        }
    }
    if (auto direct_it = child_object.find("direct_root_tree_lookup"); direct_it != child_object.end()) {
        auto const &direct = direct_it->second.as_object();
        JsonValue direct_summary = JsonValue::object();
        direct_summary.as_object()["status"] = json_string_field(direct_it->second, "status", "blocked");
        direct_summary.as_object()["root_tree_match"] = direct.find("root_tree_match") != direct.end() &&
                                                        direct.at("root_tree_match").bool_or(false);
        if (auto error_it = direct.find("error"); error_it != direct.end()) {
            direct_summary.as_object()["error"] = error_it->second;
        }
        root["direct_root_tree_lookup"] = std::move(direct_summary);
    }
    if (auto stdout_it = child_object.find("stdout_recon"); stdout_it != child_object.end()) {
        auto const &stdout_recon = stdout_it->second.as_object();
        JsonValue stdout_summary = JsonValue::object();
        auto &stdout_root = stdout_summary.as_object();
        stdout_root["framing_detected"] = stdout_recon.find("framing_detected") != stdout_recon.end() &&
                                          stdout_recon.at("framing_detected").bool_or(false);
        stdout_root["target_root_tree_match"] = stdout_recon.find("target_root_tree_match") != stdout_recon.end() &&
                                                stdout_recon.at("target_root_tree_match").bool_or(false);
        stdout_root["target_root_tree_frame_seen"] =
            stdout_recon.find("target_root_tree_frame_seen") != stdout_recon.end() &&
            stdout_recon.at("target_root_tree_frame_seen").bool_or(false);
        stdout_root["checksum_valid_object_count"] =
            stdout_recon.find("checksum_valid_object_count") == stdout_recon.end()
                ? 0LL
                : stdout_recon.at("checksum_valid_object_count").int_or();
        stdout_root["reported_stdout_bytes"] =
            stdout_recon.find("reported_stdout_bytes") == stdout_recon.end()
                ? 0LL
                : stdout_recon.at("reported_stdout_bytes").int_or();
        root["stdout_recon_summary"] = std::move(stdout_summary);
    }
    if (auto raw_it = child_object.find("raw_output_recon"); raw_it != child_object.end()) {
        auto const &raw = raw_it->second.as_object();
        JsonValue raw_summary = JsonValue::object();
        auto &raw_root = raw_summary.as_object();
        raw_root["status"] = json_string_field(raw_it->second, "status", "blocked");
        raw_root["checksum_valid_object_count"] =
            raw.find("checksum_valid_object_count") == raw.end() ? 0LL : raw.at("checksum_valid_object_count").int_or();
        raw_root["fs_tree_object_signal_count"] =
            raw.find("fs_tree_object_signal_count") == raw.end() ? 0LL : raw.at("fs_tree_object_signal_count").int_or();
        if (auto reason_it = raw.find("blocked_reason"); reason_it != raw.end()) {
            raw_root["blocked_reason"] = reason_it->second;
        }
        root["raw_output_recon_summary"] = std::move(raw_summary);
    }
    return summary;
}

auto provenance_summary_from_result(JsonValue const &provenance) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["status"] = json_string_field(provenance, "status", "blocked");
    if (auto path_it = provenance.as_object().find("path_provenance"); path_it != provenance.as_object().end()) {
        auto const &path = path_it->second.as_object();
        if (auto item_count_it = path.find("item_count"); item_count_it != path.end()) {
            root["path_provenance_item_count"] = item_count_it->second;
        }
    }
    if (auto suspect_it = provenance.as_object().find("suspect_entries"); suspect_it != provenance.as_object().end()) {
        root["suspect_entries"] = suspect_it->second;
    }
    if (auto error_it = provenance.as_object().find("error"); error_it != provenance.as_object().end()) {
        root["error"] = error_it->second;
    }
    return summary;
}

auto current_view_summary_from_result(JsonValue const &current_view) -> JsonValue{
    JsonValue child = JsonValue::object();
    child.as_object()["fsroot_current_view"] = current_view;
    return current_view_summary_from_child(child);
}

auto private_namespace_summary_from_result(JsonValue const &study) -> JsonValue{
    JsonValue child = JsonValue::object();
    child.as_object()["fsroot_private_namespace_study"] = study;
    return private_namespace_summary_from_child(child);
}

auto run_encrypted_root_tree_slurp_acquisition_cross_source_study(
    std::string const &device_name,
    std::string const &artifact_directory) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only acquisition cross-source study; existing helper artifacts are summarized and supported outputs are scanned without executing helpers";
    root["status"] = "running";

    std::vector<SlurpAcquisitionSourceMode> const modes = {
        {"slurp_v", "slurp -v", "-v", ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
         std::nullopt, std::nullopt, std::nullopt, false},
        {"slurp_upper_t", "slurp -T", "-T", ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy, true},
        {"slurp_lower_t", "slurp -t", "-t", ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy, true},
        {"slurp_upper_t_unknown", "slurp -T + -U", "-T -U",
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy, true},
        {"slurp_lower_t_unknown", "slurp -t + -U", "-t -U",
         ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
         ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy, true},
        {"slurp_g", "slurp -t -g", "-t -g", ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
         std::nullopt, std::nullopt, std::nullopt, true},
        {"slurp_upper_g", "slurp -T -g", "-T -g", ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
         std::nullopt, std::nullopt, std::nullopt, true},
        {"slurp_g_unknown", "slurp -t -U -g", "-t -U -g",
         ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
         std::nullopt, std::nullopt, std::nullopt, true},
        {"slurp_upper_g_unknown", "slurp -T -U -g", "-T -U -g",
         ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
         std::nullopt, std::nullopt, std::nullopt, true},
        {"stdout_lower_t", "slurp -t -s", "-t -s",
         ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
         std::nullopt, std::nullopt, std::nullopt, false},
        {"stdout_upper_t", "slurp -T -s", "-T -s",
         ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
         std::nullopt, std::nullopt, std::nullopt, false},
        {"raw_output", "slurp -t -r", "-t -r",
         ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
         std::nullopt, std::nullopt, std::nullopt, false},
    };

    constexpr long long kFallbackBaselineFsTreeNodeCount = 10;
    constexpr long long kFallbackBaselineFlatPathItemCount = 1;
    JsonValue sources = JsonValue::array();
    long long baseline_fs_tree_nodes = kFallbackBaselineFsTreeNodeCount;
    long long baseline_unresolved_children = 0;
    long long baseline_flat_paths = kFallbackBaselineFlatPathItemCount;
    bool baseline_loaded = false;
    long long supported_source_count = 0;
    long long improved_source_count = 0;
    long long max_fs_tree_node_count = 0;
    long long max_flat_path_item_count = 0;
    long long min_unresolved_child_count = std::numeric_limits<long long>::max();

    for (SlurpAcquisitionSourceMode const &mode : modes) {
        JsonValue item = JsonValue::object();
        auto &item_root = item.as_object();
        item_root["key"] = mode.key;
        item_root["label"] = mode.label;
        item_root["mode_flag"] = mode.mode_flag;
        item_root["helper_artifact"] = helper_artifact_basic_summary(device_name, artifact_directory, mode);

        SlurpSourceMode source_mode {
            mode.key,
            mode.label,
            mode.mode_flag,
            mode.helper_scenario,
            mode.index_scenario,
            mode.current_view_scenario,
            mode.private_namespace_scenario,
        };
        SlurpTSourceArtifact source = load_source_for_mode(device_name, artifact_directory, source_mode);
        item_root["source"] = source_artifact_mode_summary(mode.label, mode.mode_flag.c_str(), source);

        JsonValue index_summary = JsonValue::object();
        index_summary.as_object()["status"] = "blocked";
        index_summary.as_object()["error"] = mode.supports_fsroot_analysis
            ? "source is not ready"
            : "source mode is reconnaissance-only and is not an fsroot index input";
        JsonValue index_json = JsonValue::object();
        bool index_available_for_analysis = false;

        if (mode.supports_fsroot_analysis && source.ready) {
            if (mode.index_scenario.has_value()) {
                SlurpFsrootIndexArtifact index =
                    load_fsroot_index_for_mode(device_name, artifact_directory, source, source_mode);
                index_summary = index.summary;
                if (index.matches_source) {
                    index_json = index.index;
                    index_available_for_analysis = true;
                    index_summary.as_object()["metrics"] = source_index_metrics(index.index);
                }
            }
            if (!index_available_for_analysis) {
                SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
                JsonValue direct_index = run_slurp_fsroot_index_build(input, nullptr);
                index_summary.as_object()["status"] = direct_index.as_object().at("status").string_or("blocked");
                index_summary.as_object()["reuse_mode"] = "direct_readonly_scan_inside_acquisition_study";
                index_summary.as_object()["metrics"] = source_index_metrics(direct_index);
                if (index_summary.as_object()["status"].string_or() == "ok") {
                    index_json = direct_index;
                    index_available_for_analysis = true;
                } else if (auto error_it = direct_index.as_object().find("error");
                           error_it != direct_index.as_object().end()) {
                    index_summary.as_object()["error"] = error_it->second;
                }
            }
        } else if (mode.supports_fsroot_analysis && mode.index_scenario.has_value()) {
            SlurpFsrootIndexArtifact index =
                load_slurp_fsroot_index_artifact_without_source(device_name,
                                                                artifact_directory,
                                                                *mode.index_scenario,
                                                                mode.label.c_str());
            index_summary = index.summary;
            if (index.matches_source) {
                index_json = index.index;
                index_available_for_analysis = true;
                index_summary.as_object()["metrics"] = source_index_metrics(index.index);
            }
        }
        item_root["fsroot_index"] = index_summary;

        JsonValue current_view_summary = read_analysis_artifact_summary(device_name,
                                                                        artifact_directory,
                                                                        mode.current_view_scenario,
                                                                        "current_view");
        if (index_available_for_analysis &&
            current_view_summary.as_object().at("status").string_or() != "ok") {
            JsonValue current_view = run_slurp_fsroot_current_view_from_index(index_json, nullptr);
            current_view_summary = current_view_summary_from_result(current_view);
            current_view_summary.as_object()["reuse_mode"] = "direct_index_result_inside_acquisition_study";
        }
        item_root["fsroot_current_view"] = current_view_summary;

        JsonValue private_namespace_summary = read_analysis_artifact_summary(device_name,
                                                                             artifact_directory,
                                                                             mode.private_namespace_scenario,
                                                                             "private_namespace");
        if (index_available_for_analysis &&
            private_namespace_summary.as_object().at("status").string_or() != "ok") {
            JsonValue private_namespace = run_slurp_fsroot_private_namespace_study_from_index(index_json, nullptr);
            private_namespace_summary = private_namespace_summary_from_result(private_namespace);
            private_namespace_summary.as_object()["reuse_mode"] = "direct_index_result_inside_acquisition_study";
        }
        item_root["fsroot_private_namespace"] = private_namespace_summary;

        long long const fs_tree_nodes =
            index_summary.as_object().find("metrics") == index_summary.as_object().end()
                ? 0
                : json_int_field(index_summary.as_object().at("metrics"), "valid_fs_tree_node_count");
        long long unresolved_children =
            json_int_field(current_view_summary, "unresolved_child_reference_count", -1);
        if (unresolved_children < 0) {
            unresolved_children =
                selected_root_field(current_view_summary, "unresolved_child_reference_count", -1);
        }
        if (unresolved_children < 0) {
            unresolved_children =
                selected_root_field(private_namespace_summary, "unresolved_child_reference_count", -1);
        }
        if (unresolved_children < 0) {
            unresolved_children =
                json_int_field(private_namespace_summary, "attempted_missing_child_count", 0);
        }
        long long flat_path_items =
            json_int_field(current_view_summary, "flat_path_item_count", -1);
        if (flat_path_items < 0) {
            flat_path_items = selected_root_field(current_view_summary, "flat_path_item_count", -1);
        }
        if (flat_path_items < 0) {
            flat_path_items = selected_root_field(private_namespace_summary, "flat_path_item_count", -1);
        }
        if (flat_path_items < 0) {
            flat_path_items = 0;
        }
        item_root["valid_fs_tree_node_count"] = fs_tree_nodes;
        item_root["unresolved_child_reference_count"] = unresolved_children;
        item_root["flat_path_item_count"] = flat_path_items;

        if (mode.key == "slurp_lower_t" &&
            (fs_tree_nodes > 0 || unresolved_children > 0 || flat_path_items > 0)) {
            baseline_fs_tree_nodes = fs_tree_nodes;
            baseline_unresolved_children = unresolved_children;
            baseline_flat_paths = flat_path_items;
            baseline_loaded = true;
        }

        bool const improved =
            fs_tree_nodes > baseline_fs_tree_nodes ||
            (baseline_unresolved_children > 0 && unresolved_children > 0 &&
             unresolved_children < baseline_unresolved_children) ||
            flat_path_items > baseline_flat_paths;
        item_root["delta_vs_lower_t_baseline"] = JsonValue::object();
        item_root["delta_vs_lower_t_baseline"].as_object()["fs_tree_node_count"] =
            fs_tree_nodes - baseline_fs_tree_nodes;
        item_root["delta_vs_lower_t_baseline"].as_object()["unresolved_child_reference_count"] =
            baseline_unresolved_children == 0 ? JsonValue() : JsonValue(unresolved_children - baseline_unresolved_children);
        item_root["delta_vs_lower_t_baseline"].as_object()["flat_path_item_count"] =
            flat_path_items - baseline_flat_paths;
        item_root["improved_vs_lower_t_baseline"] = improved;

        bool const analysis_artifact_available =
            index_available_for_analysis ||
            current_view_summary.as_object().at("status").string_or("blocked") == "ok" ||
            private_namespace_summary.as_object().at("status").string_or("blocked") == "ok";
        item_root["analysis_artifact_available"] = analysis_artifact_available;

        if (analysis_artifact_available) {
            supported_source_count++;
            max_fs_tree_node_count = std::max(max_fs_tree_node_count, fs_tree_nodes);
            max_flat_path_item_count = std::max(max_flat_path_item_count, flat_path_items);
            if (unresolved_children > 0) {
                min_unresolved_child_count = std::min(min_unresolved_child_count, unresolved_children);
            }
            if (index_available_for_analysis && improved) {
                improved_source_count++;
                JsonValue provenance = run_slurp_fsroot_leaf_provenance_from_index(index_json, nullptr);
                item_root["fsroot_provenance"] = provenance_summary_from_result(provenance);
            } else if (improved) {
                improved_source_count++;
            }
        }

        sources.as_array().push_back(std::move(item));
    }

    root["sources"] = std::move(sources);
    root["baseline"] = JsonValue::object();
    root["baseline"].as_object()["key"] = "slurp_lower_t";
    root["baseline"].as_object()["loaded_from_artifact"] = baseline_loaded;
    root["baseline"].as_object()["valid_fs_tree_node_count"] = baseline_fs_tree_nodes;
    root["baseline"].as_object()["unresolved_child_reference_count"] =
        baseline_unresolved_children == 0 ? JsonValue() : JsonValue(baseline_unresolved_children);
    root["baseline"].as_object()["flat_path_item_count"] = baseline_flat_paths;
    root["supported_fsroot_analysis_source_count"] = supported_source_count;
    root["improved_source_count"] = improved_source_count;
    root["max_valid_fs_tree_node_count"] = max_fs_tree_node_count;
    root["max_flat_path_item_count"] = max_flat_path_item_count;
    root["min_unresolved_child_reference_count"] =
        min_unresolved_child_count == std::numeric_limits<long long>::max()
            ? JsonValue()
            : JsonValue(min_unresolved_child_count);

    JsonValue conclusion = JsonValue::object();
    auto &conclusion_root = conclusion.as_object();
    if (improved_source_count > 0) {
        conclusion_root["classification"] = "slurp_acquisition_improved_fsroot_coverage";
        conclusion_root["summary"] =
            "At least one acquisition source improved fs_tree coverage, unresolved child references, or flat path count relative to lower-t.";
    } else {
        conclusion_root["classification"] =
            "slurpAPFSMeta_current_controllable_outputs_cannot_recover_complete_encrypted_directory_tree";
        conclusion_root["summary"] =
            "No available acquisition source improved over the lower-t baseline; current controllable slurpAPFSMeta outputs remain insufficient for a complete encrypted directory tree.";
    }
    root["conclusion"] = std::move(conclusion);
    root["status"] = supported_source_count > 0 ? "ok" : "blocked";
    if (root["status"].string_or() != "ok") {
        root["error"] = "no supported fsroot analysis source is available";
    }
    return result;
}

auto probe_checksum_valid(JsonValue const &probe) -> bool{
    auto verification_it = probe.as_object().find("verification");
    if (verification_it == probe.as_object().end()) {
        return false;
    }
    auto checksum_it = verification_it->second.as_object().find("checksum_valid");
    return checksum_it != verification_it->second.as_object().end() && checksum_it->second.bool_or(false);
}

auto probe_type_is_btree(JsonValue const &probe) -> bool{
    auto verification_it = probe.as_object().find("verification");
    if (verification_it == probe.as_object().end()) {
        return false;
    }
    auto btree_it = verification_it->second.as_object().find("type_is_btree");
    return btree_it != verification_it->second.as_object().end() && btree_it->second.bool_or(false);
}

auto probe_object_header_field(JsonValue const &probe,
                               char const *field,
                               std::string const &fallback) -> std::string{
    auto header_it = probe.as_object().find("object_header");
    if (header_it == probe.as_object().end()) {
        return fallback;
    }
    auto value_it = header_it->second.as_object().find(field);
    if (value_it == header_it->second.as_object().end()) {
        return fallback;
    }
    return value_it->second.string_or(fallback);
}

auto probe_object_header_int_field(JsonValue const &probe,
                                   char const *field,
                                   long long fallback) -> long long{
    auto header_it = probe.as_object().find("object_header");
    if (header_it == probe.as_object().end()) {
        return fallback;
    }
    auto value_it = header_it->second.as_object().find(field);
    if (value_it == header_it->second.as_object().end()) {
        return fallback;
    }
    return value_it->second.int_or(fallback);
}

auto probe_matches_expected_identity(JsonValue const &probe,
                                     std::uint64_t expected_oid,
                                     std::optional<std::string> const &expected_type_name,
                                     std::optional<std::string> const &expected_subtype_name,
                                     bool require_btree) -> JsonValue{
    JsonValue identity = JsonValue::object();
    auto &root = identity.as_object();
    bool const checksum_valid = probe_checksum_valid(probe);
    bool const oid_matches = static_cast<std::uint64_t>(probe_object_header_int_field(probe, "oid")) == expected_oid;
    bool const type_matches =
        !expected_type_name.has_value() || probe_object_header_field(probe, "type_name") == *expected_type_name;
    bool const subtype_matches =
        !expected_subtype_name.has_value() || probe_object_header_field(probe, "subtype_name") == *expected_subtype_name;
    bool const btree_matches = !require_btree || probe_type_is_btree(probe);
    root["checksum_valid"] = checksum_valid;
    root["oid_matches"] = oid_matches;
    root["type_matches"] = type_matches;
    root["subtype_matches"] = subtype_matches;
    root["type_is_btree"] = probe_type_is_btree(probe);
    root["identity_matches"] = checksum_valid && oid_matches && type_matches && subtype_matches && btree_matches;
    return identity;
}

auto summarize_checksum_valid_hit(SparsebundleBlockRead const &read,
                                  JsonValue const &probe,
                                  std::uint64_t target_paddr,
                                  std::uint64_t target_root_tree_oid) -> JsonValue{
    JsonValue hit = JsonValue::object();
    auto &root = hit.as_object();
    root["paddr"] = static_cast<long long>(read.paddr);
    root["delta_blocks"] = static_cast<long long>(read.paddr) - static_cast<long long>(target_paddr);
    root["band_name"] = read.band_name;
    root["offset"] = static_cast<long long>(read.offset);
    root["candidate_sha256"] = sha256_hex(read.bytes.data(), read.bytes.size());
    root["object_header"] = probe.as_object().at("object_header");
    if (auto summary_it = probe.as_object().find("btree_node_summary"); summary_it != probe.as_object().end()) {
        root["btree_node_summary"] = summary_it->second;
    }
    root["checksum_valid"] = probe_checksum_valid(probe);
    root["type_is_btree"] = probe_type_is_btree(probe);
    root["matches_target_oid"] =
        static_cast<std::uint64_t>(probe_object_header_int_field(probe, "oid")) == target_root_tree_oid;
    root["is_fs_tree"] = probe_object_header_field(probe, "subtype_name") == "fs_tree";
    root["matches_target_root_tree"] =
        root["matches_target_oid"].bool_or(false) && root["is_fs_tree"].bool_or(false) && root["type_is_btree"].bool_or(false);
    return hit;
}

auto make_address_anchor(std::string const &anchor_name,
                         JsonValue const &sparsebundle_analysis,
                         std::uint64_t paddr,
                         std::uint64_t expected_oid,
                         std::optional<std::string> const &expected_type_name,
                         std::optional<std::string> const &expected_subtype_name,
                         bool require_btree) -> JsonValue{
    JsonValue anchor = JsonValue::object();
    auto &root = anchor.as_object();
    root["anchor_name"] = anchor_name;
    root["expected_oid"] = static_cast<long long>(expected_oid);
    if (expected_type_name.has_value()) {
        root["expected_type_name"] = *expected_type_name;
    }
    if (expected_subtype_name.has_value()) {
        root["expected_subtype_name"] = *expected_subtype_name;
    }

    SparsebundleBlockRead const read = read_sparsebundle_block(
        sparsebundle_analysis,
        paddr,
        static_cast<std::uint64_t>(sparsebundle_analysis.as_object().at("block_size").int_or()));
    JsonValue mapping = sparsebundle_block_mapping_json(read);
    for (auto const &[key, value] : mapping.as_object()) {
        root[key] = value;
    }
    if (!read.ok) {
        root["status"] = "blocked";
        root["error"] = read.error;
        return anchor;
    }

    JsonValue object_probe = probe_apfs_object_block(read.bytes);
    root["object_probe"] = object_probe;
    JsonValue identity = probe_matches_expected_identity(
        object_probe,
        expected_oid,
        expected_type_name,
        expected_subtype_name,
        require_btree);
    root["identity_match"] = identity;
    if (identity.as_object().at("identity_matches").bool_or(false)) {
        root["status"] = "ok";
    } else {
        root["status"] = "blocked";
        if (auto error_it = object_probe.as_object().find("error"); error_it != object_probe.as_object().end()) {
            root["error"] = error_it->second;
        } else {
            root["error"] = "object identity did not match expected anchor";
        }
    }
    return anchor;
}


}  // namespace apfs_poc::probe_internal
