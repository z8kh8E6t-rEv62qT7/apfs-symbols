#pragma once

#include "directory_structure.h"
#include "ondisk.h"
#include "probe_util.h"

#include <CoreFoundation/CoreFoundation.h>

#include <fcntl.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace apfs_poc::ondisk_internal {

constexpr std::uint32_t kApfsObjectTypeMask = 0x0000ffffU;

constexpr std::uint32_t kApfsObjectFlagEncrypted = 0x10000000U;

constexpr std::uint32_t kApfsObjectFlagNoHeader = 0x20000000U;

constexpr std::uint32_t kApfsObjectFlagPhysical = 0x40000000U;

constexpr std::uint32_t kApfsObjectFlagEphemeral = 0x80000000U;

constexpr std::uint32_t kObjectTypeNxSuperblock = 0x00000001U;

constexpr std::uint32_t kObjectTypeBtree = 0x00000002U;

constexpr std::uint32_t kObjectTypeBtreeNode = 0x00000003U;

constexpr std::uint32_t kObjectTypeOmap = 0x0000000bU;

constexpr std::uint32_t kObjectTypeCheckpointMap = 0x0000000cU;

constexpr std::uint32_t kObjectTypeVolumeSuperblock = 0x0000000dU;

constexpr std::uint32_t kObjectTypeFsTree = 0x0000000eU;

constexpr std::uint32_t kObjectTypeExtentRefTree = 0x0000000fU;

constexpr std::uint32_t kObjectTypeSnapMetaTree = 0x00000010U;

constexpr std::uint16_t kBtreeNodeRoot = 0x0001U;

constexpr std::uint16_t kBtreeNodeLeaf = 0x0002U;

constexpr std::uint16_t kBtreeNodeFixedKv = 0x0004U;

constexpr std::size_t kObjectHeaderSize = 32;

constexpr std::size_t kBtreeNodeHeaderSize = 24;

constexpr std::size_t kBtreeFooterSize = 40;

constexpr std::size_t kCheckpointMapHeaderSize = 40;

constexpr std::size_t kCheckpointMapEntrySize = 40;

constexpr std::size_t kOmapHeaderSize = 88;

constexpr std::size_t kVolumeNameOffset = 704;

constexpr std::size_t kVolumeNameSize = 256;

constexpr std::size_t kVolumeArrayOffset = 184;

constexpr std::size_t kVolumeArrayCount = 100;

constexpr std::size_t kMaximumCheckpointDescriptorBlocks = 16384;

constexpr std::size_t kDefaultMaximumTraversalNodes = 1000000;

constexpr std::size_t kDefaultMaximumOmapDepth = 256;

constexpr std::uint64_t kTraversalProgressNodeInterval = 1024;

constexpr std::uint64_t kTraversalProgressEntryInterval = 65536;

constexpr auto kTraversalProgressTimeInterval = std::chrono::seconds(2);

constexpr std::uint64_t kOmapProgressStartedInterval = 1024;

constexpr auto kOmapProgressReadStartedInterval = std::chrono::seconds(2);

constexpr auto kOmapProgressWriteInterval = std::chrono::seconds(2);

constexpr std::size_t kInitialProbeSize = 4096;

constexpr std::uint64_t kFsObjIdMask = 0x0fffffffffffffffULL;

constexpr std::uint64_t kFsObjTypeShift = 60;

constexpr std::uint8_t kFsRecordTypeInode = 3;

constexpr std::uint8_t kFsRecordTypeDirectoryRecord = 9;

constexpr std::uint64_t kRootInodeId = 2;

constexpr std::size_t kApfsInodeValueSize = 0x5c;

constexpr std::size_t kApfsDirectoryRecordValueSize = 0x12;

constexpr std::uint32_t kDrecNameLengthMask = 0x000003ffU;

constexpr std::uint32_t kDrecNameHashMask = 0xfffffc00U;

constexpr std::uint32_t kDrecNameHashShift = 10;

constexpr std::uint64_t kApfsIncompatCaseInsensitive = 1ULL << 0;

constexpr std::uint64_t kApfsIncompatNormalizationInsensitive = 1ULL << 3;

constexpr std::uint16_t kModeTypeMask = 0170000U;

