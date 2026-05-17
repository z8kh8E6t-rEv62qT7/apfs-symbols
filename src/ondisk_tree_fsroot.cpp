#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto lookup_omap_entry(ReadHandle const &handle,
                       std::uint64_t block_size,
                       OmapSearchState const &search_state,
                       std::uint64_t object_oid,
                       OmapLookupProgressCallback const *progress_callback,
                       std::optional<std::chrono::steady_clock::time_point> const &deadline,
                       std::size_t max_omap_depth) -> OmapLookupResult {
    OmapLookupResult result;
    result.target_oid = object_oid;

    auto emit_progress = [&](std::string const &status,
                             std::string const &message,
                             std::uint64_t depth,
                             std::uint64_t current_paddr,
                             std::uint64_t selected_next_paddr,
                             BtreeNode const *node,
                             OmapEntrySelection const *selection,
                             std::uint64_t decoded_paddr,
                             std::uint64_t matched_xid,
                             bool found,
                             std::uint32_t object_flags,
                             std::uint32_t object_size) {
        if (progress_callback == nullptr) {
            return;
        }
        std::uint64_t selected_entry_index = 0;
        std::uint64_t selected_key_oid = 0;
        std::uint64_t selected_key_xid = 0;
        if (selection != nullptr && selection->found()) {
            selected_entry_index = selection->entry_index;
            selected_key_oid = selection->key_oid;
            selected_key_xid = selection->key_xid;
        }
        (*progress_callback)(status,
                             message,
                             OmapLookupProgress {
                                 .target_oid = object_oid,
                                 .lookup_xid = search_state.lookup_xid,
                                 .depth = depth,
                                 .current_omap_physical_block = current_paddr,
                                 .selected_next_paddr = selected_next_paddr,
                                 .paddr = decoded_paddr,
                                 .matched_xid = matched_xid,
                                 .key_size = selection == nullptr || selection->entry == nullptr
                                                 ? 0
                                                 : static_cast<std::uint64_t>(selection->entry->key.size()),
                                 .value_size = selection == nullptr || selection->entry == nullptr
                                                   ? 0
                                                   : static_cast<std::uint64_t>(selection->entry->value.size()),
                                 .node_entry_count =
                                     node == nullptr ? 0 : static_cast<std::uint64_t>(node->entries.size()),
                                 .scanned_entry_count = selection == nullptr ? 0 : selection->scanned_entry_count,
                                 .node_is_leaf = node != nullptr && ((node->flags & kBtreeNodeLeaf) != 0),
                                 .selection_found = selection != nullptr && selection->found(),
                                 .selected_entry_index = selected_entry_index,
                                 .selected_key_oid = selected_key_oid,
                                 .selected_key_xid = selected_key_xid,
                                 .found = found,
                                 .object_flags = object_flags,
                                 .object_size = object_size,
                             });
    };

    emit_progress("started", "starting OMAP lookup", 0, search_state.omap_root_paddr, 0, nullptr, nullptr, 0, 0, false, 0, 0);
    std::uint64_t current_paddr = search_state.omap_root_paddr;
    std::size_t depth = 0;
    while (current_paddr != 0 && depth < max_omap_depth) {
        if (deadline_reached(deadline)) {
            result.error = "timeout_exceeded";
            emit_progress("error", "timeout_exceeded", depth, current_paddr, 0, nullptr, nullptr, 0, 0, false, 0, 0);
            return result;
        }
        depth++;
        std::optional<BtreeNode> const *node = nullptr;
        std::string const *parse_error = nullptr;
        std::string fatal_error;
        emit_progress("read_started", "reading OMAP node", depth, current_paddr, 0, nullptr, nullptr, 0, 0, false, 0, 0);
        if (!load_cached_omap_node(handle, block_size, search_state, current_paddr, node, parse_error, fatal_error)) {
            result.error = fatal_error;
            emit_progress("error", fatal_error, depth, current_paddr, 0, nullptr, nullptr, 0, 0, false, 0, 0);
            return result;
        }
        BtreeNode const &parsed_node = **node;
        emit_progress("read_ok", "OMAP node read and parsed", depth, current_paddr, 0, &parsed_node, nullptr, 0, 0, false, 0, 0);
        emit_progress("select_started",
                      "selecting OMAP entry",
                      depth,
                      current_paddr,
                      0,
                      &parsed_node,
                      nullptr,
                      0,
                      0,
                      false,
                      0,
                      0);

        OmapEntrySelection const selected = choose_omap_entry(parsed_node, object_oid, search_state.lookup_xid);
        if (!selected.found()) {
            result.error = "OMAP lookup did not find a matching entry";
            emit_progress("error", result.error, depth, current_paddr, 0, &parsed_node, &selected, 0, 0, false, 0, 0);
            return result;
        }
        emit_progress("selected_entry",
                      "OMAP entry selected",
                      depth,
                      current_paddr,
                      0,
                      &parsed_node,
                      &selected,
                      0,
                      0,
                      false,
                      0,
                      0);

        BtreeEntry const &selected_entry = *selected.entry;
        if ((parsed_node.flags & kBtreeNodeLeaf) != 0) {
            emit_progress("leaf_value_decode_started",
                          "decoding OMAP leaf value",
                          depth,
                          current_paddr,
                          0,
                          &parsed_node,
                          &selected,
                          0,
                          0,
                          false,
                          0,
                          0);
            if (selected_entry.key.size() < 16 || selected_entry.value.size() < 16) {
                result.error = "OMAP leaf entry is malformed";
                emit_progress("error", result.error, depth, current_paddr, 0, &parsed_node, &selected, 0, 0, false, 0, 0);
                return result;
            }
            result.found = true;
            result.matched_xid = read_u64(selected_entry.key.data() + 8);
            result.object_flags = read_u32(selected_entry.value.data() + 0);
            result.object_size = read_u32(selected_entry.value.data() + 4);
            result.paddr = read_u64(selected_entry.value.data() + 8);
            emit_progress("leaf_value_decode_ok",
                          "OMAP leaf value decoded",
                          depth,
                          current_paddr,
                          result.paddr,
                          &parsed_node,
                          &selected,
                          result.paddr,
                          result.matched_xid,
                          true,
                          result.object_flags,
                          result.object_size);
            emit_progress("resolved",
                          "OMAP lookup resolved object",
                          depth,
                          current_paddr,
                          result.paddr,
                          &parsed_node,
                          &selected,
                          result.paddr,
                          result.matched_xid,
                          true,
                          result.object_flags,
                          result.object_size);
            return result;
        }

        if (selected_entry.value.size() < 8) {
            result.error = "OMAP branch entry is malformed";
            emit_progress("error", result.error, depth, current_paddr, 0, &parsed_node, &selected, 0, 0, false, 0, 0);
            return result;
        }
        std::uint64_t const selected_next_paddr = read_u64(selected_entry.value.data());
        emit_progress("selected_child",
                      "OMAP branch selected child node",
                      depth,
                      current_paddr,
                      selected_next_paddr,
                      &parsed_node,
                      &selected,
                      0,
                      0,
                      false,
                      0,
                      0);
        current_paddr = selected_next_paddr;
    }

    result.error = "OMAP lookup exceeded traversal depth: limit=" + std::to_string(max_omap_depth);
    emit_progress("error", result.error, depth, current_paddr, 0, nullptr, nullptr, 0, 0, false, 0, 0);
    return result;
}

