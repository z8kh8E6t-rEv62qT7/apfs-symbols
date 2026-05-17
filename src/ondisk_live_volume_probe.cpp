#include "ondisk_internal.h"

namespace apfs_poc {
namespace { using namespace ondisk_internal; }

auto probe_apfs_object_block(std::vector<std::uint8_t> const &bytes) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();

    std::optional<ObjectHeader> const header = parse_object_header(bytes);
    if (!header.has_value()) {
        root["status"] = "error";
        root["error"] = "block is too small for an APFS object header";
        root["verification"] = JsonValue::object();
        root["verification"].as_object()["checksum_valid"] = false;
        return result;
    }

    bool const checksum_valid = validate_object_checksum(bytes, *header);
    root["object_header"] = object_header_to_json(*header);

    JsonValue verification = JsonValue::object();
    auto &verification_object = verification.as_object();
    verification_object["checksum_valid"] = checksum_valid;
    verification_object["type_is_btree"] =
        (header->type & kApfsObjectTypeMask) == kObjectTypeBtree ||
        (header->type & kApfsObjectTypeMask) == kObjectTypeBtreeNode;
    root["verification"] = verification;

    if (!checksum_valid) {
        root["status"] = "error";
        root["error"] = "object checksum mismatch";
        return result;
    }

    if (!verification_object["type_is_btree"].bool_or(false)) {
        root["status"] = "ok";
        return result;
    }

    std::string parse_error;
    std::optional<BtreeNode> const node = parse_btree_node(bytes, BtreeParseOptions {}, parse_error);
    if (!node.has_value()) {
        root["status"] = "error";
        root["error"] = parse_error;
        return result;
    }

    JsonValue summary = JsonValue::object();
    auto &summary_object = summary.as_object();
    summary_object["flags"] = static_cast<long long>(node->flags);
    summary_object["level"] = static_cast<long long>(node->level);
    summary_object["key_count"] = static_cast<long long>(node->key_count);
    summary_object["has_footer"] = node->has_footer;
    summary_object["footer_flags"] = static_cast<long long>(node->footer_flags);
    summary_object["node_size"] = static_cast<long long>(node->node_size);
    summary_object["fixed_key_size"] = static_cast<long long>(node->fixed_key_size);
    summary_object["fixed_value_size"] = static_cast<long long>(node->fixed_value_size);
    summary_object["max_key_size"] = static_cast<long long>(node->max_key_size);
    summary_object["max_value_size"] = static_cast<long long>(node->max_value_size);
    summary_object["total_keys"] = static_cast<long long>(node->total_keys);
    summary_object["total_nodes"] = static_cast<long long>(node->total_nodes);
    summary_object["is_root"] = (node->flags & kBtreeNodeRoot) != 0;
    summary_object["is_leaf"] = (node->flags & kBtreeNodeLeaf) != 0;
    summary_object["is_fixed_kv"] = (node->flags & kBtreeNodeFixedKv) != 0;
    root["btree_node_summary"] = summary;

    root["status"] = "ok";
    return result;
}

auto verify_apfs_btree_root_block(std::vector<std::uint8_t> const &bytes,
                                  std::uint64_t expected_oid,
                                  std::uint32_t expected_subtype) -> JsonValue {
    JsonValue result = probe_apfs_object_block(bytes);
    auto &root = result.as_object();
    root["expected_oid"] = static_cast<long long>(expected_oid);
    root["expected_subtype_raw"] = static_cast<long long>(expected_subtype);
    root["expected_subtype_name"] = object_type_name(expected_subtype);

    if (root.find("verification") == root.end()) {
        root["verification"] = JsonValue::object();
    }
    auto &verification_object = root["verification"].as_object();
    auto const header_it = root.find("object_header");
    if (header_it != root.end()) {
        auto const &object_header = header_it->second.as_object();
        verification_object["oid_matches"] = object_header.at("oid").int_or() == static_cast<long long>(expected_oid);
        verification_object["subtype_matches"] =
            object_header.at("subtype_base").int_or() == static_cast<long long>(expected_subtype);
    } else {
        verification_object["oid_matches"] = false;
        verification_object["subtype_matches"] = false;
    }

    if (root["status"].string_or("error") != "ok") {
        return result;
    }

    bool const object_matches =
        verification_object["oid_matches"].bool_or(false) &&
        verification_object["type_is_btree"].bool_or(false) &&
        verification_object["subtype_matches"].bool_or(false);
    root["status"] = object_matches ? "ok" : "error";
    if (!object_matches) {
        root["error"] = "object header does not match expected root tree identity";
    }
    return result;
}

