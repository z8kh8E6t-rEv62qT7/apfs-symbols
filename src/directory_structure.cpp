#include "directory_structure.h"

#include <algorithm>
#include <exception>
#include <set>
#include <utility>

namespace apfs_poc {

namespace {

auto object_string_field(JsonValue::Object const &object,
                         char const *field,
                         std::string fallback = {}) -> std::string {
    auto it = object.find(field);
    return it == object.end() ? fallback : it->second.string_or(fallback);
}

auto object_int_field(JsonValue::Object const &object,
                      char const *field,
                      std::uint64_t fallback = 0,
                      bool *present = nullptr) -> std::uint64_t {
    auto it = object.find(field);
    if (it == object.end() || it->second.is_null()) {
        if (present != nullptr) {
            *present = false;
        }
        return fallback;
    }
    if (present != nullptr) {
        *present = true;
    }
    return static_cast<std::uint64_t>(it->second.int_or(static_cast<long long>(fallback)));
}

auto normalized_directory_structure_item_to_json(NormalizedDirectoryStructureItem const &item,
                                                 std::string const &source_mode) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = item.path;
    object["parent_path"] = item.parent_path_present ? JsonValue(item.parent_path) : JsonValue();
    object["name"] = item.name;
    object["kind"] = item.kind;
    object["inode_id"] =
        item.inode_id_present ? JsonValue(static_cast<long long>(item.inode_id)) : JsonValue();
    object["size"] = item.size_present ? JsonValue(static_cast<long long>(item.size)) : JsonValue();
    object["symlink_target"] = JsonValue();
    object["source_mode"] = source_mode;
    return json;
}

auto make_normalized_flat_paths_base(std::string const &status) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = status;
    root["partial"] = false;
    root["partial_reason"] = JsonValue();
    root["item_count"] = 0LL;
    root["directory_count"] = 0LL;
    root["file_count"] = 0LL;
    root["symlink_count"] = 0LL;
    root["other_count"] = 0LL;
    root["skipped_entry_count"] = 0LL;
    root["items"] = JsonValue::array();
    return result;
}

auto append_normalized_directory_structure_item(JsonValue::Object &root,
                                                JsonValue &items,
                                                NormalizedDirectoryStructureItem const &item,
                                                std::string const &source_mode) -> void {
    items.as_array().push_back(normalized_directory_structure_item_to_json(item, source_mode));
    root["item_count"] = root["item_count"].int_or() + 1;
    if (item.kind == "directory") {
        root["directory_count"] = root["directory_count"].int_or() + 1;
    } else if (item.kind == "file") {
        root["file_count"] = root["file_count"].int_or() + 1;
    } else if (item.kind == "symlink") {
        root["symlink_count"] = root["symlink_count"].int_or() + 1;
    } else {
        root["other_count"] = root["other_count"].int_or() + 1;
    }
}

}  // namespace

auto normalize_directory_structure_kind(std::string const &kind) -> std::string {
    if (kind == "directory") {
        return "directory";
    }
    if (kind == "file") {
        return "file";
    }
    if (kind == "symlink") {
        return "symlink";
    }
    return "other";
}

auto derive_directory_parent_path(std::string const &path) -> std::optional<std::string> {
    if (path.empty() || path == "/") {
        return std::nullopt;
    }
    std::size_t separator = path.rfind('/');
    if (separator == std::string::npos || separator == 0) {
        return std::string("/");
    }
    return path.substr(0, separator);
}

auto derive_directory_name_from_path(std::string const &path) -> std::string {
    if (path == "/") {
        return "/";
    }
    std::size_t separator = path.rfind('/');
    if (separator == std::string::npos) {
        return path;
    }
    return path.substr(separator + 1);
}

auto make_normalized_directory_flat_paths(
    std::vector<NormalizedDirectoryStructureItem> const &items,
    std::string const &source_mode,
    std::string const &status,
    long long skipped_entry_count,
    std::string const &error) -> JsonValue {
    JsonValue result = make_normalized_flat_paths_base(status);
    auto &root = result.as_object();
    if (!error.empty()) {
        root["error"] = error;
    }
    if (status != "ok") {
        return result;
    }

    JsonValue normalized_items = JsonValue::array();
    for (NormalizedDirectoryStructureItem const &item : items) {
        append_normalized_directory_structure_item(root, normalized_items, item, source_mode);
    }
    root["items"] = std::move(normalized_items);
    root["skipped_entry_count"] = skipped_entry_count;
    return result;
}

