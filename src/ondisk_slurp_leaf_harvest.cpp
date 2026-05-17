#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto run_slurp_fsroot_leaf_scan(SlurpFsrootLeafHarvestInput const &input,
                                SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                std::unordered_set<std::string> const *band_name_filter)
    -> SlurpFsrootLeafScanResult {
    SlurpFsrootLeafScanResult result;
    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };

    emit("enumerate_bands_started", "running", "enumerating sparsebundle band files", JsonValue::object());
    SparsebundleHarvestGeometry geometry =
        analyze_sparsebundle_for_leaf_harvest(input.output_directory, input.block_size, input.output_format_hint);
    result.sparsebundle_analysis = geometry.analysis;
    if (!geometry.ok) {
        result.error = geometry.error;
        return result;
    }
    emit("enumerate_bands_ok",
         "running",
         "enumerated sparsebundle band files",
         make_diagnostic_details({{"band_file_count", static_cast<long long>(geometry.bands.size())},
                                  {"min_band_index", geometry.analysis.as_object().at("min_band_index")},
                                  {"max_band_index", geometry.analysis.as_object().at("max_band_index")}}));

    bool const hashed_names =
        (input.incompatible_features &
         (kApfsIncompatCaseInsensitive | kApfsIncompatNormalizationInsensitive)) != 0;
    result.hashed_names = hashed_names;

    auto &scan = result.scan_summary.as_object();
    scan["band_file_count"] = static_cast<long long>(geometry.bands.size());
    scan["processed_band_count"] = 0LL;
    scan["scanned_block_count"] = 0LL;
    scan["readable_block_count"] = 0LL;
    scan["checksum_valid_object_count"] = 0LL;
    scan["valid_fs_tree_node_count"] = 0LL;
    scan["valid_fs_tree_leaf_node_count"] = 0LL;
    scan["valid_fs_tree_root_node_count"] = 0LL;
    scan["skipped_future_xid_count"] = 0LL;
    scan["malformed_record_count"] = 0LL;
    scan["skipped_record_count"] = 0LL;
    scan["hashed_names"] = hashed_names;
    result.band_reuse.as_object()["storage_mode"] = "full_scan";
    result.band_reuse.as_object()["reused_band_count"] = 0LL;
    result.band_reuse.as_object()["rescanned_band_count"] = static_cast<long long>(geometry.bands.size());
    result.band_reuse.as_object()["deleted_band_count"] = 0LL;

    std::uint64_t sequence = 0;
    std::uint64_t next_progress_band_count = 32;
    auto next_progress_time = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    emit("fs_tree_leaf_scan_started",
         "running",
         "scanning sparsebundle fs_tree nodes",
         make_diagnostic_details({{"band_file_count", static_cast<long long>(geometry.bands.size())},
                                  {"root_tree_oid", static_cast<long long>(input.root_tree_oid)},
                                  {"volume_xid", static_cast<long long>(input.volume_xid)},
                                  {"hashed_names", hashed_names}}));

    std::uint64_t processed_bands = 0;
    for (SparsebundleHarvestBand const &band : geometry.bands) {
        if (band_name_filter != nullptr &&
            band_name_filter->find(band.band_name) == band_name_filter->end()) {
            continue;
        }
        JsonValue band_manifest_entry = JsonValue::object();
        auto &band_root = band_manifest_entry.as_object();
        band_root["band_index"] = static_cast<long long>(band.band_index);
        band_root["band_name"] = band.band_name;
        band_root["file_size"] = static_cast<long long>(band.file_size);
        band_root["mtime_sec"] = static_cast<long long>(band.mtime_sec);
        band_root["mtime_nsec"] = static_cast<long long>(band.mtime_nsec);
        band_root["block_count"] = static_cast<long long>(band.block_count);
        band_root["scanned_block_count"] = 0LL;
        band_root["readable_block_count"] = 0LL;
        band_root["checksum_valid_object_count"] = 0LL;
        band_root["valid_fs_tree_node_count"] = 0LL;
        band_root["valid_fs_tree_leaf_node_count"] = 0LL;
        band_root["valid_fs_tree_root_node_count"] = 0LL;
        band_root["skipped_future_xid_count"] = 0LL;
        band_root["malformed_record_count"] = 0LL;
        band_root["skipped_record_count"] = 0LL;

        std::ifstream stream(band.band_path, std::ios::binary);
        if (!stream) {
            result.band_manifest.as_array().push_back(std::move(band_manifest_entry));
            continue;
        }
        std::vector<std::uint8_t> block(static_cast<std::size_t>(input.block_size));
        for (std::uint64_t block_index_in_band = 0;
             block_index_in_band < band.block_count;
             ++block_index_in_band) {
            stream.read(reinterpret_cast<char *>(block.data()), static_cast<std::streamsize>(block.size()));
            if (stream.gcount() != static_cast<std::streamsize>(block.size())) {
                break;
            }

            scan["scanned_block_count"] = scan["scanned_block_count"].int_or() + 1;
            scan["readable_block_count"] = scan["readable_block_count"].int_or() + 1;
            band_root["scanned_block_count"] = band_root["scanned_block_count"].int_or() + 1;
            band_root["readable_block_count"] = band_root["readable_block_count"].int_or() + 1;

            JsonValue probe = probe_apfs_object_block(block);
            if (!harvest_probe_checksum_valid(probe)) {
                continue;
            }
            scan["checksum_valid_object_count"] = scan["checksum_valid_object_count"].int_or() + 1;
            band_root["checksum_valid_object_count"] =
                band_root["checksum_valid_object_count"].int_or() + 1;
            if (!harvest_probe_type_is_btree(probe) ||
                harvest_probe_object_header_field(probe, "subtype_name") != "fs_tree") {
                continue;
            }

            std::uint64_t const node_xid =
                static_cast<std::uint64_t>(harvest_probe_object_header_int_field(probe, "xid"));
            if (node_xid > input.volume_xid) {
                scan["skipped_future_xid_count"] = scan["skipped_future_xid_count"].int_or() + 1;
                band_root["skipped_future_xid_count"] =
                    band_root["skipped_future_xid_count"].int_or() + 1;
                continue;
            }

            if (probe.as_object().at("status").string_or() != "ok") {
                continue;
            }
            scan["valid_fs_tree_node_count"] = scan["valid_fs_tree_node_count"].int_or() + 1;
            band_root["valid_fs_tree_node_count"] = band_root["valid_fs_tree_node_count"].int_or() + 1;

            std::uint64_t const paddr = band.band_index * geometry.blocks_per_band + block_index_in_band;
            JsonValue node_summary = fs_tree_node_summary_json(paddr, band, block_index_in_band, input.block_size, probe);
            bool const is_root = node_summary.as_object().find("btree_node_summary") != node_summary.as_object().end() &&
                                 node_summary.as_object().at("btree_node_summary").as_object().at("is_root").bool_or(false);
            bool const is_leaf = node_summary.as_object().find("btree_node_summary") != node_summary.as_object().end() &&
                                 node_summary.as_object().at("btree_node_summary").as_object().at("is_leaf").bool_or(false);
            std::uint64_t const node_oid =
                static_cast<std::uint64_t>(harvest_probe_object_header_int_field(probe, "oid"));
            if (is_root) {
                scan["valid_fs_tree_root_node_count"] = scan["valid_fs_tree_root_node_count"].int_or() + 1;
                band_root["valid_fs_tree_root_node_count"] =
                    band_root["valid_fs_tree_root_node_count"].int_or() + 1;
                result.candidate_root_nodes.as_array().push_back(node_summary);
            }
            if (node_oid == input.root_tree_oid) {
                result.target_root_tree_oid_hits.as_array().push_back(node_summary);
            }
            std::string parse_error;
            std::optional<BtreeNode> node = parse_btree_node(block, BtreeParseOptions {}, parse_error);
            if (!node.has_value()) {
                continue;
            }
            ScannedFsTreeNodeVersion scanned_node {
                .source = make_record_source(node_xid,
                                             node_oid,
                                             paddr,
                                             band,
                                             block_index_in_band * input.block_size,
                                             *node,
                                             sequence++),
                .child_oids = {},
                .branch_entries = {},
            };
            if (!is_leaf) {
                for (BtreeEntry const &entry : node->entries) {
                    if (entry.value.size() >= 8) {
                        std::uint64_t const child_oid = read_u64(entry.value.data());
                        scanned_node.child_oids.push_back(child_oid);
                        scanned_node.branch_entries.push_back(FsTreeBranchEntry {
                            .key_hex = bytes_to_hex(entry.key.data(), entry.key.size()),
                            .child_oid = child_oid,
                        });
                    }
                }
            }
            result.node_versions.push_back(std::move(scanned_node));

            if (!is_leaf) {
                continue;
            }

            scan["valid_fs_tree_leaf_node_count"] = scan["valid_fs_tree_leaf_node_count"].int_or() + 1;
            band_root["valid_fs_tree_leaf_node_count"] =
                band_root["valid_fs_tree_leaf_node_count"].int_or() + 1;

            FsrootDecodedRecords node_records;
            decode_fsroot_records_from_node(*node, hashed_names, node_records);
            scan["malformed_record_count"] =
                scan["malformed_record_count"].int_or() + static_cast<long long>(node_records.malformed_record_count);
            scan["skipped_record_count"] =
                scan["skipped_record_count"].int_or() + static_cast<long long>(node_records.skipped_record_count);
            band_root["malformed_record_count"] =
                band_root["malformed_record_count"].int_or() + static_cast<long long>(node_records.malformed_record_count);
            band_root["skipped_record_count"] =
                band_root["skipped_record_count"].int_or() + static_cast<long long>(node_records.skipped_record_count);

            for (auto const &[inode_id, inode] : node_records.inodes) {
                (void)inode_id;
                result.inode_versions.push_back(HarvestedInodeVersion {
                    .inode = inode,
                    .source = make_record_source(node_xid,
                                                 node_oid,
                                                 paddr,
                                                 band,
                                                 block_index_in_band * input.block_size,
                                                 *node,
                                                 sequence++),
                });
            }
            for (DecodedDirectoryRecord const &record : node_records.directory_records) {
                result.directory_versions.push_back(HarvestedDirectoryRecordVersion {
                    .record = record,
                    .source = make_record_source(node_xid,
                                                 node_oid,
                                                 paddr,
                                                 band,
                                                 block_index_in_band * input.block_size,
                                                 *node,
                                                 sequence++),
                });
            }
        }

        processed_bands++;
        scan["processed_band_count"] = static_cast<long long>(processed_bands);
        result.band_manifest.as_array().push_back(std::move(band_manifest_entry));
        auto const now = std::chrono::steady_clock::now();
        bool emit_progress = false;
        if (processed_bands >= next_progress_band_count) {
            next_progress_band_count += 32;
            emit_progress = true;
        }
        if (now >= next_progress_time) {
            next_progress_time = now + std::chrono::seconds(5);
            emit_progress = true;
        }
        if (emit_progress) {
            emit("fs_tree_leaf_scan_progress",
                 "running",
                 "fs_tree leaf harvest progress",
                 make_diagnostic_details({{"processed_band_count", static_cast<long long>(processed_bands)},
                                          {"band_file_count", static_cast<long long>(geometry.bands.size())},
                                          {"scanned_block_count", scan["scanned_block_count"]},
                                          {"valid_fs_tree_leaf_node_count", scan["valid_fs_tree_leaf_node_count"]},
                                          {"decoded_inode_count_before_dedupe",
                                           static_cast<long long>(result.inode_versions.size())},
                                          {"decoded_drec_count_before_dedupe",
                                           static_cast<long long>(result.directory_versions.size())}}));
        }
    }

    emit("fs_tree_leaf_scan_finished",
         "running",
         "fs_tree leaf harvest scan completed",
         make_diagnostic_details({{"processed_band_count", static_cast<long long>(processed_bands)},
                                  {"band_file_count", static_cast<long long>(geometry.bands.size())},
                                  {"scanned_block_count", scan["scanned_block_count"]},
                                  {"valid_fs_tree_leaf_node_count", scan["valid_fs_tree_leaf_node_count"]},
                                  {"decoded_inode_count_before_dedupe",
                                   static_cast<long long>(result.inode_versions.size())},
                                  {"decoded_drec_count_before_dedupe",
                                   static_cast<long long>(result.directory_versions.size())}}));
    result.band_reuse.as_object()["rescanned_band_count"] = static_cast<long long>(processed_bands);
    result.ok = true;
    return result;
}