constexpr std::uint16_t kModeSocket = 0140000U;

constexpr std::uint16_t kModeSymlink = 0120000U;

constexpr std::uint16_t kModeRegular = 0100000U;

constexpr std::uint16_t kModeBlock = 0060000U;

constexpr std::uint16_t kModeDirectory = 0040000U;

constexpr std::uint16_t kModeCharacter = 0020000U;

constexpr std::uint16_t kModeFifo = 0010000U;

constexpr std::uint8_t kInodeExtTypeDstream = 8;

constexpr std::size_t kDstreamValueSize = 40;

struct ResolvedPath {
    std::string input;
    std::string path;
    bool exists = false;
    bool readable = false;
    bool raw_candidate = false;
    bool is_block_device = false;
    bool is_character_device = false;
    std::string error;
};

struct MountedApfsVolume {
    std::string device_name;
    std::string mount_from;
    std::string mount_on;
    std::string uuid;
    bool uuid_resolved = false;
    std::string uuid_error;
};

struct ReadHandle {
    int fd = -1;

    ReadHandle() = default;
    explicit ReadHandle(int raw_fd) : fd(raw_fd) {}
    ReadHandle(ReadHandle const &) = delete;
    auto operator=(ReadHandle const &) -> ReadHandle & = delete;

    ReadHandle(ReadHandle &&other) noexcept : fd(other.fd) {
        other.fd = -1;
    }

    auto operator=(ReadHandle &&other) noexcept -> ReadHandle & {
        if (this != &other) {
            reset();
            fd = other.fd;
            other.fd = -1;
        }
        return *this;
    }

    ~ReadHandle() {
        reset();
    }

    auto reset() -> void {
        if (fd >= 0) {
            close(fd);
            fd = -1;
        }
    }

    [[nodiscard]] auto valid() const -> bool {
        return fd >= 0;
    }
};

struct BlockReadResult {
    bool ok = false;
    std::vector<std::uint8_t> bytes;
    std::string error;
};

struct ObjectHeader {
    std::uint64_t checksum = 0;
    std::uint64_t oid = 0;
    std::uint64_t xid = 0;
    std::uint32_t type = 0;
    std::uint32_t subtype = 0;
};

struct NxSuperblock {
    ObjectHeader header;
    std::uint32_t block_size = 0;
    std::uint64_t block_count = 0;
    std::string uuid;
    std::uint64_t next_oid = 0;
    std::uint64_t next_xid = 0;
    std::uint32_t xp_desc_blocks_raw = 0;
    std::uint32_t xp_data_blocks_raw = 0;
    std::uint32_t xp_desc_blocks = 0;
    std::uint32_t xp_data_blocks = 0;
    bool xp_desc_tree_backed = false;
    bool xp_data_tree_backed = false;
    std::uint64_t xp_desc_base = 0;
    std::uint64_t xp_data_base = 0;
    std::uint32_t xp_desc_next = 0;
    std::uint32_t xp_data_next = 0;
    std::uint32_t xp_desc_index = 0;
    std::uint32_t xp_desc_len = 0;
    std::uint32_t xp_data_index = 0;
    std::uint32_t xp_data_len = 0;
    std::uint64_t spaceman_oid = 0;
    std::uint64_t omap_paddr = 0;
    std::uint64_t reaper_oid = 0;
    std::uint32_t max_volumes = 0;
    std::vector<std::uint64_t> volume_oids;
};

struct CheckpointMapEntry {
    std::uint32_t object_type = 0;
    std::uint32_t object_subtype = 0;
    std::uint32_t size = 0;
    std::uint64_t fs_oid = 0;
    std::uint64_t oid = 0;
    std::uint64_t paddr = 0;
};

struct CheckpointMapSummary {
    ObjectHeader header;
    std::uint32_t flags = 0;
    std::uint32_t entry_count = 0;
    std::uint64_t physical_block = 0;
    std::vector<CheckpointMapEntry> entries;
};

struct OmapDescriptor {
    ObjectHeader header;
    std::uint32_t flags = 0;
    std::uint32_t snapshot_count = 0;
    std::uint32_t btree_type = 0;
    std::uint32_t snapshot_btree_type = 0;
    std::uint64_t btree_paddr = 0;
    std::uint64_t snapshots_btree_paddr = 0;
    std::uint64_t most_recent_snapshot_oid = 0;
};