auto traverse_tree(ReadHandle const &handle,
                   std::uint64_t block_size,
                   TreeSummary summary,
                   TraversalNode root_node,
                   ChildReferenceMode child_mode,
                   std::optional<OmapSearchState> const &omap_state,
                   TraversalProgressCallback const *progress_callback,
                   OmapLookupProgressCallback const *omap_progress_callback,
                   std::optional<std::chrono::steady_clock::time_point> const &deadline,
                   std::optional<std::size_t> max_traversal_nodes,
                   std::size_t max_omap_depth) -> TreeSummary {
    summary.root_physical_block = root_node.physical_block;
    summary.traversal_node_limit_enabled = max_traversal_nodes.has_value();
    summary.traversal_node_limit = max_traversal_nodes.has_value()
                                       ? static_cast<std::uint64_t>(*max_traversal_nodes)
                                       : 0;
    if (root_node.physical_block == 0) {
        summary.status = "blocked";
        summary.error = "root physical block is zero";
        return summary;
    }

    std::set<std::uint64_t> visited;
    std::vector<TraversalNode> pending {root_node};
    std::uint64_t next_progress_node_count = kTraversalProgressNodeInterval;
    std::uint64_t next_progress_entry_count = kTraversalProgressEntryInterval;
    auto next_progress_time = std::chrono::steady_clock::now() + kTraversalProgressTimeInterval;

    auto maybe_emit_progress = [&](std::uint64_t current_physical_block) {
        if (progress_callback == nullptr) {
            return;
        }

        auto const now = std::chrono::steady_clock::now();
        bool emit = false;
        if (summary.visited_nodes >= next_progress_node_count) {
            while (summary.visited_nodes >= next_progress_node_count) {
                next_progress_node_count += kTraversalProgressNodeInterval;
            }
            emit = true;
        }
        if (summary.visited_entries >= next_progress_entry_count) {
            while (summary.visited_entries >= next_progress_entry_count) {
                next_progress_entry_count += kTraversalProgressEntryInterval;
            }
            emit = true;
        }
        if (now >= next_progress_time) {
            next_progress_time = now + kTraversalProgressTimeInterval;
            emit = true;
        }
        if (!emit) {
            return;
        }

        (*progress_callback)(TraversalProgress {
            .summary = summary,
            .pending_nodes = static_cast<std::uint64_t>(pending.size()),
            .current_physical_block = current_physical_block,
        });
    };

    while (!pending.empty()) {
        if (deadline_reached(deadline)) {
            summary.status = "blocked";
            summary.error = "timeout_exceeded";
            return summary;
        }
        TraversalNode const current = pending.back();
        pending.pop_back();
        std::uint64_t const physical_block = current.physical_block;

        if (!visited.insert(physical_block).second) {
            summary.duplicate_node_references++;
            maybe_emit_progress(physical_block);
            continue;
        }
        if (max_traversal_nodes.has_value() && visited.size() > *max_traversal_nodes) {
            summary.status = "blocked";
            summary.traversal_node_cap_hit = true;
            summary.visited_nodes = static_cast<std::uint64_t>(visited.size());
            summary.error = "traversal_node_cap_exceeded: limit=" + std::to_string(*max_traversal_nodes);
            return summary;
        }

        maybe_emit_progress(physical_block);
        BlockReadResult const block = read_block(handle, block_size, physical_block);
        if (!block.ok) {
            summary.parse_failures++;
            summary.status = "error";
            summary.error = "failed to read tree node at block " + std::to_string(physical_block) + ": " + block.error;
            return summary;
        }

        std::string parse_error;
        BtreeParseOptions options;
        if ((current.object_flags & 0x00000008U) != 0) {
            options.has_object_header = false;
            options.assumed_subtype = summary.expected_subtype;
        }
        std::optional<BtreeNode> const node = parse_btree_node(block.bytes, options, parse_error);
        if (!node.has_value()) {
            if ((current.object_flags & 0x00000004U) != 0 && parse_error == "B-tree node checksum mismatch") {
                summary.parse_failures++;
                summary.status = "blocked";
                summary.error = "tree root appears to be metadata-encrypted on disk";
                return summary;
            }
            summary.parse_failures++;
            summary.status = "error";
            summary.error = "failed to parse tree node at block " + std::to_string(physical_block) + ": " + parse_error;
            return summary;
        }
        if (summary.expected_subtype != 0 &&
            ((node->header.subtype & kApfsObjectTypeMask) != (summary.expected_subtype & kApfsObjectTypeMask))) {
            summary.parse_failures++;
            summary.status = "error";
            summary.error = "tree node subtype does not match the expected tree type";
            return summary;
        }
        if (summary.declared_node_size == 0 && node->node_size != 0) {
            summary.declared_node_size = node->node_size;
            summary.footer_total_nodes = node->total_nodes;
            summary.footer_total_keys = node->total_keys;
        }

        summary.visited_nodes++;
        summary.visited_entries += node->entries.size();
        summary.max_level = std::max(summary.max_level, static_cast<std::uint32_t>(node->level));
        if ((node->flags & kBtreeNodeLeaf) != 0) {
            summary.visited_leaf_nodes++;
            maybe_emit_progress(physical_block);
            continue;
        }

        summary.visited_branch_nodes++;
        maybe_emit_progress(physical_block);
        for (BtreeEntry const &entry : node->entries) {
            maybe_emit_progress(physical_block);
            if (entry.value.size() < 8) {
                summary.parse_failures++;
                summary.status = "error";
                summary.error = "branch entry value is too small to contain a child reference";
                return summary;
            }

            TraversalNode child;
            if (child_mode == ChildReferenceMode::Physical) {
                child.physical_block = read_u64(entry.value.data());
            } else {
                if (!omap_state.has_value()) {
                    summary.unresolved_child_references++;
                    continue;
                }
                std::uint64_t const child_oid = read_u64(entry.value.data());
                OmapLookupResult const lookup =
                    lookup_omap_entry(handle,
                                      block_size,
                                      *omap_state,
                                      child_oid,
                                      omap_progress_callback,
                                      deadline,
                                      max_omap_depth);
                if (lookup.error == "timeout_exceeded") {
                    summary.status = "blocked";
                    summary.error = "timeout_exceeded";
                    return summary;
                }
                if (!lookup.found || lookup.paddr == 0) {
                    summary.unresolved_child_references++;
                    continue;
                }
                child.physical_block = lookup.paddr;
                child.object_flags = lookup.object_flags;
            }

            if (child.physical_block == 0) {
                summary.unresolved_child_references++;
                continue;
            }
            pending.push_back(child);
        }
        maybe_emit_progress(physical_block);
    }

    summary.status = "ok";
    return summary;
}

