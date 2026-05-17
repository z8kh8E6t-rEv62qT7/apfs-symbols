#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_root_tree_neighborhood_scan(JsonValue const &sparsebundle_analysis,
                                     std::uint64_t root_tree_paddr,
                                     std::uint64_t root_tree_oid) -> JsonValue{
    JsonValue scan = JsonValue::object();
    auto &root = scan.as_object();
    root["status"] = "ok";
    root["window_radius_blocks"] = 256LL;
    root["window_start_paddr"] = static_cast<long long>(root_tree_paddr >= 256 ? root_tree_paddr - 256 : 0);
    root["window_end_paddr"] = static_cast<long long>(root_tree_paddr + 256);
    root["scanned_block_count"] = 0LL;
    root["readable_block_count"] = 0LL;
    root["checksum_valid_object_count"] = 0LL;
    root["checksum_valid_fs_tree_count"] = 0LL;
    root["target_root_tree_hit_count"] = 0LL;
    root["interesting_hits"] = JsonValue::array();
    root["first_valid_fs_tree_hit"] = JsonValue();
    root["target_root_tree_hit"] = JsonValue();

    for (long long delta = -256; delta <= 256; ++delta) {
        if (delta < 0 && root_tree_paddr < static_cast<std::uint64_t>(-delta)) {
            continue;
        }
        std::uint64_t const current_paddr = static_cast<std::uint64_t>(static_cast<long long>(root_tree_paddr) + delta);
        root["scanned_block_count"] = root["scanned_block_count"].int_or() + 1;

        SparsebundleBlockRead const read = read_sparsebundle_block(
            sparsebundle_analysis,
            current_paddr,
            static_cast<std::uint64_t>(sparsebundle_analysis.as_object().at("block_size").int_or()));
        if (!read.ok) {
            continue;
        }
        root["readable_block_count"] = root["readable_block_count"].int_or() + 1;

        JsonValue const object_probe = probe_apfs_object_block(read.bytes);
        if (!probe_checksum_valid(object_probe)) {
            continue;
        }

        root["checksum_valid_object_count"] = root["checksum_valid_object_count"].int_or() + 1;
        JsonValue hit = summarize_checksum_valid_hit(read, object_probe, root_tree_paddr, root_tree_oid);
        if (hit.as_object().at("is_fs_tree").bool_or(false)) {
            root["checksum_valid_fs_tree_count"] = root["checksum_valid_fs_tree_count"].int_or() + 1;
            if (root["first_valid_fs_tree_hit"].is_null()) {
                root["first_valid_fs_tree_hit"] = hit;
            }
        }
        if (hit.as_object().at("matches_target_root_tree").bool_or(false)) {
            root["target_root_tree_hit_count"] = root["target_root_tree_hit_count"].int_or() + 1;
            if (root["target_root_tree_hit"].is_null()) {
                root["target_root_tree_hit"] = hit;
            }
        }
        root["interesting_hits"].as_array().push_back(std::move(hit));
    }

    root["target_root_tree_found"] = root["target_root_tree_hit_count"].int_or() > 0;
    return scan;
}