struct VolumeSuperblock {
    ObjectHeader header;
    std::uint64_t compatible_features = 0;
    std::uint64_t readonly_features = 0;
    std::uint64_t incompatible_features = 0;
    std::uint64_t reserved_blocks = 0;
    std::uint64_t quota_blocks = 0;
    std::uint16_t meta_crypto_major_version = 0;
    std::uint16_t meta_crypto_minor_version = 0;
    std::uint32_t meta_crypto_flags = 0;
    std::uint32_t meta_crypto_persistent_class = 0;
    std::uint32_t meta_crypto_key_os_version = 0;
    std::uint16_t meta_crypto_key_revision = 0;
    std::uint16_t meta_crypto_unused = 0;
    std::array<std::uint8_t, 20> meta_crypto_raw {};
    std::uint32_t root_tree_type = 0;
    std::uint32_t extentref_tree_type = 0;
    std::uint32_t snap_meta_tree_type = 0;
    std::uint64_t omap_paddr = 0;
    std::uint64_t root_tree_oid = 0;
    std::uint64_t extentref_tree_oid = 0;
    std::uint64_t snap_meta_tree_oid = 0;
    std::uint64_t next_fs_oid = 0;
    std::string uuid;
    std::uint64_t modification_time_ns = 0;
    std::uint64_t volume_flags = 0;
    std::string volume_name;
};

struct BtreeEntry {
    std::vector<std::uint8_t> key;
    std::vector<std::uint8_t> value;
};

struct BtreeNode {
    ObjectHeader header;
    std::uint16_t flags = 0;
    std::uint16_t level = 0;
    std::uint32_t key_count = 0;
    bool has_footer = false;
    std::uint32_t footer_flags = 0;
    std::uint32_t node_size = 0;
    std::uint32_t fixed_key_size = 0;
    std::uint32_t fixed_value_size = 0;
    std::uint32_t max_key_size = 0;
    std::uint32_t max_value_size = 0;
    std::uint64_t total_keys = 0;
    std::uint64_t total_nodes = 0;
    std::vector<BtreeEntry> entries;
};

struct BtreeParseOptions {
    bool has_object_header = true;
    std::uint32_t assumed_subtype = 0;
    std::uint64_t assumed_oid = 0;
    std::uint64_t assumed_xid = 0;
};

struct TreeSummary {
    std::string status = "blocked";
    std::string name;
    std::string child_mode;
    std::uint64_t root_identifier = 0;
    std::uint64_t root_physical_block = 0;
    std::uint64_t traversal_xid = 0;
    std::uint32_t expected_subtype = 0;
    std::uint32_t declared_node_size = 0;
    std::uint64_t footer_total_nodes = 0;
    std::uint64_t footer_total_keys = 0;
    std::uint64_t visited_nodes = 0;
    std::uint64_t visited_branch_nodes = 0;
    std::uint64_t visited_leaf_nodes = 0;
    std::uint64_t visited_entries = 0;
    std::uint32_t max_level = 0;
    std::uint64_t duplicate_node_references = 0;
    std::uint64_t unresolved_child_references = 0;
    std::uint64_t parse_failures = 0;
    bool traversal_node_cap_hit = false;
    bool traversal_node_limit_enabled = true;
    std::uint64_t traversal_node_limit = kDefaultMaximumTraversalNodes;
    std::string error;
};

struct DecodedInode {
    std::uint64_t inode_id = 0;
    std::uint64_t parent_inode_id = 0;
    std::uint64_t private_id = 0;
    std::uint64_t atime_ns = 0;
    std::uint64_t mtime_ns = 0;
    std::uint64_t ctime_ns = 0;
    std::uint64_t birthtime_ns = 0;
    std::uint64_t internal_flags = 0;
    std::uint32_t nlink = 0;
    std::uint32_t write_generation_counter = 0;
    std::uint32_t bsd_flags = 0;
    std::uint32_t uid = 0;
    std::uint32_t gid = 0;
    std::uint16_t mode = 0;
    std::uint64_t logical_size = 0;
    std::uint64_t allocated_size = 0;
    bool allocated_size_present = false;
    std::string kind = "unknown";
    bool raw_xfields_present = false;
};