auto decode_inode_record(BtreeEntry const &entry, std::uint64_t inode_id) -> std::optional<DecodedInode> {
    if (entry.key.size() != 8 || entry.value.size() < kApfsInodeValueSize) {
        return std::nullopt;
    }

    DecodedInode inode;
    inode.inode_id = inode_id;
    inode.parent_inode_id = read_u64(entry.value.data() + 0);
    inode.private_id = read_u64(entry.value.data() + 8);
    inode.birthtime_ns = read_u64(entry.value.data() + 0x10);
    inode.mtime_ns = read_u64(entry.value.data() + 0x18);
    inode.ctime_ns = read_u64(entry.value.data() + 0x20);
    inode.atime_ns = read_u64(entry.value.data() + 0x28);
    inode.internal_flags = read_u64(entry.value.data() + 0x30);
    inode.nlink = read_u32(entry.value.data() + 0x38);
    inode.write_generation_counter = read_u32(entry.value.data() + 0x40);
    inode.bsd_flags = read_u32(entry.value.data() + 0x44);
    inode.uid = read_u32(entry.value.data() + 0x48);
    inode.gid = read_u32(entry.value.data() + 0x4c);
    inode.mode = read_u16(entry.value.data() + 0x50);
    inode.kind = file_kind_from_mode(inode.mode);

    if (entry.value.size() > kApfsInodeValueSize) {
        inode.raw_xfields_present = true;
        std::uint8_t const *xfield_blob = entry.value.data() + kApfsInodeValueSize;
        std::size_t const xfield_blob_size = entry.value.size() - kApfsInodeValueSize;
        if (xfield_blob_size >= 4) {
            std::uint16_t const field_count = read_u16(xfield_blob + 0);
            std::uint16_t const used_data = read_u16(xfield_blob + 2);
            std::size_t offset = 4 + (static_cast<std::size_t>(field_count) * 4);
            if (offset <= xfield_blob_size && used_data <= (xfield_blob_size - offset)) {
                for (std::uint16_t index = 0; index < field_count; ++index) {
                    std::size_t const descriptor_offset = 4 + (static_cast<std::size_t>(index) * 4);
                    std::uint8_t const field_type = xfield_blob[descriptor_offset + 0];
                    std::uint16_t const field_size = read_u16(xfield_blob + descriptor_offset + 2);
                    std::size_t const padded_size = (static_cast<std::size_t>(field_size) + 7U) & ~std::size_t(7U);
                    if (offset > xfield_blob_size || padded_size > (xfield_blob_size - offset)) {
                        break;
                    }
                    if (field_type == kInodeExtTypeDstream && field_size == kDstreamValueSize) {
                        inode.logical_size = read_u64(xfield_blob + offset + 0);
                        inode.allocated_size = read_u64(xfield_blob + offset + 8);
                        inode.allocated_size_present = true;
                    }
                    offset += padded_size;
                }
            }
        }
    }

    return inode;
}

