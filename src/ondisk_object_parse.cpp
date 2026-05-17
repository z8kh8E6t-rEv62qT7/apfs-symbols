#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto try_parse_nx_superblock(std::vector<std::uint8_t> const &bytes,
                             std::string &error) -> std::optional<NxSuperblock> {
    std::optional<ObjectHeader> const header = parse_object_header(bytes);
    if (!header.has_value()) {
        error = "block is too small for an APFS object header";
        return std::nullopt;
    }
    if (!validate_object_checksum(bytes, *header)) {
        error = "object checksum mismatch";
        return std::nullopt;
    }
    if (bytes.size() < 1382) {
        error = "block is too small for an APFS container superblock";
        return std::nullopt;
    }
    if (std::memcmp(bytes.data() + 32, "NXSB", 4) != 0) {
        error = "missing NXSB signature";
        return std::nullopt;
    }

    NxSuperblock superblock;
    superblock.header = *header;
    superblock.block_size = read_u32(bytes.data() + 36);
    superblock.block_count = read_u64(bytes.data() + 40);
    superblock.uuid = bytes_to_uuid(bytes.data() + 72);
    superblock.next_oid = read_u64(bytes.data() + 88);
    superblock.next_xid = read_u64(bytes.data() + 96);
    superblock.xp_desc_blocks_raw = read_u32(bytes.data() + 104);
    superblock.xp_data_blocks_raw = read_u32(bytes.data() + 108);
    superblock.xp_desc_tree_backed = (superblock.xp_desc_blocks_raw & 0x80000000U) != 0;
    superblock.xp_data_tree_backed = (superblock.xp_data_blocks_raw & 0x80000000U) != 0;
    superblock.xp_desc_blocks = superblock.xp_desc_blocks_raw & 0x7fffffffU;
    superblock.xp_data_blocks = superblock.xp_data_blocks_raw & 0x7fffffffU;
    superblock.xp_desc_base = read_u64(bytes.data() + 112);
    superblock.xp_data_base = read_u64(bytes.data() + 120);
    superblock.xp_desc_next = read_u32(bytes.data() + 128);
    superblock.xp_data_next = read_u32(bytes.data() + 132);
    superblock.xp_desc_index = read_u32(bytes.data() + 136);
    superblock.xp_desc_len = read_u32(bytes.data() + 140);
    superblock.xp_data_index = read_u32(bytes.data() + 144);
    superblock.xp_data_len = read_u32(bytes.data() + 148);
    superblock.spaceman_oid = read_u64(bytes.data() + 152);
    superblock.omap_paddr = read_u64(bytes.data() + 160);
    superblock.reaper_oid = read_u64(bytes.data() + 168);
    superblock.max_volumes = read_u32(bytes.data() + 180);

    std::size_t const limit = std::min<std::size_t>(superblock.max_volumes, kVolumeArrayCount);
    for (std::size_t index = 0; index < limit; ++index) {
        std::uint64_t const volume_oid = read_u64(bytes.data() + kVolumeArrayOffset + (index * 8));
        if (volume_oid != 0) {
            superblock.volume_oids.push_back(volume_oid);
        }
    }
    return superblock;
}

auto parse_checkpoint_map_entry(std::uint8_t const *data) -> CheckpointMapEntry {
    CheckpointMapEntry entry;
    entry.object_type = read_u32(data + 0);
    entry.object_subtype = read_u32(data + 4);
    entry.size = read_u32(data + 8);
    entry.fs_oid = read_u64(data + 16);
    entry.oid = read_u64(data + 24);
    entry.paddr = read_u64(data + 32);
    return entry;
}

auto try_parse_checkpoint_map(std::vector<std::uint8_t> const &bytes,
                              std::string &error) -> std::optional<CheckpointMapSummary> {
    std::optional<ObjectHeader> const header = parse_object_header(bytes);
    if (!header.has_value()) {
        error = "block is too small for a checkpoint map";
        return std::nullopt;
    }
    if (!validate_object_checksum(bytes, *header)) {
        error = "checkpoint map checksum mismatch";
        return std::nullopt;
    }
    if ((header->type & kApfsObjectTypeMask) != kObjectTypeCheckpointMap) {
        error = "object is not a checkpoint map";
        return std::nullopt;
    }
    if (bytes.size() < kCheckpointMapHeaderSize) {
        error = "block is too small for a checkpoint map header";
        return std::nullopt;
    }

    CheckpointMapSummary map;
    map.header = *header;
    map.flags = read_u32(bytes.data() + 32);
    map.entry_count = read_u32(bytes.data() + 36);
    std::size_t const max_entries = std::min<std::size_t>(map.entry_count, (bytes.size() - kCheckpointMapHeaderSize) / kCheckpointMapEntrySize);
    for (std::size_t index = 0; index < max_entries; ++index) {
        map.entries.push_back(parse_checkpoint_map_entry(bytes.data() + kCheckpointMapHeaderSize + (index * kCheckpointMapEntrySize)));
    }
    return map;
}

