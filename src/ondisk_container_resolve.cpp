#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto run_slurp_fsroot_current_view_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                    SlurpFsrootLeafScanResult const &scan_result,
                                                    SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";

    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };

    root["sparsebundle_analysis"] = scan_result.sparsebundle_analysis;
    if (!scan_result.ok) {
        root["error"] = scan_result.error.empty() ? "fs_tree leaf scan did not complete" : scan_result.error;
        return result;
    }

    FsTreeNodeIndex const node_index = build_fs_tree_node_index(scan_result);
    std::uint64_t root_candidate_count = 0;
    for (ScannedFsTreeNodeVersion const &node : scan_result.node_versions) {
        if (node.source.node_is_root) {
            root_candidate_count++;
        }
    }

    root["scan_summary"] = scan_result.scan_summary;
    root["candidate_root_count"] = static_cast<long long>(root_candidate_count);
    root["current_view_selection_timeout_seconds"] =
        static_cast<long long>(kCurrentViewSelectionTimeout.count());
    root["selection_policy"] =
        "prefer_rebuildable_roots_then_fewer_root_kind_mismatches_then_fewer_missing_root_inodes_then_fewer_unresolved_children_then_latest_root_xid";
    root["candidate_roots"] = JsonValue::array();
    if (root_candidate_count == 0) {
        root["error"] = "no checksum-valid fs_tree root candidates were found in the sparsebundle";
        return result;
    }

    emit("current_view_selection_started",
         "running",
         "evaluating reachable current-view candidates from fs_tree roots",
         make_diagnostic_details({{"candidate_root_count", static_cast<long long>(root_candidate_count)}}));

    VolumeSuperblock harvested_volume;
    harvested_volume.uuid = input.volume_uuid;
    harvested_volume.volume_name = input.volume_name;

    CurrentViewSelectionControl selection_control {
        .progress_callback = progress_callback,
        .deadline = progress_callback == nullptr
            ? std::nullopt
            : std::optional<std::chrono::steady_clock::time_point>(
                  std::chrono::steady_clock::now() + kCurrentViewSelectionTimeout),
        .next_progress_time = std::chrono::steady_clock::now() + kCurrentViewSelectionProgressInterval,
    };
    std::string selection_error;
    std::optional<CurrentViewCandidateData> best_candidate =
        select_best_current_view_candidate(scan_result,
                                           harvested_volume,
                                           node_index,
                                           input.volume_xid,
                                           &root["candidate_roots"],
                                           progress_callback == nullptr ? nullptr : &selection_control,
                                           &selection_error);
    bool const selection_timed_out = selection_error == "current-view selection timeout exceeded";
    root["current_view_selection_timed_out"] = selection_timed_out;
    if (selection_timed_out) {
        root["current_view_selection_partial_reason"] = "current_view_selection_timeout_exceeded";
    }

    if (!best_candidate.has_value()) {
        if (!selection_error.empty()) {
            root["error"] = selection_error;
            if (selection_error == "current-view selection timeout exceeded") {
                root["blocked_reason"] = "current_view_selection_timeout_exceeded";
            }
        } else {
            root["error"] = "no current-view candidate could be evaluated";
        }
        return result;
    }

    emit("current_view_selection_finished",
         best_candidate->flat_paths.status == "ok" ? "running" : best_candidate->flat_paths.status,
         best_candidate->flat_paths.status == "ok"
             ? (selection_timed_out
                    ? "selected best current-view root candidate before selection timeout"
                    : "selected best current-view root candidate")
             : best_candidate->flat_paths.error,
         make_diagnostic_details({{"selected_root_oid", static_cast<long long>(best_candidate->root_source.source_oid)},
                                  {"selected_root_xid", static_cast<long long>(best_candidate->root_source.source_xid)},
                                  {"reachable_leaf_paddr_count",
                                   static_cast<long long>(best_candidate->reachable.reachable_leaf_paddrs.size())}}));

    LiveSupplementResult live_supplement;
    if (selection_timed_out && best_candidate->reachable.unresolved_child_reference_count > 0) {
        JsonValue skipped = JsonValue::object();
        skipped.as_object()["status"] = "skipped";
        skipped.as_object()["reason"] = "current_view_selection_timeout_exceeded";
        skipped.as_object()["unresolved_child_reference_count"] =
            static_cast<long long>(best_candidate->reachable.unresolved_child_reference_count);
        root["live_supplement"] = std::move(skipped);
    } else if (!input.device_name.empty() && best_candidate->reachable.unresolved_child_reference_count > 0) {
        emit("current_view_live_supplement_started",
             "running",
             "attempting live APFS OMAP supplement for unresolved child nodes",
             make_diagnostic_details({{"unresolved_child_reference_count",
                                       static_cast<long long>(best_candidate->reachable.unresolved_child_reference_count)}}));
        live_supplement = run_live_current_view_supplement(input, scan_result, *best_candidate);
        root["live_supplement"] = live_supplement.diagnostics;
        if (live_supplement.diagnostics.as_object().at("status").string_or() == "ok" &&
            (!live_supplement.node_versions.empty() ||
             !live_supplement.inode_versions.empty() ||
             !live_supplement.directory_versions.empty())) {
            SlurpFsrootLeafScanResult supplemented_scan = scan_result;
            supplemented_scan.node_versions.insert(supplemented_scan.node_versions.end(),
                                                   live_supplement.node_versions.begin(),
                                                   live_supplement.node_versions.end());
            supplemented_scan.inode_versions.insert(supplemented_scan.inode_versions.end(),
                                                    live_supplement.inode_versions.begin(),
                                                    live_supplement.inode_versions.end());
            supplemented_scan.directory_versions.insert(supplemented_scan.directory_versions.end(),
                                                        live_supplement.directory_versions.begin(),
                                                        live_supplement.directory_versions.end());
            FsTreeNodeIndex supplemented_index = build_fs_tree_node_index(supplemented_scan);
            ScannedFsTreeNodeVersion const *supplemented_root =
                find_scanned_node_version_exact(supplemented_index, best_candidate->root_source);
            if (supplemented_root != nullptr) {
            CurrentViewCandidateData supplemented_candidate =
                    evaluate_current_view_candidate(supplemented_scan,
                                                    *supplemented_root,
                                                    harvested_volume,
                                                    supplemented_index,
                                                    input.volume_xid);
                if (supplemented_candidate.flat_paths.status == "ok" &&
                    supplemented_candidate.reachable.unresolved_child_reference_count <=
                        best_candidate->reachable.unresolved_child_reference_count) {
                    root["live_supplement"].as_object()["reduced_unresolved_by"] = static_cast<long long>(
                        best_candidate->reachable.unresolved_child_reference_count -
                        supplemented_candidate.reachable.unresolved_child_reference_count);
                    best_candidate = std::move(supplemented_candidate);
                } else {
                    root["live_supplement"].as_object()["reduced_unresolved_by"] = 0LL;
                }
            } else {
                root["live_supplement"].as_object()["reduced_unresolved_by"] = 0LL;
            }
        }
        emit("current_view_live_supplement_finished",
             "running",
             "live APFS OMAP supplement completed",
             root["live_supplement"]);
    }

    root["selected_root"] = current_view_candidate_summary_json(*best_candidate);
    JsonValue filtering_diagnostics = JsonValue::object();
    filtering_diagnostics.as_object()["excluded_inode_version_count"] =
        static_cast<long long>(scan_result.inode_versions.size() - best_candidate->filtered_inode_version_count);
    filtering_diagnostics.as_object()["excluded_drec_version_count"] =
        static_cast<long long>(scan_result.directory_versions.size() - best_candidate->filtered_drec_version_count);
    filtering_diagnostics.as_object()["reachable_leaf_paddr_count"] =
        static_cast<long long>(best_candidate->reachable.reachable_leaf_paddrs.size());
    filtering_diagnostics.as_object()["reachable_node_count"] =
        static_cast<long long>(best_candidate->reachable.visited_node_count);
    filtering_diagnostics.as_object()["unresolved_child_reference_count"] =
        static_cast<long long>(best_candidate->reachable.unresolved_child_reference_count);
    filtering_diagnostics.as_object()["relaxed_future_version_reference_count"] =
        static_cast<long long>(best_candidate->reachable.relaxed_future_version_reference_count);
    filtering_diagnostics.as_object()["missing_from_index_child_reference_count"] =
        static_cast<long long>(best_candidate->reachable.missing_from_index_child_reference_count);
    filtering_diagnostics.as_object()["same_oid_branch_overlay_count"] =
        static_cast<long long>(best_candidate->reachable.same_oid_branch_overlay_count);
    filtering_diagnostics.as_object()["alternate_child_resolution_count"] =
        static_cast<long long>(best_candidate->reachable.alternate_child_resolution_count);
    filtering_diagnostics.as_object()["unresolved_child_samples"] =
        best_candidate->reachable.unresolved_child_samples;
    filtering_diagnostics.as_object()["selection_timed_out"] = selection_timed_out;
    if (selection_timed_out) {
        filtering_diagnostics.as_object()["partial_reason"] = "current_view_selection_timeout_exceeded";
    }
    root["filtering_diagnostics"] = filtering_diagnostics;

    root["filtered_flat_paths"] = flat_path_list_to_json(best_candidate->flat_paths);
    if (best_candidate->flat_paths.status != "ok") {
        root["error"] = best_candidate->flat_paths.error;
        return result;
    }
    root["status"] = "ok";
    return result;
}