auto classify_address_semantics_study(JsonValue const &volume_superblock_anchor,
                                      JsonValue const &volume_omap_anchor,
                                      JsonValue const &root_tree_anchor,
                                      JsonValue const &root_tree_neighborhood_scan) -> JsonValue{
    JsonValue conclusion = JsonValue::object();
    auto &root = conclusion.as_object();
    bool const volume_superblock_ok = volume_superblock_anchor.as_object().at("status").string_or() == "ok";
    bool const volume_omap_ok = volume_omap_anchor.as_object().at("status").string_or() == "ok";
    bool const root_tree_ok = root_tree_anchor.as_object().at("status").string_or() == "ok" ||
                              root_tree_neighborhood_scan.as_object().at("target_root_tree_found").bool_or(false);
    bool const neighborhood_has_valid_objects =
        root_tree_neighborhood_scan.as_object().at("checksum_valid_object_count").int_or() > 0;

    root["volume_superblock_anchor_ok"] = volume_superblock_ok;
    root["volume_omap_anchor_ok"] = volume_omap_ok;
    root["root_tree_anchor_ok"] = root_tree_anchor.as_object().at("status").string_or() == "ok";
    root["root_tree_neighborhood_valid_object_count"] =
        root_tree_neighborhood_scan.as_object().at("checksum_valid_object_count");
    root["root_tree_neighborhood_valid_fs_tree_count"] =
        root_tree_neighborhood_scan.as_object().at("checksum_valid_fs_tree_count");

    if (root_tree_ok) {
        root["classification"] = "target_root_tree_found";
        root["summary"] = "the target root tree identity was found directly or within the local paddr neighborhood";
    } else if (volume_superblock_ok && volume_omap_ok) {
        root["classification"] = "physical_mapping_confirmed_for_volume_metadata_but_not_root_tree";
        root["summary"] = "container-level metadata anchors match live paddrs, but the root tree anchor does not";
    } else if (!volume_superblock_ok && !volume_omap_ok) {
        root["classification"] = "physical_mapping_unconfirmed";
        root["summary"] = "neither volume superblock nor volume omap anchor matched the live paddr mapping";
    } else if (neighborhood_has_valid_objects) {
        root["classification"] = "root_tree_region_contains_other_valid_objects";
        root["summary"] = "the root-tree neighborhood contains checksum-valid APFS objects, but not the target root tree";
    } else {
        root["classification"] = "root_tree_region_looks_non_apfs_or_encrypted";
        root["summary"] = "the root-tree neighborhood did not yield checksum-valid APFS objects";
    }
    return conclusion;
}

auto run_address_semantics_study(SlurpTSourceArtifact const &source) -> JsonValue{
    JsonValue study = JsonValue::object();
    auto &root = study.as_object();
    root["status"] = "blocked";

    JsonValue sparsebundle_analysis = sparsebundle_analysis_json(source.output_directory, source.block_size);
    root["sparsebundle_analysis"] = sparsebundle_analysis;
    if (sparsebundle_analysis.as_object().at("status").string_or() != "ok") {
        root["error"] = sparsebundle_analysis.as_object().find("error") == sparsebundle_analysis.as_object().end()
            ? JsonValue("failed to resolve sparsebundle geometry from source slurp -T output")
            : sparsebundle_analysis.as_object().at("error");
        return study;
    }

    JsonValue anchors = JsonValue::object();
    anchors.as_object()["volume_superblock_anchor"] = make_address_anchor(
        "volume_superblock_anchor",
        sparsebundle_analysis,
        source.volume_superblock_paddr,
        source.selected_volume_oid,
        std::optional<std::string>("volume_superblock"),
        std::nullopt,
        false);
    anchors.as_object()["volume_omap_anchor"] = make_address_anchor(
        "volume_omap_anchor",
        sparsebundle_analysis,
        source.omap_paddr,
        source.omap_oid,
        std::optional<std::string>("omap"),
        std::nullopt,
        false);
    anchors.as_object()["root_tree_anchor"] = make_address_anchor(
        "root_tree_anchor",
        sparsebundle_analysis,
        source.root_tree_paddr,
        source.root_tree_oid,
        std::nullopt,
        std::optional<std::string>("fs_tree"),
        true);
    root["anchors"] = anchors;

    JsonValue neighborhood_scan = run_root_tree_neighborhood_scan(
        sparsebundle_analysis,
        source.root_tree_paddr,
        source.root_tree_oid);
    root["root_tree_neighborhood_scan"] = neighborhood_scan;

    if (!source.first_valid_metadata_block.is_null() &&
        probe_object_header_field(source.first_valid_metadata_block.as_object().at("verification"), "subtype_name") == "fs_tree") {
        root["first_valid_fs_tree_reference"] = source.first_valid_metadata_block;
    } else {
        root["first_valid_fs_tree_reference"] = neighborhood_scan.as_object().at("first_valid_fs_tree_hit");
    }

    JsonValue conclusion = classify_address_semantics_study(
        anchors.as_object().at("volume_superblock_anchor"),
        anchors.as_object().at("volume_omap_anchor"),
        anchors.as_object().at("root_tree_anchor"),
        neighborhood_scan);
    root["conclusion"] = conclusion;
    root["status"] = "ok";
    return study;
}