auto locate_apfs_root_tree_for_live_volume(std::string const &device_name) -> ApfsRootTreeLocation {
    ApfsRootTreeLocation location;
    location.input_device = device_name;
    auto &diagnostics = location.diagnostics.as_object();

    ResolvedPath const resolved = resolve_path(device_name);
    diagnostics["resolved_path"] = describe_resolved_path(resolved);
    if (!resolved.exists) {
        location.status = "error";
        location.error = resolved.error;
        return location;
    }

    std::vector<MountedApfsVolume> const mounted_apfs_volumes = list_mounted_apfs_volumes();
    std::optional<MountedApfsVolume> const mounted_volume =
        mounted_volume_for_input(mounted_apfs_volumes, device_name, resolved);
    std::optional<ResolvedPath> const raw_volume_resolved =
        raw_volume_device_for_reverse_resolve(device_name, resolved);
    diagnostics["mounted_volume_uuid_fallback"] =
        mounted_volume_fallback_diagnostics(mounted_apfs_volumes,
                                            mounted_volume,
                                            raw_volume_resolved,
                                            device_name,
                                            resolved);
    if (!raw_volume_resolved.has_value()) {
        location.status = "blocked";
        location.blocked_reason = "not_live_raw_apfs_volume_device";
        location.error = "encrypted-root-tree bridge only supports live APFS volume devices";
        return location;
    }
    if (!mounted_volume.has_value()) {
        location.status = "blocked";
        location.blocked_reason = "no_matching_mounted_apfs_volume";
        location.error = "no mounted APFS volume matched the requested input";
        return location;
    }
    location.mounted_device = mounted_volume->device_name;
    location.mount_path = mounted_volume->mount_on;
    if (!mounted_volume->uuid_resolved) {
        location.status = "blocked";
        location.blocked_reason = "mounted_volume_uuid_unresolved";
        location.error = "mounted APFS volume UUID could not be resolved";
        return location;
    }
    location.volume_uuid = mounted_volume->uuid;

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
    JsonValue reverse = JsonValue::object();
    auto &reverse_object = reverse.as_object();
    reverse_object["target_volume_uuid"] = mounted_volume->uuid;
    reverse_object["scan"] = std::move(reverse_scan);
    if (!match.has_value()) {
        reverse_object["status"] = "blocked";
        reverse_object["reason"] = blocked_reason.empty() ? "no_container_match_for_volume_uuid" : blocked_reason;
        diagnostics["volume_container_reverse_resolve"] = reverse;
        location.status = "blocked";
        location.blocked_reason = reverse_object["reason"].string_or();
        location.error = reverse_error;
        return location;
    }

    ContainerParseContext &context = match->context;
    location.container_path = context.resolved.path;
    location.container_device = context.resolved.input;
    location.container_uuid = context.selected_superblock.uuid;
    location.selected_volume_oid = match->volume_oid;
    location.block_size = context.selected_superblock.block_size;
    reverse_object["status"] = "ok";
    reverse_object["container_path"] = context.resolved.path;
    reverse_object["selected_volume_oid"] = static_cast<long long>(match->volume_oid);
    diagnostics["volume_container_reverse_resolve"] = reverse;

    OmapLookupResult volume_lookup;
    VolumeSuperblock volume_superblock;
    std::string volume_error;
    if (!read_volume_superblock_from_container(context,
                                               match->volume_oid,
                                               volume_lookup,
                                               volume_superblock,
                                               volume_error)) {
        location.status = volume_lookup.found ? "error" : "blocked";
        location.blocked_reason = volume_lookup.found ? "" : "volume_superblock_unresolved";
        location.error = volume_error;
        diagnostics["volume_superblock_lookup"] = lookup_result_to_json(volume_lookup);
        return location;
    }

    location.volume_name = volume_superblock.volume_name;
    location.volume_xid = volume_superblock.header.xid;
    location.root_tree_oid = volume_superblock.root_tree_oid;
    diagnostics["volume_superblock_lookup"] = lookup_result_to_json(volume_lookup);
    diagnostics["volume_superblock"] = volume_superblock_to_json(volume_superblock);

    BlockReadResult const volume_omap_block =
        read_block(context.handle, context.selected_superblock.block_size, volume_superblock.omap_paddr);
    if (!volume_omap_block.ok) {
        location.status = "error";
        location.error = "failed to read volume object map: " + volume_omap_block.error;
        return location;
    }

    std::string parse_error;
    std::optional<OmapDescriptor> const volume_omap = try_parse_omap_descriptor(volume_omap_block.bytes, parse_error);
    if (!volume_omap.has_value()) {
        location.status = "error";
        location.error = "failed to parse volume object map: " + parse_error;
        return location;
    }
    diagnostics["volume_omap"] = omap_to_json(*volume_omap);

    OmapSearchState const volume_omap_state {
        .omap_root_paddr = volume_omap->btree_paddr,
        .lookup_xid = volume_superblock.header.xid,
        .cache = std::make_shared<OmapCache>(),
    };
    OmapLookupResult const root_lookup =
        lookup_omap_entry(context.handle,
                          context.selected_superblock.block_size,
                          volume_omap_state,
                          volume_superblock.root_tree_oid);
    diagnostics["root_tree_lookup"] = lookup_result_to_json(root_lookup);
    if (!root_lookup.found || root_lookup.paddr == 0) {
        location.status = "blocked";
        location.blocked_reason = "root_tree_lookup_unresolved";
        location.error = "volume object map did not resolve the root tree";
        return location;
    }

    location.root_tree_paddr = root_lookup.paddr;
    location.root_tree_matched_xid = root_lookup.matched_xid;
    location.root_tree_object_flags = root_lookup.object_flags;
    location.root_tree_object_size = root_lookup.object_size;
    location.root_tree_encrypted = (root_lookup.object_flags & 0x00000004U) != 0;

    BlockReadResult const root_block =
        read_block(context.handle, context.selected_superblock.block_size, root_lookup.paddr);
    if (!root_block.ok) {
        location.status = "error";
        location.error = "failed to read raw root tree block: " + root_block.error;
        return location;
    }
    location.raw_root_block = root_block.bytes;
    diagnostics["raw_root_tree_verification"] =
        verify_apfs_btree_root_block(root_block.bytes, volume_superblock.root_tree_oid, kObjectTypeFsTree);

    location.status = "ok";
    return location;
}


}  // namespace apfs_poc
