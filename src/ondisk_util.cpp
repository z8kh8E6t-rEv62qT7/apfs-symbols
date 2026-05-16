#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto sanitize_file_component(std::string const &value) -> std::string {
    std::string result;
    result.reserve(value.size());
    for (char ch : value) {
        bool const keep = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                          ch == '-' || ch == '_' || ch == '.';
        result.push_back(keep ? ch : '_');
    }
    if (result.empty()) {
        return "unknown";
    }
    return result;
}

auto ensure_artifact_directory(std::string const &path) -> void {
    std::filesystem::create_directories(path);
}

auto write_artifact(std::string const &directory,
                    std::string const &file_name,
                    JsonValue const &payload) -> std::string {
    ensure_artifact_directory(directory);
    std::filesystem::path output_path = std::filesystem::path(directory) / file_name;
    std::filesystem::path temp_path = output_path;
    temp_path += ".tmp." + std::to_string(getpid());
    {
        std::ofstream stream(temp_path);
        stream << payload.to_string() << '\n';
    }
    std::error_code ec;
    std::filesystem::rename(temp_path, output_path, ec);
    if (ec) {
        std::filesystem::remove(temp_path);
        std::ofstream stream(output_path);
        stream << payload.to_string() << '\n';
    }
    return output_path.string();
}

auto make_diagnostic_details(std::initializer_list<std::pair<char const *, JsonValue>> entries) -> JsonValue {
    JsonValue details = JsonValue::object();
    auto &object = details.as_object();
    for (auto const &[key, value] : entries) {
        object[key] = value;
    }
    return details;
}

auto traversal_progress_to_json(TraversalProgress const &progress) -> JsonValue {
    JsonValue details = JsonValue::object();
    auto &object = details.as_object();
    object["visited_nodes"] = static_cast<long long>(progress.summary.visited_nodes);
    object["visited_entries"] = static_cast<long long>(progress.summary.visited_entries);
    object["pending_nodes"] = static_cast<long long>(progress.pending_nodes);
    object["visited_leaf_nodes"] = static_cast<long long>(progress.summary.visited_leaf_nodes);
    object["visited_branch_nodes"] = static_cast<long long>(progress.summary.visited_branch_nodes);
    object["duplicate_node_references"] = static_cast<long long>(progress.summary.duplicate_node_references);
    object["unresolved_child_references"] = static_cast<long long>(progress.summary.unresolved_child_references);
    object["current_physical_block"] = static_cast<long long>(progress.current_physical_block);
    return details;
}

auto fsroot_collect_progress_to_json(TraversalProgress const &progress,
                                     FsrootDecodedRecords const &records) -> JsonValue {
    JsonValue details = traversal_progress_to_json(progress);
    auto &object = details.as_object();
    object["decoded_inode_count"] = static_cast<long long>(records.inodes.size());
    object["decoded_drec_count"] = static_cast<long long>(records.directory_records.size());
    object["skipped_record_count"] = static_cast<long long>(records.skipped_record_count);
    object["malformed_record_count"] = static_cast<long long>(records.malformed_record_count);
    return details;
}

auto omap_lookup_progress_to_json(OmapLookupProgress const &progress) -> JsonValue {
    JsonValue details = JsonValue::object();
    auto &object = details.as_object();
    object["target_oid"] = static_cast<long long>(progress.target_oid);
    object["lookup_xid"] = static_cast<long long>(progress.lookup_xid);
    object["depth"] = static_cast<long long>(progress.depth);
    object["current_omap_physical_block"] = static_cast<long long>(progress.current_omap_physical_block);
    object["selected_next_paddr"] = static_cast<long long>(progress.selected_next_paddr);
    object["paddr"] = static_cast<long long>(progress.paddr);
    object["matched_xid"] = static_cast<long long>(progress.matched_xid);
    object["key_size"] = static_cast<long long>(progress.key_size);
    object["value_size"] = static_cast<long long>(progress.value_size);
    object["node_entry_count"] = static_cast<long long>(progress.node_entry_count);
    object["scanned_entry_count"] = static_cast<long long>(progress.scanned_entry_count);
    object["node_is_leaf"] = progress.node_is_leaf;
    object["selection_found"] = progress.selection_found;
    object["selected_entry_index"] = static_cast<long long>(progress.selected_entry_index);
    object["selected_key_oid"] = static_cast<long long>(progress.selected_key_oid);
    object["selected_key_xid"] = static_cast<long long>(progress.selected_key_xid);
    object["found"] = progress.found;
    object["object_flags"] = static_cast<long long>(progress.object_flags);
    object["object_size"] = static_cast<long long>(progress.object_size);
    return details;
}

auto read_u16(std::uint8_t const *data) -> std::uint16_t {
    return static_cast<std::uint16_t>(data[0]) | (static_cast<std::uint16_t>(data[1]) << 8);
}

auto read_u32(std::uint8_t const *data) -> std::uint32_t {
    return static_cast<std::uint32_t>(data[0]) | (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) | (static_cast<std::uint32_t>(data[3]) << 24);
}

auto read_u64(std::uint8_t const *data) -> std::uint64_t {
    std::uint64_t value = 0;
    for (int index = 7; index >= 0; --index) {
        value <<= 8;
        value |= data[index];
    }
    return value;
}

auto bytes_to_uuid(std::uint8_t const *data) -> std::string {
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for (int index = 0; index < 16; ++index) {
        stream << std::setw(2) << static_cast<unsigned int>(data[index]);
        if (index == 3 || index == 5 || index == 7 || index == 9) {
            stream << '-';
        }
    }
    return stream.str();
}


}  // namespace apfs_poc::ondisk_internal