auto normalize_apfs_tree_current_view_flat_paths(JsonValue const &current_view,
                                                 std::string const &source_mode) -> JsonValue {
    JsonValue result = make_normalized_flat_paths_base("blocked");
    auto &root = result.as_object();

    try {
        auto const &current_root = current_view.as_object();
        auto flat_paths_it = current_root.find("filtered_flat_paths");
        if (flat_paths_it == current_root.end()) {
            flat_paths_it = current_root.find("flat_paths");
        }
        if (flat_paths_it == current_root.end()) {
            root["error"] = "current-view result has no flat path payload";
            return result;
        }

        auto const &flat_paths = flat_paths_it->second.as_object();
        std::string const source_status = object_string_field(flat_paths, "status", "blocked");
        if (source_status != "ok") {
            root["error"] = object_string_field(flat_paths, "error", "current-view flat paths are not ready");
            return result;
        }

        auto items_it = flat_paths.find("items");
        if (items_it == flat_paths.end()) {
            root["error"] = "current-view flat paths have no items array";
            return result;
        }

        std::vector<NormalizedDirectoryStructureItem> parsed_items;
        parsed_items.reserve(items_it->second.as_array().size());
        long long skipped_entry_count = 0;

        for (JsonValue const &raw_item : items_it->second.as_array()) {
            auto const &item_root = raw_item.as_object();
            std::string const path = object_string_field(item_root, "path");
            if (path.empty()) {
                skipped_entry_count++;
                continue;
            }

            NormalizedDirectoryStructureItem item;
            item.path = path;
            item.name = object_string_field(item_root, "name");
            if (item.name.empty()) {
                item.name = derive_directory_name_from_path(item.path);
            }

            if (item.path == "/") {
                item.parent_path_present = false;
            } else {
                auto parent_it = item_root.find("parent_path");
                if (parent_it != item_root.end() && !parent_it->second.is_null()) {
                    item.parent_path = parent_it->second.string_or();
                    item.parent_path_present = !item.parent_path.empty();
                }
                if (!item.parent_path_present) {
                    std::optional<std::string> derived = derive_directory_parent_path(item.path);
                    if (derived.has_value()) {
                        item.parent_path = *derived;
                        item.parent_path_present = true;
                    }
                }
            }

            std::string kind = object_string_field(item_root, "kind");
            auto inode_it = item_root.find("inode");
            if ((kind.empty() || kind == "unknown") &&
                inode_it != item_root.end() && !inode_it->second.is_null()) {
                kind = object_string_field(inode_it->second.as_object(), "kind", kind);
            }
            auto drec_it = item_root.find("directory_entry");
            if ((kind.empty() || kind == "unknown") &&
                drec_it != item_root.end() && !drec_it->second.is_null()) {
                kind = object_string_field(drec_it->second.as_object(), "kind_hint", kind);
            }
            item.kind = normalize_directory_structure_kind(kind);

            item.inode_id = object_int_field(item_root, "inode_id", 0, &item.inode_id_present);
            if (!item.inode_id_present &&
                inode_it != item_root.end() && !inode_it->second.is_null()) {
                item.inode_id =
                    object_int_field(inode_it->second.as_object(), "inode_id", 0, &item.inode_id_present);
            }

            if (inode_it != item_root.end() && !inode_it->second.is_null()) {
                item.size =
                    object_int_field(inode_it->second.as_object(), "logical_size", 0, &item.size_present);
            }

            parsed_items.push_back(std::move(item));
        }

        std::sort(parsed_items.begin(),
                  parsed_items.end(),
                  [](NormalizedDirectoryStructureItem const &left,
                     NormalizedDirectoryStructureItem const &right) {
                      if (left.path != right.path) {
                          return left.path < right.path;
                      }
                      return left.name < right.name;
                  });

        std::vector<NormalizedDirectoryStructureItem> deduped_items;
        deduped_items.reserve(parsed_items.size());
        for (NormalizedDirectoryStructureItem const &item : parsed_items) {
            if (!deduped_items.empty() && deduped_items.back().path == item.path) {
                skipped_entry_count++;
                continue;
            }
            deduped_items.push_back(item);
        }

        bool root_present = false;
        for (NormalizedDirectoryStructureItem const &item : deduped_items) {
            if (item.path == "/") {
                root_present = true;
                break;
            }
        }
        if (!root_present) {
            root["error"] = "current-view flat paths do not include a root entry";
            root["skipped_entry_count"] = skipped_entry_count;
            return result;
        }

        std::vector<bool> keep(deduped_items.size(), true);
        bool changed = true;
        while (changed) {
            changed = false;
            std::set<std::string> kept_paths;
            for (std::size_t index = 0; index < deduped_items.size(); ++index) {
                if (keep[index]) {
                    kept_paths.insert(deduped_items[index].path);
                }
            }
            for (std::size_t index = 0; index < deduped_items.size(); ++index) {
                if (!keep[index]) {
                    continue;
                }
                NormalizedDirectoryStructureItem const &item = deduped_items[index];
                if (item.path == "/" || !item.parent_path_present) {
                    continue;
                }
                if (kept_paths.find(item.parent_path) == kept_paths.end()) {
                    keep[index] = false;
                    skipped_entry_count++;
                    changed = true;
                }
            }
        }

        JsonValue normalized_items = JsonValue::array();
        for (std::size_t index = 0; index < deduped_items.size(); ++index) {
            if (!keep[index]) {
                continue;
            }
            NormalizedDirectoryStructureItem const &item = deduped_items[index];
            append_normalized_directory_structure_item(root, normalized_items, item, source_mode);
        }

        root["items"] = std::move(normalized_items);
        root["skipped_entry_count"] = skipped_entry_count;
        root["status"] = "ok";
        return result;
    } catch (std::exception const &exception) {
        root["error"] = std::string("failed to normalize current-view flat paths: ") + exception.what();
        return result;
    }
}

