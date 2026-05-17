#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto collect_reachable_leaf_selection(ScannedFsTreeNodeVersion const &root_node,
                                      FsTreeNodeIndex const &index,
                                      std::uint64_t volume_xid,
                                      CurrentViewSelectionControl *selection_control,
                                      SlurpCurrentViewLimits limits) -> ReachableLeafSelection {
    ReachableLeafSelection selection;
    std::vector<ScannedFsTreeNodeVersion const *> pending {&root_node};
    std::unordered_set<std::uint64_t> visited_paddrs;
    selection.reachable_node_limit_enabled = limits.max_reachable_nodes.has_value();
    selection.reachable_node_limit = limits.max_reachable_nodes.has_value()
                                         ? static_cast<std::uint64_t>(*limits.max_reachable_nodes)
                                         : 0;

    while (!pending.empty()) {
        if (current_view_selection_deadline_reached(selection_control)) {
            selection.ok = false;
            selection.timed_out = true;
            selection.error = "current-view selection timeout exceeded";
            emit_current_view_selection_event(selection_control,
                                              "current_view_selection_timeout",
                                              "blocked",
                                              selection.error,
                                              &selection,
                                              pending.size());
            return selection;
        }

        ScannedFsTreeNodeVersion const *current = pending.back();
        pending.pop_back();
        if (!visited_paddrs.insert(current->source.source_paddr).second) {
            selection.duplicate_node_references++;
            continue;
        }
        if (limits.max_reachable_nodes.has_value() &&
            visited_paddrs.size() > *limits.max_reachable_nodes) {
            selection.ok = false;
            selection.reachable_node_cap_hit = true;
            selection.visited_node_count = static_cast<std::uint64_t>(visited_paddrs.size());
            selection.error = "current-view reachable node cap exceeded: limit=" +
                              std::to_string(*limits.max_reachable_nodes);
            emit_current_view_selection_event(selection_control,
                                              "current_view_reachable_node_cap_exceeded",
                                              "blocked",
                                              selection.error,
                                              &selection,
                                              pending.size());
            return selection;
        }

        selection.visited_node_count++;
        auto const now = std::chrono::steady_clock::now();
        if (selection_control != nullptr &&
            (selection.visited_node_count % kCurrentViewSelectionProgressNodeInterval == 0 ||
             now >= selection_control->next_progress_time)) {
            selection_control->next_progress_time = now + kCurrentViewSelectionProgressInterval;
            emit_current_view_selection_event(selection_control,
                                              "current_view_selection_progress",
                                              "running",
                                              "current-view reachable traversal progress",
                                              &selection,
                                              pending.size());
        }
        if (current->source.node_is_leaf) {
            selection.visited_leaf_node_count++;
            if (selection.reachable_leaf_paddrs.insert(current->source.source_paddr).second) {
                selection.reachable_leaf_paddr_sequence.push_back(current->source.source_paddr);
            }
            continue;
        }

        for (ChildNodeResolution const &child_resolution :
             collect_branch_child_resolutions(*current, index, root_node.source.source_xid, volume_xid)) {
            if (child_resolution.selected == nullptr) {
                selection.unresolved_child_reference_count++;
                selection.missing_child_oids.push_back(child_resolution.child_oid);
                if (child_resolution.missing_from_index) {
                    selection.missing_from_index_child_reference_count++;
                    append_unresolved_child_sample(selection.unresolved_child_samples,
                                                  child_resolution,
                                                  "missing_from_index");
                } else {
                    append_unresolved_child_sample(selection.unresolved_child_samples,
                                                  child_resolution,
                                                  "unresolved_after_relaxed_lookup");
                }
                continue;
            }
            if (child_resolution.used_same_oid_branch_overlay) {
                selection.same_oid_branch_overlay_count++;
            }
            if (child_resolution.used_alternate_child_resolution) {
                selection.alternate_child_resolution_count++;
            }
            if (child_resolution.used_relaxed_future_version) {
                selection.relaxed_future_version_reference_count++;
            }
            pending.push_back(child_resolution.selected);
        }
    }

    return selection;
}

