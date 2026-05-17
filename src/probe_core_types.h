#pragma once

#include "apfs_api_scenario.h"
#include "artifact_writer.h"
#include "directory_structure.h"
#include "external_command.h"
#include "ondisk.h"
#include "probe.h"
#include "probe_util.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CommonCrypto/CommonDigest.h>
#include <IOKit/IOKitLib.h>

#include <sys/wait.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <mach/mach_error.h>
#include <mach/mach.h>
#include <dlfcn.h>
#include <uuid/uuid.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace apfs_poc::probe_internal {


constexpr std::string_view kFrameworkPath = "/System/Library/PrivateFrameworks/APFS.framework/Versions/A/APFS";

constexpr std::string_view kFrameworkCompatPath = "/System/Library/PrivateFrameworks/APFS.framework/APFS";

constexpr std::string_view kFrameworkLinkPath = "/System/Library/PrivateFrameworks/APFS.framework";

using APFSVolumeRoleFn = int (*)(const char *device, short *role, CFMutableArrayRef *details);

using APFSGetVolumeGroupIDFn = int (*)(const char *device, uuid_t uuid);

using APFSExtendedSpaceInfoFn = int (*)(const char *device, CFDictionaryRef dict);

using APFSVolumeInfoForUnmountedDiskFn = int (*)(const char *device, CFDictionaryRef dict);

using APFSStatisticsProcessContainerFn = int (*)(io_service_t container, int include_extended, CFMutableDictionaryRef output, void *reserved);

using APFSStreamCreatePrepareFn = int (*)(void *input, void *state_slot_a, void *state_slot_b, void *options, void **stream);

using APFSStreamCreateReadFn = int (*)(void *stream, void *buffer, int length, void *result_out);

using APFSStreamCreateEstimateProgressFn = int (*)(void *stream, double *progress_out);

using APFSStreamCreateFinishFn = int (*)(void *stream);

using APFSStreamRestorePrepareFn = int (*)(void *input, void *buffer, std::uint64_t length, void *options, void **stream);

using APFSStreamRestoreWriteFn = int (*)(void *stream, void *buffer, std::uint64_t length, unsigned char *finished_out);

using APFSStreamRestoreFinishFn = int (*)(void *stream, int finalize_flag);

using APFSVolumeCreateFn = int (*)(char const *device, CFDictionaryRef options);

using APFSVolumeInfoObjectFn = int (*)(void *device, void *output);

using APFSVolumePayloadGetOutSizeFn = int (*)(void *device, void **payload_out, std::size_t *length_inout);

using APFSVolumePayloadGetOutU64Fn = int (*)(void *device, void **payload_out, std::uint64_t *length_inout);

using APFSVolumePayloadGetBufferSizeFn = int (*)(void *device, void *buffer, std::size_t *length_inout);

using APFSVolumePayloadGetBufferU64Fn = int (*)(void *device, void *buffer, std::uint64_t *length_inout);

using APFSVolumePayloadGetCfOutFn = int (*)(void *device, CFTypeRef *payload_out);

using APFSVolumeGetVEKStateFn = int (*)(void *device, std::uint8_t *state_a_out, std::uint8_t *state_b_out);

using APFSVolumeListCFUUIDsOfUnlockRecordsFn = int (*)(char const *device, void *output);

using APFSVolumeGetUnlockRecordFn = int (*)(char const *device, void const *unlock_record, void *output);

using APFSVolumeUnlockGetUnlockRecordStateFn = int (*)(char const *device, void const *unlock_record, void *output);

using APFSVolumeUnlockUnlockRecordWithOptionsFn =
    int (*)(char const *device, void const *unlock_record, CFDataRef passphrase, CFDictionaryRef options);

using APFSFirmlinksGetFn = int (*)(void *device, void *output);

using APFSStitchVolumeGroupFn = int (*)(char const *bsd_name);

struct FrameworkSession {
    void *handle = nullptr;
    std::string error;
};

class ScopedIoObject {
public:
    ScopedIoObject() = default;
    explicit ScopedIoObject(io_object_t object) : object_(object) {}

    ScopedIoObject(ScopedIoObject const &) = delete;
    auto operator=(ScopedIoObject const &) -> ScopedIoObject & = delete;

    ScopedIoObject(ScopedIoObject &&other) noexcept : object_(other.release()) {}