auto decode_directory_record(BtreeEntry const &entry,
                             std::uint64_t parent_inode_id,
                             bool hashed_names) -> std::optional<DecodedDirectoryRecord> {
    std::size_t const name_length_offset = 8;
    std::size_t const name_offset = hashed_names ? 12 : 10;
    if (entry.key.size() < name_offset || entry.value.size() < kApfsDirectoryRecordValueSize) {
        return std::nullopt;
    }

    std::uint32_t name_length = 0;
    std::uint32_t name_hash = 0;
    bool name_hash_present = false;
    if (hashed_names) {
        std::uint32_t const name_len_and_hash = read_u32(entry.key.data() + name_length_offset);
        name_length = name_len_and_hash & kDrecNameLengthMask;
        name_hash = (name_len_and_hash & kDrecNameHashMask) >> kDrecNameHashShift;
        name_hash_present = true;
    } else {
        name_length = read_u16(entry.key.data() + name_length_offset);
    }
    if (name_length == 0 || name_offset + name_length != entry.key.size()) {
        return std::nullopt;
    }

    std::size_t printable_length = name_length;
    if (entry.key[name_offset + name_length - 1] == 0) {
        printable_length--;
    }

    DecodedDirectoryRecord record;
    record.parent_inode_id = parent_inode_id;
    record.target_inode_id = read_u64(entry.value.data() + 0);
    record.date_added_ns = read_u64(entry.value.data() + 8);
    record.file_type_raw = read_u16(entry.value.data() + 0x10);
    record.kind_hint = file_kind_from_drec_type(record.file_type_raw);
    record.name_hex = bytes_to_hex(entry.key.data() + name_offset, printable_length);
    record.name = display_bytes_as_utf8_or_escaped(entry.key.data() + name_offset, printable_length);
    record.name_hash = name_hash;
    record.name_hash_present = name_hash_present;
    return record;
}