auto summarize_root_directory_diagnostics(FlatPathList const &flat_paths,
                                          DedupedFsrootVersions const &deduped) -> JsonValue {
    JsonValue diagnostics = JsonValue::object();
    auto &root = diagnostics.as_object();
    root["root_entry_count"] = 0LL;
    root["kind_mismatch_count"] = 0LL;
    root["missing_selected_inode_count"] = 0LL;
    root["source_xid_mismatch_count"] = 0LL;
    root["multiple_inode_versions_count"] = 0LL;
    root["multiple_drec_versions_count"] = 0LL;
    root["stale_candidate_count"] = 0LL;

    for (FlatPathItem const &item : flat_paths.items) {
        JsonValue provenance = path_provenance_item_json(item, deduped);
        auto const &flags = provenance.as_object().at("mismatch_flags").as_array();
        auto has_flag = [&](char const *flag) {
            return std::any_of(flags.begin(), flags.end(), [&](JsonValue const &value) {
                return value.string_or() == flag;
            });
        };
        if (!has_flag("root_dir_entry")) {
            continue;
        }
        root["root_entry_count"] = root["root_entry_count"].int_or() + 1;
        if (has_flag("kind_mismatch")) {
            root["kind_mismatch_count"] = root["kind_mismatch_count"].int_or() + 1;
        }
        if (has_flag("missing_selected_inode")) {
            root["missing_selected_inode_count"] = root["missing_selected_inode_count"].int_or() + 1;
        }
        if (has_flag("source_xid_mismatch")) {
            root["source_xid_mismatch_count"] = root["source_xid_mismatch_count"].int_or() + 1;
        }
        if (has_flag("multiple_inode_versions")) {
            root["multiple_inode_versions_count"] = root["multiple_inode_versions_count"].int_or() + 1;
        }
        if (has_flag("multiple_drec_versions")) {
            root["multiple_drec_versions_count"] = root["multiple_drec_versions_count"].int_or() + 1;
        }
        if (has_flag("stale_candidate")) {
            root["stale_candidate_count"] = root["stale_candidate_count"].int_or() + 1;
        }
    }
    return diagnostics;
}

auto evaluate_current_view_candidate(SlurpFsrootLeafScanResult const &scan_result,
                                     ScannedFsTreeNodeVersion const &root_node,
                                     VolumeSuperblock const &harvested_volume,
                                     FsTreeNodeIndex const &index,
                                     std::uint64_t volume_xid,
                                     FsrootRecordPaddrIndex const *record_index,
                                     CurrentViewSelectionControl *selection_control,
                                     SlurpCurrentViewLimits limits) -> CurrentViewCandidateData {
    CurrentViewCandidateData candidate;
    candidate.root_source = root_node.source;
    candidate.reachable = collect_reachable_leaf_selection(root_node, index, volume_xid, selection_control, limits);
    if (!candidate.reachable.ok) {
        candidate.flat_paths.status = "blocked";
        candidate.flat_paths.error = candidate.reachable.error;
        return candidate;
    }

    std::vector<HarvestedInodeVersion> filtered_inode_versions;
    std::vector<HarvestedDirectoryRecordVersion> filtered_directory_versions;
    FsrootRecordPaddrIndex local_record_index;
    FsrootRecordPaddrIndex const *effective_record_index = record_index;
    if (effective_record_index == nullptr) {
        local_record_index = build_fsroot_record_paddr_index(scan_result);
        effective_record_index = &local_record_index;
    }
    for (std::uint64_t paddr : candidate.reachable.reachable_leaf_paddr_sequence) {
        if (auto inode_it = effective_record_index->inode_versions_by_paddr.find(paddr);
            inode_it != effective_record_index->inode_versions_by_paddr.end()) {
            for (HarvestedInodeVersion const *version : inode_it->second) {
                filtered_inode_versions.push_back(*version);
            }
        }
        if (auto drec_it = effective_record_index->drec_versions_by_paddr.find(paddr);
            drec_it != effective_record_index->drec_versions_by_paddr.end()) {
            for (HarvestedDirectoryRecordVersion const *version : drec_it->second) {
                filtered_directory_versions.push_back(*version);
            }
        }
    }
    candidate.filtered_inode_version_count = filtered_inode_versions.size();
    candidate.filtered_drec_version_count = filtered_directory_versions.size();
    candidate.deduped = build_deduped_fsroot_versions(
        filtered_inode_versions,
        filtered_directory_versions,
        static_cast<std::uint64_t>(scan_result.scan_summary.as_object().at("skipped_record_count").int_or()),
        static_cast<std::uint64_t>(scan_result.scan_summary.as_object().at("malformed_record_count").int_or()));
    candidate.flat_paths = build_flat_path_list(candidate.deduped.records, harvested_volume);
    candidate.root_directory_diagnostics = summarize_root_directory_diagnostics(candidate.flat_paths, candidate.deduped);
    return candidate;
}