struct DecodedDirectoryRecord {
    std::uint64_t parent_inode_id = 0;
    std::uint64_t target_inode_id = 0;
    std::string name;
    std::string name_hex;
    std::uint32_t name_hash = 0;
    bool name_hash_present = false;
    std::uint16_t file_type_raw = 0;
    std::string kind_hint = "unknown";
    std::uint64_t date_added_ns = 0;
};

struct FsrootDecodedRecords {
    std::unordered_map<std::uint64_t, DecodedInode> inodes;
    std::vector<DecodedDirectoryRecord> directory_records;
    std::uint64_t skipped_record_count = 0;
    std::uint64_t malformed_record_count = 0;
    bool partial = false;
    std::string partial_reason;
    bool traversal_node_cap_hit = false;
    bool traversal_node_limit_enabled = true;
    std::uint64_t traversal_node_limit = kDefaultMaximumTraversalNodes;
    std::uint64_t visited_nodes = 0;
    std::string status = "ok";
    std::string error;
};

struct FlatPathItem {
    std::string path;
    std::string name;
    std::string name_hex;
    std::string kind = "unknown";
    std::uint64_t inode_id = 0;
    std::uint64_t parent_inode_id = 0;
    std::optional<std::string> parent_path;
    DecodedDirectoryRecord const *directory_record = nullptr;
    DecodedInode const *inode = nullptr;
    bool root_selected = false;
    bool resolved_inode = false;
    bool orphan = false;
    bool cycle_detected = false;
    bool hardlink_like = false;
};

struct FlatPathList {
    std::string status = "blocked";
    std::string selected_volume_uuid;
    std::string selected_volume_name;
    std::uint64_t decoded_inode_count = 0;
    std::uint64_t decoded_drec_count = 0;
    std::uint64_t skipped_record_count = 0;
    bool partial = false;
    std::string partial_reason;
    bool traversal_node_cap_hit = false;
    bool traversal_node_limit_enabled = true;
    std::uint64_t traversal_node_limit = kDefaultMaximumTraversalNodes;
    std::uint64_t visited_nodes = 0;
    std::string error;
    std::vector<FlatPathItem> items;
};

struct OmapLookupResult {
    bool found = false;
    std::uint64_t target_oid = 0;
    std::uint64_t matched_xid = 0;
    std::uint64_t paddr = 0;
    std::uint32_t object_size = 0;
    std::uint32_t object_flags = 0;
    std::string error;
};

struct OmapCachedNode {
    bool block_loaded = false;
    bool parse_attempted = false;
    BlockReadResult block;
    std::optional<BtreeNode> parsed_node;
    std::string parse_error;
};

struct OmapCache {
    std::map<std::uint64_t, OmapCachedNode> nodes_by_paddr;
};

struct OmapSearchState {
    std::uint64_t omap_root_paddr = 0;
    std::uint64_t lookup_xid = 0;
    std::shared_ptr<OmapCache> cache;
};

enum class ChildReferenceMode {
    Physical,
    OmapResolvedOid,
};

enum class RootReferenceMode {
    Physical,
    OmapResolvedOid,
};

struct TraversalNode {
    std::uint64_t physical_block = 0;
    std::uint32_t object_flags = 0;
};

struct ContainerParseContext {
    ReadHandle handle;
    ResolvedPath resolved;
    NxSuperblock initial_superblock;
    NxSuperblock selected_superblock;
    std::optional<CheckpointMapSummary> selected_checkpoint_map;
    OmapDescriptor container_omap;
    TreeSummary container_omap_tree;
    OmapSearchState container_omap_state;
    JsonValue checkpoint_descriptor_scan = JsonValue::array();
};

struct VolumeContainerMatch {
    std::string path;
    std::string device_name;
    std::uint64_t volume_oid = 0;
    ContainerParseContext context;
};

using DiagnosticCheckpoint = std::function<void(std::string const &phase,
                                                std::string const &status,
                                                std::string const &message,
                                                JsonValue const &details)>;