auto decode_fsroot_records_from_node(BtreeNode const &node,
                                     bool hashed_names,
                                     FsrootDecodedRecords &records) -> void {
    if ((node.flags & kBtreeNodeLeaf) == 0) {
        return;
    }

    for (BtreeEntry const &entry : node.entries) {
        if (entry.key.size() < 8) {
            records.malformed_record_count++;
            records.skipped_record_count++;
            continue;
        }
        std::uint64_t const obj_id_and_type = read_u64(entry.key.data());
        std::uint8_t const record_type = static_cast<std::uint8_t>(obj_id_and_type >> kFsObjTypeShift);
        std::uint64_t const object_id = obj_id_and_type & kFsObjIdMask;

        if (record_type == kFsRecordTypeInode) {
            std::optional<DecodedInode> inode = decode_inode_record(entry, object_id);
            if (inode.has_value()) {
                records.inodes[inode->inode_id] = *inode;
            } else {
                records.malformed_record_count++;
                records.skipped_record_count++;
            }
            continue;
        }

        if (record_type == kFsRecordTypeDirectoryRecord) {
            std::optional<DecodedDirectoryRecord> directory_record = decode_directory_record(entry, object_id, hashed_names);
            if (directory_record.has_value()) {
                records.directory_records.push_back(*directory_record);
            } else {
                records.malformed_record_count++;
                records.skipped_record_count++;
            }
            continue;
        }

        records.skipped_record_count++;
    }
}