auto current_view_candidate_summary_json(CurrentViewCandidateData const &candidate) -> JsonValue {
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["root_source"] = record_source_to_json(candidate.root_source);
    root["reachable_node_count"] = static_cast<long long>(candidate.reachable.visited_node_count);
    root["reachable_leaf_node_count"] = static_cast<long long>(candidate.reachable.visited_leaf_node_count);
    root["reachable_leaf_paddr_count"] = static_cast<long long>(candidate.reachable.reachable_leaf_paddrs.size());
    root["duplicate_node_references"] = static_cast<long long>(candidate.reachable.duplicate_node_references);
    root["unresolved_child_reference_count"] =
        static_cast<long long>(candidate.reachable.unresolved_child_reference_count);
    root["relaxed_future_version_reference_count"] =
        static_cast<long long>(candidate.reachable.relaxed_future_version_reference_count);
    root["missing_from_index_child_reference_count"] =
        static_cast<long long>(candidate.reachable.missing_from_index_child_reference_count);
    root["same_oid_branch_overlay_count"] =
        static_cast<long long>(candidate.reachable.same_oid_branch_overlay_count);
    root["alternate_child_resolution_count"] =
        static_cast<long long>(candidate.reachable.alternate_child_resolution_count);
    root["reachable_node_cap_hit"] = candidate.reachable.reachable_node_cap_hit;
    root["reachable_node_limit_enabled"] = candidate.reachable.reachable_node_limit_enabled;
    root["reachable_node_limit"] = candidate.reachable.reachable_node_limit_enabled
                                       ? JsonValue(static_cast<long long>(candidate.reachable.reachable_node_limit))
                                       : JsonValue();
    root["unresolved_child_samples"] = candidate.reachable.unresolved_child_samples;
    root["filtered_inode_version_count"] = static_cast<long long>(candidate.filtered_inode_version_count);
    root["filtered_drec_version_count"] = static_cast<long long>(candidate.filtered_drec_version_count);
    root["selected_inode_count"] = static_cast<long long>(candidate.deduped.records.inodes.size());
    root["selected_drec_count"] = static_cast<long long>(candidate.deduped.records.directory_records.size());
    root["flat_paths_status"] = candidate.flat_paths.status;
    root["flat_path_item_count"] = static_cast<long long>(candidate.flat_paths.items.size());
    root["root_directory_diagnostics"] = candidate.root_directory_diagnostics;
    if (!candidate.reachable.ok) {
        root["status"] = "blocked";
        root["error"] = candidate.reachable.error;
    } else {
        root["status"] = candidate.flat_paths.status;
        if (candidate.flat_paths.status != "ok") {
            root["error"] = candidate.flat_paths.error;
        }
    }
    return summary;
}

auto current_view_candidate_is_better(CurrentViewCandidateData const &left,
                                      CurrentViewCandidateData const &right) -> bool {
    bool const left_ok = left.reachable.ok && left.flat_paths.status == "ok";
    bool const right_ok = right.reachable.ok && right.flat_paths.status == "ok";
    if (left_ok != right_ok) {
        return left_ok;
    }

    auto const &left_diag = left.root_directory_diagnostics.as_object();
    auto const &right_diag = right.root_directory_diagnostics.as_object();
    auto compare_ascending = [](long long left_value, long long right_value) {
        if (left_value != right_value) {
            return left_value < right_value ? -1 : 1;
        }
        return 0;
    };
    int comparison = compare_ascending(left_diag.at("kind_mismatch_count").int_or(),
                                       right_diag.at("kind_mismatch_count").int_or());
    if (comparison != 0) {
        return comparison < 0;
    }
    comparison = compare_ascending(left_diag.at("missing_selected_inode_count").int_or(),
                                   right_diag.at("missing_selected_inode_count").int_or());
    if (comparison != 0) {
        return comparison < 0;
    }
    comparison = compare_ascending(static_cast<long long>(left.reachable.unresolved_child_reference_count),
                                   static_cast<long long>(right.reachable.unresolved_child_reference_count));
    if (comparison != 0) {
        return comparison < 0;
    }
    if (left.root_source.source_xid != right.root_source.source_xid) {
        return left.root_source.source_xid > right.root_source.source_xid;
    }
    if (left.filtered_drec_version_count != right.filtered_drec_version_count) {
        return left.filtered_drec_version_count > right.filtered_drec_version_count;
    }
    return left.root_source.sequence > right.root_source.sequence;
}

auto current_view_candidate_is_good_enough(CurrentViewCandidateData const &candidate,
                                           std::uint64_t newest_root_xid) -> bool {
    if (!candidate.reachable.ok || candidate.flat_paths.status != "ok") {
        return false;
    }
    if (candidate.root_source.source_xid != newest_root_xid) {
        return false;
    }
    if (candidate.reachable.unresolved_child_reference_count != 0 ||
        candidate.reachable.missing_from_index_child_reference_count != 0) {
        return false;
    }
    auto const &diagnostics = candidate.root_directory_diagnostics.as_object();
    return diagnostics.at("kind_mismatch_count").int_or() == 0 &&
           diagnostics.at("missing_selected_inode_count").int_or() == 0;
}