auto run_slurp_fsroot_leaf_harvest_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                    SlurpFsrootLeafScanResult const &scan_result,
                                                    SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";
    root["sparsebundle_analysis"] = scan_result.sparsebundle_analysis;
    if (!scan_result.ok) {
        root["error"] = scan_result.error.empty() ? "fs_tree leaf scan did not complete" : scan_result.error;
        return result;
    }

    DedupedFsrootVersions deduped = build_deduped_fsroot_versions(scan_result);

    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("flat_path_rebuild_started",
         "running",
         "rebuilding flat path list from harvested fs_tree leaves",
         make_diagnostic_details({{"decoded_inode_count_after_dedupe",
                                   static_cast<long long>(deduped.records.inodes.size())},
                                  {"decoded_drec_count_after_dedupe",
                                   static_cast<long long>(deduped.records.directory_records.size())}}));

    VolumeSuperblock harvested_volume;
    harvested_volume.uuid = input.volume_uuid;
    harvested_volume.volume_name = input.volume_name;
    FlatPathList flat_paths = build_flat_path_list(deduped.records, harvested_volume);
    JsonValue flat_paths_json = flat_path_list_to_json(flat_paths);

    emit("flat_path_rebuild_finished",
         flat_paths.status == "ok" ? "ok" : flat_paths.status,
         flat_paths.status == "ok" ? "flat path list rebuilt from harvested leaves" : flat_paths.error,
         make_diagnostic_details({{"flat_paths_status", flat_paths.status},
                                  {"item_count", static_cast<long long>(flat_paths.items.size())},
                                  {"decoded_inode_count_after_dedupe",
                                   static_cast<long long>(deduped.records.inodes.size())},
                                  {"decoded_drec_count_after_dedupe",
                                   static_cast<long long>(deduped.records.directory_records.size())}}));

    root["scan_summary"] = scan_result.scan_summary;
    root["candidate_root_nodes"] = std::move(scan_result.candidate_root_nodes);
    root["target_root_tree_oid_hits"] = std::move(scan_result.target_root_tree_oid_hits);
    root["decoded_inode_count_before_dedupe"] = static_cast<long long>(scan_result.inode_versions.size());
    root["decoded_drec_count_before_dedupe"] = static_cast<long long>(scan_result.directory_versions.size());
    root["decoded_inode_count_after_dedupe"] = static_cast<long long>(deduped.records.inodes.size());
    root["decoded_drec_count_after_dedupe"] = static_cast<long long>(deduped.records.directory_records.size());
    root["flat_paths"] = std::move(flat_paths_json);
    root["status"] = "ok";
    return result;
}