auto first_u64_from_key_hex(std::string const &key_hex) -> std::optional<std::uint64_t> {
    if (key_hex.size() < 16) {
        return std::nullopt;
    }
    std::uint8_t bytes[8] = {};
    for (std::size_t index = 0; index < 8; ++index) {
        std::string const byte_text = key_hex.substr(index * 2, 2);
        try {
            std::size_t parsed = 0;
            unsigned long const value = std::stoul(byte_text, &parsed, 16);
            if (parsed != 2 || value > 0xffUL) {
                return std::nullopt;
            }
            bytes[index] = static_cast<std::uint8_t>(value);
        } catch (...) {
            return std::nullopt;
        }
    }
    return read_u64(bytes);
}

auto append_private_namespace_sample(JsonValue &samples, JsonValue const &sample) -> void {
    constexpr std::size_t kSampleLimit = 128;
    if (samples.as_array().size() < kSampleLimit) {
        samples.as_array().push_back(sample);
    }
}

auto run_slurp_fsroot_private_namespace_study_from_scan_result(
    SlurpFsrootLeafHarvestInput const &input,
    SlurpFsrootLeafScanResult const &scan_result,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";
    root["selected_version_policy"] = "same_current_view_root_selection_as_encrypted-root-tree-slurp-t-fsroot-current-view";
    root["study_scope"] =
        "index-only classification of current-view unresolved child references; no helper subprocess and no live OMAP lookup";

    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };

    if (!scan_result.ok) {
        root["error"] = scan_result.error.empty() ? "fsroot index scan result is not ok" : scan_result.error;
        return result;
    }

    FsTreeNodeIndex const node_index = build_fs_tree_node_index(scan_result);
    VolumeSuperblock harvested_volume;
    harvested_volume.uuid = input.volume_uuid;
    harvested_volume.volume_name = input.volume_name;

    emit("private_namespace_current_view_selection_started",
         "running",
         "selecting the current-view root used for namespace diagnostics",
         JsonValue::object());
    std::optional<CurrentViewCandidateData> best_candidate =
        select_best_current_view_candidate(scan_result, harvested_volume, node_index, input.volume_xid, nullptr);
    if (!best_candidate.has_value()) {
        root["error"] = "no current-view candidate could be evaluated from the fsroot index";
        return result;
    }
    emit("private_namespace_current_view_selection_finished",
         "running",
         "selected current-view root for namespace diagnostics",
         make_diagnostic_details({{"selected_root_oid", static_cast<long long>(best_candidate->root_source.source_oid)},
                                  {"selected_root_xid", static_cast<long long>(best_candidate->root_source.source_xid)},
                                  {"unresolved_child_reference_count",
                                   static_cast<long long>(best_candidate->reachable.unresolved_child_reference_count)}}));

    std::unordered_set<std::uint64_t> sparse_oids;
    std::unordered_set<std::uint64_t> sparse_paddrs;
    std::unordered_map<std::uint64_t, std::uint64_t> branch_child_frequency;
    std::unordered_map<std::uint64_t, std::uint64_t> branch_key_prefix_frequency;
    std::uint64_t total_branch_entry_count = 0;
    for (ScannedFsTreeNodeVersion const &node : scan_result.node_versions) {
        sparse_oids.insert(node.source.source_oid);
        sparse_paddrs.insert(node.source.source_paddr);
        for (FsTreeBranchEntry const &entry : node_branch_entries_view(node)) {
            branch_child_frequency[entry.child_oid]++;
            total_branch_entry_count++;
            if (std::optional<std::uint64_t> key_prefix = first_u64_from_key_hex(entry.key_hex);
                key_prefix.has_value()) {
                branch_key_prefix_frequency[*key_prefix]++;
            }
        }
    }

    JsonValue classification = JsonValue::object();
    auto &class_root = classification.as_object();
    class_root["attempted_missing_child_count"] =
        static_cast<long long>(best_candidate->reachable.missing_child_oids.size());
    class_root["present_as_sparse_oid_count"] = 0LL;
    class_root["present_as_sparse_paddr_count"] = 0LL;
    class_root["present_as_branch_child_value_count"] = 0LL;
    class_root["present_as_branch_key_prefix_count"] = 0LL;
    class_root["strictly_below_known_oid_range_count"] = 0LL;
    class_root["strictly_above_known_oid_range_count"] = 0LL;
    class_root["samples"] = JsonValue::array();

    std::uint64_t min_sparse_oid = sparse_oids.empty() ? 0 : *std::min_element(sparse_oids.begin(), sparse_oids.end());
    std::uint64_t max_sparse_oid = sparse_oids.empty() ? 0 : *std::max_element(sparse_oids.begin(), sparse_oids.end());
    std::unordered_set<std::uint64_t> seen_missing;
    for (std::uint64_t child_oid : best_candidate->reachable.missing_child_oids) {
        if (!seen_missing.insert(child_oid).second) {
            continue;
        }
        bool const present_as_oid = sparse_oids.find(child_oid) != sparse_oids.end();
        bool const present_as_paddr = sparse_paddrs.find(child_oid) != sparse_paddrs.end();
        auto branch_child_it = branch_child_frequency.find(child_oid);
        auto key_prefix_it = branch_key_prefix_frequency.find(child_oid);
        bool const present_as_branch_child = branch_child_it != branch_child_frequency.end();
        bool const present_as_key_prefix = key_prefix_it != branch_key_prefix_frequency.end();
        if (present_as_oid) {
            class_root["present_as_sparse_oid_count"] = class_root["present_as_sparse_oid_count"].int_or() + 1;
        }
        if (present_as_paddr) {
            class_root["present_as_sparse_paddr_count"] = class_root["present_as_sparse_paddr_count"].int_or() + 1;
        }
        if (present_as_branch_child) {
            class_root["present_as_branch_child_value_count"] =
                class_root["present_as_branch_child_value_count"].int_or() + 1;
        }
        if (present_as_key_prefix) {
            class_root["present_as_branch_key_prefix_count"] =
                class_root["present_as_branch_key_prefix_count"].int_or() + 1;
        }
        if (!sparse_oids.empty() && child_oid < min_sparse_oid) {
            class_root["strictly_below_known_oid_range_count"] =
                class_root["strictly_below_known_oid_range_count"].int_or() + 1;
        }
        if (!sparse_oids.empty() && child_oid > max_sparse_oid) {
            class_root["strictly_above_known_oid_range_count"] =
                class_root["strictly_above_known_oid_range_count"].int_or() + 1;
        }

        JsonValue sample = JsonValue::object();
        auto &sample_root = sample.as_object();
        sample_root["child_reference"] = static_cast<long long>(child_oid);
        sample_root["present_as_sparse_oid"] = present_as_oid;
        sample_root["present_as_sparse_paddr"] = present_as_paddr;
        sample_root["present_as_branch_child_value"] = present_as_branch_child;
        sample_root["present_as_branch_key_prefix"] = present_as_key_prefix;
        sample_root["branch_child_value_frequency"] =
            static_cast<long long>(present_as_branch_child ? branch_child_it->second : 0);
        sample_root["branch_key_prefix_frequency"] =
            static_cast<long long>(present_as_key_prefix ? key_prefix_it->second : 0);
        append_private_namespace_sample(class_root["samples"], sample);
    }
    class_root["unique_missing_child_count"] = static_cast<long long>(seen_missing.size());
    class_root["sample_limit"] = 128LL;
    class_root["omitted_sample_count"] =
        seen_missing.size() > 128 ? static_cast<long long>(seen_missing.size() - 128) : 0LL;

    JsonValue reference_space = JsonValue::object();
    auto &space_root = reference_space.as_object();
    space_root["indexed_node_oid_count"] = static_cast<long long>(sparse_oids.size());
    space_root["indexed_node_paddr_count"] = static_cast<long long>(sparse_paddrs.size());
    space_root["branch_entry_count"] = static_cast<long long>(total_branch_entry_count);
    space_root["branch_child_value_unique_count"] = static_cast<long long>(branch_child_frequency.size());
    space_root["branch_key_prefix_unique_count"] = static_cast<long long>(branch_key_prefix_frequency.size());
    space_root["min_indexed_node_oid"] = static_cast<long long>(min_sparse_oid);
    space_root["max_indexed_node_oid"] = static_cast<long long>(max_sparse_oid);

    bool const helper_private_namespace_suspected =
        best_candidate->reachable.unresolved_child_reference_count > 0 &&
        class_root["present_as_sparse_oid_count"].int_or() == 0 &&
        class_root["present_as_sparse_paddr_count"].int_or() == 0;
    JsonValue conclusion = JsonValue::object();
    auto &conclusion_root = conclusion.as_object();
    conclusion_root["helper_private_namespace_suspected"] = helper_private_namespace_suspected;
    if (helper_private_namespace_suspected) {
        conclusion_root["classification"] = "helper_private_child_reference_namespace_suspected";
        conclusion_root["summary"] =
            "selected current-view child references are branch child values inside the -T index, but the unresolved subset is absent from indexed node OIDs and sparsebundle paddrs";
    } else if (best_candidate->reachable.unresolved_child_reference_count == 0) {
        conclusion_root["classification"] = "no_unresolved_child_references";
        conclusion_root["summary"] = "selected current-view root has no unresolved child references";
    } else {
        conclusion_root["classification"] = "mixed_or_index_gap_reference_space";
        conclusion_root["summary"] =
            "at least one unresolved child reference also appears as an indexed node OID or sparsebundle paddr, so the blocker may still be an index gap";
    }

    root["selected_root"] = current_view_candidate_summary_json(*best_candidate);
    root["reference_space_summary"] = std::move(reference_space);
    root["unresolved_child_classification"] = std::move(classification);
    root["conclusion"] = std::move(conclusion);
    root["status"] = "ok";
    return result;
}