auto select_best_current_view_candidate(SlurpFsrootLeafScanResult const &scan_result,
                                        VolumeSuperblock const &harvested_volume,
                                        FsTreeNodeIndex const &node_index,
                                        std::uint64_t volume_xid,
                                        JsonValue *candidate_summaries,
                                        CurrentViewSelectionControl *selection_control,
                                        std::string *selection_error,
                                        SlurpCurrentViewLimits limits) -> std::optional<CurrentViewCandidateData> {
    std::vector<ScannedFsTreeNodeVersion const *> root_candidates;
    for (ScannedFsTreeNodeVersion const &node : scan_result.node_versions) {
        if (node.source.node_is_root) {
            root_candidates.push_back(&node);
        }
    }
    std::sort(root_candidates.begin(),
              root_candidates.end(),
              [](ScannedFsTreeNodeVersion const *left, ScannedFsTreeNodeVersion const *right) {
                  return record_source_is_newer(left->source, right->source);
              });

    std::optional<CurrentViewCandidateData> best_candidate;
    FsrootRecordPaddrIndex const record_index = build_fsroot_record_paddr_index(scan_result);
    std::uint64_t const newest_root_xid =
        root_candidates.empty() ? 0 : root_candidates.front()->source.source_xid;
    for (std::size_t candidate_index = 0; candidate_index < root_candidates.size(); ++candidate_index) {
        ScannedFsTreeNodeVersion const *candidate_root = root_candidates[candidate_index];
        if (selection_control != nullptr) {
            selection_control->candidate_index = static_cast<std::uint64_t>(candidate_index + 1);
            selection_control->candidate_count = static_cast<std::uint64_t>(root_candidates.size());
            selection_control->current_root_oid = candidate_root->source.source_oid;
            selection_control->current_root_xid = candidate_root->source.source_xid;
            emit_current_view_selection_event(selection_control,
                                              "current_view_selection_candidate_started",
                                              "running",
                                              "evaluating current-view root candidate",
                                              nullptr);
        }
        if (current_view_selection_deadline_reached(selection_control)) {
            if (selection_error != nullptr) {
                *selection_error = "current-view selection timeout exceeded";
            }
            bool const can_return_partial = best_candidate.has_value();
            emit_current_view_selection_event(selection_control,
                                              "current_view_selection_timeout",
                                              can_return_partial ? "ok" : "blocked",
                                              can_return_partial
                                                  ? "current-view selection timeout exceeded; using best evaluated candidate"
                                                  : "current-view selection timeout exceeded before candidate evaluation",
                                              nullptr);
            return best_candidate;
        }
        CurrentViewCandidateData candidate =
            evaluate_current_view_candidate(scan_result,
                                            *candidate_root,
                                            harvested_volume,
                                            node_index,
                                            volume_xid,
                                            &record_index,
                                            selection_control,
                                            limits);
        if (candidate_summaries != nullptr) {
            candidate_summaries->as_array().push_back(current_view_candidate_summary_json(candidate));
        }
        if (selection_control != nullptr) {
            emit_current_view_selection_event(selection_control,
                                              candidate.reachable.timed_out
                                                  ? "current_view_selection_timeout"
                                                  : "current_view_selection_candidate_finished",
                                              candidate.reachable.timed_out
                                                  ? "blocked"
                                                  : candidate.flat_paths.status,
                                              candidate.reachable.timed_out
                                                  ? candidate.reachable.error
                                                  : "current-view root candidate evaluation finished",
                                              &candidate.reachable,
                                              0,
                                              &candidate.flat_paths);
        }
        if (candidate.reachable.timed_out) {
            if (selection_error != nullptr) {
                *selection_error = candidate.reachable.error;
            }
            return best_candidate;
        }
        if (!best_candidate.has_value() || current_view_candidate_is_better(candidate, *best_candidate)) {
            best_candidate = std::move(candidate);
            if (current_view_candidate_is_good_enough(*best_candidate, newest_root_xid)) {
                emit_current_view_selection_event(selection_control,
                                                  "current_view_selection_early_stop",
                                                  "ok",
                                                  "latest current-view root candidate is complete enough; skipping older candidates",
                                                  &best_candidate->reachable,
                                                  0,
                                                  &best_candidate->flat_paths);
                return best_candidate;
            }
        }
    }
    return best_candidate;
}