auto run_slurp_fsroot_leaf_harvest_impl(SlurpFsrootLeafHarvestInput const &input,
                                        SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    SlurpFsrootLeafScanResult scan_result = run_slurp_fsroot_leaf_scan(input, progress_callback);
    return run_slurp_fsroot_leaf_harvest_from_scan_result(input, scan_result, progress_callback);
}

auto source_xid_delta(HarvestedRecordSource const *left,
                      HarvestedRecordSource const *right) -> std::uint64_t {
    if (left == nullptr || right == nullptr) {
        return 0;
    }
    return left->source_xid > right->source_xid
        ? left->source_xid - right->source_xid
        : right->source_xid - left->source_xid;
}

auto make_empty_bounded_bucket(std::uint64_t sample_limit) -> JsonValue {
    JsonValue bucket = JsonValue::object();
    auto &root = bucket.as_object();
    root["sample_limit"] = static_cast<long long>(sample_limit);
    root["items"] = JsonValue::array();
    root["omitted_count"] = 0LL;
    return bucket;
}

auto append_bounded_sample(JsonValue &bucket, JsonValue const &item) -> void {
    auto &root = bucket.as_object();
    std::uint64_t const limit = static_cast<std::uint64_t>(root.at("sample_limit").int_or());
    if (root["items"].as_array().size() < limit) {
        root["items"].as_array().push_back(item);
    } else {
        root["omitted_count"] = root["omitted_count"].int_or() + 1;
    }
}