auto run_slurp_fsroot_current_view_impl(SlurpFsrootLeafHarvestInput const &input,
                                        SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    SlurpFsrootLeafScanResult scan_result = run_slurp_fsroot_leaf_scan(input, progress_callback);
    return run_slurp_fsroot_current_view_from_scan_result(input, scan_result, progress_callback);
}

auto run_slurp_fsroot_index_build_impl(SlurpFsrootLeafHarvestInput const &input,
                                       SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };

    SlurpFsrootLeafScanResult scan_result = run_slurp_fsroot_leaf_scan(input, progress_callback);
    if (!scan_result.ok) {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["error"] = scan_result.error.empty() ? "fs_tree leaf scan did not complete" : scan_result.error;
        blocked.as_object()["sparsebundle_analysis"] = scan_result.sparsebundle_analysis;
        return blocked;
    }

    emit("fsroot_index_serialize_started",
         "running",
         "serializing fsroot index from scanned nodes",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    JsonValue index = scan_result_to_index_json(input, scan_result);
    emit("fsroot_index_serialize_finished",
         "ok",
         "serialized fsroot index",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    return index;
}

auto run_slurp_fsroot_leaf_harvest_from_index_impl(JsonValue const &index_json,
                                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("fsroot_index_load_started", "running", "loading fsroot index for harvest reuse", JsonValue::object());
    SlurpFsrootLeafHarvestInput input;
    SlurpFsrootLeafScanResult scan_result;
    std::string error;
    if (!index_json_to_scan_result(index_json, input, scan_result, error)) {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["error"] = error.empty() ? "failed to load fsroot index" : error;
        return blocked;
    }
    emit("fsroot_index_load_finished",
         "running",
         "loaded fsroot index for harvest reuse",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    return run_slurp_fsroot_leaf_harvest_from_scan_result(input, scan_result, progress_callback);
}

auto run_slurp_fsroot_leaf_provenance_from_index_impl(JsonValue const &index_json,
                                                      SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("fsroot_index_load_started", "running", "loading fsroot index for provenance reuse", JsonValue::object());
    SlurpFsrootLeafHarvestInput input;
    SlurpFsrootLeafScanResult scan_result;
    std::string error;
    if (!index_json_to_scan_result(index_json, input, scan_result, error)) {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["error"] = error.empty() ? "failed to load fsroot index" : error;
        return blocked;
    }
    emit("fsroot_index_load_finished",
         "running",
         "loaded fsroot index for provenance reuse",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    return run_slurp_fsroot_leaf_provenance_from_scan_result(input, scan_result, progress_callback);
}

auto run_slurp_fsroot_current_view_from_index_impl(JsonValue const &index_json,
                                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("fsroot_index_load_started", "running", "loading fsroot index for current-view reuse", JsonValue::object());
    SlurpFsrootLeafHarvestInput input;
    SlurpFsrootLeafScanResult scan_result;
    std::string error;
    if (!index_json_to_scan_result(index_json, input, scan_result, error)) {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["error"] = error.empty() ? "failed to load fsroot index" : error;
        return blocked;
    }
    emit("fsroot_index_load_finished",
         "running",
         "loaded fsroot index for current-view reuse",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    return run_slurp_fsroot_current_view_from_scan_result(input, scan_result, progress_callback);
}

auto run_slurp_fsroot_private_namespace_study_from_index_impl(
    JsonValue const &index_json,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("fsroot_index_load_started",
         "running",
         "loading fsroot index for private namespace study",
         JsonValue::object());
    SlurpFsrootLeafHarvestInput input;
    SlurpFsrootLeafScanResult scan_result;
    std::string error;
    if (!index_json_to_scan_result(index_json, input, scan_result, error)) {
        JsonValue blocked = JsonValue::object();
        blocked.as_object()["status"] = "blocked";
        blocked.as_object()["error"] = error.empty() ? "failed to load fsroot index" : error;
        return blocked;
    }
    emit("fsroot_index_load_finished",
         "running",
         "loaded fsroot index for private namespace study",
         make_diagnostic_details({{"node_version_count", static_cast<long long>(scan_result.node_versions.size())},
                                  {"inode_version_count", static_cast<long long>(scan_result.inode_versions.size())},
                                  {"drec_version_count", static_cast<long long>(scan_result.directory_versions.size())}}));
    return run_slurp_fsroot_private_namespace_study_from_scan_result(input, scan_result, progress_callback);
}

auto parse_container_context(ResolvedPath const &resolved,
                             std::optional<ReadHandle> existing_handle,
                             ContainerParseContext &context,
                             std::string &error) -> bool {
    context.resolved = resolved;
    if (existing_handle.has_value()) {
        context.handle = std::move(*existing_handle);
    } else {
        auto [opened_handle, open_error] = open_readonly(resolved.path);
        if (!opened_handle.valid()) {
            error = "failed to open resolved path: " + open_error;
            return false;
        }
        context.handle = std::move(opened_handle);
    }

    BlockReadResult const initial_probe = block_read(context.handle, 0, kInitialProbeSize);
    if (!initial_probe.ok) {
        error = "failed to read initial probe block: " + initial_probe.error;
        return false;
    }

    std::string parse_error;
    std::optional<NxSuperblock> initial_superblock = try_parse_nx_superblock(initial_probe.bytes, parse_error);
    if (!initial_superblock.has_value()) {
        error = "failed to parse block 0 as an APFS container superblock: " + parse_error;
        return false;
    }
    if (initial_superblock->block_size < 4096 || initial_superblock->block_size > (1024 * 1024) ||
        (initial_superblock->block_size % 4) != 0) {
        error = "container block size is outside the supported prototype range";
        context.initial_superblock = *initial_superblock;
        return false;
    }

    BlockReadResult const block0 = read_block(context.handle, initial_superblock->block_size, 0);
    if (!block0.ok) {
        error = "failed to reread block 0 with discovered APFS block size: " + block0.error;
        return false;
    }
    std::optional<NxSuperblock> precise_initial_superblock = try_parse_nx_superblock(block0.bytes, parse_error);
    if (!precise_initial_superblock.has_value()) {
        error = "failed to validate block 0 with the discovered APFS block size: " + parse_error;
        return false;
    }
    context.initial_superblock = *precise_initial_superblock;

    context.checkpoint_descriptor_scan = JsonValue::array();
    context.selected_checkpoint_map.reset();
    context.selected_superblock =
        select_latest_checkpoint_superblock(context.handle,
                                            context.initial_superblock,
                                            context.checkpoint_descriptor_scan.as_array(),
                                            context.selected_checkpoint_map);

    BlockReadResult const container_omap_block =
        read_block(context.handle, context.selected_superblock.block_size, context.selected_superblock.omap_paddr);
    if (!container_omap_block.ok) {
        error = "failed to read container object map block: " + container_omap_block.error;
        return false;
    }

    std::optional<OmapDescriptor> const container_omap = try_parse_omap_descriptor(container_omap_block.bytes, parse_error);
    if (!container_omap.has_value()) {
        error = "failed to parse container object map: " + parse_error;
        return false;
    }
    context.container_omap = *container_omap;

    TreeSummary container_omap_tree {
        .name = "container_omap_btree",
        .child_mode = "physical_block",
        .root_identifier = context.container_omap.header.oid,
        .traversal_xid = context.container_omap.header.xid,
        .expected_subtype = kObjectTypeOmap,
        .error = "",
    };
    context.container_omap_tree = traverse_tree(context.handle,
                                               context.selected_superblock.block_size,
                                               std::move(container_omap_tree),
                                               TraversalNode {.physical_block = context.container_omap.btree_paddr, .object_flags = 0},
                                               ChildReferenceMode::Physical,
                                               std::nullopt);

    context.container_omap_state = OmapSearchState {
        .omap_root_paddr = context.container_omap.btree_paddr,
        .lookup_xid = context.selected_superblock.header.xid,
        .cache = std::make_shared<OmapCache>(),
    };
    return true;
}

auto read_volume_superblock_from_container(ContainerParseContext const &context,
                                           std::uint64_t volume_oid,
                                           OmapLookupResult &volume_lookup,
                                           VolumeSuperblock &volume_superblock,
                                           std::string &error) -> bool {
    volume_lookup =
        lookup_omap_entry(context.handle, context.selected_superblock.block_size, context.container_omap_state, volume_oid);
    if (!volume_lookup.found || volume_lookup.paddr == 0) {
        error = "container object map did not resolve this volume";
        return false;
    }

    BlockReadResult const volume_block = read_block(context.handle, context.selected_superblock.block_size, volume_lookup.paddr);
    if (!volume_block.ok) {
        error = "failed to read volume superblock: " + volume_block.error;
        return false;
    }

    std::string parse_error;
    std::optional<VolumeSuperblock> parsed = try_parse_volume_superblock(volume_block.bytes, parse_error);
    if (!parsed.has_value()) {
        error = "failed to parse volume superblock: " + parse_error;
        return false;
    }
    volume_superblock = *parsed;
    return true;
}

auto enumerate_raw_disk_candidates() -> std::vector<ResolvedPath> {
    std::vector<ResolvedPath> candidates;
    std::error_code ec;
    for (std::filesystem::directory_entry const &entry : std::filesystem::directory_iterator("/dev", ec)) {
        if (ec) {
            break;
        }
        std::string const file_name = entry.path().filename().string();
        if (file_name.rfind("rdisk", 0) != 0) {
            continue;
        }
        if (!is_disk_device_name(file_name) || is_disk_partition_device_name(file_name)) {
            continue;
        }
        ResolvedPath resolved = resolve_path(file_name.substr(1));
        if (resolved.exists && resolved.readable && resolved.is_character_device) {
            candidates.push_back(std::move(resolved));
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](ResolvedPath const &left, ResolvedPath const &right) {
        return left.path < right.path;
    });
    return candidates;
}

auto reverse_resolve_volume_container(std::string const &volume_uuid,
                                      ResolvedPath const &volume_resolved,
                                      JsonValue &diagnostics,
                                      std::string &blocked_reason,
                                      std::string &error,
                                      DiagnosticCheckpoint const *checkpoint) -> std::optional<VolumeContainerMatch> {
    diagnostics = JsonValue::array();
    if (!volume_resolved.is_character_device || volume_resolved.path.rfind("/dev/rdisk", 0) != 0) {
        blocked_reason = "no_container_match_for_volume_uuid";
        error = "volume_via_container mode only supports live raw APFS volume devices";
        if (checkpoint != nullptr) {
            (*checkpoint)("volume_container_reverse_resolve", "blocked", error, JsonValue::object());
        }
        return std::nullopt;
    }

    if (checkpoint != nullptr) {
        (*checkpoint)("volume_container_reverse_resolve",
                      "started",
                      "scanning readable raw APFS container candidates",
                      make_diagnostic_details({{"target_volume_uuid", volume_uuid}}));
    }

    std::vector<ResolvedPath> const candidates = enumerate_raw_disk_candidates();
    if (checkpoint != nullptr) {
        (*checkpoint)("volume_container_reverse_resolve.candidates",
                      "ok",
                      "raw container candidate enumeration completed",
                      make_diagnostic_details({{"candidate_count", static_cast<long long>(candidates.size())}}));
    }

    std::vector<VolumeContainerMatch> matches;
    for (ResolvedPath const &candidate : candidates) {
        JsonValue diagnostic = JsonValue::object();
        auto &diagnostic_object = diagnostic.as_object();
        diagnostic_object["candidate_path"] = candidate.path;
        diagnostic_object["candidate_input"] = candidate.input;
        if (checkpoint != nullptr) {
            (*checkpoint)("volume_container_reverse_resolve.candidate",
                          "started",
                          "parsing candidate container",
                          make_diagnostic_details({{"candidate_path", candidate.path}}));
        }

        ContainerParseContext candidate_context;
        std::string parse_error;
        if (!parse_container_context(candidate, std::nullopt, candidate_context, parse_error)) {
            diagnostic_object["status"] = "ignored";
            diagnostic_object["reason"] = parse_error;
            diagnostics.as_array().push_back(std::move(diagnostic));
            if (checkpoint != nullptr) {
                (*checkpoint)("volume_container_reverse_resolve.candidate",
                              "ignored",
                              parse_error,
                              make_diagnostic_details({{"candidate_path", candidate.path}}));
            }
            continue;
        }

        diagnostic_object["status"] = "parsed_container";
        diagnostic_object["container_uuid"] = candidate_context.selected_superblock.uuid;
        if (checkpoint != nullptr) {
            (*checkpoint)("volume_container_reverse_resolve.candidate",
                          "parsed_container",
                          "candidate container parsed",
                          make_diagnostic_details({{"candidate_path", candidate.path},
                                                   {"container_uuid", candidate_context.selected_superblock.uuid},
                                                   {"volume_oid_count",
                                                    static_cast<long long>(candidate_context.selected_superblock.volume_oids.size())}}));
        }
        JsonValue volume_matches = JsonValue::array();
        for (std::uint64_t volume_oid : candidate_context.selected_superblock.volume_oids) {
            OmapLookupResult volume_lookup;
            VolumeSuperblock volume_superblock;
            std::string volume_error;
            if (!read_volume_superblock_from_container(candidate_context,
                                                       volume_oid,
                                                       volume_lookup,
                                                       volume_superblock,
                                                       volume_error)) {
                continue;
            }
            if (volume_superblock.uuid != volume_uuid) {
                continue;
            }

            JsonValue item = JsonValue::object();
            item.as_object()["volume_oid"] = static_cast<long long>(volume_oid);
            item.as_object()["volume_uuid"] = volume_superblock.uuid;
            item.as_object()["volume_name"] = volume_superblock.volume_name;
            volume_matches.as_array().push_back(std::move(item));

            VolumeContainerMatch match;
            match.path = candidate.path;
            match.device_name = candidate.input;
            match.volume_oid = volume_oid;
            match.context = std::move(candidate_context);
            matches.push_back(std::move(match));
            if (checkpoint != nullptr) {
                (*checkpoint)("volume_container_reverse_resolve.match",
                              "ok",
                              "matched target volume UUID in candidate container",
                              make_diagnostic_details({{"candidate_path", candidate.path},
                                                       {"volume_oid", static_cast<long long>(volume_oid)},
                                                       {"volume_name", volume_superblock.volume_name}}));
            }
            break;
        }
        diagnostic_object["matching_volumes"] = std::move(volume_matches);
        diagnostics.as_array().push_back(std::move(diagnostic));
    }

    if (matches.empty()) {
        blocked_reason = "no_container_match_for_volume_uuid";
        error = "no readable APFS container matched the input volume UUID";
        if (checkpoint != nullptr) {
            (*checkpoint)("volume_container_reverse_resolve", "blocked", error, JsonValue::object());
        }
        return std::nullopt;
    }
    if (matches.size() > 1) {
        blocked_reason = "ambiguous_volume_container_match";
        error = "more than one readable APFS container matched the input volume UUID";
        if (checkpoint != nullptr) {
            (*checkpoint)("volume_container_reverse_resolve",
                          "blocked",
                          error,
                          make_diagnostic_details({{"match_count", static_cast<long long>(matches.size())}}));
        }
        return std::nullopt;
    }
    if (checkpoint != nullptr) {
        (*checkpoint)("volume_container_reverse_resolve",
                      "ok",
                      "unique container match selected",
                      make_diagnostic_details({{"container_path", matches.front().path},
                                               {"selected_volume_oid", static_cast<long long>(matches.front().volume_oid)}}));
    }
    return std::optional<VolumeContainerMatch>(std::move(matches.front()));
}


}  // namespace apfs_poc::ondisk_internal