    auto operator=(ScopedIoObject &&other) noexcept -> ScopedIoObject & {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    ~ScopedIoObject() {
        reset();
    }

    [[nodiscard]] auto get() const -> io_object_t {
        return object_;
    }

    [[nodiscard]] auto valid() const -> bool {
        return object_ != IO_OBJECT_NULL;
    }

    auto reset(io_object_t object = IO_OBJECT_NULL) -> void {
        if (object_ != IO_OBJECT_NULL) {
            IOObjectRelease(object_);
        }
        object_ = object;
    }

    auto release() -> io_object_t {
        io_object_t released = object_;
        object_ = IO_OBJECT_NULL;
        return released;
    }

private:
    io_object_t object_ = IO_OBJECT_NULL;
};

enum class StreamApiKind {
    CreatePrepare,
    CreateRead,
    CreateEstimateProgress,
    CreateFinish,
    RestorePrepare,
    RestoreWrite,
    RestoreFinish,
};

enum class VolumeCreateApiKind {
    Create,
    CreateForMSU,
};

enum class VolumeInfoApiKind {
    InfoForUnmountedDisk,
};

enum class VolumeInfoSecondArgKind {
    Null,
    MutableDictionary,
    MutableDictionaryOutSlot,
    CfTypeOutSlot,
    CfDictionaryOutSlot,
    RawOutSlot,
};

enum class PayloadApiKind {
    VolumePayloadGet,
};

enum class VekStateApiKind {
    VolumeGetVEKState,
};

enum class UnlockApiKind {
    VolumeGetUnlockRecord,
    VolumeUnlockUnlockRecordWithOptions,
    VolumeUnlockGetUnlockRecordState,
};

enum class UnlockRecordArgKind {
    ListedUuidBytes,
    ListedUuidString,
    ListedCfUuid,
    ZeroUuidBytes,
};

enum class UnlockStateOutputKind {
    ByteSlot,
    U32Slot,
    U64Slot,
    RawOutSlot,
    CfTypeOutSlot,
    CfDictionaryOutSlot,
};

enum class UnlockRecordOutputKind {
    ByteSlot,
    U32Slot,
    U64Slot,
    RawOutSlot,
    CfTypeOutSlot,
    CfDataOutSlot,
    CfDictionaryOutSlot,
    MutableData,
    MutableDataOutSlot,
};

enum class UnlockRecordKind {
    Null,
    EmptyCString,
    ZeroUuidBytes,
    MountedVolumeUuidBytes,
    ListedUnlockRecordUuidBytes,
    RetrievedUnlockRecordBlob,
};

enum class UnlockPassphraseKind {
    Null,
    EmptyCfData,
    PasswordLiteralCfData,
};

enum class UnlockOptionsKind {
    Null,
    EmptyDictionary,
};

enum class UnlockListOutputKind {
    MutableArray,
    MutableArrayOutSlot,
    CfTypeOutSlot,
    CfArrayOutSlot,
    RawOutSlot,
};

enum class PayloadInputKind {
    CStringBsdName,
    CStringDevicePath,
    CFStringBsdName,
    CFStringDevicePath,
};

enum class PayloadCallKind {
    OutPointerSizeTLength,
    OutPointerU64Length,
    BufferSizeTLength,
    BufferU64Length,
    CfTypeOutSlot,
};

enum class FirmlinkApiKind {
    GetFirmlinks,
    StitchVolumeGroup,
};

enum class FirmlinkInputKind {
    CStringBsdName,
    CStringDevicePath,
    CFStringBsdName,
    CFStringDevicePath,
};

enum class FirmlinkOutputKind {
    Null,
    MutableDictionary,
    MutableDictionaryOutSlot,
    CfTypeOutSlot,
    CfArrayOutSlot,
    RawOutSlot,
};

class ScopedIoConnect {
public:
    ScopedIoConnect() = default;
    explicit ScopedIoConnect(io_connect_t connect) : connect_(connect) {}

    ScopedIoConnect(ScopedIoConnect const &) = delete;
    auto operator=(ScopedIoConnect const &) -> ScopedIoConnect & = delete;

    ScopedIoConnect(ScopedIoConnect &&other) noexcept : connect_(other.release()) {}