auto version_index_summary_json(SlurpFsrootLeafScanResult const &scan_result,
                                DedupedFsrootVersions const &deduped) -> JsonValue {
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["inode_version_count"] = static_cast<long long>(scan_result.inode_versions.size());
    root["drec_version_count"] = static_cast<long long>(scan_result.directory_versions.size());
    root["unique_inode_count"] = static_cast<long long>(deduped.latest_inodes.size());
    root["unique_drec_count"] = static_cast<long long>(deduped.latest_directory_records.size());
    root["selected_inode_count"] = static_cast<long long>(deduped.records.inodes.size());
    root["selected_drec_count"] = static_cast<long long>(deduped.records.directory_records.size());

    std::uint64_t min_xid = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t max_xid = 0;
    auto include_xid = [&](std::uint64_t xid) {
        min_xid = std::min(min_xid, xid);
        max_xid = std::max(max_xid, xid);
    };
    for (HarvestedInodeVersion const &version : scan_result.inode_versions) {
        include_xid(version.source.source_xid);
    }
    for (HarvestedDirectoryRecordVersion const &version : scan_result.directory_versions) {
        include_xid(version.source.source_xid);
    }
    if (min_xid != std::numeric_limits<std::uint64_t>::max()) {
        root["min_source_xid"] = static_cast<long long>(min_xid);
        root["max_source_xid"] = static_cast<long long>(max_xid);
    } else {
        root["min_source_xid"] = JsonValue();
        root["max_source_xid"] = JsonValue();
    }
    return summary;
}