struct TraversalProgress {
    TreeSummary const &summary;
    std::uint64_t pending_nodes = 0;
    std::uint64_t current_physical_block = 0;
};

using TraversalProgressCallback = std::function<void(TraversalProgress const &progress)>;

using FsrootCollectProgressCallback =
    std::function<void(TraversalProgress const &progress, FsrootDecodedRecords const &records)>;

struct OmapLookupProgress {
    std::uint64_t target_oid = 0;
    std::uint64_t lookup_xid = 0;
    std::uint64_t depth = 0;
    std::uint64_t current_omap_physical_block = 0;
    std::uint64_t selected_next_paddr = 0;
    std::uint64_t paddr = 0;
    std::uint64_t matched_xid = 0;
    std::uint64_t key_size = 0;
    std::uint64_t value_size = 0;
    std::uint64_t node_entry_count = 0;
    std::uint64_t scanned_entry_count = 0;
    bool node_is_leaf = false;
    bool selection_found = false;
    std::uint64_t selected_entry_index = 0;
    std::uint64_t selected_key_oid = 0;
    std::uint64_t selected_key_xid = 0;
    bool found = false;
    std::uint32_t object_flags = 0;
    std::uint32_t object_size = 0;
};

using OmapLookupProgressCallback = std::function<void(std::string const &status,
                                                      std::string const &message,
                                                      OmapLookupProgress const &progress)>;

struct OmapEntrySelection {
    BtreeEntry const *entry = nullptr;
    std::uint64_t entry_index = 0;
    std::uint64_t scanned_entry_count = 0;
    std::uint64_t key_oid = 0;
    std::uint64_t key_xid = 0;

    [[nodiscard]] auto found() const -> bool {
        return entry != nullptr;
    }
};

struct SparsebundleHarvestBand {
    std::uint64_t band_index = 0;
    std::string band_name;
    std::filesystem::path band_path;
    std::uintmax_t file_size = 0;
    std::int64_t mtime_sec = 0;
    std::int64_t mtime_nsec = 0;
    std::uint64_t block_count = 0;
};

struct SparsebundleHarvestGeometry {
    bool ok = false;
    std::string error;
    std::string output_format = "sparsebundle";
    std::filesystem::path output_root;
    std::filesystem::path sparsebundle_path;
    std::filesystem::path bands_path;
    std::uint64_t block_size = 0;
    std::uint64_t band_size = 0;
    std::uint64_t blocks_per_band = 0;
    std::vector<SparsebundleHarvestBand> bands;
    JsonValue analysis = JsonValue::object();
};

struct HarvestedRecordSource {
    std::uint64_t source_xid = 0;
    std::uint64_t source_oid = 0;
    std::uint64_t source_paddr = 0;
    std::string band_name;
    std::uint64_t offset = 0;
    std::uint32_t node_level = 0;
    bool node_is_root = false;
    bool node_is_leaf = false;
    std::uint64_t sequence = 0;
};

struct HarvestedInodeVersion {
    DecodedInode inode;
    HarvestedRecordSource source;
};

struct HarvestedDirectoryRecordVersion {
    DecodedDirectoryRecord record;
    HarvestedRecordSource source;
};

struct FsTreeBranchEntry {
    std::string key_hex;
    std::uint64_t child_oid = 0;
};

struct ScannedFsTreeNodeVersion {
    HarvestedRecordSource source;
    std::vector<std::uint64_t> child_oids;
    std::vector<FsTreeBranchEntry> branch_entries;
};

struct SlurpFsrootLeafScanResult {
    bool ok = false;
    std::string error;
    bool hashed_names = false;
    JsonValue sparsebundle_analysis = JsonValue::object();
    JsonValue scan_summary = JsonValue::object();
    JsonValue band_manifest = JsonValue::array();
    JsonValue band_reuse = JsonValue::object();
    JsonValue candidate_root_nodes = JsonValue::array();
    JsonValue target_root_tree_oid_hits = JsonValue::array();
    std::vector<ScannedFsTreeNodeVersion> node_versions;
    std::vector<HarvestedInodeVersion> inode_versions;
    std::vector<HarvestedDirectoryRecordVersion> directory_versions;
};