    auto operator=(ScopedIoConnect &&other) noexcept -> ScopedIoConnect & {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    ~ScopedIoConnect() {
        reset();
    }

    [[nodiscard]] auto get() const -> io_connect_t {
        return connect_;
    }

    [[nodiscard]] auto valid() const -> bool {
        return connect_ != IO_OBJECT_NULL;
    }

    auto reset(io_connect_t connect = IO_OBJECT_NULL) -> void {
        if (connect_ != IO_OBJECT_NULL) {
            IOServiceClose(connect_);
        }
        connect_ = connect;
    }

    auto release() -> io_connect_t {
        io_connect_t released = connect_;
        connect_ = IO_OBJECT_NULL;
        return released;
    }

private:
    io_connect_t connect_ = IO_OBJECT_NULL;
};

enum class AbiApiKind {
    ExtendedSpaceInfo,
    VolumeInfoForUnmountedDisk,
};

enum class AbiArg2Kind {
    Null,
    MutableDictionary,
    MutableDictionaryOutSlot,
    RawOutPointerSlot,
    CfTypeOutSlot,
    CfDictionaryOutSlot,
    RawBuffer256,
    RawBuffer512,
    RawBuffer1024,
    RawBuffer256Slot,
    RawBuffer512Slot,
    RawBuffer1024Slot,
    RawBuffer256WithLengthSlot,
    RawBuffer512WithLengthSlot,
    RawBuffer1024WithLengthSlot,
};

struct RawBufferWithLength {
    std::uint8_t *buffer = nullptr;
    std::size_t length = 0;
};

struct AbiCaseSpec {
    std::string device_name;
    AbiApiKind api_kind;
    std::string api_name;
    std::string first_argument_kind;
    std::string first_argument_value;
    AbiArg2Kind second_argument_kind;
    std::string second_argument_name;
};

struct UnlockRecordCandidate {
    UnlockRecordKind kind = UnlockRecordKind::Null;
    std::vector<std::uint8_t> bytes;
    std::string description;
    std::string source;
};

constexpr std::string_view kSlurpApfsMetaPath =
    "/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta";

constexpr std::string_view kFsckApfsPath =
    "/System/Library/Filesystems/apfs.fs/Contents/Resources/fsck_apfs";

constexpr std::string_view kStorageKitdPath = "/usr/libexec/storagekitd";

constexpr std::string_view kApfsdPath = "/usr/libexec/apfsd";

struct DerNode {
    std::size_t offset = 0;
    std::size_t header_length = 0;
    std::size_t content_length = 0;
    std::uint8_t tag = 0;
    int tag_class = 0;
    bool constructed = false;
    int tag_number = 0;
    std::vector<DerNode> children;
};

struct ContainerLookupResult {
    ScopedIoObject service;
    JsonValue detail = JsonValue::object();
};

struct StreamCreateScenarioState {
    std::vector<std::uint8_t> state_slot_a = std::vector<std::uint8_t>(32, 0);
    std::vector<std::uint8_t> state_slot_b = std::vector<std::uint8_t>(32, 0);
    void *stream_handle = nullptr;
    std::vector<std::uint8_t> chunk_buffer = std::vector<std::uint8_t>(4096, 0x41);
    std::vector<std::uint8_t> chunk_result = std::vector<std::uint8_t>(64, 0);
    double progress = 0.0;
};

struct StreamRestoreScenarioState {
    void *stream_handle = nullptr;
    std::vector<std::uint8_t> chunk_buffer = std::vector<std::uint8_t>(4096, 0x42);
    unsigned char finished = 0;
};

struct VolumeCreateKeyResolution {
    std::string symbol_name;
    std::string fallback_literal;
    CFStringRef key = nullptr;
    bool owns_key = false;
    JsonValue observation = JsonValue::object();
};

struct ApiStringInputStorage {
    std::vector<char> c_string;
    CFStringRef cf_string = nullptr;

    ~ApiStringInputStorage() {
        if (cf_string != nullptr) {
            CFRelease(cf_string);
        }
    }
};

struct RetrievedUnlockRecordBlob {
    std::vector<std::uint8_t> bytes;
    JsonValue classification = JsonValue::object();
    std::string source_output_kind;
};

struct UnlockRecordArgumentStorage {
    std::vector<std::uint8_t> byte_storage;
    std::vector<char> string_storage;
    CFUUIDRef cf_uuid = nullptr;
    CFStringRef cf_string = nullptr;