auto path_provenance_item_json(FlatPathItem const &item,
                               DedupedFsrootVersions const &deduped) -> JsonValue {
    JsonValue output = JsonValue::object();
    auto &root = output.as_object();
    root["path"] = item.path;
    root["inode_id"] = static_cast<long long>(item.inode_id);
    root["parent_inode_id"] = static_cast<long long>(item.parent_inode_id);
    root["kind"] = item.kind;
    root["kind_hint"] = item.directory_record == nullptr ? std::string("directory") : item.directory_record->kind_hint;

    HarvestedRecordSource const *inode_source = nullptr;
    auto inode_it = deduped.latest_inodes.find(item.inode_id);
    if (inode_it != deduped.latest_inodes.end()) {
        inode_source = &inode_it->second.source;
        root["selected_inode_source"] = record_source_to_json(*inode_source);
    } else {
        root["selected_inode_source"] = JsonValue();
    }

    HarvestedRecordSource const *drec_source = nullptr;
    std::uint64_t drec_version_count = 0;
    if (item.directory_record != nullptr) {
        std::string const drec_key = directory_record_dedupe_key(*item.directory_record);
        auto drec_it = deduped.latest_directory_records.find(drec_key);
        if (drec_it != deduped.latest_directory_records.end()) {
            drec_source = &drec_it->second.source;
            root["selected_drec_source"] = record_source_to_json(*drec_source);
        } else {
            root["selected_drec_source"] = JsonValue();
        }
        auto drec_count_it = deduped.directory_record_version_counts.find(drec_key);
        if (drec_count_it != deduped.directory_record_version_counts.end()) {
            drec_version_count = drec_count_it->second;
        }
    } else {
        root["selected_drec_source"] = JsonValue();
    }

    std::uint64_t inode_version_count = 0;
    auto inode_count_it = deduped.inode_version_counts.find(item.inode_id);
    if (inode_count_it != deduped.inode_version_counts.end()) {
        inode_version_count = inode_count_it->second;
    }
    root["inode_version_count"] = static_cast<long long>(inode_version_count);
    root["drec_version_count"] = static_cast<long long>(drec_version_count);
    root["source_xid_delta"] = static_cast<long long>(source_xid_delta(inode_source, drec_source));

    bool const root_dir_entry = !item.root_selected && item.parent_inode_id == kRootInodeId;
    bool const missing_selected_inode = item.directory_record != nullptr && !item.resolved_inode;
    bool const source_xid_mismatch = inode_source != nullptr && drec_source != nullptr &&
                                     inode_source->source_xid != drec_source->source_xid;
    bool const multiple_inode_versions = inode_version_count > 1;
    bool const multiple_drec_versions = drec_version_count > 1;
    bool const kind_mismatch = item.directory_record != nullptr &&
                               item.inode != nullptr &&
                               item.directory_record->kind_hint != "unknown" &&
                               item.inode->kind != "unknown" &&
                               item.directory_record->kind_hint != item.inode->kind;
    bool const stale_candidate = root_dir_entry &&
                                 (kind_mismatch ||
                                  missing_selected_inode ||
                                  source_xid_mismatch ||
                                  multiple_inode_versions ||
                                  multiple_drec_versions);

    JsonValue flags = JsonValue::array();
    auto add_flag = [&](char const *flag, bool enabled) {
        if (enabled) {
            flags.as_array().emplace_back(flag);
        }
    };
    add_flag("root_dir_entry", root_dir_entry);
    add_flag("missing_selected_inode", missing_selected_inode);
    add_flag("kind_mismatch", kind_mismatch);
    add_flag("source_xid_mismatch", source_xid_mismatch);
    add_flag("multiple_inode_versions", multiple_inode_versions);
    add_flag("multiple_drec_versions", multiple_drec_versions);
    add_flag("stale_candidate", stale_candidate);
    root["mismatch_flags"] = std::move(flags);
    return output;
}