struct DedupedFsrootVersions {
    FsrootDecodedRecords records;
    std::unordered_map<std::uint64_t, HarvestedInodeVersion> latest_inodes;
    std::unordered_map<std::string, HarvestedDirectoryRecordVersion> latest_directory_records;
    std::unordered_map<std::uint64_t, std::uint64_t> inode_version_counts;
    std::unordered_map<std::string, std::uint64_t> directory_record_version_counts;
};

using FsTreeNodeIndex = std::unordered_map<std::uint64_t, std::vector<ScannedFsTreeNodeVersion const *>>;

struct FsrootRecordPaddrIndex {
    std::unordered_map<std::uint64_t, std::vector<HarvestedInodeVersion const *>> inode_versions_by_paddr;
    std::unordered_map<std::uint64_t, std::vector<HarvestedDirectoryRecordVersion const *>> drec_versions_by_paddr;
};

constexpr std::chrono::seconds kCurrentViewSelectionProgressInterval = std::chrono::seconds(5);

constexpr std::uint64_t kCurrentViewSelectionProgressNodeInterval = 16384;

struct CurrentViewSelectionControl {
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback = nullptr;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    SlurpCurrentViewLimits limits;
    std::chrono::steady_clock::time_point next_progress_time =
        std::chrono::steady_clock::now() + kCurrentViewSelectionProgressInterval;
    std::uint64_t candidate_index = 0;
    std::uint64_t candidate_count = 0;
    std::uint64_t current_root_oid = 0;
    std::uint64_t current_root_xid = 0;
};

struct ReachableLeafSelection {
    bool ok = true;
    std::string error;
    bool timed_out = false;
    std::uint64_t visited_node_count = 0;
    std::uint64_t visited_leaf_node_count = 0;
    std::uint64_t unresolved_child_reference_count = 0;
    std::uint64_t duplicate_node_references = 0;
    std::uint64_t relaxed_future_version_reference_count = 0;
    std::uint64_t missing_from_index_child_reference_count = 0;
    std::uint64_t same_oid_branch_overlay_count = 0;
    std::uint64_t alternate_child_resolution_count = 0;
    bool reachable_node_cap_hit = false;
    bool reachable_node_limit_enabled = true;
    std::uint64_t reachable_node_limit = 1000000;
    std::unordered_set<std::uint64_t> reachable_leaf_paddrs;
    std::vector<std::uint64_t> reachable_leaf_paddr_sequence;
    std::vector<std::uint64_t> missing_child_oids;
    JsonValue unresolved_child_samples = JsonValue::array();
};

struct CurrentViewCandidateData {
    HarvestedRecordSource root_source;
    ReachableLeafSelection reachable;
    std::uint64_t filtered_inode_version_count = 0;
    std::uint64_t filtered_drec_version_count = 0;
    DedupedFsrootVersions deduped;
    FlatPathList flat_paths;
    JsonValue root_directory_diagnostics = JsonValue::object();
};

struct LiveVolumeOmapContext {
    bool ok = false;
    std::string status = "blocked";
    std::string error;
    std::string blocked_reason;
    ReadHandle handle;
    std::uint64_t block_size = 0;
    std::uint64_t volume_xid = 0;
    OmapSearchState omap_state {
        .omap_root_paddr = 0,
        .lookup_xid = 0,
        .cache = std::make_shared<OmapCache>(),
    };
    JsonValue diagnostics = JsonValue::object();
};

struct LiveSupplementResult {
    JsonValue diagnostics = JsonValue::object();
    std::vector<ScannedFsTreeNodeVersion> node_versions;
    std::vector<HarvestedInodeVersion> inode_versions;
    std::vector<HarvestedDirectoryRecordVersion> directory_versions;
};

struct ChildNodeResolution {
    ScannedFsTreeNodeVersion const *selected = nullptr;
    bool used_relaxed_future_version = false;
    bool missing_from_index = false;
    bool used_same_oid_branch_overlay = false;
    bool used_alternate_child_resolution = false;
    std::uint64_t child_oid = 0;
    std::uint64_t min_source_xid = 0;
    std::uint64_t max_source_xid = 0;
    std::uint64_t version_count = 0;
    std::string key_identity;
};


}  // namespace apfs_poc::ondisk_internal