auto directory_structure_flat_paths_payload(JsonValue const &flat_paths_with_audit) -> JsonValue {
    JsonValue payload = flat_paths_with_audit;
    auto &root = payload.as_object();
    root.erase("fsroot_index_reuse");
    root.erase("index_reuse_mode");
    root.erase("index_artifact_path");
    root.erase("source_output_directory");
    root.erase("apfs_tree_diagnostics");
    return payload;
}

auto directory_structure_payload_from_flat_paths(JsonValue const &flat_paths_with_audit,
                                                 std::string const &source_mode,
                                                 JsonValue const &target_volume) -> JsonValue {
    JsonValue directory_structure = JsonValue::object();
    auto &root = directory_structure.as_object();
    root["source_mode"] = source_mode;
    root["target_volume"] = target_volume;
    root["flat_paths"] = directory_structure_flat_paths_payload(flat_paths_with_audit);
    if (auto diag_it = flat_paths_with_audit.as_object().find("apfs_tree_diagnostics");
        diag_it != flat_paths_with_audit.as_object().end()) {
        root["diagnostics"] = diag_it->second;
    }
    return directory_structure;
}

auto blocked_directory_structure_payload(std::string const &error) -> JsonValue {
    JsonValue directory_structure = JsonValue::object();
    auto &root = directory_structure.as_object();
    root["source_mode"] = JsonValue();
    root["target_volume"] = JsonValue();

    JsonValue flat_paths = JsonValue::object();
    auto &flat_paths_root = flat_paths.as_object();
    flat_paths_root["status"] = "blocked";
    flat_paths_root["partial"] = true;
    flat_paths_root["partial_reason"] = "directory_structure_unavailable";
    flat_paths_root["item_count"] = 0LL;
    flat_paths_root["directory_count"] = 0LL;
    flat_paths_root["file_count"] = 0LL;
    flat_paths_root["symlink_count"] = 0LL;
    flat_paths_root["other_count"] = 0LL;
    flat_paths_root["skipped_entry_count"] = 0LL;
    flat_paths_root["items"] = JsonValue::array();
    if (!error.empty()) {
        flat_paths_root["error"] = error;
    }
    root["flat_paths"] = std::move(flat_paths);

    JsonValue diagnostics = JsonValue::object();
    diagnostics.as_object()["file_content_reading"] = false;
    diagnostics.as_object()["error"] = error;
    JsonValue provenance = JsonValue::object();
    provenance.as_object()["record_source"] = "unavailable";
    provenance.as_object()["selected_version_policy"] = JsonValue();
    provenance.as_object()["flat_path_item_source"] = "unavailable";
    provenance.as_object()["file_content_reading"] = false;
    diagnostics.as_object()["provenance"] = std::move(provenance);
    root["diagnostics"] = std::move(diagnostics);
    return directory_structure;
}

}  // namespace apfs_poc
