#pragma once

#include "ondisk_types.h"

namespace apfs_poc::ondisk_internal {

auto describe_resolved_path(ResolvedPath const &resolved) -> JsonValue;

auto sanitize_file_component(std::string const &value) -> std::string;

auto mounted_apfs_volume_to_json(MountedApfsVolume const &volume) -> JsonValue;

auto mounted_apfs_volumes_to_json(std::vector<MountedApfsVolume> const &volumes) -> JsonValue;

auto make_diagnostic_details(std::initializer_list<std::pair<char const *, JsonValue>> entries) -> JsonValue;

auto deadline_reached(std::optional<std::chrono::steady_clock::time_point> const &deadline) -> bool;

auto traversal_progress_to_json(TraversalProgress const &progress) -> JsonValue;

auto fsroot_collect_progress_to_json(TraversalProgress const &progress,
                                     FsrootDecodedRecords const &records) -> JsonValue;

auto omap_lookup_progress_to_json(OmapLookupProgress const &progress) -> JsonValue;

auto read_u16(std::uint8_t const *data) -> std::uint16_t;

auto read_u32(std::uint8_t const *data) -> std::uint32_t;

auto read_u64(std::uint8_t const *data) -> std::uint64_t;

auto bytes_to_uuid(std::uint8_t const *data) -> std::string;

auto list_mounted_apfs_volumes() -> std::vector<MountedApfsVolume>;

auto device_basename(std::string const &value) -> std::string;

auto disk_device_prefix_size(std::string const &base) -> std::optional<std::size_t>;

auto consume_decimal_digits(std::string const &value, std::size_t &index) -> bool;

auto is_disk_device_name(std::string const &base) -> bool;

auto is_disk_partition_device_name(std::string const &base) -> bool;

auto disk_aliases(std::string const &value) -> std::set<std::string>;

auto raw_disk_alias(std::string const &base) -> std::optional<std::string>;

auto resolve_raw_partition_alias(std::string const &raw_base) -> std::optional<ResolvedPath>;

auto raw_volume_device_for_reverse_resolve(std::string const &input,
                                           ResolvedPath const &resolved) -> std::optional<ResolvedPath>;

auto mounted_volume_matches_input(MountedApfsVolume const &volume,
                                  std::string const &input,
                                  ResolvedPath const &resolved) -> bool;

auto mounted_volume_for_input(std::vector<MountedApfsVolume> const &volumes,
                              std::string const &input,
                              ResolvedPath const &resolved) -> std::optional<MountedApfsVolume>;

auto string_set_to_json(std::set<std::string> const &values) -> JsonValue;

auto mounted_volume_fallback_diagnostics(std::vector<MountedApfsVolume> const &volumes,
                                         std::optional<MountedApfsVolume> const &matched_volume,
                                         std::optional<ResolvedPath> const &raw_volume_resolved,
                                         std::string const &input,
                                         ResolvedPath const &resolved) -> JsonValue;

auto summarize_vek_state_case(JsonValue const &case_value) -> JsonValue;

auto summarize_vek_state_probe(JsonValue const &probe) -> JsonValue;

auto build_metadata_crypto_assessment(JsonValue::Object const &volume_object) -> JsonValue;

auto object_type_name(std::uint32_t type) -> std::string;

auto omap_value_flags_to_json(std::uint32_t flags) -> JsonValue;

auto bytes_to_hex(std::uint8_t const *data, std::size_t size) -> std::string;

auto storage_type_name(std::uint32_t type) -> std::string;

auto object_header_to_json(ObjectHeader const &header) -> JsonValue;

auto fletcher64(std::uint8_t const *buffer, std::size_t size) -> std::optional<std::uint64_t>;

auto parse_object_header(std::vector<std::uint8_t> const &bytes) -> std::optional<ObjectHeader>;

auto validate_object_checksum(std::vector<std::uint8_t> const &bytes, ObjectHeader const &header) -> bool;

auto trim_utf8_name(std::uint8_t const *data, std::size_t size) -> std::string;

auto is_valid_utf8(std::uint8_t const *data, std::size_t size) -> bool;

auto escaped_bytes(std::uint8_t const *data, std::size_t size) -> std::string;

auto display_bytes_as_utf8_or_escaped(std::uint8_t const *data, std::size_t size) -> std::string;

auto file_kind_from_mode(std::uint16_t mode) -> std::string;

auto file_kind_from_drec_type(std::uint16_t file_type) -> std::string;

auto join_path(std::string const &parent, std::string const &name) -> std::string;

auto try_parse_nx_superblock(std::vector<std::uint8_t> const &bytes,
                             std::string &error) -> std::optional<NxSuperblock>;

auto parse_checkpoint_map_entry(std::uint8_t const *data) -> CheckpointMapEntry;

auto try_parse_checkpoint_map(std::vector<std::uint8_t> const &bytes,
                              std::string &error) -> std::optional<CheckpointMapSummary>;

auto try_parse_omap_descriptor(std::vector<std::uint8_t> const &bytes,
                               std::string &error) -> std::optional<OmapDescriptor>;

auto try_parse_volume_superblock(std::vector<std::uint8_t> const &bytes,
                                 std::string &error) -> std::optional<VolumeSuperblock>;

auto parse_btree_node(std::vector<std::uint8_t> const &bytes,
                      BtreeParseOptions const &options,
                      std::string &error) -> std::optional<BtreeNode>;

auto resolve_path(std::string const &input) -> ResolvedPath;

auto open_readonly(std::string const &path) -> std::pair<ReadHandle, std::string>;

auto block_read(ReadHandle const &handle, std::uint64_t offset, std::size_t size) -> BlockReadResult;

auto read_block(ReadHandle const &handle, std::uint64_t block_size, std::uint64_t block_number) -> BlockReadResult;

auto describe_resolved_path(ResolvedPath const &resolved) -> JsonValue;

auto nx_superblock_to_json(NxSuperblock const &superblock) -> JsonValue;

auto checkpoint_map_to_json(CheckpointMapSummary const &map) -> JsonValue;

auto omap_to_json(OmapDescriptor const &omap) -> JsonValue;

auto volume_superblock_to_json(VolumeSuperblock const &superblock) -> JsonValue;

auto tree_summary_to_json(TreeSummary const &summary) -> JsonValue;

auto inode_to_json(DecodedInode const &inode) -> JsonValue;

auto directory_record_to_json(DecodedDirectoryRecord const &record) -> JsonValue;

auto flat_path_item_to_json(FlatPathItem const &item,
                            std::string const &volume_uuid,
                            std::string const &volume_name) -> JsonValue;

auto flat_path_list_to_json(FlatPathList const &list) -> JsonValue;

auto normalize_flat_path_list_impl(FlatPathList const &list,
                                   std::string const &source_mode) -> JsonValue;

auto directory_structure_from_flat_path_list_impl(FlatPathList const &list,
                                                  std::string const &source_mode,
                                                  VolumeSuperblock const &volume_superblock,
                                                  std::uint64_t selected_volume_oid,
                                                  std::uint64_t block_size,
                                                  std::uint64_t root_tree_paddr) -> JsonValue;

auto lookup_result_to_json(OmapLookupResult const &lookup) -> JsonValue;

auto choose_omap_entry(BtreeNode const &node,
                       std::uint64_t target_oid,
                       std::uint64_t target_xid) -> OmapEntrySelection;

auto load_cached_omap_node(ReadHandle const &handle,
                           std::uint64_t block_size,
                           OmapSearchState const &search_state,
                           std::uint64_t physical_block,
                           std::optional<BtreeNode> const *&parsed_node,
                           std::string const *&parse_error,
                           std::string &fatal_error) -> bool;

auto lookup_omap_entry(ReadHandle const &handle,
                       std::uint64_t block_size,
                       OmapSearchState const &search_state,
                       std::uint64_t object_oid,
                       OmapLookupProgressCallback const *progress_callback = nullptr,
                       std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                       std::size_t max_omap_depth = kDefaultMaximumOmapDepth) -> OmapLookupResult;

auto traverse_tree(ReadHandle const &handle,
                   std::uint64_t block_size,
                   TreeSummary summary,
                   TraversalNode root_node,
                   ChildReferenceMode child_mode,
                   std::optional<OmapSearchState> const &omap_state,
                   TraversalProgressCallback const *progress_callback = nullptr,
                   OmapLookupProgressCallback const *omap_progress_callback = nullptr,
                   std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                   std::optional<std::size_t> max_traversal_nodes = kDefaultMaximumTraversalNodes,
                   std::size_t max_omap_depth = kDefaultMaximumOmapDepth) -> TreeSummary;

auto decode_inode_record(BtreeEntry const &entry, std::uint64_t inode_id) -> std::optional<DecodedInode>;

auto decode_directory_record(BtreeEntry const &entry,
                             std::uint64_t parent_inode_id,
                             bool hashed_names) -> std::optional<DecodedDirectoryRecord>;

auto decode_fsroot_records_from_node(BtreeNode const &node,
                                     bool hashed_names,
                                     FsrootDecodedRecords &records) -> void;

auto collect_fsroot_records(ReadHandle const &handle,
                            std::uint64_t block_size,
                            TraversalNode root_node,
                            ChildReferenceMode child_mode,
                            OmapSearchState const &omap_state,
                            bool hashed_names,
                            std::uint32_t expected_subtype,
                            FsrootCollectProgressCallback const *progress_callback = nullptr,
                            OmapLookupProgressCallback const *omap_progress_callback = nullptr,
                            std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                            std::optional<std::size_t> max_traversal_nodes = kDefaultMaximumTraversalNodes,
                            std::size_t max_omap_depth = kDefaultMaximumOmapDepth)
    -> FsrootDecodedRecords;

auto build_flat_path_list(FsrootDecodedRecords const &records,
                          VolumeSuperblock const &volume_superblock) -> FlatPathList;

auto ondisk_cf_string_to_std(CFStringRef value) -> std::string;

auto ondisk_cf_error_description(CFErrorRef error) -> std::string;

auto ondisk_make_dictionary_key(char const *literal) -> CFStringRef;

auto ondisk_dictionary_lookup(CFDictionaryRef dictionary, char const *key) -> CFTypeRef;

auto ondisk_cf_number_to_long_long(CFTypeRef value) -> std::optional<long long>;

auto find_sparsebundle_root_for_harvest(std::filesystem::path const &root_path) -> std::optional<std::filesystem::path>;

auto output_hint_allows_linear_block_image(std::string const &hint) -> bool;

auto find_linear_block_image_for_harvest(std::filesystem::path const &root_path,
                                         std::uint64_t block_size) -> std::optional<std::filesystem::path>;

auto plist_integer_value_for_harvest(std::filesystem::path const &plist_path,
                                     char const *key,
                                     JsonValue &diagnostics) -> std::optional<long long>;

auto parse_hex_band_name(std::string const &name) -> std::optional<std::uint64_t>;

auto analyze_sparsebundle_for_leaf_harvest(std::string const &output_directory,
                                           std::uint64_t block_size,
                                           std::string const &output_format_hint) -> SparsebundleHarvestGeometry;

auto directory_record_dedupe_key(DecodedDirectoryRecord const &record) -> std::string;

auto harvest_probe_checksum_valid(JsonValue const &probe) -> bool;

auto harvest_probe_type_is_btree(JsonValue const &probe) -> bool;

auto harvest_probe_object_header_field(JsonValue const &probe,
                                       char const *field,
                                       std::string const &fallback = {}) -> std::string;
auto harvest_probe_object_header_int_field(JsonValue const &probe,
                                           char const *field,
                                           long long fallback = 0) -> long long;
auto fs_tree_node_summary_json(std::uint64_t paddr,
                               SparsebundleHarvestBand const &band,
                               std::uint64_t block_index_in_band,
                               std::uint64_t block_size,
                               JsonValue const &probe) -> JsonValue;
auto record_source_to_json(HarvestedRecordSource const &source) -> JsonValue;
auto record_source_is_newer(HarvestedRecordSource const &candidate,
                            HarvestedRecordSource const &current) -> bool;
auto make_record_source(std::uint64_t node_xid,
                        std::uint64_t node_oid,
                        std::uint64_t paddr,
                        SparsebundleHarvestBand const &band,
                        std::uint64_t offset,
                        BtreeNode const &node,
                        std::uint64_t sequence) -> HarvestedRecordSource;
auto build_deduped_fsroot_versions(std::vector<HarvestedInodeVersion> const &inode_versions,
                                   std::vector<HarvestedDirectoryRecordVersion> const &directory_versions,
                                   std::uint64_t skipped_record_count,
                                   std::uint64_t malformed_record_count) -> DedupedFsrootVersions;
auto build_deduped_fsroot_versions(SlurpFsrootLeafScanResult const &scan_result) -> DedupedFsrootVersions;
auto version_index_summary_json(SlurpFsrootLeafScanResult const &scan_result,
                                DedupedFsrootVersions const &deduped) -> JsonValue;

auto harvested_node_version_to_json(ScannedFsTreeNodeVersion const &version) -> JsonValue;
auto harvested_inode_version_to_json(HarvestedInodeVersion const &version) -> JsonValue;
auto harvested_directory_record_version_to_json(HarvestedDirectoryRecordVersion const &version) -> JsonValue;
auto parse_record_source_json(JsonValue const &json) -> HarvestedRecordSource;
auto parse_inode_json(JsonValue const &json) -> DecodedInode;
auto parse_directory_record_json(JsonValue const &json) -> DecodedDirectoryRecord;
auto scan_result_to_index_json(SlurpFsrootLeafHarvestInput const &input,
                               SlurpFsrootLeafScanResult const &scan_result,
                               std::string const &index_artifact_path) -> JsonValue;
auto index_json_to_scan_result(JsonValue const &index_json,
                               SlurpFsrootLeafHarvestInput &input,
                               SlurpFsrootLeafScanResult &scan_result,
                               std::string &error) -> bool;
auto run_slurp_fsroot_leaf_scan(SlurpFsrootLeafHarvestInput const &input,
                                SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                std::unordered_set<std::string> const *band_name_filter = nullptr)
    -> SlurpFsrootLeafScanResult;
auto run_slurp_fsroot_leaf_harvest_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                    SlurpFsrootLeafScanResult const &scan_result,
                                                    SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue;
auto run_slurp_fsroot_leaf_harvest_impl(SlurpFsrootLeafHarvestInput const &input,
                                        SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue;
auto source_xid_delta(HarvestedRecordSource const *left,
                      HarvestedRecordSource const *right) -> std::uint64_t;
auto make_empty_bounded_bucket(std::uint64_t sample_limit) -> JsonValue;
auto append_bounded_sample(JsonValue &bucket, JsonValue const &item) -> void;
auto version_index_summary_json(SlurpFsrootLeafScanResult const &scan_result,
                                DedupedFsrootVersions const &deduped) -> JsonValue;
auto path_provenance_item_json(FlatPathItem const &item,
                               DedupedFsrootVersions const &deduped) -> JsonValue;
auto run_slurp_fsroot_leaf_provenance_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                       SlurpFsrootLeafScanResult const &scan_result,
                                                       SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue;
auto run_slurp_fsroot_leaf_provenance_impl(SlurpFsrootLeafHarvestInput const &input,
                                           SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue;
auto emit_current_view_selection_event(CurrentViewSelectionControl const *control,
                                       std::string const &phase,
                                       std::string const &status,
                                       std::string const &message,
                                       ReachableLeafSelection const *selection,
                                       std::size_t pending_node_count = 0,
                                       FlatPathList const *flat_paths = nullptr) -> void;

auto current_view_selection_deadline_reached(CurrentViewSelectionControl const *control) -> bool;

auto build_fs_tree_node_index(SlurpFsrootLeafScanResult const &scan_result) -> FsTreeNodeIndex;

auto build_fsroot_record_paddr_index(SlurpFsrootLeafScanResult const &scan_result) -> FsrootRecordPaddrIndex;

auto find_scanned_node_version_exact(FsTreeNodeIndex const &index,
                                     HarvestedRecordSource const &source) -> ScannedFsTreeNodeVersion const *;

auto append_unresolved_child_sample(JsonValue &samples,
                                    ChildNodeResolution const &resolution,
                                    char const *reason) -> void;

auto node_branch_entries_view(ScannedFsTreeNodeVersion const &node) -> std::vector<FsTreeBranchEntry>;

auto resolve_child_node_version(FsTreeNodeIndex const &index,
                                std::uint64_t oid,
                                std::uint64_t root_xid,
                                std::uint64_t volume_xid) -> ChildNodeResolution;

auto collect_branch_child_resolutions(ScannedFsTreeNodeVersion const &current,
                                      FsTreeNodeIndex const &index,
                                      std::uint64_t root_xid,
                                      std::uint64_t volume_xid) -> std::vector<ChildNodeResolution>;

auto collect_reachable_leaf_selection(ScannedFsTreeNodeVersion const &root_node,
                                      FsTreeNodeIndex const &index,
                                      std::uint64_t volume_xid,
                                      CurrentViewSelectionControl *selection_control = nullptr,
                                      SlurpCurrentViewLimits limits = {}) -> ReachableLeafSelection;

auto summarize_root_directory_diagnostics(FlatPathList const &flat_paths,
                                          DedupedFsrootVersions const &deduped) -> JsonValue;

auto evaluate_current_view_candidate(SlurpFsrootLeafScanResult const &scan_result,
                                     ScannedFsTreeNodeVersion const &root_node,
                                     VolumeSuperblock const &harvested_volume,
                                     FsTreeNodeIndex const &index,
                                     std::uint64_t volume_xid,
                                     FsrootRecordPaddrIndex const *record_index = nullptr,
                                     CurrentViewSelectionControl *selection_control = nullptr,
                                     SlurpCurrentViewLimits limits = {}) -> CurrentViewCandidateData;

auto current_view_candidate_summary_json(CurrentViewCandidateData const &candidate) -> JsonValue;

auto current_view_candidate_is_better(CurrentViewCandidateData const &left,
                                      CurrentViewCandidateData const &right) -> bool;

auto current_view_candidate_is_good_enough(CurrentViewCandidateData const &candidate,
                                           std::uint64_t newest_root_xid) -> bool;

auto select_best_current_view_candidate(SlurpFsrootLeafScanResult const &scan_result,
                                        VolumeSuperblock const &harvested_volume,
                                        FsTreeNodeIndex const &node_index,
                                        std::uint64_t volume_xid,
                                        JsonValue *candidate_summaries,
                                        CurrentViewSelectionControl *selection_control = nullptr,
                                        std::string *selection_error = nullptr,
                                        SlurpCurrentViewLimits limits = {}) -> std::optional<CurrentViewCandidateData>;

auto open_live_volume_omap_context(SlurpFsrootLeafHarvestInput const &input) -> LiveVolumeOmapContext;

auto append_live_supplement_sample(JsonValue &samples,
                                   JsonValue const &sample) -> void;

auto run_live_current_view_supplement(SlurpFsrootLeafHarvestInput const &input,
                                      SlurpFsrootLeafScanResult const &base_scan_result,
                                      CurrentViewCandidateData const &selected_candidate,
                                      SlurpCurrentViewLimits limits = {}) -> LiveSupplementResult;

auto run_slurp_fsroot_current_view_from_scan_result(SlurpFsrootLeafHarvestInput const &input,
                                                    SlurpFsrootLeafScanResult const &scan_result,
                                                    SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                                    std::optional<std::chrono::seconds> timeout,
                                                    SlurpCurrentViewLimits limits = {})
    -> JsonValue;

auto first_u64_from_key_hex(std::string const &key_hex) -> std::optional<std::uint64_t>;

auto append_private_namespace_sample(JsonValue &samples, JsonValue const &sample) -> void;

auto run_slurp_fsroot_private_namespace_study_from_scan_result(
    SlurpFsrootLeafHarvestInput const &input,
    SlurpFsrootLeafScanResult const &scan_result,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
    SlurpCurrentViewLimits limits = {}) -> JsonValue;

auto run_slurp_fsroot_current_view_impl(SlurpFsrootLeafHarvestInput const &input,
                                        SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                        std::optional<std::chrono::seconds> timeout,
                                        SlurpCurrentViewLimits limits = {}) -> JsonValue;

auto run_slurp_fsroot_index_build_impl(SlurpFsrootLeafHarvestInput const &input,
                                       SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                       std::string const &index_artifact_path) -> JsonValue;

auto run_slurp_fsroot_leaf_harvest_from_index_impl(JsonValue const &index_json,
                                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue;

auto run_slurp_fsroot_leaf_provenance_from_index_impl(JsonValue const &index_json,
                                                      SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue;

auto run_slurp_fsroot_current_view_from_index_impl(JsonValue const &index_json,
                                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                                   std::optional<std::chrono::seconds> timeout,
                                                   SlurpCurrentViewLimits limits = {})
    -> JsonValue;

auto slurp_fsroot_index_matches_source_impl(JsonValue const &index_json,
                                            SlurpFsrootLeafHarvestInput const &input,
                                            std::string &error) -> bool;

auto run_slurp_fsroot_private_namespace_study_from_index_impl(
    JsonValue const &index_json,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
    SlurpCurrentViewLimits limits = {}) -> JsonValue;

auto parse_container_context(ResolvedPath const &resolved,
                             std::optional<ReadHandle> existing_handle,
                             ContainerParseContext &context,
                             std::string &error,
                             std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                             std::optional<std::size_t> max_traversal_nodes = kDefaultMaximumTraversalNodes,
                             std::optional<std::size_t> max_checkpoint_descriptor_blocks = kMaximumCheckpointDescriptorBlocks,
                             std::size_t max_omap_depth = kDefaultMaximumOmapDepth) -> bool;

auto read_volume_superblock_from_container(ContainerParseContext const &context,
                                           std::uint64_t volume_oid,
                                           OmapLookupResult &volume_lookup,
                                           VolumeSuperblock &volume_superblock,
                                           std::string &error,
                                           std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                                           std::size_t max_omap_depth = kDefaultMaximumOmapDepth) -> bool;

auto enumerate_raw_disk_candidates() -> std::vector<ResolvedPath>;

auto reverse_resolve_volume_container(std::string const &volume_uuid,
                                      ResolvedPath const &volume_resolved,
                                      JsonValue &diagnostics,
                                      std::string &blocked_reason,
                                      std::string &error,
                                      DiagnosticCheckpoint const *checkpoint,
                                      std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                                      std::optional<std::size_t> max_traversal_nodes = kDefaultMaximumTraversalNodes,
                                      std::optional<std::size_t> max_checkpoint_descriptor_blocks = kMaximumCheckpointDescriptorBlocks,
                                      std::size_t max_omap_depth = kDefaultMaximumOmapDepth)
    -> std::optional<VolumeContainerMatch>;

auto enter_volume_via_container(std::string const &volume_uuid,
                                ResolvedPath const &resolved,
                                JsonValue::Object &root,
                                std::optional<std::uint64_t> &selected_volume_oid,
                                ContainerParseContext &parse_context,
                                std::string &error,
                                DiagnosticCheckpoint const *checkpoint = nullptr,
                                std::optional<std::chrono::steady_clock::time_point> const &deadline = std::nullopt,
                                std::optional<std::size_t> max_traversal_nodes = kDefaultMaximumTraversalNodes,
                                std::optional<std::size_t> max_checkpoint_descriptor_blocks = kMaximumCheckpointDescriptorBlocks,
                                std::size_t max_omap_depth = kDefaultMaximumOmapDepth) -> bool;

auto select_latest_checkpoint_superblock(ReadHandle const &handle,
                                         NxSuperblock const &seed,
                                         JsonValue::Array &scan_log,
                                         std::optional<CheckpointMapSummary> &selected_checkpoint_map,
                                         std::optional<std::size_t> max_checkpoint_descriptor_blocks = kMaximumCheckpointDescriptorBlocks) -> NxSuperblock;


}  // namespace apfs_poc::ondisk_internal