auto collect_fsroot_records(ReadHandle const &handle,
                            std::uint64_t block_size,
                            TraversalNode root_node,
                            ChildReferenceMode child_mode,
                            OmapSearchState const &omap_state,
                            bool hashed_names,
                            std::uint32_t expected_subtype,
                            FsrootCollectProgressCallback const *progress_callback,
                            OmapLookupProgressCallback const *omap_progress_callback,
                            std::optional<std::chrono::steady_clock::time_point> const &deadline,
                            std::optional<std::size_t> max_traversal_nodes,
                            std::size_t max_omap_depth) -> FsrootDecodedRecords {
    FsrootDecodedRecords records;
    records.traversal_node_limit_enabled = max_traversal_nodes.has_value();
    records.traversal_node_limit = max_traversal_nodes.has_value()
                                       ? static_cast<std::uint64_t>(*max_traversal_nodes)
                                       : 0;
    if (root_node.physical_block == 0) {
        records.status = "blocked";
        records.error = "root physical block is zero";
        return records;
    }

    TreeSummary progress_summary {
        .name = "fsroot_record_collect",
        .child_mode = child_mode == ChildReferenceMode::Physical ? "physical_block" : "object_id_via_volume_omap",
        .root_identifier = root_node.physical_block,
        .root_physical_block = root_node.physical_block,
        .expected_subtype = expected_subtype,
        .error = "",
    };
    progress_summary.traversal_node_limit_enabled = records.traversal_node_limit_enabled;
    progress_summary.traversal_node_limit = records.traversal_node_limit;
    std::set<std::uint64_t> visited;
    std::vector<TraversalNode> pending {root_node};
    std::unordered_map<std::uint64_t, OmapLookupResult> child_lookup_cache;
    std::uint64_t next_progress_node_count = kTraversalProgressNodeInterval;
    std::uint64_t next_progress_entry_count = kTraversalProgressEntryInterval;
    auto next_progress_time = std::chrono::steady_clock::now() + kTraversalProgressTimeInterval;

    auto maybe_emit_progress = [&](std::uint64_t current_physical_block) {
        if (progress_callback == nullptr) {
            return;
        }

        auto const now = std::chrono::steady_clock::now();
        bool emit = false;
        if (progress_summary.visited_nodes >= next_progress_node_count) {
            while (progress_summary.visited_nodes >= next_progress_node_count) {
                next_progress_node_count += kTraversalProgressNodeInterval;
            }
            emit = true;
        }
        if (progress_summary.visited_entries >= next_progress_entry_count) {
            while (progress_summary.visited_entries >= next_progress_entry_count) {
                next_progress_entry_count += kTraversalProgressEntryInterval;
            }
            emit = true;
        }
        if (now >= next_progress_time) {
            next_progress_time = now + kTraversalProgressTimeInterval;
            emit = true;
        }
        if (!emit) {
            return;
        }

        (*progress_callback)(TraversalProgress {
                                 .summary = progress_summary,
                                 .pending_nodes = static_cast<std::uint64_t>(pending.size()),
                                 .current_physical_block = current_physical_block,
                             },
                             records);
    };

    while (!pending.empty()) {
        if (deadline_reached(deadline)) {
            records.status = "blocked";
            records.error = "timeout_exceeded";
            return records;
        }
        TraversalNode const current = pending.back();
        pending.pop_back();
        records.visited_nodes = progress_summary.visited_nodes;
        if (!visited.insert(current.physical_block).second) {
            progress_summary.duplicate_node_references++;
            maybe_emit_progress(current.physical_block);
            continue;
        }
        if (max_traversal_nodes.has_value() && visited.size() > *max_traversal_nodes) {
            progress_summary.traversal_node_cap_hit = true;
            progress_summary.visited_nodes = static_cast<std::uint64_t>(visited.size());
            records.status = "ok";
            records.partial = true;
            records.partial_reason = "traversal_node_cap_exceeded";
            records.traversal_node_cap_hit = true;
            records.visited_nodes = progress_summary.visited_nodes;
            return records;
        }

        maybe_emit_progress(current.physical_block);
        BlockReadResult const block = read_block(handle, block_size, current.physical_block);
        if (!block.ok) {
            progress_summary.parse_failures++;
            records.status = "error";
            records.error = "failed to read fsroot node at block " + std::to_string(current.physical_block) + ": " + block.error;
            return records;
        }

        BtreeParseOptions options;
        if ((current.object_flags & 0x00000008U) != 0) {
            options.has_object_header = false;
            options.assumed_subtype = expected_subtype;
        }
        std::string parse_error;
        std::optional<BtreeNode> node = parse_btree_node(block.bytes, options, parse_error);
        if (!node.has_value()) {
            progress_summary.parse_failures++;
            if ((current.object_flags & 0x00000004U) != 0 && parse_error == "B-tree node checksum mismatch") {
                records.status = "blocked";
                records.error = "tree root appears to be metadata-encrypted on disk";
                return records;
            }
            records.status = "error";
            records.error = "failed to parse fsroot node at block " + std::to_string(current.physical_block) + ": " + parse_error;
            return records;
        }
        if (expected_subtype != 0 &&
            ((node->header.subtype & kApfsObjectTypeMask) != (expected_subtype & kApfsObjectTypeMask))) {
            progress_summary.parse_failures++;
            records.status = "error";
            records.error = "fsroot node subtype does not match the expected tree type";
            return records;
        }

        if (progress_summary.declared_node_size == 0 && node->node_size != 0) {
            progress_summary.declared_node_size = node->node_size;
            progress_summary.footer_total_nodes = node->total_nodes;
            progress_summary.footer_total_keys = node->total_keys;
        }
        progress_summary.visited_nodes++;
        records.visited_nodes = progress_summary.visited_nodes;
        progress_summary.visited_entries += node->entries.size();
        progress_summary.max_level = std::max(progress_summary.max_level, static_cast<std::uint32_t>(node->level));
        if ((node->flags & kBtreeNodeLeaf) != 0) {
            progress_summary.visited_leaf_nodes++;
            decode_fsroot_records_from_node(*node, hashed_names, records);
            maybe_emit_progress(current.physical_block);
            continue;
        }

        progress_summary.visited_branch_nodes++;
        maybe_emit_progress(current.physical_block);
        for (BtreeEntry const &entry : node->entries) {
            maybe_emit_progress(current.physical_block);
            if (entry.value.size() < 8) {
                progress_summary.parse_failures++;
                records.status = "error";
                records.error = "branch entry value is too small to contain a child reference";
                return records;
            }

            TraversalNode child;
            if (child_mode == ChildReferenceMode::Physical) {
                child.physical_block = read_u64(entry.value.data());
            } else {
                std::uint64_t child_oid = read_u64(entry.value.data());
                auto lookup_it = child_lookup_cache.find(child_oid);
                if (lookup_it == child_lookup_cache.end()) {
                    OmapLookupResult lookup =
                        lookup_omap_entry(handle,
                                          block_size,
                                          omap_state,
                                          child_oid,
                                          omap_progress_callback,
                                          deadline,
                                          max_omap_depth);
                    if (lookup.error == "timeout_exceeded") {
                        records.status = "blocked";
                        records.error = "timeout_exceeded";
                        return records;
                    }
                    lookup_it = child_lookup_cache.emplace(child_oid, std::move(lookup)).first;
                }
                OmapLookupResult const &lookup = lookup_it->second;
                if (!lookup.found || lookup.paddr == 0) {
                    progress_summary.unresolved_child_references++;
                    records.skipped_record_count++;
                    continue;
                }
                child.physical_block = lookup.paddr;
                child.object_flags = lookup.object_flags;
            }

            if (child.physical_block != 0) {
                pending.push_back(child);
            } else {
                progress_summary.unresolved_child_references++;
            }
        }
        maybe_emit_progress(current.physical_block);
    }

    records.status = "ok";
    records.visited_nodes = progress_summary.visited_nodes;
    return records;
}