auto open_live_volume_omap_context(SlurpFsrootLeafHarvestInput const &input) -> LiveVolumeOmapContext {
    LiveVolumeOmapContext live;
    auto &diag = live.diagnostics.as_object();
    diag["device_name"] = input.device_name;
    diag["container_path_hint"] = input.container_path;
    diag["container_device_hint"] = input.container_device;
    diag["selected_volume_oid_hint"] = static_cast<long long>(input.selected_volume_oid);
    if (input.device_name.empty()) {
        live.error = "device name is not available for live current-view supplement";
        diag["error"] = live.error;
        return live;
    }

    std::optional<ResolvedPath> preferred_container_resolved;
    bool preferred_container_unreadable = false;
    if (!input.container_path.empty()) {
        ResolvedPath const hinted = resolve_path(input.container_path);
        diag["preferred_container_resolved"] = describe_resolved_path(hinted);
        if (hinted.exists && hinted.readable) {
            preferred_container_resolved = hinted;
        } else if (hinted.exists && !hinted.readable) {
            preferred_container_unreadable = true;
        }
    }

    ResolvedPath const resolved = resolve_path(input.device_name);
    diag["resolved_path"] = describe_resolved_path(resolved);
    if (!resolved.exists) {
        live.status = "error";
        live.error = resolved.error;
        diag["error"] = live.error;
        return live;
    }

    std::vector<MountedApfsVolume> const mounted_apfs_volumes = list_mounted_apfs_volumes();
    std::optional<MountedApfsVolume> const mounted_volume =
        mounted_volume_for_input(mounted_apfs_volumes, input.device_name, resolved);
    std::optional<ResolvedPath> const raw_volume_resolved =
        raw_volume_device_for_reverse_resolve(input.device_name, resolved);
    diag["mounted_volume_uuid_fallback"] =
        mounted_volume_fallback_diagnostics(mounted_apfs_volumes,
                                            mounted_volume,
                                            raw_volume_resolved,
                                            input.device_name,
                                            resolved);
    if (!preferred_container_resolved.has_value() &&
        (!raw_volume_resolved.has_value() || !mounted_volume.has_value() || !mounted_volume->uuid_resolved)) {
        if (preferred_container_unreadable) {
            live.blocked_reason = "container_hint_unreadable";
            live.error = "preferred APFS container device is not readable without elevated privileges";
        } else {
            live.blocked_reason = !raw_volume_resolved.has_value()
                ? "not_live_raw_apfs_volume_device"
                : (!mounted_volume.has_value() ? "no_matching_mounted_apfs_volume" : "mounted_volume_uuid_unresolved");
            live.error = !raw_volume_resolved.has_value()
                ? "live supplement only supports mounted APFS volume devices"
                : (!mounted_volume.has_value()
                    ? "no mounted APFS volume matched the requested input"
                    : "mounted APFS volume UUID could not be resolved");
        }
        diag["error"] = live.error;
        return live;
    }

    if (preferred_container_resolved.has_value()) {
        std::string parse_error;
        ContainerParseContext context;
        if (!parse_container_context(*preferred_container_resolved, std::nullopt, context, parse_error)) {
            diag["preferred_container_parse_error"] = parse_error;
        } else {
            diag["preferred_container_path_used"] = preferred_container_resolved->path;
            OmapLookupResult volume_lookup;
            VolumeSuperblock volume_superblock;
            std::string volume_error;
            if (input.selected_volume_oid != 0 &&
                read_volume_superblock_from_container(context,
                                                      input.selected_volume_oid,
                                                      volume_lookup,
                                                      volume_superblock,
                                                      volume_error)) {
                BlockReadResult const volume_omap_block =
                    read_block(context.handle, context.selected_superblock.block_size, volume_superblock.omap_paddr);
                std::optional<OmapDescriptor> volume_omap;
                if (volume_omap_block.ok) {
                    volume_omap = try_parse_omap_descriptor(volume_omap_block.bytes, parse_error);
                }
                if (volume_omap_block.ok && volume_omap.has_value()) {
                    diag["volume_superblock_lookup"] = lookup_result_to_json(volume_lookup);
                    diag["volume_superblock"] = volume_superblock_to_json(volume_superblock);
                    diag["volume_omap"] = omap_to_json(*volume_omap);
                    diag["status"] = "ok";
                    live.handle = std::move(context.handle);
                    live.block_size = context.selected_superblock.block_size;
                    live.volume_xid = volume_superblock.header.xid;
                    live.omap_state = OmapSearchState {
                        .omap_root_paddr = volume_omap->btree_paddr,
                        .lookup_xid = volume_superblock.header.xid,
                        .cache = std::make_shared<OmapCache>(),
                    };
                    live.ok = true;
                    live.status = "ok";
                    return live;
                }
                diag["preferred_container_volume_error"] = volume_error.empty() ? parse_error : volume_error;
            }
        }
    }

    if (!mounted_volume.has_value() || !mounted_volume->uuid_resolved || !raw_volume_resolved.has_value()) {
        if (preferred_container_unreadable) {
            live.blocked_reason = "container_hint_unreadable";
            live.error = "preferred APFS container device is not readable without elevated privileges";
        } else {
            live.blocked_reason = !mounted_volume.has_value() ? "no_matching_mounted_apfs_volume"
                                                              : "mounted_volume_uuid_unresolved";
            live.error = !mounted_volume.has_value()
                ? "no mounted APFS volume matched the requested input"
                : "mounted APFS volume UUID could not be resolved";
        }
        diag["error"] = live.error;
        return live;
    }

    JsonValue reverse_scan = JsonValue::array();
    std::string blocked_reason;
    std::string reverse_error;
    std::optional<VolumeContainerMatch> match =
        reverse_resolve_volume_container(mounted_volume->uuid,
                                         *raw_volume_resolved,
                                         reverse_scan,
                                         blocked_reason,
                                         reverse_error,
                                         nullptr);
    diag["volume_container_reverse_resolve"] = JsonValue::object();
    diag["volume_container_reverse_resolve"].as_object()["target_volume_uuid"] = mounted_volume->uuid;
    diag["volume_container_reverse_resolve"].as_object()["scan"] = std::move(reverse_scan);
    if (!match.has_value()) {
        if (preferred_container_unreadable) {
            live.blocked_reason = "container_hint_unreadable";
            live.error = "preferred APFS container device is not readable without elevated privileges";
        } else {
            live.blocked_reason = blocked_reason.empty() ? "no_container_match_for_volume_uuid" : blocked_reason;
            live.error = reverse_error;
        }
        diag["volume_container_reverse_resolve"].as_object()["status"] = "blocked";
        diag["error"] = live.error;
        return live;
    }

    ContainerParseContext &context = match->context;
    OmapLookupResult volume_lookup;
    VolumeSuperblock volume_superblock;
    std::string volume_error;
    if (!read_volume_superblock_from_container(context,
                                               match->volume_oid,
                                               volume_lookup,
                                               volume_superblock,
                                               volume_error)) {
        live.status = volume_lookup.found ? "error" : "blocked";
        live.blocked_reason = volume_lookup.found ? "" : "volume_superblock_unresolved";
        live.error = volume_error;
        diag["volume_superblock_lookup"] = lookup_result_to_json(volume_lookup);
        diag["error"] = live.error;
        return live;
    }
    diag["volume_superblock_lookup"] = lookup_result_to_json(volume_lookup);
    diag["volume_superblock"] = volume_superblock_to_json(volume_superblock);

    BlockReadResult const volume_omap_block =
        read_block(context.handle, context.selected_superblock.block_size, volume_superblock.omap_paddr);
    if (!volume_omap_block.ok) {
        live.status = "error";
        live.error = "failed to read volume object map: " + volume_omap_block.error;
        diag["error"] = live.error;
        return live;
    }

    std::string parse_error;
    std::optional<OmapDescriptor> const volume_omap = try_parse_omap_descriptor(volume_omap_block.bytes, parse_error);
    if (!volume_omap.has_value()) {
        live.status = "error";
        live.error = "failed to parse volume object map: " + parse_error;
        diag["error"] = live.error;
        return live;
    }
    diag["volume_omap"] = omap_to_json(*volume_omap);
    diag["status"] = "ok";

    live.handle = std::move(context.handle);
    live.block_size = context.selected_superblock.block_size;
    live.volume_xid = volume_superblock.header.xid;
    live.omap_state = OmapSearchState {
        .omap_root_paddr = volume_omap->btree_paddr,
        .lookup_xid = volume_superblock.header.xid,
        .cache = std::make_shared<OmapCache>(),
    };
    live.ok = true;
    live.status = "ok";
    return live;
}