    ~UnlockRecordArgumentStorage() {
        if (cf_uuid != nullptr) {
            CFRelease(cf_uuid);
        }
        if (cf_string != nullptr) {
            CFRelease(cf_string);
        }
    }
};

struct CryptoConnectionDeviceCandidate {
    std::string source;
    std::string raw;
    std::string bsd_name;
};

struct SlurpTSourceArtifact {
    bool ready = false;
    std::string error;
    std::string artifact_path;
    std::string mounted_device;
    std::string mount_path;
    std::string container_device;
    std::string container_path;
    std::string output_directory;
    std::string output_format_kind;
    std::string source_status;
    std::uint64_t block_size = 0;
    std::uint64_t selected_volume_oid = 0;
    std::uint64_t volume_xid = 0;
    std::uint64_t root_tree_oid = 0;
    std::uint64_t root_tree_paddr = 0;
    std::uint64_t volume_superblock_paddr = 0;
    std::uint64_t omap_paddr = 0;
    std::uint64_t omap_oid = 0;
    std::uint64_t incompatible_features = 0;
    std::string volume_uuid;
    std::string volume_name;
    JsonValue first_valid_metadata_block = JsonValue();
    JsonValue summary = JsonValue::object();
};

enum class SlurpHelperOutputMode {
    Sparsebundle,
    SparseDmg,
    StdoutRecon,
    RawOutputRecon,
};

struct SparsebundleBlockRead {
    bool ok = false;
    std::string error;
    std::uint64_t paddr = 0;
    std::uint64_t block_size = 0;
    std::uint64_t band_index = 0;
    std::string band_name;
    std::filesystem::path band_path;
    std::uint64_t block_index_in_band = 0;
    std::uint64_t offset = 0;
    std::uintmax_t band_file_size = 0;
    std::vector<std::uint8_t> bytes;
};

struct LinearImageBlockRead {
    bool ok = false;
    std::string error;
    std::uint64_t paddr = 0;
    std::uint64_t block_size = 0;
    std::filesystem::path image_path;
    std::uint64_t offset = 0;
    std::uintmax_t image_size = 0;
    std::vector<std::uint8_t> bytes;
};

struct SlurpHelperProbeConfig {
    ApfsApiScenario scenario;
    char const *primary_mode_flag;
    bool allow_container_fallback;
    bool append_unknown_password_flag = false;
    SlurpHelperOutputMode output_mode = SlurpHelperOutputMode::Sparsebundle;
    std::size_t capture_limit = kExternalCaptureLimit;
    std::optional<std::chrono::seconds> timeout;
    std::optional<std::string> slurp_output_parent_directory;
    bool checkpoint_enabled = false;
};

auto slurp_helper_artifact_filename(std::string const &device_name, ApfsApiScenario scenario) -> std::string;

struct SlurpProbeCheckpointWriter {
    std::string device_name;
    std::string password_literal;
    bool password_literal_provided = false;
    std::string artifact_directory;
    ApfsApiScenario scenario = ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe;
    bool checkpoint_enabled = false;
    std::chrono::steady_clock::time_point started_at = std::chrono::steady_clock::now();

    auto append_phase(JsonValue &child_result,
                      std::string const &phase,
                      std::string const &status,
                      std::string const &message = {},
                      JsonValue const &details = JsonValue()) const -> void {
        auto &root = child_result.as_object();
        root["checkpoint_enabled"] = checkpoint_enabled;
        root["phase"] = phase;
        root["status"] = status;
        JsonValue entry = JsonValue::object();
        auto &entry_object = entry.as_object();
        entry_object["phase"] = phase;
        entry_object["status"] = status;
        entry_object["timestamp_epoch_s"] = now_epoch_seconds();
        entry_object["elapsed_ms"] = static_cast<long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started_at)
                .count());
        if (!message.empty()) {
            entry_object["message"] = message;
        }
        if (!details.is_null()) {
            entry_object["details"] = details;
        }
        if (root.find("stage_log") == root.end()) {
            root["stage_log"] = JsonValue::array();
        }
        root["stage_log"].as_array().push_back(std::move(entry));
        if (checkpoint_enabled) {
            write(child_result);
        }
    }

    auto flush(JsonValue &child_result) const -> void {
        child_result.as_object()["checkpoint_enabled"] = checkpoint_enabled;
        if (checkpoint_enabled) {
            write(child_result);
        }
    }

    auto write(JsonValue const &child_result) const -> void {
        JsonValue payload = JsonValue::object();
        auto &root = payload.as_object();
        std::string const scenario_name = apfs_api_scenario_name(scenario);
        root["command"] = "apfs-api";
        root["device"] = device_name;
        root["api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
        root["scenario"] = scenario_name;
        if (password_literal_provided) {
            root["password_literal"] = password_literal;
            root["password_literal_provided"] = true;
        }
        root["timestamp_epoch_s"] = now_epoch_seconds();
        root["artifact_directory"] = artifact_directory;
        root["checkpoint_enabled"] = checkpoint_enabled;
        root["status"] = child_result.as_object().at("status").string_or("running");
        root["blocked"] = root["status"].string_or() == "blocked";
        root["blocked_reasons"] = JsonValue::array();
        std::string const filename = slurp_helper_artifact_filename(device_name, scenario);

        JsonValue runtime_case = JsonValue::object();
        auto &runtime_object = runtime_case.as_object();
        runtime_object["status"] = root["status"];
        runtime_object["api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
        runtime_object["scenario"] = scenario_name;
        runtime_object["device"] = device_name;
        runtime_object["parsed_child_result"] = child_result;
        root["runtime_case"] = std::move(runtime_case);

        try {
            (void)stamp_and_write_json_artifact(payload, artifact_directory, filename);
        } catch (...) {
            // Checkpoints are best-effort; the final stdout path still reports the result.
        }
    }
};

}  // namespace apfs_poc::probe_internal