auto run_slurp_fsroot_leaf_provenance_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                       SlurpFsrootLeafScanResult const &scan_result,
                                                       SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";
    root["sparsebundle_analysis"] = scan_result.sparsebundle_analysis;
    if (!scan_result.ok) {
        root["error"] = scan_result.error.empty() ? "fs_tree leaf scan did not complete" : scan_result.error;
        return result;
    }

    DedupedFsrootVersions deduped = build_deduped_fsroot_versions(scan_result);

    auto emit = [&](std::string const &phase,
                    std::string const &status,
                    std::string const &message,
                    JsonValue const &details) {
        if (progress_callback != nullptr) {
            (*progress_callback)(phase, status, message, details);
        }
    };
    emit("flat_path_rebuild_started",
         "running",
         "rebuilding flat path list for provenance indexing",
         make_diagnostic_details({{"decoded_inode_count_after_dedupe",
                                   static_cast<long long>(deduped.records.inodes.size())},
                                  {"decoded_drec_count_after_dedupe",
                                   static_cast<long long>(deduped.records.directory_records.size())}}));

    VolumeSuperblock harvested_volume;
    harvested_volume.uuid = input.volume_uuid;
    harvested_volume.volume_name = input.volume_name;
    FlatPathList flat_paths = build_flat_path_list(deduped.records, harvested_volume);

    JsonValue path_provenance = JsonValue::object();
    auto &path_root = path_provenance.as_object();
    path_root["status"] = flat_paths.status;
    path_root["item_count"] = static_cast<long long>(flat_paths.items.size());
    path_root["items"] = JsonValue::array();
    if (flat_paths.status != "ok") {
        path_root["error"] = flat_paths.error;
    }

    constexpr std::uint64_t kSampleLimit = 256;
    JsonValue suspect_entries = JsonValue::object();
    auto &suspects = suspect_entries.as_object();
    suspects["sample_limit"] = static_cast<long long>(kSampleLimit);
    suspects["kind_mismatch"] = make_empty_bounded_bucket(kSampleLimit);
    suspects["stale_candidates"] = make_empty_bounded_bucket(kSampleLimit);
    suspects["missing_selected_inode"] = make_empty_bounded_bucket(kSampleLimit);

    JsonValue root_directory_diagnostics = JsonValue::object();
    auto &root_diag = root_directory_diagnostics.as_object();
    root_diag["root_entry_count"] = 0LL;
    root_diag["kind_mismatch_count"] = 0LL;
    root_diag["stale_candidate_count"] = 0LL;
    root_diag["missing_selected_inode_count"] = 0LL;
    root_diag["source_xid_mismatch_count"] = 0LL;
    root_diag["multiple_inode_versions_count"] = 0LL;
    root_diag["multiple_drec_versions_count"] = 0LL;

    for (FlatPathItem const &item : flat_paths.items) {
        JsonValue provenance_item = path_provenance_item_json(item, deduped);
        auto const &provenance_object = provenance_item.as_object();
        auto const &flags = provenance_object.at("mismatch_flags").as_array();
        auto has_flag = [&](char const *flag) {
            return std::any_of(flags.begin(), flags.end(), [&](JsonValue const &value) {
                return value.string_or() == flag;
            });
        };
        if (has_flag("root_dir_entry")) {
            root_diag["root_entry_count"] = root_diag["root_entry_count"].int_or() + 1;
        }
        if (has_flag("kind_mismatch")) {
            if (has_flag("root_dir_entry")) {
                root_diag["kind_mismatch_count"] = root_diag["kind_mismatch_count"].int_or() + 1;
            }
            append_bounded_sample(suspects["kind_mismatch"], provenance_item);
        }
        if (has_flag("stale_candidate")) {
            root_diag["stale_candidate_count"] = root_diag["stale_candidate_count"].int_or() + 1;
            append_bounded_sample(suspects["stale_candidates"], provenance_item);
        }
        if (has_flag("missing_selected_inode")) {
            if (has_flag("root_dir_entry")) {
                root_diag["missing_selected_inode_count"] = root_diag["missing_selected_inode_count"].int_or() + 1;
            }
            append_bounded_sample(suspects["missing_selected_inode"], provenance_item);
        }
        if (has_flag("root_dir_entry") && has_flag("source_xid_mismatch")) {
            root_diag["source_xid_mismatch_count"] = root_diag["source_xid_mismatch_count"].int_or() + 1;
        }
        if (has_flag("root_dir_entry") && has_flag("multiple_inode_versions")) {
            root_diag["multiple_inode_versions_count"] = root_diag["multiple_inode_versions_count"].int_or() + 1;
        }
        if (has_flag("root_dir_entry") && has_flag("multiple_drec_versions")) {
            root_diag["multiple_drec_versions_count"] = root_diag["multiple_drec_versions_count"].int_or() + 1;
        }
        path_root["items"].as_array().push_back(std::move(provenance_item));
    }

    emit("flat_path_rebuild_finished",
         flat_paths.status == "ok" ? "ok" : flat_paths.status,
         flat_paths.status == "ok" ? "provenance path index rebuilt from harvested leaves" : flat_paths.error,
         make_diagnostic_details({{"flat_paths_status", flat_paths.status},
                                  {"item_count", static_cast<long long>(flat_paths.items.size())},
                                  {"root_stale_candidate_count",
                                   root_diag["stale_candidate_count"]}}));

    root["scan_summary"] = scan_result.scan_summary;
    root["version_index_summary"] = version_index_summary_json(scan_result, deduped);
    root["selected_version_policy"] = "max_source_xid_then_scan_sequence";
    root["candidate_root_nodes"] = std::move(scan_result.candidate_root_nodes);
    root["target_root_tree_oid_hits"] = std::move(scan_result.target_root_tree_oid_hits);
    root["path_provenance"] = std::move(path_provenance);
    root["root_directory_diagnostics"] = std::move(root_directory_diagnostics);
    root["suspect_entries"] = std::move(suspect_entries);
    root["status"] = "ok";
    return result;
}