auto try_parse_omap_descriptor(std::vector<std::uint8_t> const &bytes,
                               std::string &error) -> std::optional<OmapDescriptor> {
    std::optional<ObjectHeader> const header = parse_object_header(bytes);
    if (!header.has_value()) {
        error = "block is too small for an object map";
        return std::nullopt;
    }
    if (!validate_object_checksum(bytes, *header)) {
        error = "object map checksum mismatch";
        return std::nullopt;
    }
    if ((header->type & kApfsObjectTypeMask) != kObjectTypeOmap) {
        error = "object is not an object map";
        return std::nullopt;
    }
    if (bytes.size() < kOmapHeaderSize) {
        error = "block is too small for an object map header";
        return std::nullopt;
    }

    OmapDescriptor descriptor;
    descriptor.header = *header;
    descriptor.flags = read_u32(bytes.data() + 32);
    descriptor.snapshot_count = read_u32(bytes.data() + 36);
    descriptor.btree_type = read_u32(bytes.data() + 40);
    descriptor.snapshot_btree_type = read_u32(bytes.data() + 44);
    descriptor.btree_paddr = read_u64(bytes.data() + 48);
    descriptor.snapshots_btree_paddr = read_u64(bytes.data() + 56);
    descriptor.most_recent_snapshot_oid = read_u64(bytes.data() + 64);
    return descriptor;
}

auto try_parse_volume_superblock(std::vector<std::uint8_t> const &bytes,
                                 std::string &error) -> std::optional<VolumeSuperblock> {
    std::optional<ObjectHeader> const header = parse_object_header(bytes);
    if (!header.has_value()) {
        error = "block is too small for a volume superblock";
        return std::nullopt;
    }
    if (!validate_object_checksum(bytes, *header)) {
        error = "volume superblock checksum mismatch";
        return std::nullopt;
    }
    if (bytes.size() < 940) {
        error = "block is too small for a volume superblock";
        return std::nullopt;
    }
    if (std::memcmp(bytes.data() + 32, "APSB", 4) != 0) {
        error = "missing APSB signature";
        return std::nullopt;
    }

    VolumeSuperblock superblock;
    superblock.header = *header;
    superblock.compatible_features = read_u64(bytes.data() + 40);
    superblock.readonly_features = read_u64(bytes.data() + 48);
    superblock.incompatible_features = read_u64(bytes.data() + 56);
    superblock.reserved_blocks = read_u64(bytes.data() + 72);
    superblock.quota_blocks = read_u64(bytes.data() + 80);
    std::copy(bytes.begin() + 96, bytes.begin() + 116, superblock.meta_crypto_raw.begin());
    superblock.meta_crypto_major_version = read_u16(bytes.data() + 96);
    superblock.meta_crypto_minor_version = read_u16(bytes.data() + 98);
    superblock.meta_crypto_flags = read_u32(bytes.data() + 100);
    superblock.meta_crypto_persistent_class = read_u32(bytes.data() + 104);
    superblock.meta_crypto_key_os_version = read_u32(bytes.data() + 108);
    superblock.meta_crypto_key_revision = read_u16(bytes.data() + 112);
    superblock.meta_crypto_unused = read_u16(bytes.data() + 114);
    superblock.root_tree_type = read_u32(bytes.data() + 116);
    superblock.extentref_tree_type = read_u32(bytes.data() + 120);
    superblock.snap_meta_tree_type = read_u32(bytes.data() + 124);
    // libfsapfs's structure layout and the asciidoc offsets disagree by 4 bytes
    // for these fields. Empirically, the structure layout yields sane values on
    // live volumes, while the documentation offsets shift the next field into
    // the high 32 bits and produce impossible object identifiers.
    superblock.omap_paddr = read_u64(bytes.data() + 128);
    superblock.root_tree_oid = read_u64(bytes.data() + 136);
    superblock.extentref_tree_oid = read_u64(bytes.data() + 144);
    superblock.snap_meta_tree_oid = read_u64(bytes.data() + 152);
    superblock.next_fs_oid = read_u64(bytes.data() + 176);
    superblock.uuid = bytes_to_uuid(bytes.data() + 240);
    superblock.modification_time_ns = read_u64(bytes.data() + 256);
    superblock.volume_flags = read_u64(bytes.data() + 264);
    if (bytes.size() >= kVolumeNameOffset + kVolumeNameSize) {
        superblock.volume_name = trim_utf8_name(bytes.data() + kVolumeNameOffset, kVolumeNameSize);
    }
    return superblock;
}