auto append_live_supplement_sample(JsonValue &samples,
                                   JsonValue const &sample) -> void {
    constexpr std::size_t kSampleLimit = 64;
    if (samples.as_array().size() < kSampleLimit) {
        samples.as_array().push_back(sample);
    }
}

auto run_live_current_view_supplement(SlurpFsrootLeafHarvestInput const &input,
                                      SlurpFsrootLeafScanResult const &base_scan_result,
                                      CurrentViewCandidateData const &selected_candidate,
                                      SlurpCurrentViewLimits limits) -> LiveSupplementResult {
    LiveSupplementResult supplement;
    auto &diag = supplement.diagnostics.as_object();
    diag["status"] = "blocked";
    diag["device_name"] = input.device_name;
    diag["max_live_supplement_lookups_enabled"] = limits.max_live_supplement_lookups.has_value();
    diag["max_live_supplement_lookups"] = limits.max_live_supplement_lookups.has_value()
                                              ? JsonValue(static_cast<long long>(*limits.max_live_supplement_lookups))
                                              : JsonValue();
    diag["live_supplement_lookup_cap_hit"] = false;
    diag["attempted_missing_child_count"] =
        static_cast<long long>(selected_candidate.reachable.missing_child_oids.size());
    diag["resolved_live_omap_count"] = 0LL;
    diag["raw_fs_tree_node_count"] = 0LL;
    diag["raw_fs_tree_leaf_node_count"] = 0LL;
    diag["raw_fs_tree_branch_node_count"] = 0LL;
    diag["raw_parse_failure_count"] = 0LL;
    diag["live_lookup_unresolved_count"] = 0LL;
    diag["samples"] = JsonValue::array();

    std::unordered_set<std::uint64_t> sparse_oids;
    std::unordered_set<std::uint64_t> sparse_paddrs;
    for (ScannedFsTreeNodeVersion const &node : base_scan_result.node_versions) {
        sparse_oids.insert(node.source.source_oid);
        sparse_paddrs.insert(node.source.source_paddr);
    }
    std::uint64_t missing_present_as_sparse_oid_count = 0;
    std::uint64_t missing_present_as_sparse_paddr_count = 0;
    for (std::uint64_t child_oid : selected_candidate.reachable.missing_child_oids) {
        if (sparse_oids.find(child_oid) != sparse_oids.end()) {
            missing_present_as_sparse_oid_count++;
        }
        if (sparse_paddrs.find(child_oid) != sparse_paddrs.end()) {
            missing_present_as_sparse_paddr_count++;
        }
    }
    diag["missing_child_present_as_sparse_oid_count"] =
        static_cast<long long>(missing_present_as_sparse_oid_count);
    diag["missing_child_present_as_sparse_paddr_count"] =
        static_cast<long long>(missing_present_as_sparse_paddr_count);

    LiveVolumeOmapContext live = open_live_volume_omap_context(input);
    diag["live_volume_context"] = live.diagnostics;
    if (!live.ok) {
        diag["status"] = live.status;
        if (!live.blocked_reason.empty()) {
            diag["blocked_reason"] = live.blocked_reason;
        }
        if (!live.error.empty()) {
            diag["error"] = live.error;
        }
        return supplement;
    }

    std::vector<std::uint64_t> pending = selected_candidate.reachable.missing_child_oids;
    std::unordered_set<std::uint64_t> seen_oids;
    std::uint64_t sequence = 1000000000ULL;
    while (!pending.empty() &&
           (!limits.max_live_supplement_lookups.has_value() ||
            seen_oids.size() < *limits.max_live_supplement_lookups)) {
        std::uint64_t const child_oid = pending.back();
        pending.pop_back();
        if (!seen_oids.insert(child_oid).second) {
            continue;
        }

        OmapLookupResult const lookup =
            lookup_omap_entry(live.handle, live.block_size, live.omap_state, child_oid);
        if (!lookup.found || lookup.paddr == 0) {
            diag["live_lookup_unresolved_count"] = diag["live_lookup_unresolved_count"].int_or() + 1;
            JsonValue sample = JsonValue::object();
            sample.as_object()["child_oid"] = static_cast<long long>(child_oid);
            sample.as_object()["status"] = "live_lookup_unresolved";
            sample.as_object()["lookup"] = lookup_result_to_json(lookup);
            append_live_supplement_sample(diag["samples"], sample);
            continue;
        }

        diag["resolved_live_omap_count"] = diag["resolved_live_omap_count"].int_or() + 1;
        BlockReadResult const block = read_block(live.handle, live.block_size, lookup.paddr);
        JsonValue sample = JsonValue::object();
        sample.as_object()["child_oid"] = static_cast<long long>(child_oid);
        sample.as_object()["lookup"] = lookup_result_to_json(lookup);
        if (!block.ok) {
            diag["raw_parse_failure_count"] = diag["raw_parse_failure_count"].int_or() + 1;
            sample.as_object()["status"] = "raw_block_read_failed";
            sample.as_object()["error"] = block.error;
            append_live_supplement_sample(diag["samples"], sample);
            continue;
        }

        std::string parse_error;
        BtreeParseOptions options;
        if ((lookup.object_flags & 0x00000008U) != 0) {
            options.has_object_header = false;
            options.assumed_subtype = kObjectTypeFsTree;
            options.assumed_oid = child_oid;
            options.assumed_xid = lookup.matched_xid;
        }
        std::optional<BtreeNode> node = parse_btree_node(block.bytes, options, parse_error);
        if (!node.has_value() || ((node->header.subtype & kApfsObjectTypeMask) != kObjectTypeFsTree)) {
            diag["raw_parse_failure_count"] = diag["raw_parse_failure_count"].int_or() + 1;
            sample.as_object()["status"] = "raw_block_not_parseable_fs_tree";
            sample.as_object()["parse_error"] = parse_error;
            sample.as_object()["object_probe"] = probe_apfs_object_block(block.bytes);
            append_live_supplement_sample(diag["samples"], sample);
            continue;
        }

        diag["raw_fs_tree_node_count"] = diag["raw_fs_tree_node_count"].int_or() + 1;
        bool const is_leaf = (node->flags & kBtreeNodeLeaf) != 0;
        if (is_leaf) {
            diag["raw_fs_tree_leaf_node_count"] = diag["raw_fs_tree_leaf_node_count"].int_or() + 1;
        } else {
            diag["raw_fs_tree_branch_node_count"] = diag["raw_fs_tree_branch_node_count"].int_or() + 1;
        }

        HarvestedRecordSource source {
            .source_xid = lookup.matched_xid,
            .source_oid = child_oid,
            .source_paddr = lookup.paddr,
            .band_name = "live_raw",
            .offset = static_cast<std::uint64_t>(lookup.paddr * live.block_size),
            .node_level = node->level,
            .node_is_root = (node->flags & kBtreeNodeRoot) != 0,
            .node_is_leaf = is_leaf,
            .sequence = sequence++,
        };
        ScannedFsTreeNodeVersion scanned_node {.source = source, .child_oids = {}, .branch_entries = {}};
        if (!is_leaf) {
            for (BtreeEntry const &entry : node->entries) {
                if (entry.value.size() >= 8) {
                    std::uint64_t const grandchild_oid = read_u64(entry.value.data());
                    scanned_node.child_oids.push_back(grandchild_oid);
                    scanned_node.branch_entries.push_back(FsTreeBranchEntry {
                        .key_hex = bytes_to_hex(entry.key.data(), entry.key.size()),
                        .child_oid = grandchild_oid,
                    });
                    if (seen_oids.find(grandchild_oid) == seen_oids.end()) {
                        pending.push_back(grandchild_oid);
                    }
                }
            }
        }
        supplement.node_versions.push_back(scanned_node);
        if (is_leaf) {
            FsrootDecodedRecords records;
            decode_fsroot_records_from_node(*node, base_scan_result.hashed_names, records);
            for (auto const &[inode_id, inode] : records.inodes) {
                (void)inode_id;
                supplement.inode_versions.push_back(HarvestedInodeVersion {.inode = inode, .source = source});
            }
            for (DecodedDirectoryRecord const &record : records.directory_records) {
                supplement.directory_versions.push_back(HarvestedDirectoryRecordVersion {.record = record, .source = source});
            }
        }

        sample.as_object()["status"] = "raw_fs_tree_node_loaded";
        sample.as_object()["source"] = record_source_to_json(source);
        sample.as_object()["child_count"] = static_cast<long long>(scanned_node.child_oids.size());
        append_live_supplement_sample(diag["samples"], sample);
    }

    if (!pending.empty() && limits.max_live_supplement_lookups.has_value() &&
        seen_oids.size() >= *limits.max_live_supplement_lookups) {
        diag["live_supplement_lookup_cap_hit"] = true;
        diag["pending_child_count_after_cap"] = static_cast<long long>(pending.size());
    }

    diag["supplemented_node_version_count"] = static_cast<long long>(supplement.node_versions.size());
    diag["supplemented_inode_version_count"] = static_cast<long long>(supplement.inode_versions.size());
    diag["supplemented_drec_version_count"] = static_cast<long long>(supplement.directory_versions.size());
    bool const helper_namespace_mismatch_suspected =
        !selected_candidate.reachable.missing_child_oids.empty() &&
        diag["resolved_live_omap_count"].int_or() == 0 &&
        diag["live_lookup_unresolved_count"].int_or() ==
            static_cast<long long>(selected_candidate.reachable.missing_child_oids.size()) &&
        missing_present_as_sparse_oid_count == 0 &&
        missing_present_as_sparse_paddr_count == 0;
    diag["helper_namespace_mismatch_suspected"] = helper_namespace_mismatch_suspected;
    if (helper_namespace_mismatch_suspected) {
        diag["summary"] =
            "missing current-view child references are absent from both the helper fs_tree index and live volume OMAP lookups; slurpAPFSMeta likely emitted a private child-reference namespace rather than live APFS object ids";
    }
    diag["status"] = "ok";
    return supplement;
}


}  // namespace apfs_poc::ondisk_internal