auto run_encrypted_root_tree_slurp_t_address_study(std::string const &device_name,
                                                   std::string const &artifact_directory) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] = "read-only analysis of the latest slurpAPFSMeta -T artifact; no helper subprocess is executed";

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
    if (!source.ready) {
        root["status"] = "blocked";
        root["error"] = source.error;
        return result;
    }

    JsonValue study = run_address_semantics_study(source);
    root["address_semantics_study"] = study;
    root["status"] = study.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = study.as_object().find("error"); error_it != study.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    return result;
}

auto slurp_fsroot_input_from_source(std::string const &device_name,
                                    SlurpTSourceArtifact const &source) -> SlurpFsrootLeafHarvestInput{
    return SlurpFsrootLeafHarvestInput {
        .device_name = device_name,
        .mounted_device = source.mounted_device,
        .mount_path = source.mount_path,
        .container_device = source.container_device,
        .container_path = source.container_path,
        .output_directory = source.output_directory,
        .output_format_hint = source.output_format_kind,
        .volume_uuid = source.volume_uuid,
        .volume_name = source.volume_name,
        .selected_volume_oid = source.selected_volume_oid,
        .block_size = source.block_size,
        .volume_xid = source.volume_xid,
        .root_tree_oid = source.root_tree_oid,
        .incompatible_features = source.incompatible_features,
    };
}

auto append_matching_fsroot_index_phase(JsonValue &result,
                                        SlurpProbeCheckpointWriter const &checkpoint,
                                        SlurpFsrootIndexArtifact const &index,
                                        std::string const &used_message,
                                        std::string const &fallback_message) -> void{
    JsonValue details = JsonValue::object();
    details.as_object()["artifact_path"] = index.artifact_path;
    details.as_object()["summary"] = index.summary;
    checkpoint.append_phase(result,
                            index.matches_source ? "fsroot_index_reuse" : "fsroot_index_fallback",
                            "running",
                            index.matches_source ? used_message : fallback_message,
                            details);
}

auto attach_fsroot_index_reuse_summary(JsonValue::Object &root,
                                       SlurpFsrootIndexArtifact const &index) -> void{
    root["fsroot_index_reuse"] = index.summary;
}

auto run_encrypted_root_tree_slurp_t_fsroot_index_build(std::string const &device_name,
                                                        std::string const &artifact_directory,
                                                        bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fsroot index build from the latest slurpAPFSMeta -T output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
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
    checkpoint.append_phase(
        result,
        "load_source_artifact_ok",
        "running",
        "loaded source slurp -T artifact",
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
                                         ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild).string());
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