auto parse_btree_node(std::vector<std::uint8_t> const &bytes,
                      BtreeParseOptions const &options,
                      std::string &error) -> std::optional<BtreeNode> {
    std::size_t object_header_size = 0;
    ObjectHeader header {};

    if (options.has_object_header) {
        std::optional<ObjectHeader> const parsed_header = parse_object_header(bytes);
        if (!parsed_header.has_value()) {
            error = "block is too small for a B-tree node";
            return std::nullopt;
        }
        if (!validate_object_checksum(bytes, *parsed_header)) {
            error = "B-tree node checksum mismatch";
            return std::nullopt;
        }
        std::uint32_t const base_type = parsed_header->type & kApfsObjectTypeMask;
        if (base_type != kObjectTypeBtree && base_type != kObjectTypeBtreeNode) {
            error = "object is not a B-tree root or node";
            return std::nullopt;
        }
        header = *parsed_header;
        object_header_size = kObjectHeaderSize;
    } else {
        header.oid = options.assumed_oid;
        header.xid = options.assumed_xid;
        header.subtype = options.assumed_subtype;
    }

    if (bytes.size() < (object_header_size + kBtreeNodeHeaderSize)) {
        error = "block is too small for a B-tree node header";
        return std::nullopt;
    }

    BtreeNode node;
    node.header = header;
    node.flags = read_u16(bytes.data() + object_header_size + 0);
    node.level = read_u16(bytes.data() + object_header_size + 2);
    node.key_count = read_u32(bytes.data() + object_header_size + 4);

    if (!options.has_object_header) {
        node.header.type = ((node.flags & kBtreeNodeRoot) != 0) ? kObjectTypeBtree : kObjectTypeBtreeNode;
    }

    std::uint16_t const entries_data_offset = read_u16(bytes.data() + object_header_size + 8);
    std::uint16_t const entries_data_size = read_u16(bytes.data() + object_header_size + 10);
    std::size_t const remaining_data_size = bytes.size() - object_header_size - kBtreeNodeHeaderSize;
    if (entries_data_offset >= remaining_data_size || entries_data_size > (remaining_data_size - entries_data_offset)) {
        error = "B-tree entries region is out of bounds";
        return std::nullopt;
    }

    std::size_t footer_offset = bytes.size();
    if ((node.flags & kBtreeNodeRoot) != 0) {
        if (bytes.size() < kBtreeFooterSize) {
            error = "root B-tree block is too small for a footer";
            return std::nullopt;
        }
        node.has_footer = true;
        footer_offset -= kBtreeFooterSize;
        node.footer_flags = read_u32(bytes.data() + footer_offset + 0);
        node.node_size = read_u32(bytes.data() + footer_offset + 4);
        node.fixed_key_size = read_u32(bytes.data() + footer_offset + 8);
        node.fixed_value_size = read_u32(bytes.data() + footer_offset + 12);
        node.max_key_size = read_u32(bytes.data() + footer_offset + 16);
        node.max_value_size = read_u32(bytes.data() + footer_offset + 20);
        node.total_keys = read_u64(bytes.data() + footer_offset + 24);
        node.total_nodes = read_u64(bytes.data() + footer_offset + 32);
    }

    std::size_t const entry_stride = ((node.flags & kBtreeNodeFixedKv) != 0) ? 4U : 8U;
    if (node.key_count > 0 && (entries_data_size / entry_stride) < node.key_count) {
        error = "B-tree key count exceeds entry table capacity";
        return std::nullopt;
    }

    std::size_t const entry_table_start = object_header_size + kBtreeNodeHeaderSize + entries_data_offset;
    std::size_t const entry_data_base = object_header_size + kBtreeNodeHeaderSize + entries_data_offset + entries_data_size;
    for (std::uint32_t index = 0; index < node.key_count; ++index) {
        std::size_t const entry_offset = entry_table_start + (index * entry_stride);
        if (entry_offset + entry_stride > bytes.size()) {
            error = "B-tree entry metadata is out of bounds";
            return std::nullopt;
        }

        std::uint16_t key_offset = read_u16(bytes.data() + entry_offset + 0);
        std::uint16_t key_size = 0;
        std::uint16_t value_offset = 0;
        std::uint16_t value_size = 0;

        if ((node.flags & kBtreeNodeFixedKv) != 0) {
            value_offset = read_u16(bytes.data() + entry_offset + 2);
            switch (node.header.subtype & kApfsObjectTypeMask) {
                case kObjectTypeOmap:
                    key_size = 16;
                    value_size = ((node.flags & kBtreeNodeLeaf) != 0) ? 16 : 8;
                    break;
                default:
                    error = "fixed-size B-tree subtype is not implemented in the prototype";
                    return std::nullopt;
            }
        } else {
            key_size = read_u16(bytes.data() + entry_offset + 2);
            value_offset = read_u16(bytes.data() + entry_offset + 4);
            value_size = read_u16(bytes.data() + entry_offset + 6);
        }

        std::size_t const key_data_offset = entry_data_base + key_offset;
        std::size_t const value_data_offset = footer_offset - value_offset;
        if (key_data_offset > bytes.size() || key_size > (bytes.size() - key_data_offset)) {
            error = "B-tree key data is out of bounds";
            return std::nullopt;
        }
        if (value_data_offset > bytes.size() || value_size > (bytes.size() - value_data_offset)) {
            error = "B-tree value data is out of bounds";
            return std::nullopt;
        }

        BtreeEntry entry;
        entry.key.assign(bytes.begin() + static_cast<std::ptrdiff_t>(key_data_offset),
                         bytes.begin() + static_cast<std::ptrdiff_t>(key_data_offset + key_size));
        entry.value.assign(bytes.begin() + static_cast<std::ptrdiff_t>(value_data_offset),
                           bytes.begin() + static_cast<std::ptrdiff_t>(value_data_offset + value_size));
        node.entries.push_back(std::move(entry));
    }
    return node;
}