auto build_flat_path_list(FsrootDecodedRecords const &records,
                          VolumeSuperblock const &volume_superblock) -> FlatPathList {
    FlatPathList list;
    list.selected_volume_uuid = volume_superblock.uuid;
    list.selected_volume_name = volume_superblock.volume_name;
    list.decoded_inode_count = records.inodes.size();
    list.decoded_drec_count = records.directory_records.size();
    list.skipped_record_count = records.skipped_record_count;
    list.partial = records.partial;
    list.partial_reason = records.partial_reason;
    list.traversal_node_cap_hit = records.traversal_node_cap_hit;
    list.traversal_node_limit_enabled = records.traversal_node_limit_enabled;
    list.traversal_node_limit = records.traversal_node_limit;
    list.visited_nodes = records.visited_nodes;
    if (records.status != "ok") {
        list.status = records.status;
        list.error = records.error;
        return list;
    }

    std::optional<std::uint64_t> root_inode_id;
    if (records.inodes.find(kRootInodeId) != records.inodes.end()) {
        root_inode_id = kRootInodeId;
    } else if (records.traversal_node_cap_hit) {
        list.status = "blocked";
        list.error = "could not identify root directory inode after traversal node cap was exceeded";
        return list;
    } else {
        std::unordered_set<std::uint64_t> referenced_children;
        for (DecodedDirectoryRecord const &record : records.directory_records) {
            referenced_children.insert(record.target_inode_id);
        }
        for (auto const &[inode_id, inode] : records.inodes) {
            if (inode.kind == "directory" && referenced_children.find(inode_id) == referenced_children.end()) {
                root_inode_id = inode_id;
                break;
            }
        }
    }
    if (!root_inode_id.has_value()) {
        list.status = "blocked";
        list.error = "could not identify a root directory inode";
        return list;
    }

    std::unordered_map<std::uint64_t, std::vector<DecodedDirectoryRecord const *>> children_by_parent;
    for (DecodedDirectoryRecord const &record : records.directory_records) {
        children_by_parent[record.parent_inode_id].push_back(&record);
    }
    for (auto &[parent, children] : children_by_parent) {
        (void)parent;
        std::sort(children.begin(), children.end(), [](DecodedDirectoryRecord const *left, DecodedDirectoryRecord const *right) {
            if (left->name != right->name) {
                return left->name < right->name;
            }
            return left->target_inode_id < right->target_inode_id;
        });
    }

    auto inode_it = records.inodes.find(*root_inode_id);
    DecodedInode const *root_inode = inode_it == records.inodes.end() ? nullptr : &inode_it->second;
    FlatPathItem root_item;
    root_item.path = "/";
    root_item.name = "/";
    root_item.name_hex = "2f";
    root_item.kind = root_inode == nullptr ? "directory" : root_inode->kind;
    root_item.inode_id = *root_inode_id;
    root_item.parent_inode_id = 0;
    root_item.inode = root_inode;
    root_item.root_selected = true;
    root_item.resolved_inode = root_inode != nullptr;
    list.items.push_back(root_item);

    struct PendingPath {
        std::uint64_t parent_inode_id = 0;
        std::string parent_path;
        std::unordered_set<std::uint64_t> ancestors;
    };
    std::vector<PendingPath> pending;
    pending.push_back(PendingPath {.parent_inode_id = *root_inode_id, .parent_path = "/", .ancestors = {*root_inode_id}});

    while (!pending.empty()) {
        PendingPath current = std::move(pending.back());
        pending.pop_back();
        auto child_it = children_by_parent.find(current.parent_inode_id);
        if (child_it == children_by_parent.end()) {
            continue;
        }

        for (DecodedDirectoryRecord const *record : child_it->second) {
            auto target_inode_it = records.inodes.find(record->target_inode_id);
            DecodedInode const *target_inode = target_inode_it == records.inodes.end() ? nullptr : &target_inode_it->second;
            bool const cycle = current.ancestors.find(record->target_inode_id) != current.ancestors.end();

            FlatPathItem item;
            item.path = join_path(current.parent_path, record->name);
            item.name = record->name;
            item.name_hex = record->name_hex;
            item.kind = target_inode == nullptr ? record->kind_hint : target_inode->kind;
            item.inode_id = record->target_inode_id;
            item.parent_inode_id = record->parent_inode_id;
            item.parent_path = current.parent_path;
            item.directory_record = record;
            item.inode = target_inode;
            item.resolved_inode = target_inode != nullptr;
            item.orphan = false;
            item.cycle_detected = cycle;
            list.items.push_back(std::move(item));

            if (!cycle && target_inode != nullptr && target_inode->kind == "directory") {
                PendingPath child;
                child.parent_inode_id = record->target_inode_id;
                child.parent_path = join_path(current.parent_path, record->name);
                child.ancestors = current.ancestors;
                child.ancestors.insert(record->target_inode_id);
                pending.push_back(std::move(child));
            }
        }
    }

    std::unordered_map<std::uint64_t, std::size_t> inode_path_counts;
    for (FlatPathItem const &item : list.items) {
        inode_path_counts[item.inode_id]++;
    }
    for (FlatPathItem &item : list.items) {
        item.hardlink_like = inode_path_counts[item.inode_id] > 1;
    }

    std::sort(list.items.begin(), list.items.end(), [](FlatPathItem const &left, FlatPathItem const &right) {
        if (left.path == "/") {
            return right.path != "/";
        }
        if (right.path == "/") {
            return false;
        }
        return left.path < right.path;
    });
    list.status = "ok";
    return list;
}

