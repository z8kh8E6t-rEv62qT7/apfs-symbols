#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto enter_volume_via_container(std::string const &volume_uuid,
                                ResolvedPath const &resolved,
                                JsonValue::Object &root,
                                std::optional<std::uint64_t> &selected_volume_oid,
                                ContainerParseContext &parse_context,
                                std::string &error,
                                DiagnosticCheckpoint const *checkpoint,
                                std::optional<std::chrono::steady_clock::time_point> const &deadline,
                                std::optional<std::size_t> max_traversal_nodes,
                                std::optional<std::size_t> max_checkpoint_descriptor_blocks,
                                std::size_t max_omap_depth) -> bool {
    JsonValue reverse_scan = JsonValue::array();
    std::string blocked_reason;
    std::string reverse_error;
    std::optional<VolumeContainerMatch> match =
        reverse_resolve_volume_container(volume_uuid,
                                         resolved,
                                         reverse_scan,
                                         blocked_reason,
                                         reverse_error,
                                         checkpoint,
                                         deadline,
                                         max_traversal_nodes,
                                         max_checkpoint_descriptor_blocks,
                                         max_omap_depth);
    root["volume_container_reverse_resolve"] = JsonValue::object();
    root["volume_container_reverse_resolve"].as_object()["target_volume_uuid"] = volume_uuid;
    root["volume_container_reverse_resolve"].as_object()["scan"] = std::move(reverse_scan);
    if (!match.has_value()) {
        root["status"] = "blocked";
        root["blocked"] = true;
        root["blocked_reasons"].as_array().emplace_back(blocked_reason.empty() ? "no_container_match_for_volume_uuid" : blocked_reason);
        root["volume_container_reverse_resolve"].as_object()["status"] = "blocked";
        root["volume_container_reverse_resolve"].as_object()["reason"] =
            blocked_reason.empty() ? "no_container_match_for_volume_uuid" : blocked_reason;
        error = reverse_error;
        return false;
    }

    selected_volume_oid = match->volume_oid;
    parse_context = std::move(match->context);
    root["volume_container_reverse_resolve"].as_object()["status"] = "ok";
    root["volume_container_reverse_resolve"].as_object()["container_path"] = parse_context.resolved.path;
    root["volume_container_reverse_resolve"].as_object()["selected_volume_oid"] = static_cast<long long>(*selected_volume_oid);
    return true;
}

auto select_latest_checkpoint_superblock(ReadHandle const &handle,
                                         NxSuperblock const &seed,
                                         JsonValue::Array &scan_log,
                                         std::optional<CheckpointMapSummary> &selected_checkpoint_map,
                                         std::optional<std::size_t> max_checkpoint_descriptor_blocks) -> NxSuperblock {
    NxSuperblock selected = seed;
    if (seed.xp_desc_tree_backed) {
        JsonValue entry = JsonValue::object();
        entry.as_object()["status"] = "blocked";
        entry.as_object()["reason"] = "tree-backed checkpoint descriptor areas are not implemented in the prototype";
        scan_log.push_back(std::move(entry));
        return selected;
    }
    if (seed.block_size == 0 || seed.xp_desc_blocks == 0) {
        return selected;
    }
    if (max_checkpoint_descriptor_blocks.has_value() &&
        seed.xp_desc_blocks > *max_checkpoint_descriptor_blocks) {
        JsonValue entry = JsonValue::object();
        entry.as_object()["status"] = "blocked";
        entry.as_object()["reason"] = "checkpoint_descriptor_block_cap_exceeded";
        entry.as_object()["checkpoint_descriptor_block_cap_hit"] = true;
        entry.as_object()["checkpoint_descriptor_block_limit_enabled"] = true;
        entry.as_object()["checkpoint_descriptor_block_limit"] =
            static_cast<long long>(*max_checkpoint_descriptor_blocks);
        entry.as_object()["xp_desc_blocks"] = static_cast<long long>(seed.xp_desc_blocks);
        scan_log.push_back(std::move(entry));
        return selected;
    }

    std::map<std::uint64_t, CheckpointMapSummary> checkpoint_maps_by_xid;
    for (std::uint32_t block_index = 0; block_index < seed.xp_desc_blocks; ++block_index) {
        std::uint64_t const physical_block = seed.xp_desc_base + block_index;
        BlockReadResult const block = read_block(handle, seed.block_size, physical_block);

        JsonValue entry = JsonValue::object();
        auto &entry_object = entry.as_object();
        entry_object["physical_block"] = static_cast<long long>(physical_block);
        if (!block.ok) {
            entry_object["status"] = "error";
            entry_object["error"] = block.error;
            scan_log.push_back(std::move(entry));
            continue;
        }

        std::string parse_error;
        if (std::optional<NxSuperblock> const candidate = try_parse_nx_superblock(block.bytes, parse_error); candidate.has_value()) {
            entry_object["status"] = "ok";
            entry_object["kind"] = "nx_superblock";
            entry_object["xid"] = static_cast<long long>(candidate->header.xid);
            if (candidate->header.xid > selected.header.xid) {
                selected = *candidate;
            }
            scan_log.push_back(std::move(entry));
            continue;
        }

        if (std::optional<CheckpointMapSummary> const checkpoint_map = try_parse_checkpoint_map(block.bytes, parse_error);
            checkpoint_map.has_value()) {
            CheckpointMapSummary map = *checkpoint_map;
            map.physical_block = physical_block;
            entry_object["status"] = "ok";
            entry_object["kind"] = "checkpoint_map";
            entry_object["xid"] = static_cast<long long>(map.header.xid);
            entry_object["entry_count"] = static_cast<long long>(map.entry_count);
            checkpoint_maps_by_xid[map.header.xid] = std::move(map);
            scan_log.push_back(std::move(entry));
            continue;
        }

        entry_object["status"] = "ignored";
        entry_object["reason"] = parse_error;
        scan_log.push_back(std::move(entry));
    }

    auto checkpoint_it = checkpoint_maps_by_xid.find(selected.header.xid);
    if (checkpoint_it != checkpoint_maps_by_xid.end()) {
        selected_checkpoint_map = checkpoint_it->second;
    }
    return selected;
}


}  // namespace apfs_poc::ondisk_internal