auto resolve_path(std::string const &input) -> ResolvedPath {
    ResolvedPath resolved;
    resolved.input = input;

    std::vector<std::pair<std::string, bool>> candidates;
    if (input.rfind("/dev/", 0) == 0 || (!input.empty() && input.front() == '/')) {
        candidates.emplace_back(input, input.find("/dev/rdisk") == 0);
    } else {
        candidates.emplace_back("/dev/r" + input, true);
        candidates.emplace_back("/dev/" + input, false);
    }

    struct stat path_stat {};
    for (auto const &[candidate, raw_candidate] : candidates) {
        if (::stat(candidate.c_str(), &path_stat) != 0) {
            continue;
        }
        resolved.path = candidate;
        resolved.exists = true;
        resolved.raw_candidate = raw_candidate;
        resolved.is_block_device = S_ISBLK(path_stat.st_mode);
        resolved.is_character_device = S_ISCHR(path_stat.st_mode);
        resolved.readable = (access(candidate.c_str(), R_OK) == 0);
        return resolved;
    }

    resolved.error = "could not resolve device or image path";
    return resolved;
}

auto open_readonly(std::string const &path) -> std::pair<ReadHandle, std::string> {
    int const fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        return {ReadHandle(), std::strerror(errno)};
    }
    return {ReadHandle(fd), ""};
}

auto block_read(ReadHandle const &handle, std::uint64_t offset, std::size_t size) -> BlockReadResult {
    BlockReadResult result;
    if (!handle.valid()) {
        result.error = "file descriptor is not open";
        return result;
    }

    result.bytes.resize(size);
    std::size_t total_read = 0;
    while (total_read < size) {
        ssize_t const bytes_read =
            pread(handle.fd, result.bytes.data() + total_read, size - total_read, static_cast<off_t>(offset + total_read));
        if (bytes_read < 0) {
            result.error = std::strerror(errno);
            result.bytes.clear();
            return result;
        }
        if (bytes_read == 0) {
            result.error = "unexpected EOF";
            result.bytes.resize(total_read);
            return result;
        }
        total_read += static_cast<std::size_t>(bytes_read);
    }
    result.ok = true;
    return result;
}

auto read_block(ReadHandle const &handle, std::uint64_t block_size, std::uint64_t block_number) -> BlockReadResult {
    if (block_size == 0) {
        return BlockReadResult {.ok = false, .bytes = {}, .error = "block size is zero"};
    }
    if (block_number > (std::numeric_limits<std::uint64_t>::max() / block_size)) {
        return BlockReadResult {.ok = false, .bytes = {}, .error = "block offset overflow"};
    }
    return block_read(handle, block_number * block_size, static_cast<std::size_t>(block_size));
}

auto describe_resolved_path(ResolvedPath const &resolved) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["input"] = resolved.input;
    object["path"] = resolved.path;
    object["exists"] = resolved.exists;
    object["readable"] = resolved.readable;
    object["raw_candidate"] = resolved.raw_candidate;
    object["is_block_device"] = resolved.is_block_device;
    object["is_character_device"] = resolved.is_character_device;
    if (!resolved.error.empty()) {
        object["error"] = resolved.error;
    }
    return json;
}

auto nx_superblock_to_json(NxSuperblock const &superblock) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["header"] = object_header_to_json(superblock.header);
    object["block_size"] = static_cast<long long>(superblock.block_size);
    object["block_count"] = static_cast<long long>(superblock.block_count);
    object["uuid"] = superblock.uuid;
    object["next_oid"] = static_cast<long long>(superblock.next_oid);
    object["next_xid"] = static_cast<long long>(superblock.next_xid);
    object["xp_desc_blocks_raw"] = static_cast<long long>(superblock.xp_desc_blocks_raw);
    object["xp_data_blocks_raw"] = static_cast<long long>(superblock.xp_data_blocks_raw);
    object["xp_desc_blocks"] = static_cast<long long>(superblock.xp_desc_blocks);
    object["xp_data_blocks"] = static_cast<long long>(superblock.xp_data_blocks);
    object["xp_desc_tree_backed"] = superblock.xp_desc_tree_backed;
    object["xp_data_tree_backed"] = superblock.xp_data_tree_backed;
    object["xp_desc_base"] = static_cast<long long>(superblock.xp_desc_base);
    object["xp_data_base"] = static_cast<long long>(superblock.xp_data_base);
    object["xp_desc_next"] = static_cast<long long>(superblock.xp_desc_next);
    object["xp_data_next"] = static_cast<long long>(superblock.xp_data_next);
    object["xp_desc_index"] = static_cast<long long>(superblock.xp_desc_index);
    object["xp_desc_len"] = static_cast<long long>(superblock.xp_desc_len);
    object["xp_data_index"] = static_cast<long long>(superblock.xp_data_index);
    object["xp_data_len"] = static_cast<long long>(superblock.xp_data_len);
    object["spaceman_oid"] = static_cast<long long>(superblock.spaceman_oid);
    object["omap_paddr"] = static_cast<long long>(superblock.omap_paddr);
    object["reaper_oid"] = static_cast<long long>(superblock.reaper_oid);
    object["max_volumes"] = static_cast<long long>(superblock.max_volumes);
    JsonValue volume_oids = JsonValue::array();
    for (std::uint64_t oid : superblock.volume_oids) {
        volume_oids.as_array().emplace_back(static_cast<long long>(oid));
    }
    object["volume_oids"] = std::move(volume_oids);
    return json;
}