auto run_slurp_fsroot_leaf_provenance_impl(SlurpFsrootLeafHarvestInput const &input,
                                           SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    SlurpFsrootLeafScanResult scan_result = run_slurp_fsroot_leaf_scan(input, progress_callback);
    return run_slurp_fsroot_leaf_provenance_from_scan_result(input, scan_result, progress_callback);
}

auto emit_current_view_selection_event(CurrentViewSelectionControl const *control,
                                       std::string const &phase,
                                       std::string const &status,
                                       std::string const &message,
                                       ReachableLeafSelection const *selection,
                                       std::size_t pending_node_count,
                                       FlatPathList const *flat_paths) -> void {
    if (control == nullptr || control->progress_callback == nullptr) {
        return;
    }
    JsonValue details = make_diagnostic_details({
        {"candidate_index", static_cast<long long>(control->candidate_index)},
        {"candidate_root_count", static_cast<long long>(control->candidate_count)},
        {"candidate_root_oid", static_cast<long long>(control->current_root_oid)},
        {"candidate_root_xid", static_cast<long long>(control->current_root_xid)},
    });
    auto &root = details.as_object();
    if (selection != nullptr) {
        root["visited_node_count"] = static_cast<long long>(selection->visited_node_count);
        root["visited_leaf_node_count"] = static_cast<long long>(selection->visited_leaf_node_count);
        root["reachable_leaf_paddr_count"] = static_cast<long long>(selection->reachable_leaf_paddrs.size());
        root["unresolved_child_reference_count"] =
            static_cast<long long>(selection->unresolved_child_reference_count);
        root["missing_from_index_child_reference_count"] =
            static_cast<long long>(selection->missing_from_index_child_reference_count);
        root["duplicate_node_references"] = static_cast<long long>(selection->duplicate_node_references);
        root["pending_node_count"] = static_cast<long long>(pending_node_count);
    }
    if (flat_paths != nullptr) {
        root["flat_paths_status"] = flat_paths->status;
        root["flat_path_item_count"] = static_cast<long long>(flat_paths->items.size());
    }
    (*control->progress_callback)(phase, status, message, details);
}

auto current_view_selection_deadline_reached(CurrentViewSelectionControl const *control) -> bool {
    return control != nullptr &&
           control->deadline.has_value() &&
           std::chrono::steady_clock::now() >= *control->deadline;
}

auto build_fs_tree_node_index(SlurpFsrootLeafScanResult const &scan_result) -> FsTreeNodeIndex {
    FsTreeNodeIndex index;
    for (ScannedFsTreeNodeVersion const &version : scan_result.node_versions) {
        index[version.source.source_oid].push_back(&version);
    }
    for (auto &[oid, versions] : index) {
        (void)oid;
        std::sort(versions.begin(),
                  versions.end(),
                  [](ScannedFsTreeNodeVersion const *left, ScannedFsTreeNodeVersion const *right) {
                      return record_source_is_newer(left->source, right->source);
                  });
    }
    return index;
}

auto build_fsroot_record_paddr_index(SlurpFsrootLeafScanResult const &scan_result) -> FsrootRecordPaddrIndex {
    FsrootRecordPaddrIndex index;
    for (HarvestedInodeVersion const &version : scan_result.inode_versions) {
        index.inode_versions_by_paddr[version.source.source_paddr].push_back(&version);
    }
    for (HarvestedDirectoryRecordVersion const &version : scan_result.directory_versions) {
        index.drec_versions_by_paddr[version.source.source_paddr].push_back(&version);
    }
    return index;
}

auto find_scanned_node_version_exact(FsTreeNodeIndex const &index,
                                     HarvestedRecordSource const &source) -> ScannedFsTreeNodeVersion const * {
    auto it = index.find(source.source_oid);
    if (it == index.end()) {
        return nullptr;
    }
    for (ScannedFsTreeNodeVersion const *candidate : it->second) {
        if (candidate->source.source_xid == source.source_xid &&
            candidate->source.source_paddr == source.source_paddr) {
            return candidate;
        }
    }
    return nullptr;
}

auto append_unresolved_child_sample(JsonValue &samples,
                                    ChildNodeResolution const &resolution,
                                    char const *reason) -> void {
    constexpr std::size_t kSampleLimit = 64;
    if (samples.as_array().size() >= kSampleLimit) {
        return;
    }
    JsonValue sample = JsonValue::object();
    auto &root = sample.as_object();
    root["child_oid"] = static_cast<long long>(resolution.child_oid);
    root["reason"] = reason;
    root["key_identity"] = resolution.key_identity;
    root["version_count"] = static_cast<long long>(resolution.version_count);
    root["min_source_xid"] = static_cast<long long>(resolution.min_source_xid);
    root["max_source_xid"] = static_cast<long long>(resolution.max_source_xid);
    samples.as_array().push_back(std::move(sample));
}

