#pragma once

#include "json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace apfs_poc {

struct NormalizedDirectoryStructureItem {
    std::string path;
    std::string parent_path;
    bool parent_path_present = false;
    std::string name;
    std::string kind = "other";
    std::uint64_t inode_id = 0;
    bool inode_id_present = false;
    std::uint64_t size = 0;
    bool size_present = false;
};

auto normalize_directory_structure_kind(std::string const &kind) -> std::string;
auto derive_directory_parent_path(std::string const &path) -> std::optional<std::string>;
auto derive_directory_name_from_path(std::string const &path) -> std::string;

auto make_normalized_directory_flat_paths(
    std::vector<NormalizedDirectoryStructureItem> const &items,
    std::string const &source_mode,
    std::string const &status = "ok",
    long long skipped_entry_count = 0,
    std::string const &error = {}) -> JsonValue;

auto normalize_apfs_tree_current_view_flat_paths(JsonValue const &current_view,
                                                 std::string const &source_mode) -> JsonValue;

auto directory_structure_flat_paths_payload(JsonValue const &flat_paths_with_audit) -> JsonValue;
auto directory_structure_payload_from_flat_paths(JsonValue const &flat_paths_with_audit,
                                                 std::string const &source_mode,
                                                 JsonValue const &target_volume) -> JsonValue;
auto blocked_directory_structure_payload(std::string const &error) -> JsonValue;

}  // namespace apfs_poc