auto checkpoint_map_to_json(CheckpointMapSummary const &map) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["header"] = object_header_to_json(map.header);
    object["physical_block"] = static_cast<long long>(map.physical_block);
    object["flags"] = static_cast<long long>(map.flags);
    object["entry_count"] = static_cast<long long>(map.entry_count);
    JsonValue entries = JsonValue::array();
    for (CheckpointMapEntry const &entry : map.entries) {
        JsonValue item = JsonValue::object();
        auto &item_object = item.as_object();
        item_object["object_type_raw"] = static_cast<long long>(entry.object_type);
        item_object["object_type_name"] = object_type_name(entry.object_type);
        item_object["object_subtype_raw"] = static_cast<long long>(entry.object_subtype);
        item_object["object_subtype_name"] = object_type_name(entry.object_subtype);
        item_object["size"] = static_cast<long long>(entry.size);
        item_object["fs_oid"] = static_cast<long long>(entry.fs_oid);
        item_object["oid"] = static_cast<long long>(entry.oid);
        item_object["paddr"] = static_cast<long long>(entry.paddr);
        entries.as_array().push_back(std::move(item));
    }
    object["entries"] = std::move(entries);
    return json;
}

auto omap_to_json(OmapDescriptor const &omap) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["header"] = object_header_to_json(omap.header);
    object["flags"] = static_cast<long long>(omap.flags);
    object["snapshot_count"] = static_cast<long long>(omap.snapshot_count);
    object["btree_type_raw"] = static_cast<long long>(omap.btree_type);
    object["btree_type_name"] = object_type_name(omap.btree_type);
    object["snapshot_btree_type_raw"] = static_cast<long long>(omap.snapshot_btree_type);
    object["snapshot_btree_type_name"] = object_type_name(omap.snapshot_btree_type);
    object["btree_paddr"] = static_cast<long long>(omap.btree_paddr);
    object["snapshots_btree_paddr"] = static_cast<long long>(omap.snapshots_btree_paddr);
    object["most_recent_snapshot_oid"] = static_cast<long long>(omap.most_recent_snapshot_oid);
    return json;
}

auto volume_superblock_to_json(VolumeSuperblock const &superblock) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["header"] = object_header_to_json(superblock.header);
    object["uuid"] = superblock.uuid;
    object["volume_name"] = superblock.volume_name;
    object["compatible_features"] = static_cast<long long>(superblock.compatible_features);
    object["readonly_features"] = static_cast<long long>(superblock.readonly_features);
    object["incompatible_features"] = static_cast<long long>(superblock.incompatible_features);
    object["reserved_blocks"] = static_cast<long long>(superblock.reserved_blocks);
    object["quota_blocks"] = static_cast<long long>(superblock.quota_blocks);
    object["meta_crypto"] = JsonValue::object();
    object["meta_crypto"].as_object()["raw_hex"] =
        bytes_to_hex(superblock.meta_crypto_raw.data(), superblock.meta_crypto_raw.size());
    object["meta_crypto"].as_object()["major_version"] = static_cast<long long>(superblock.meta_crypto_major_version);
    object["meta_crypto"].as_object()["minor_version"] = static_cast<long long>(superblock.meta_crypto_minor_version);
    object["meta_crypto"].as_object()["flags"] = static_cast<long long>(superblock.meta_crypto_flags);
    object["meta_crypto"].as_object()["persistent_class"] = static_cast<long long>(superblock.meta_crypto_persistent_class);
    object["meta_crypto"].as_object()["key_os_version"] = static_cast<long long>(superblock.meta_crypto_key_os_version);
    object["meta_crypto"].as_object()["key_revision"] = static_cast<long long>(superblock.meta_crypto_key_revision);
    object["meta_crypto"].as_object()["unused"] = static_cast<long long>(superblock.meta_crypto_unused);
    object["root_tree_type_raw"] = static_cast<long long>(superblock.root_tree_type);
    object["root_tree_type_name"] = object_type_name(superblock.root_tree_type);
    object["extentref_tree_type_raw"] = static_cast<long long>(superblock.extentref_tree_type);
    object["extentref_tree_type_name"] = object_type_name(superblock.extentref_tree_type);
    object["snap_meta_tree_type_raw"] = static_cast<long long>(superblock.snap_meta_tree_type);
    object["snap_meta_tree_type_name"] = object_type_name(superblock.snap_meta_tree_type);
    object["omap_paddr"] = static_cast<long long>(superblock.omap_paddr);
    object["root_tree_oid"] = static_cast<long long>(superblock.root_tree_oid);
    object["extentref_tree_oid"] = static_cast<long long>(superblock.extentref_tree_oid);
    object["snap_meta_tree_oid"] = static_cast<long long>(superblock.snap_meta_tree_oid);
    object["next_fs_oid"] = static_cast<long long>(superblock.next_fs_oid);
    object["modification_time_ns"] = static_cast<long long>(superblock.modification_time_ns);
    object["volume_flags"] = static_cast<long long>(superblock.volume_flags);
    return json;
}