auto run_encrypted_root_tree_slurp_t_fsroot_leaf_harvest(std::string const &device_name,
                                                         std::string const &artifact_directory,
                                                         bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fs_tree leaf harvest from the latest slurpAPFSMeta -T output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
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
    checkpoint.append_phase(
        result,
        "load_source_artifact_ok",
        "running",
        "loaded source slurp -T artifact",
        source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_t_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for harvest",
                                       "matching fsroot index not available; falling back to full sparsebundle scan");
    JsonValue harvest = index.matches_source
        ? run_slurp_fsroot_leaf_harvest_from_index(index.index, &progress_callback)
        : run_slurp_fsroot_leaf_harvest(input, &progress_callback);
    root["fsroot_leaf_harvest"] = harvest;
    root["status"] = harvest.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = harvest.as_object().find("error"); error_it != harvest.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_t_fsroot_leaf_provenance(std::string const &device_name,
                                                            std::string const &artifact_directory,
                                                            bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fs_tree provenance analysis from the latest slurpAPFSMeta -T output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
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
    checkpoint.append_phase(
        result,
        "load_source_artifact_ok",
        "running",
        "loaded source slurp -T artifact",
        source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_t_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for provenance",
                                       "matching fsroot index not available; falling back to full sparsebundle scan");
    JsonValue provenance = index.matches_source
        ? run_slurp_fsroot_leaf_provenance_from_index(index.index, &progress_callback)
        : run_slurp_fsroot_leaf_provenance(input, &progress_callback);
    root["fsroot_leaf_provenance"] = provenance;
    root["status"] = provenance.as_object().at("status").string_or("error");
    if (root["status"].string_or() != "ok") {
        if (auto error_it = provenance.as_object().find("error"); error_it != provenance.as_object().end()) {
            root["error"] = error_it->second;
        }
    }
    checkpoint.flush(result);
    return result;
}

auto run_encrypted_root_tree_slurp_t_fsroot_current_view(std::string const &device_name,
                                                         std::string const &artifact_directory,
                                                         std::optional<std::chrono::seconds> timeout,
                                                         ::apfs_poc::SlurpCurrentViewLimits limits,
                                                         bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only current-view reconstruction from the latest slurpAPFSMeta -T output; no helper subprocess is executed";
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
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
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
    checkpoint.append_phase(
        result,
        "load_source_artifact_ok",
        "running",
        "loaded source slurp -T artifact",
        source_details);

    SlurpFsrootLeafHarvestInput input = slurp_fsroot_input_from_source(device_name, source);
    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_t_fsroot_index_artifact(device_name, artifact_directory, source);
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

auto run_encrypted_root_tree_slurp_t_fsroot_private_namespace_study(std::string const &device_name,
                                                                    std::string const &artifact_directory,
                                                                    ::apfs_poc::SlurpCurrentViewLimits limits,
                                                                    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only private namespace diagnosis from the matching slurpAPFSMeta -T fsroot index; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
        .checkpoint_enabled = checkpoint_enabled,
    };
    checkpoint.append_phase(result, "load_source_artifact_started", "running");

    SlurpTSourceArtifact source = load_slurp_t_source_artifact(device_name, artifact_directory);
    root["source_slurp_t_probe"] = source.summary;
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
                            "loaded source slurp -T artifact",
                            source_details);

    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_t_fsroot_index_artifact(device_name, artifact_directory, source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for private namespace study",
                                       "matching fsroot index is required for private namespace study");
    if (!index.matches_source) {
        root["status"] = "blocked";
        root["error"] = "matching fsroot index not available; run encrypted-root-tree-slurp-t-fsroot-index-build first";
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

auto run_encrypted_root_tree_slurp_lower_t_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits,
    bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] =
        apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only private namespace diagnosis from the matching slurpAPFSMeta -t fsroot index; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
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

    SlurpFsrootLeafHarvestProgressCallback progress_callback =
        [&](std::string const &phase,
            std::string const &status,
            std::string const &message,
            JsonValue const &details) {
            checkpoint.append_phase(result, phase, status, message, details);
        };

    SlurpFsrootIndexArtifact index = load_slurp_lower_t_fsroot_index_artifact(
        device_name,
        artifact_directory,
        source);
    attach_fsroot_index_reuse_summary(root, index);
    append_matching_fsroot_index_phase(result,
                                       checkpoint,
                                       index,
                                       "reusing matching fsroot index for private namespace study",
                                       "matching fsroot index is required for private namespace study");
    if (!index.matches_source) {
        root["status"] = "blocked";
        root["error"] =
            "matching fsroot index not available; run encrypted-root-tree-slurp-lower-t-fsroot-index-build first";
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

auto run_encrypted_root_tree_slurp_lower_t_fsroot_index_build(std::string const &device_name,
                                                              std::string const &artifact_directory,
                                                              bool checkpoint_enabled) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only fsroot index build from the latest slurpAPFSMeta -t output; no helper subprocess is executed";
    root["status"] = "running";
    root["phase"] = "load_source_artifact_started";

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = "",
        .password_literal_provided = false,
        .artifact_directory = artifact_directory,
        .scenario = ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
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

    JsonValue index = run_slurp_fsroot_index_build(
        input,
        &progress_callback,
        slurp_fsroot_index_artifact_path(device_name,
                                         artifact_directory,
                                         ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild).string());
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


}  // namespace apfs_poc::probe_internal