auto ondisk_cf_string_to_std(CFStringRef value) -> std::string {
    if (value == nullptr) {
        return {};
    }
    char buffer[4096] = {};
    if (CFStringGetCString(value, buffer, sizeof(buffer), kCFStringEncodingUTF8)) {
        return buffer;
    }
    CFIndex const length = CFStringGetLength(value);
    CFIndex const max_size =
        CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
    std::string dynamic(static_cast<std::size_t>(max_size), '\0');
    if (CFStringGetCString(value, dynamic.data(), max_size, kCFStringEncodingUTF8)) {
        dynamic.resize(std::strlen(dynamic.c_str()));
        return dynamic;
    }
    return {};
}

auto ondisk_cf_error_description(CFErrorRef error) -> std::string {
    if (error == nullptr) {
        return {};
    }
    CFStringRef description = CFCopyDescription(error);
    if (description == nullptr) {
        return {};
    }
    std::string result = ondisk_cf_string_to_std(description);
    CFRelease(description);
    return result;
}

auto ondisk_make_dictionary_key(char const *literal) -> CFStringRef {
    return CFStringCreateWithCString(kCFAllocatorDefault, literal, kCFStringEncodingUTF8);
}

auto ondisk_dictionary_lookup(CFDictionaryRef dictionary, char const *key) -> CFTypeRef {
    if (dictionary == nullptr) {
        return nullptr;
    }
    CFStringRef cf_key = ondisk_make_dictionary_key(key);
    if (cf_key == nullptr) {
        return nullptr;
    }
    CFTypeRef value = nullptr;
    if (!CFDictionaryGetValueIfPresent(dictionary, cf_key, reinterpret_cast<void const **>(&value))) {
        value = nullptr;
    }
    CFRelease(cf_key);
    return value;
}


}  // namespace apfs_poc::ondisk_internal