auto tree_summary_to_json(TreeSummary const &summary) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["status"] = summary.status;
    object["name"] = summary.name;
    object["child_mode"] = summary.child_mode;
    object["root_identifier"] = static_cast<long long>(summary.root_identifier);
    object["root_physical_block"] = static_cast<long long>(summary.root_physical_block);
    object["traversal_xid"] = static_cast<long long>(summary.traversal_xid);
    object["expected_subtype_raw"] = static_cast<long long>(summary.expected_subtype);
    object["expected_subtype_name"] = object_type_name(summary.expected_subtype);
    object["declared_node_size"] = static_cast<long long>(summary.declared_node_size);
    object["footer_total_nodes"] = static_cast<long long>(summary.footer_total_nodes);
    object["footer_total_keys"] = static_cast<long long>(summary.footer_total_keys);
    object["visited_nodes"] = static_cast<long long>(summary.visited_nodes);
    object["visited_branch_nodes"] = static_cast<long long>(summary.visited_branch_nodes);
    object["visited_leaf_nodes"] = static_cast<long long>(summary.visited_leaf_nodes);
    object["visited_entries"] = static_cast<long long>(summary.visited_entries);
    object["max_level"] = static_cast<long long>(summary.max_level);
    object["duplicate_node_references"] = static_cast<long long>(summary.duplicate_node_references);
    object["unresolved_child_references"] = static_cast<long long>(summary.unresolved_child_references);
    object["parse_failures"] = static_cast<long long>(summary.parse_failures);
    object["traversal_node_cap_hit"] = summary.traversal_node_cap_hit;
    object["traversal_node_limit_enabled"] = summary.traversal_node_limit_enabled;
    object["traversal_node_limit"] = summary.traversal_node_limit_enabled
                                         ? JsonValue(static_cast<long long>(summary.traversal_node_limit))
                                         : JsonValue();
    if (!summary.error.empty()) {
        object["error"] = summary.error;
    }
    return json;
}

auto inode_to_json(DecodedInode const &inode) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["inode_id"] = static_cast<long long>(inode.inode_id);
    object["parent_inode_id"] = static_cast<long long>(inode.parent_inode_id);
    object["private_id"] = static_cast<long long>(inode.private_id);
    object["mode"] = static_cast<long long>(inode.mode);
    object["uid"] = static_cast<long long>(inode.uid);
    object["gid"] = static_cast<long long>(inode.gid);
    object["nlink"] = static_cast<long long>(inode.nlink);
    object["bsd_flags"] = static_cast<long long>(inode.bsd_flags);
    object["logical_size"] = static_cast<long long>(inode.logical_size);
    if (inode.allocated_size_present) {
        object["allocated_size"] = static_cast<long long>(inode.allocated_size);
    } else {
        object["allocated_size"] = JsonValue();
    }
    object["atime_ns"] = static_cast<long long>(inode.atime_ns);
    object["mtime_ns"] = static_cast<long long>(inode.mtime_ns);
    object["ctime_ns"] = static_cast<long long>(inode.ctime_ns);
    object["birthtime_ns"] = static_cast<long long>(inode.birthtime_ns);
    object["kind"] = inode.kind;
    object["raw_xfields_present"] = inode.raw_xfields_present;
    return json;
}

auto directory_record_to_json(DecodedDirectoryRecord const &record) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["parent_inode_id"] = static_cast<long long>(record.parent_inode_id);
    object["target_inode_id"] = static_cast<long long>(record.target_inode_id);
    object["name"] = record.name;
    object["name_hex"] = record.name_hex;
    if (record.name_hash_present) {
        object["name_hash"] = static_cast<long long>(record.name_hash);
    } else {
        object["name_hash"] = JsonValue();
    }
    object["kind_hint"] = record.kind_hint;
    object["file_type_raw"] = static_cast<long long>(record.file_type_raw);
    object["date_added_ns"] = static_cast<long long>(record.date_added_ns);
    return json;
}

auto flat_path_item_to_json(FlatPathItem const &item,
                            std::string const &volume_uuid,
                            std::string const &volume_name) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = item.path;
    object["name"] = item.name;
    object["name_hex"] = item.name_hex;
    object["kind"] = item.kind;
    object["inode_id"] = static_cast<long long>(item.inode_id);
    object["parent_inode_id"] = static_cast<long long>(item.parent_inode_id);
    object["parent_path"] = item.parent_path.has_value() ? JsonValue(*item.parent_path) : JsonValue();
    object["volume_uuid"] = volume_uuid;
    object["volume_name"] = volume_name;
    object["directory_entry"] =
        item.directory_record == nullptr ? JsonValue() : directory_record_to_json(*item.directory_record);
    object["inode"] = item.inode == nullptr ? JsonValue() : inode_to_json(*item.inode);

    JsonValue reconstruction = JsonValue::object();
    auto &reconstruction_object = reconstruction.as_object();
    reconstruction_object["root_selected"] = item.root_selected;
    reconstruction_object["resolved_inode"] = item.resolved_inode;
    reconstruction_object["orphan"] = item.orphan;
    reconstruction_object["cycle_detected"] = item.cycle_detected;
    reconstruction_object["hardlink_like"] = item.hardlink_like;
    object["reconstruction"] = std::move(reconstruction);
    return json;
}

