#pragma once

#include "json.h"
#include "probe.h"

#include <cstdint>
#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace apfs_poc {

struct ApfsRootTreeLocation {
    std::string status = "blocked";
    std::string error;
    std::string blocked_reason;
    std::string input_device;
    std::string mounted_device;
    std::string mount_path;
    std::string volume_uuid;
    std::string volume_name;
    std::string container_uuid;
    std::string container_path;
    std::string container_device;
    std::uint64_t selected_volume_oid = 0;
    std::uint64_t volume_xid = 0;
    std::uint64_t block_size = 0;
    std::uint64_t root_tree_oid = 0;
    std::uint64_t root_tree_paddr = 0;
    std::uint64_t root_tree_matched_xid = 0;
    std::uint32_t root_tree_object_flags = 0;
    std::uint32_t root_tree_object_size = 0;
    bool root_tree_encrypted = false;
    std::vector<std::uint8_t> raw_root_block;
    JsonValue diagnostics = JsonValue::object();
};

struct SlurpFsrootLeafHarvestInput {
    std::string device_name;
    std::string mounted_device;
    std::string mount_path;
    std::string container_device;
    std::string container_path;
    std::string output_directory;
    std::string output_format_hint;
    std::string volume_uuid;
    std::string volume_name;
    std::uint64_t selected_volume_oid = 0;
    std::uint64_t block_size = 0;
    std::uint64_t volume_xid = 0;
    std::uint64_t root_tree_oid = 0;
    std::uint64_t incompatible_features = 0;
};

struct SlurpCurrentViewLimits {
    std::optional<std::size_t> max_reachable_nodes = 1000000;
    std::optional<std::size_t> max_live_supplement_lookups = 4096;
};

using SlurpFsrootLeafHarvestProgressCallback =
    std::function<void(std::string const &phase,
                       std::string const &status,
                       std::string const &message,
                       JsonValue const &details)>;

auto run_parse_ondisk(ProbeContext const &context) -> JsonValue;
auto locate_apfs_root_tree_for_live_volume(std::string const &device_name) -> ApfsRootTreeLocation;
auto probe_apfs_object_block(std::vector<std::uint8_t> const &bytes) -> JsonValue;
auto verify_apfs_btree_root_block(std::vector<std::uint8_t> const &bytes,
                                  std::uint64_t expected_oid,
                                  std::uint32_t expected_subtype) -> JsonValue;
auto run_slurp_fsroot_leaf_harvest(SlurpFsrootLeafHarvestInput const &input,
                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr)
    -> JsonValue;
auto run_slurp_fsroot_index_build(SlurpFsrootLeafHarvestInput const &input,
                                  SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr,
                                  std::string const &index_artifact_path = {})
    -> JsonValue;
auto run_slurp_fsroot_leaf_harvest_from_index(JsonValue const &index,
                                              SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr)
    -> JsonValue;
auto run_slurp_fsroot_leaf_provenance(SlurpFsrootLeafHarvestInput const &input,
                                      SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr)
    -> JsonValue;
auto run_slurp_fsroot_leaf_provenance_from_index(JsonValue const &index,
                                                 SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr)
    -> JsonValue;
auto run_slurp_fsroot_current_view(SlurpFsrootLeafHarvestInput const &input,
                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr,
                                   std::optional<std::chrono::seconds> timeout = std::nullopt,
                                   SlurpCurrentViewLimits limits = {})
    -> JsonValue;
auto run_slurp_fsroot_current_view_from_index(JsonValue const &index,
                                              SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr,
                                              std::optional<std::chrono::seconds> timeout = std::nullopt,
                                              SlurpCurrentViewLimits limits = {})
    -> JsonValue;
auto slurp_fsroot_index_matches_source(JsonValue const &index,
                                       SlurpFsrootLeafHarvestInput const &input,
                                       std::string &error) -> bool;
auto run_slurp_fsroot_private_namespace_study_from_index(
    JsonValue const &index,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr,
    SlurpCurrentViewLimits limits = {}) -> JsonValue;

}  // namespace apfs_poc