auto node_branch_entries_view(ScannedFsTreeNodeVersion const &node) -> std::vector<FsTreeBranchEntry> {
    if (!node.branch_entries.empty()) {
        return node.branch_entries;
    }
    std::vector<FsTreeBranchEntry> entries;
    entries.reserve(node.child_oids.size());
    for (std::size_t index = 0; index < node.child_oids.size(); ++index) {
        entries.push_back(FsTreeBranchEntry {
            .key_hex = "slot:" + std::to_string(index),
            .child_oid = node.child_oids[index],
        });
    }
    return entries;
}

auto resolve_child_node_version(FsTreeNodeIndex const &index,
                                std::uint64_t oid,
                                std::uint64_t root_xid,
                                std::uint64_t volume_xid) -> ChildNodeResolution {
    ChildNodeResolution resolution;
    resolution.child_oid = oid;
    auto it = index.find(oid);
    if (it == index.end() || it->second.empty()) {
        resolution.missing_from_index = true;
        return resolution;
    }

    resolution.version_count = it->second.size();
    resolution.min_source_xid = it->second.back()->source.source_xid;
    resolution.max_source_xid = it->second.front()->source.source_xid;
    for (ScannedFsTreeNodeVersion const *candidate : it->second) {
        if (candidate->source.source_xid <= root_xid) {
            resolution.selected = candidate;
            return resolution;
        }
    }
    for (ScannedFsTreeNodeVersion const *candidate : it->second) {
        if (candidate->source.source_xid <= volume_xid) {
            resolution.selected = candidate;
            resolution.used_relaxed_future_version = true;
            return resolution;
        }
    }
    return resolution;
}

auto collect_branch_child_resolutions(ScannedFsTreeNodeVersion const &current,
                                      FsTreeNodeIndex const &index,
                                      std::uint64_t root_xid,
                                      std::uint64_t volume_xid) -> std::vector<ChildNodeResolution> {
    std::vector<ChildNodeResolution> resolutions;
    auto it = index.find(current.source.source_oid);
    if (it == index.end()) {
        for (std::uint64_t child_oid : current.child_oids) {
            resolutions.push_back(resolve_child_node_version(index, child_oid, root_xid, volume_xid));
        }
        return resolutions;
    }

    std::vector<ScannedFsTreeNodeVersion const *> versions;
    for (ScannedFsTreeNodeVersion const *candidate : it->second) {
        if (candidate->source.source_xid <= root_xid) {
            versions.push_back(candidate);
        }
    }
    if (versions.empty()) {
        for (std::uint64_t child_oid : current.child_oids) {
            resolutions.push_back(resolve_child_node_version(index, child_oid, root_xid, volume_xid));
        }
        return resolutions;
    }

    std::vector<FsTreeBranchEntry> const current_entries = node_branch_entries_view(current);
    std::vector<std::string> ordered_keys;
    ordered_keys.reserve(current_entries.size());
    std::map<std::string, std::vector<std::uint64_t>> candidates_by_key;
    for (FsTreeBranchEntry const &entry : current_entries) {
        ordered_keys.push_back(entry.key_hex);
    }
    for (ScannedFsTreeNodeVersion const *version : versions) {
        for (FsTreeBranchEntry const &entry : node_branch_entries_view(*version)) {
            auto &candidates = candidates_by_key[entry.key_hex];
            if (std::find(candidates.begin(), candidates.end(), entry.child_oid) == candidates.end()) {
                candidates.push_back(entry.child_oid);
            }
            if (std::find(ordered_keys.begin(), ordered_keys.end(), entry.key_hex) == ordered_keys.end()) {
                ordered_keys.push_back(entry.key_hex);
            }
        }
    }

    for (std::string const &key : ordered_keys) {
        auto key_it = candidates_by_key.find(key);
        if (key_it == candidates_by_key.end()) {
            continue;
        }
        ChildNodeResolution fallback;
        fallback.key_identity = key;
        bool resolved = false;
        for (std::size_t index_in_key = 0; index_in_key < key_it->second.size(); ++index_in_key) {
            ChildNodeResolution candidate =
                resolve_child_node_version(index, key_it->second[index_in_key], root_xid, volume_xid);
            candidate.key_identity = key;
            candidate.used_same_oid_branch_overlay = versions.size() > 1;
            candidate.used_alternate_child_resolution = index_in_key > 0;
            if (index_in_key == 0) {
                fallback = candidate;
            }
            if (candidate.selected != nullptr) {
                resolutions.push_back(candidate);
                resolved = true;
                break;
            }
        }
        if (!resolved) {
            resolutions.push_back(fallback);
        }
    }
    return resolutions;
}


}  // namespace apfs_poc::ondisk_internal