auto flat_path_list_to_json(FlatPathList const &list) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["status"] = list.status;
    object["selected_volume_uuid"] = list.selected_volume_uuid;
    object["selected_volume_name"] = list.selected_volume_name;
    object["mode"] = "volume_via_container";
    object["item_count"] = static_cast<long long>(list.items.size());
    object["decoded_inode_count"] = static_cast<long long>(list.decoded_inode_count);
    object["decoded_drec_count"] = static_cast<long long>(list.decoded_drec_count);
    object["skipped_record_count"] = static_cast<long long>(list.skipped_record_count);
    object["partial"] = list.partial;
    object["partial_reason"] = list.partial ? JsonValue(list.partial_reason) : JsonValue();
    object["traversal_node_cap_hit"] = list.traversal_node_cap_hit;
    object["traversal_node_limit_enabled"] = list.traversal_node_limit_enabled;
    object["traversal_node_limit"] = list.traversal_node_limit_enabled
                                         ? JsonValue(static_cast<long long>(list.traversal_node_limit))
                                         : JsonValue();
    object["visited_nodes"] = static_cast<long long>(list.visited_nodes);
    if (!list.error.empty()) {
        object["error"] = list.error;
    }

    JsonValue items = JsonValue::array();
    for (FlatPathItem const &item : list.items) {
        items.as_array().push_back(flat_path_item_to_json(item, list.selected_volume_uuid, list.selected_volume_name));
    }
    object["items"] = std::move(items);
    return json;
}

auto normalize_flat_path_list_impl(FlatPathList const &list,
                                   std::string const &source_mode) -> JsonValue {
    if (list.status != "ok") {
        JsonValue normalized = make_normalized_directory_flat_paths({}, source_mode, list.status, 0, list.error);
        normalized.as_object()["partial"] = list.partial;
        normalized.as_object()["partial_reason"] = list.partial ? JsonValue(list.partial_reason) : JsonValue();
        return normalized;
    }

    std::vector<NormalizedDirectoryStructureItem> normalized_items;
    normalized_items.reserve(list.items.size());
    for (FlatPathItem const &flat_item : list.items) {
        NormalizedDirectoryStructureItem item;
        item.path = flat_item.path;
        item.name = flat_item.name.empty() ? derive_directory_name_from_path(flat_item.path) : flat_item.name;
        item.kind = normalize_directory_structure_kind(flat_item.kind);
        if (flat_item.parent_path.has_value()) {
            item.parent_path = *flat_item.parent_path;
            item.parent_path_present = true;
        } else if (flat_item.path != "/") {
            std::optional<std::string> derived = derive_directory_parent_path(flat_item.path);
            if (derived.has_value()) {
                item.parent_path = *derived;
                item.parent_path_present = true;
            }
        }
        item.inode_id = flat_item.inode_id;
        item.inode_id_present = flat_item.resolved_inode || flat_item.inode_id != 0;
        if (flat_item.inode != nullptr) {
            item.size = flat_item.inode->logical_size;
            item.size_present = true;
        }

        normalized_items.push_back(std::move(item));
    }

    JsonValue normalized = make_normalized_directory_flat_paths(normalized_items, source_mode, list.status, 0, list.error);
    normalized.as_object()["partial"] = list.partial;
    normalized.as_object()["partial_reason"] = list.partial ? JsonValue(list.partial_reason) : JsonValue();
    return normalized;
}

auto directory_structure_from_flat_path_list_impl(FlatPathList const &list,
                                                  std::string const &source_mode,
                                                  VolumeSuperblock const &volume_superblock,
                                                  std::uint64_t selected_volume_oid,
                                                  std::uint64_t block_size,
                                                  std::uint64_t root_tree_paddr) -> JsonValue {
    JsonValue directory_structure = JsonValue::object();
    auto &root = directory_structure.as_object();
    root["source_mode"] = source_mode;
    JsonValue target_volume = JsonValue::object();
    target_volume.as_object()["volume_uuid"] = list.selected_volume_uuid;
    target_volume.as_object()["volume_name"] = list.selected_volume_name;
    target_volume.as_object()["selected_volume_oid"] = static_cast<long long>(selected_volume_oid);
    target_volume.as_object()["volume_xid"] = static_cast<long long>(volume_superblock.header.xid);
    target_volume.as_object()["block_size"] = static_cast<long long>(block_size);
    target_volume.as_object()["root_tree_oid"] = static_cast<long long>(volume_superblock.root_tree_oid);
    target_volume.as_object()["root_tree_paddr"] = static_cast<long long>(root_tree_paddr);
    root["target_volume"] = std::move(target_volume);
    root["flat_paths"] = normalize_flat_path_list_impl(list, source_mode);

    JsonValue diagnostics = JsonValue::object();
    auto &diag = diagnostics.as_object();
    diag["record_source"] = "parse_ondisk_fsroot_tree";
    diag["selected_volume_uuid"] = list.selected_volume_uuid;
    diag["selected_volume_name"] = list.selected_volume_name;
    diag["decoded_inode_count"] = static_cast<long long>(list.decoded_inode_count);
    diag["decoded_drec_count"] = static_cast<long long>(list.decoded_drec_count);
    diag["skipped_record_count"] = static_cast<long long>(list.skipped_record_count);
    diag["partial"] = list.partial;
    diag["partial_reason"] = list.partial ? JsonValue(list.partial_reason) : JsonValue();
    diag["traversal_node_cap_hit"] = list.traversal_node_cap_hit;
    diag["traversal_node_limit_enabled"] = list.traversal_node_limit_enabled;
    diag["traversal_node_limit"] = list.traversal_node_limit_enabled
                                       ? JsonValue(static_cast<long long>(list.traversal_node_limit))
                                       : JsonValue();
    diag["visited_nodes"] = static_cast<long long>(list.visited_nodes);
    diag["file_content_reading"] = false;
    JsonValue provenance = JsonValue::object();
    auto &provenance_object = provenance.as_object();
    provenance_object["record_source"] = "parse_ondisk_fsroot_tree";
    provenance_object["selected_version_policy"] = "parse_ondisk_root_reachable_flat_path_reconstruction";
    provenance_object["flat_path_item_source"] =
        "APFS fs_tree inode and directory records decoded from on-disk metadata blocks";
    provenance_object["file_content_reading"] = false;
    diag["provenance"] = std::move(provenance);
    root["diagnostics"] = std::move(diagnostics);
    return directory_structure;
}

auto lookup_result_to_json(OmapLookupResult const &lookup) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["found"] = lookup.found;
    object["target_oid"] = static_cast<long long>(lookup.target_oid);
    object["matched_xid"] = static_cast<long long>(lookup.matched_xid);
    object["paddr"] = static_cast<long long>(lookup.paddr);
    object["object_size"] = static_cast<long long>(lookup.object_size);
    object["object_flags"] = static_cast<long long>(lookup.object_flags);
    object["object_flags_decoded"] = omap_value_flags_to_json(lookup.object_flags);
    if (!lookup.error.empty()) {
        object["error"] = lookup.error;
    }
    return json;
}

auto choose_omap_entry(BtreeNode const &node,
                       std::uint64_t target_oid,
                       std::uint64_t target_xid) -> OmapEntrySelection {
    OmapEntrySelection previous;
    OmapEntrySelection current;
    std::uint64_t current_oid = 0;
    std::uint64_t current_xid = 0;

    for (std::size_t entry_index = 0; entry_index < node.entries.size(); ++entry_index) {
        BtreeEntry const &entry = node.entries[entry_index];
        if (entry.key.size() < 16) {
            continue;
        }
        current = OmapEntrySelection {
            .entry = &entry,
            .entry_index = static_cast<std::uint64_t>(entry_index),
            .scanned_entry_count = static_cast<std::uint64_t>(entry_index + 1),
        };
        current_oid = read_u64(entry.key.data() + 0);
        current_xid = read_u64(entry.key.data() + 8);
        current.key_oid = current_oid;
        current.key_xid = current_xid;
        if (current_oid > target_oid) {
            break;
        }
        if (current_oid == target_oid && current_xid > target_xid) {
            break;
        }
        previous = current;
    }

    if ((node.flags & kBtreeNodeLeaf) != 0) {
        if (previous.found() && previous.key_oid == target_oid) {
            return previous;
        }
        OmapEntrySelection missed;
        missed.scanned_entry_count = std::max(previous.scanned_entry_count, current.scanned_entry_count);
        return missed;
    }

    if (!previous.found()) {
        return current;
    }
    if (current.found() && current_oid == target_oid && current_xid <= target_xid) {
        return current;
    }
    return previous;
}

auto load_cached_omap_node(ReadHandle const &handle,
                           std::uint64_t block_size,
                           OmapSearchState const &search_state,
                           std::uint64_t physical_block,
                           std::optional<BtreeNode> const *&parsed_node,
                           std::string const *&parse_error,
                           std::string &fatal_error) -> bool {
    if (!search_state.cache) {
        fatal_error = "OMAP cache is not initialized";
        return false;
    }

    OmapCachedNode &cached = search_state.cache->nodes_by_paddr[physical_block];
    if (!cached.block_loaded) {
        cached.block = read_block(handle, block_size, physical_block);
        cached.block_loaded = true;
        if (!cached.block.ok) {
            fatal_error = "failed to read OMAP node: " + cached.block.error;
            return false;
        }
    }

    if (!cached.parse_attempted) {
        cached.parsed_node = parse_btree_node(cached.block.bytes, BtreeParseOptions {}, cached.parse_error);
        cached.parse_attempted = true;
    }

    parsed_node = &cached.parsed_node;
    parse_error = &cached.parse_error;
    if (!cached.parsed_node.has_value()) {
        fatal_error = "failed to parse OMAP node: " + cached.parse_error;
        return false;
    }
    return true;
}


}  // namespace apfs_poc::ondisk_internal
