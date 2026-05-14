#include "probe.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#include <sys/wait.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <mach/mach_error.h>
#include <signal.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <uuid/uuid.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace apfs_poc {

namespace {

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

auto gather_mounts_for_device(std::string const &device_name) -> JsonValue;
auto observe_cf_pointer(CFTypeRef value) -> JsonValue;

enum class ApfsApiScenario {
    StreamCreate,
    StreamRestore,
    VolumeCreateFsIndexDryRun,
    VolumeInfoCfStringReadonly,
    VolumePayloadGetCapture,
    FirmlinkReadonlyDryRun,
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

auto now_epoch_seconds() -> long long {
    auto const now = std::chrono::system_clock::now();
    auto const seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    return seconds.time_since_epoch().count();
}

auto ensure_artifact_directory(std::string const &path) -> void {
    std::filesystem::create_directories(path);
}

auto write_artifact(std::string const &directory,
                    std::string const &file_name,
                    JsonValue const &payload) -> std::string {
    ensure_artifact_directory(directory);
    std::filesystem::path output_path = std::filesystem::path(directory) / file_name;
    std::ofstream stream(output_path);
    stream << payload.to_string() << '\n';
    return output_path.string();
}

auto path_status_json(std::string const &path) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = path;
    object["exists"] = std::filesystem::exists(path);
    object["is_symlink"] = std::filesystem::is_symlink(path);
    std::error_code ec;
    std::filesystem::path symlink_target = std::filesystem::read_symlink(path, ec);
    if (!ec) {
        object["symlink_target"] = symlink_target.string();
    }

    char resolved[PATH_MAX] = {};
    if (realpath(path.c_str(), resolved) != nullptr) {
        object["realpath_succeeded"] = true;
        object["resolved_path"] = std::string(resolved);
        object["resolved_exists"] = std::filesystem::exists(resolved);
    } else {
        object["realpath_succeeded"] = false;
        object["realpath_error"] = std::string(std::strerror(errno));
    }

    return json;
}

auto tool_status_json(std::string const &path) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = path;
    object["exists"] = std::filesystem::exists(path);
    bool const executable = (access(path.c_str(), X_OK) == 0);
    object["executable"] = executable;
    if (!std::filesystem::exists(path)) {
        object["blocked_reason"] = "tool missing";
    } else if (!executable) {
        object["blocked_reason"] = std::string(std::strerror(errno));
    }
    return json;
}

auto current_executable_path() -> std::string {
    uint32_t buffer_size = 0;
    _NSGetExecutablePath(nullptr, &buffer_size);
    std::vector<char> buffer(buffer_size + 1, '\0');
    if (_NSGetExecutablePath(buffer.data(), &buffer_size) != 0) {
        return {};
    }
    return std::filesystem::weakly_canonical(buffer.data()).string();
}

auto cf_string_to_std(CFStringRef value) -> std::string {
    if (value == nullptr) {
        return {};
    }

    char buffer[4096] = {};
    if (CFStringGetCString(value, buffer, sizeof(buffer), kCFStringEncodingUTF8)) {
        return buffer;
    }

    CFIndex const length = CFStringGetLength(value);
    CFIndex const capacity = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
    std::vector<char> dynamic_buffer(static_cast<std::size_t>(capacity));
    if (CFStringGetCString(value, dynamic_buffer.data(), capacity, kCFStringEncodingUTF8)) {
        return dynamic_buffer.data();
    }

    return {};
}

auto cf_type_to_json(CFTypeRef value) -> JsonValue {
    if (value == nullptr) {
        return JsonValue();
    }

    CFTypeID const type_id = CFGetTypeID(value);
    if (type_id == CFStringGetTypeID()) {
        return cf_string_to_std(static_cast<CFStringRef>(value));
    }

    if (type_id == CFBooleanGetTypeID()) {
        return CFBooleanGetValue(static_cast<CFBooleanRef>(value));
    }

    if (type_id == CFNumberGetTypeID()) {
        long long numeric_value = 0;
        if (CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &numeric_value)) {
            return numeric_value;
        }
    }

    if (type_id == CFArrayGetTypeID()) {
        JsonValue array = JsonValue::array();
        CFArrayRef const array_ref = static_cast<CFArrayRef>(value);
        CFIndex const count = CFArrayGetCount(array_ref);
        for (CFIndex index = 0; index < count; ++index) {
            CFTypeRef const item = static_cast<CFTypeRef>(CFArrayGetValueAtIndex(array_ref, index));
            array.as_array().push_back(cf_type_to_json(item));
        }
        return array;
    }

    if (type_id == CFDictionaryGetTypeID()) {
        JsonValue object = JsonValue::object();
        CFDictionaryRef const dictionary = static_cast<CFDictionaryRef>(value);
        CFIndex const count = CFDictionaryGetCount(dictionary);
        if (count > 0) {
            std::vector<void const *> keys(static_cast<std::size_t>(count), nullptr);
            std::vector<void const *> values(static_cast<std::size_t>(count), nullptr);
            CFDictionaryGetKeysAndValues(dictionary, keys.data(), values.data());
            for (CFIndex index = 0; index < count; ++index) {
                CFTypeRef const key = static_cast<CFTypeRef>(keys[static_cast<std::size_t>(index)]);
                CFTypeRef const item = static_cast<CFTypeRef>(values[static_cast<std::size_t>(index)]);
                std::string key_name;
                if (key != nullptr && CFGetTypeID(key) == CFStringGetTypeID()) {
                    key_name = cf_string_to_std(static_cast<CFStringRef>(key));
                } else {
                    key_name = cf_type_to_json(key).string_or("<non-string-key>");
                }
                object.as_object()[key_name] = cf_type_to_json(item);
            }
        }
        return object;
    }

    CFStringRef description = CFCopyDescription(value);
    if (description != nullptr) {
        std::string const string_value = cf_string_to_std(description);
        CFRelease(description);
        return string_value;
    }

    return "<unrenderable-cf-object>";
}

auto open_framework_session() -> FrameworkSession {
    FrameworkSession session;
    session.handle = dlopen(std::string(kFrameworkPath).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (session.handle == nullptr) {
        char const *error = dlerror();
        session.error = error != nullptr ? std::string(error) : "unknown dlopen failure";
    }
    return session;
}

template <typename FunctionType>
auto lookup_symbol(FrameworkSession const &session, char const *symbol_name) -> std::pair<FunctionType, std::string> {
    if (session.handle == nullptr) {
        return {nullptr, "framework not loaded"};
    }

    dlerror();
    void *symbol = dlsym(session.handle, symbol_name);
    char const *error = dlerror();
    if (symbol == nullptr || error != nullptr) {
        return {nullptr, error != nullptr ? std::string(error) : "symbol not found"};
    }

    return {reinterpret_cast<FunctionType>(symbol), {}};
}

auto uuid_to_string(uuid_t value) -> std::string {
    uuid_string_t buffer {};
    uuid_unparse_lower(value, buffer);
    return buffer;
}

auto decode_apfs_role(short role) -> JsonValue {
    JsonValue names = JsonValue::array();
    struct RoleEntry {
        short bit;
        char const *name;
    };

    std::vector<RoleEntry> entries = {
        {0x0001, "system"},
        {0x0002, "user"},
        {0x0004, "recovery"},
        {0x0008, "vm"},
        {0x0010, "preboot"},
        {0x0020, "installer"},
        {0x0040, "data"},
        {0x0080, "baseband"},
        {0x0200, "reserved_200"},
    };

    for (RoleEntry const &entry : entries) {
        if ((role & entry.bit) != 0) {
            names.as_array().emplace_back(entry.name);
        }
    }

    if (names.as_array().empty() && role == 0) {
        names.as_array().emplace_back("none");
    }

    return names;
}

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

auto hex_address(std::uintptr_t value) -> std::string {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::setw(sizeof(std::uintptr_t) * 2) << std::setfill('0') << value;
    return stream.str();
}

auto pointer_json(void const *pointer) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    std::uintptr_t const raw = reinterpret_cast<std::uintptr_t>(pointer);
    object["is_null"] = (pointer == nullptr);
    object["address_hex"] = hex_address(raw);
    object["address_value"] = static_cast<long long>(raw);
    return json;
}

auto signal_name(int signal_number) -> std::string {
    switch (signal_number) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGTRAP:
            return "SIGTRAP";
        case SIGABRT:
            return "SIGABRT";
        case SIGBUS:
            return "SIGBUS";
        case SIGILL:
            return "SIGILL";
        default:
            return {};
    }
}

auto kind_name(AbiApiKind kind) -> char const * {
    switch (kind) {
        case AbiApiKind::ExtendedSpaceInfo:
            return "APFSExtendedSpaceInfo";
        case AbiApiKind::VolumeInfoForUnmountedDisk:
            return "APFSVolumeInfoForUnmountedDisk";
    }
    return "unknown";
}

auto second_arg_kind_name(AbiArg2Kind kind) -> char const * {
    switch (kind) {
        case AbiArg2Kind::Null:
            return "null";
        case AbiArg2Kind::MutableDictionary:
            return "mutable_dictionary";
        case AbiArg2Kind::MutableDictionaryOutSlot:
            return "mutable_dictionary_out_slot";
        case AbiArg2Kind::RawOutPointerSlot:
            return "raw_out_pointer_slot";
        case AbiArg2Kind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case AbiArg2Kind::CfDictionaryOutSlot:
            return "cf_dictionary_out_slot";
        case AbiArg2Kind::RawBuffer256:
            return "raw_buffer_256";
        case AbiArg2Kind::RawBuffer512:
            return "raw_buffer_512";
        case AbiArg2Kind::RawBuffer1024:
            return "raw_buffer_1024";
        case AbiArg2Kind::RawBuffer256Slot:
            return "raw_buffer_256_slot";
        case AbiArg2Kind::RawBuffer512Slot:
            return "raw_buffer_512_slot";
        case AbiArg2Kind::RawBuffer1024Slot:
            return "raw_buffer_1024_slot";
        case AbiArg2Kind::RawBuffer256WithLengthSlot:
            return "raw_buffer_256_with_length_slot";
        case AbiArg2Kind::RawBuffer512WithLengthSlot:
            return "raw_buffer_512_with_length_slot";
        case AbiArg2Kind::RawBuffer1024WithLengthSlot:
            return "raw_buffer_1024_with_length_slot";
    }
    return "unknown";
}

auto parse_api_kind(std::string const &name) -> std::optional<AbiApiKind> {
    if (name == "APFSExtendedSpaceInfo") {
        return AbiApiKind::ExtendedSpaceInfo;
    }
    if (name == "APFSVolumeInfoForUnmountedDisk") {
        return AbiApiKind::VolumeInfoForUnmountedDisk;
    }
    return std::nullopt;
}

auto parse_second_arg_kind(std::string const &name) -> std::optional<AbiArg2Kind> {
    if (name == "null") {
        return AbiArg2Kind::Null;
    }
    if (name == "mutable_dictionary") {
        return AbiArg2Kind::MutableDictionary;
    }
    if (name == "mutable_dictionary_out_slot") {
        return AbiArg2Kind::MutableDictionaryOutSlot;
    }
    if (name == "raw_out_pointer_slot") {
        return AbiArg2Kind::RawOutPointerSlot;
    }
    if (name == "cf_type_out_slot") {
        return AbiArg2Kind::CfTypeOutSlot;
    }
    if (name == "cf_dictionary_out_slot") {
        return AbiArg2Kind::CfDictionaryOutSlot;
    }
    if (name == "raw_buffer_256") {
        return AbiArg2Kind::RawBuffer256;
    }
    if (name == "raw_buffer_512") {
        return AbiArg2Kind::RawBuffer512;
    }
    if (name == "raw_buffer_1024") {
        return AbiArg2Kind::RawBuffer1024;
    }
    if (name == "raw_buffer_256_slot") {
        return AbiArg2Kind::RawBuffer256Slot;
    }
    if (name == "raw_buffer_512_slot") {
        return AbiArg2Kind::RawBuffer512Slot;
    }
    if (name == "raw_buffer_1024_slot") {
        return AbiArg2Kind::RawBuffer1024Slot;
    }
    if (name == "raw_buffer_256_with_length_slot") {
        return AbiArg2Kind::RawBuffer256WithLengthSlot;
    }
    if (name == "raw_buffer_512_with_length_slot") {
        return AbiArg2Kind::RawBuffer512WithLengthSlot;
    }
    if (name == "raw_buffer_1024_with_length_slot") {
        return AbiArg2Kind::RawBuffer1024WithLengthSlot;
    }
    return std::nullopt;
}

auto apfs_api_scenario_name(ApfsApiScenario scenario) -> char const * {
    switch (scenario) {
        case ApfsApiScenario::StreamCreate:
            return "stream-create";
        case ApfsApiScenario::StreamRestore:
            return "stream-restore";
        case ApfsApiScenario::VolumeCreateFsIndexDryRun:
            return "volume-create-fsindex-dry-run";
        case ApfsApiScenario::VolumeInfoCfStringReadonly:
            return "volume-info-cfstring-readonly";
        case ApfsApiScenario::VolumePayloadGetCapture:
            return "volume-payload-get-capture";
        case ApfsApiScenario::FirmlinkReadonlyDryRun:
            return "firmlink-readonly-dry-run";
    }
    return "unknown";
}

auto parse_apfs_api_scenario(std::string const &name) -> std::optional<ApfsApiScenario> {
    if (name == "stream-create") {
        return ApfsApiScenario::StreamCreate;
    }
    if (name == "stream-restore") {
        return ApfsApiScenario::StreamRestore;
    }
    if (name == "volume-create-fsindex-dry-run") {
        return ApfsApiScenario::VolumeCreateFsIndexDryRun;
    }
    if (name == "volume-info-cfstring-readonly") {
        return ApfsApiScenario::VolumeInfoCfStringReadonly;
    }
    if (name == "volume-payload-get-capture") {
        return ApfsApiScenario::VolumePayloadGetCapture;
    }
    if (name == "firmlink-readonly-dry-run") {
        return ApfsApiScenario::FirmlinkReadonlyDryRun;
    }
    return std::nullopt;
}

auto stream_api_name(StreamApiKind api_kind) -> char const * {
    switch (api_kind) {
        case StreamApiKind::CreatePrepare:
            return "APFSStreamCreatePrepare";
        case StreamApiKind::CreateRead:
            return "APFSStreamCreateRead";
        case StreamApiKind::CreateEstimateProgress:
            return "APFSStreamCreateEstimateProgress";
        case StreamApiKind::CreateFinish:
            return "APFSStreamCreateFinish";
        case StreamApiKind::RestorePrepare:
            return "APFSStreamRestorePrepare";
        case StreamApiKind::RestoreWrite:
            return "APFSStreamRestoreWrite";
        case StreamApiKind::RestoreFinish:
            return "APFSStreamRestoreFinish";
    }
    return "unknown";
}

auto parse_stream_api_kind(std::string const &name) -> std::optional<StreamApiKind> {
    if (name == "APFSStreamCreatePrepare") {
        return StreamApiKind::CreatePrepare;
    }
    if (name == "APFSStreamCreateRead") {
        return StreamApiKind::CreateRead;
    }
    if (name == "APFSStreamCreateEstimateProgress") {
        return StreamApiKind::CreateEstimateProgress;
    }
    if (name == "APFSStreamCreateFinish") {
        return StreamApiKind::CreateFinish;
    }
    if (name == "APFSStreamRestorePrepare") {
        return StreamApiKind::RestorePrepare;
    }
    if (name == "APFSStreamRestoreWrite") {
        return StreamApiKind::RestoreWrite;
    }
    if (name == "APFSStreamRestoreFinish") {
        return StreamApiKind::RestoreFinish;
    }
    return std::nullopt;
}

auto volume_create_api_name(VolumeCreateApiKind api_kind) -> char const * {
    switch (api_kind) {
        case VolumeCreateApiKind::Create:
            return "APFSVolumeCreate";
        case VolumeCreateApiKind::CreateForMSU:
            return "APFSVolumeCreateForMSU";
    }
    return "unknown";
}

auto parse_volume_create_api_kind(std::string const &name) -> std::optional<VolumeCreateApiKind> {
    if (name == "APFSVolumeCreate") {
        return VolumeCreateApiKind::Create;
    }
    if (name == "APFSVolumeCreateForMSU") {
        return VolumeCreateApiKind::CreateForMSU;
    }
    return std::nullopt;
}

auto volume_info_api_name(VolumeInfoApiKind api_kind) -> char const * {
    switch (api_kind) {
        case VolumeInfoApiKind::InfoForUnmountedDisk:
            return "APFSVolumeInfoForUnmountedDisk";
    }
    return "unknown";
}

auto parse_volume_info_api_kind(std::string const &name) -> std::optional<VolumeInfoApiKind> {
    if (name == "APFSVolumeInfoForUnmountedDisk") {
        return VolumeInfoApiKind::InfoForUnmountedDisk;
    }
    return std::nullopt;
}

auto payload_api_name(PayloadApiKind api_kind) -> char const * {
    switch (api_kind) {
        case PayloadApiKind::VolumePayloadGet:
            return "APFSVolumePayloadGet";
    }
    return "unknown";
}

auto parse_payload_api_kind(std::string const &name) -> std::optional<PayloadApiKind> {
    if (name == "APFSVolumePayloadGet") {
        return PayloadApiKind::VolumePayloadGet;
    }
    return std::nullopt;
}

auto firmlink_api_name(FirmlinkApiKind api_kind) -> char const * {
    switch (api_kind) {
        case FirmlinkApiKind::GetFirmlinks:
            return "APFSContainerVolumeGroupGetFirmlinks";
        case FirmlinkApiKind::StitchVolumeGroup:
            return "APFSContainerStitchVolumeGroup";
    }
    return "unknown";
}

auto parse_firmlink_api_kind(std::string const &name) -> std::optional<FirmlinkApiKind> {
    if (name == "APFSContainerVolumeGroupGetFirmlinks") {
        return FirmlinkApiKind::GetFirmlinks;
    }
    if (name == "APFSContainerStitchVolumeGroup") {
        return FirmlinkApiKind::StitchVolumeGroup;
    }
    return std::nullopt;
}

auto scenario_matches_stream_api(ApfsApiScenario scenario, StreamApiKind api_kind) -> bool {
    switch (scenario) {
        case ApfsApiScenario::StreamCreate:
            return api_kind == StreamApiKind::CreatePrepare || api_kind == StreamApiKind::CreateRead ||
                   api_kind == StreamApiKind::CreateEstimateProgress || api_kind == StreamApiKind::CreateFinish;
        case ApfsApiScenario::StreamRestore:
            return api_kind == StreamApiKind::RestorePrepare || api_kind == StreamApiKind::RestoreWrite ||
                   api_kind == StreamApiKind::RestoreFinish;
        case ApfsApiScenario::VolumeCreateFsIndexDryRun:
            return false;
        case ApfsApiScenario::VolumeInfoCfStringReadonly:
            return false;
        case ApfsApiScenario::VolumePayloadGetCapture:
            return false;
        case ApfsApiScenario::FirmlinkReadonlyDryRun:
            return false;
    }
    return false;
}

auto scenario_matches_volume_create_api(ApfsApiScenario scenario, VolumeCreateApiKind api_kind) -> bool {
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumeCreateFsIndexDryRun;
}

auto scenario_matches_volume_info_api(ApfsApiScenario scenario, VolumeInfoApiKind api_kind) -> bool {
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumeInfoCfStringReadonly;
}

auto scenario_matches_payload_api(ApfsApiScenario scenario, PayloadApiKind api_kind) -> bool {
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumePayloadGetCapture;
}

auto scenario_matches_firmlink_api(ApfsApiScenario scenario, FirmlinkApiKind api_kind) -> bool {
    (void)api_kind;
    return scenario == ApfsApiScenario::FirmlinkReadonlyDryRun;
}

auto append_arg_layout(JsonValue &layout,
                       long long index,
                       char const *name,
                       char const *kind,
                       char const *source,
                       char const *notes = nullptr) -> void {
    JsonValue argument = JsonValue::object();
    auto &object = argument.as_object();
    object["index"] = index;
    object["name"] = name;
    object["kind"] = kind;
    object["source"] = source;
    if (notes != nullptr) {
        object["notes"] = notes;
    }
    layout.as_array().push_back(std::move(argument));
}

auto stream_api_hypothesis_json(StreamApiKind api_kind, ApfsApiScenario scenario) -> JsonValue {
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(scenario);
    root["api"] = stream_api_name(api_kind);
    root["support_level"] = "hypothesis-from-asr-static-analysis";
    JsonValue layout = JsonValue::array();

    switch (api_kind) {
        case StreamApiKind::CreatePrepare:
            root["arity"] = 5;
            append_arg_layout(layout, 0, "input_context", "opaque_pointer", "scenario input",
                              "Observed in asr as x22; exact concrete type remains unresolved.");
            append_arg_layout(layout, 1, "state_slot_a", "opaque_out_buffer", "scenario scratch buffer");
            append_arg_layout(layout, 2, "state_slot_b", "opaque_out_buffer", "scenario scratch buffer");
            append_arg_layout(layout, 3, "options", "opaque_pointer", "null in current scenario");
            append_arg_layout(layout, 4, "stream_handle_out", "void **", "scenario stream handle slot");
            break;
        case StreamApiKind::CreateRead:
            root["arity"] = 4;
            append_arg_layout(layout, 0, "stream_handle", "opaque_pointer", "prepare step output");
            append_arg_layout(layout, 1, "chunk_buffer", "void *", "scenario buffer");
            append_arg_layout(layout, 2, "chunk_length", "int32", "scenario buffer length");
            append_arg_layout(layout, 3, "chunk_result_out", "opaque_out_buffer", "scenario result buffer");
            break;
        case StreamApiKind::CreateEstimateProgress:
            root["arity"] = 2;
            append_arg_layout(layout, 0, "stream_handle", "opaque_pointer", "prepare step output");
            append_arg_layout(layout, 1, "progress_out", "double *", "scenario progress slot");
            break;
        case StreamApiKind::CreateFinish:
            root["arity"] = 1;
            append_arg_layout(layout, 0, "stream_handle", "opaque_pointer", "prepare step output");
            break;
        case StreamApiKind::RestorePrepare:
            root["arity"] = 5;
            append_arg_layout(layout, 0, "input_context", "opaque_pointer", "scenario input",
                              "Observed in asr as [x19]; exact concrete type remains unresolved.");
            append_arg_layout(layout, 1, "chunk_buffer", "void *", "scenario buffer");
            append_arg_layout(layout, 2, "chunk_length", "uint64", "scenario buffer length");
            append_arg_layout(layout, 3, "options", "opaque_pointer", "null in current scenario");
            append_arg_layout(layout, 4, "stream_handle_out", "void **", "scenario stream handle slot");
            break;
        case StreamApiKind::RestoreWrite:
            root["arity"] = 4;
            append_arg_layout(layout, 0, "stream_handle", "opaque_pointer", "prepare step output");
            append_arg_layout(layout, 1, "chunk_buffer", "void *", "scenario buffer");
            append_arg_layout(layout, 2, "chunk_length", "uint64", "scenario buffer length");
            append_arg_layout(layout, 3, "finished_out", "uint8_t *", "scenario finished flag slot");
            break;
        case StreamApiKind::RestoreFinish:
            root["arity"] = 2;
            append_arg_layout(layout, 0, "stream_handle", "opaque_pointer", "prepare step output");
            append_arg_layout(layout, 1, "finalize_flag", "int32", "hard-coded zero in current scenario");
            break;
    }

    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto volume_create_fsindex_hypothesis_json(VolumeCreateApiKind api_kind) -> JsonValue {
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeCreateFsIndexDryRun);
    root["api"] = volume_create_api_name(api_kind);
    root["support_level"] = "dry-run-from-asr-static-analysis";
    root["arity"] = 2;
    root["side_effect_boundary"] = "APFSVolumeCreate* is resolved but never invoked by this scenario";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "char const *", "command --device",
                      "Would identify the target APFS container for a live create call.");
    append_arg_layout(layout, 1, "options", "CFDictionaryRef", "dry-run constructed dictionary",
                      "Contains exported APFS volume creation keys observed in system clients.");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto volume_info_second_arg_kind_name(VolumeInfoSecondArgKind kind) -> char const * {
    switch (kind) {
        case VolumeInfoSecondArgKind::Null:
            return "null";
        case VolumeInfoSecondArgKind::MutableDictionary:
            return "mutable_dictionary";
        case VolumeInfoSecondArgKind::MutableDictionaryOutSlot:
            return "mutable_dictionary_out_slot";
        case VolumeInfoSecondArgKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case VolumeInfoSecondArgKind::CfDictionaryOutSlot:
            return "cf_dictionary_out_slot";
        case VolumeInfoSecondArgKind::RawOutSlot:
            return "raw_out_slot";
    }
    return "unknown";
}

auto volume_info_cfstring_hypothesis_json(VolumeInfoApiKind api_kind) -> JsonValue {
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["api"] = volume_info_api_name(api_kind);
    root["support_level"] = "readonly-cfstring-probe-from-backupd-static-analysis";
    root["arity"] = 2;
    root["side_effect_boundary"] = "read-only isolated subprocess probe; no APFS mutation APIs are called";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "CFStringRef-compatible object", "scenario variants",
                      "CFString values include BSD name, /dev path, and mounted path.");
    append_arg_layout(layout, 1, "output", "mutable dictionary or out slot", "scenario variants",
                      "Temporary validation showed /dev path plus mutable dictionary returns without crashing.");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto payload_input_kind_name(PayloadInputKind kind) -> char const * {
    switch (kind) {
        case PayloadInputKind::CStringBsdName:
            return "cstring_bsd_name";
        case PayloadInputKind::CStringDevicePath:
            return "cstring_device_path";
        case PayloadInputKind::CFStringBsdName:
            return "cfstring_bsd_name";
        case PayloadInputKind::CFStringDevicePath:
            return "cfstring_device_path";
    }
    return "unknown";
}

auto payload_call_kind_name(PayloadCallKind kind) -> char const * {
    switch (kind) {
        case PayloadCallKind::OutPointerSizeTLength:
            return "out_pointer_size_t_length";
        case PayloadCallKind::OutPointerU64Length:
            return "out_pointer_u64_length";
        case PayloadCallKind::BufferSizeTLength:
            return "buffer_size_t_length";
        case PayloadCallKind::BufferU64Length:
            return "buffer_u64_length";
        case PayloadCallKind::CfTypeOutSlot:
            return "cf_type_out_slot";
    }
    return "unknown";
}

auto payload_get_hypothesis_json(PayloadApiKind api_kind) -> JsonValue {
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["api"] = payload_api_name(api_kind);
    root["support_level"] = "isolated-abi-matrix";
    root["full_payload_capture"] = true;
    root["safety_boundary"] = "read-only subprocess probe; returned payload bytes are serialized in full when a case succeeds";
    JsonValue layouts = JsonValue::array();

    JsonValue out_pointer = JsonValue::object();
    out_pointer.as_object()["name"] = payload_call_kind_name(PayloadCallKind::OutPointerSizeTLength);
    out_pointer.as_object()["arity"] = 3;
    out_pointer.as_object()["notes"] = "device, payload pointer out-slot, length in/out slot";
    layouts.as_array().push_back(std::move(out_pointer));

    JsonValue out_pointer_u64 = JsonValue::object();
    out_pointer_u64.as_object()["name"] = payload_call_kind_name(PayloadCallKind::OutPointerU64Length);
    out_pointer_u64.as_object()["arity"] = 3;
    out_pointer_u64.as_object()["notes"] = "device, payload pointer out-slot, uint64 length in/out slot";
    layouts.as_array().push_back(std::move(out_pointer_u64));

    JsonValue buffer = JsonValue::object();
    buffer.as_object()["name"] = payload_call_kind_name(PayloadCallKind::BufferSizeTLength);
    buffer.as_object()["arity"] = 3;
    buffer.as_object()["notes"] = "device, caller-owned buffer, length in/out slot";
    layouts.as_array().push_back(std::move(buffer));

    JsonValue buffer_u64 = JsonValue::object();
    buffer_u64.as_object()["name"] = payload_call_kind_name(PayloadCallKind::BufferU64Length);
    buffer_u64.as_object()["arity"] = 3;
    buffer_u64.as_object()["notes"] = "device, caller-owned buffer, uint64 length in/out slot";
    layouts.as_array().push_back(std::move(buffer_u64));

    JsonValue cf_out = JsonValue::object();
    cf_out.as_object()["name"] = payload_call_kind_name(PayloadCallKind::CfTypeOutSlot);
    cf_out.as_object()["arity"] = 2;
    cf_out.as_object()["notes"] = "device, CFTypeRef out-slot";
    layouts.as_array().push_back(std::move(cf_out));

    root["candidate_layouts"] = std::move(layouts);
    return hypothesis;
}

auto firmlink_input_kind_name(FirmlinkInputKind kind) -> char const * {
    switch (kind) {
        case FirmlinkInputKind::CStringBsdName:
            return "cstring_bsd_name";
        case FirmlinkInputKind::CStringDevicePath:
            return "cstring_device_path";
        case FirmlinkInputKind::CFStringBsdName:
            return "cfstring_bsd_name";
        case FirmlinkInputKind::CFStringDevicePath:
            return "cfstring_device_path";
    }
    return "unknown";
}

auto firmlink_output_kind_name(FirmlinkOutputKind kind) -> char const * {
    switch (kind) {
        case FirmlinkOutputKind::Null:
            return "null";
        case FirmlinkOutputKind::MutableDictionary:
            return "mutable_dictionary";
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            return "mutable_dictionary_out_slot";
        case FirmlinkOutputKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case FirmlinkOutputKind::CfArrayOutSlot:
            return "cf_array_out_slot";
        case FirmlinkOutputKind::RawOutSlot:
            return "raw_out_slot";
    }
    return "unknown";
}

auto firmlink_hypothesis_json(FirmlinkApiKind api_kind) -> JsonValue {
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["api"] = firmlink_api_name(api_kind);
    root["support_level"] = "readonly-dry-run";
    root["safety_boundary"] = api_kind == FirmlinkApiKind::StitchVolumeGroup
        ? "symbol resolution only; APFSContainerStitchVolumeGroup is not invoked"
        : "isolated read-only ABI probes";
    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "candidate string object", "scenario variants");
    if (api_kind == FirmlinkApiKind::GetFirmlinks) {
        append_arg_layout(layout, 1, "output", "candidate dictionary/array out slot", "scenario variants");
    }
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto make_dictionary_key(char const *literal) -> CFStringRef {
    return CFStringCreateWithCString(kCFAllocatorDefault, literal, kCFStringEncodingUTF8);
}

auto dictionary_lookup(CFDictionaryRef dictionary, char const *key) -> CFTypeRef {
    if (dictionary == nullptr) {
        return nullptr;
    }
    CFStringRef cf_key = make_dictionary_key(key);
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

auto cf_number_to_long_long(CFTypeRef value) -> std::optional<long long> {
    if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID()) {
        return std::nullopt;
    }
    long long out = 0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &out)) {
        return std::nullopt;
    }
    return out;
}

auto decode_known_role_names(long long role_value) -> JsonValue {
    return decode_apfs_role(static_cast<short>(role_value));
}

auto copy_dictionary_extra_fields(CFDictionaryRef dictionary,
                                  std::vector<std::string> const &known_keys) -> JsonValue {
    JsonValue extra = JsonValue::object();
    if (dictionary == nullptr) {
        return extra;
    }

    CFIndex const count = CFDictionaryGetCount(dictionary);
    if (count <= 0) {
        return extra;
    }

    std::vector<void const *> keys(static_cast<std::size_t>(count), nullptr);
    std::vector<void const *> values(static_cast<std::size_t>(count), nullptr);
    CFDictionaryGetKeysAndValues(dictionary, keys.data(), values.data());

    for (CFIndex index = 0; index < count; ++index) {
        CFTypeRef key = static_cast<CFTypeRef>(keys[static_cast<std::size_t>(index)]);
        CFTypeRef value = static_cast<CFTypeRef>(values[static_cast<std::size_t>(index)]);
        if (key == nullptr || CFGetTypeID(key) != CFStringGetTypeID()) {
            continue;
        }
        std::string const key_name = cf_string_to_std(static_cast<CFStringRef>(key));
        if (std::find(known_keys.begin(), known_keys.end(), key_name) != known_keys.end()) {
            continue;
        }
        extra.as_object()[key_name] = cf_type_to_json(value);
    }

    return extra;
}

auto extract_extended_space_info_fields(CFDictionaryRef dictionary,
                                        std::string const &arg1_kind,
                                        std::string const &arg1_value,
                                        std::string const &arg2_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["source_arg1_kind"] = arg1_kind;
    root["source_arg1_value"] = arg1_value;
    root["source_arg2_kind"] = arg2_kind;

    JsonValue observation = observe_cf_pointer(dictionary);
    root["dictionary_observation"] = observation;
    if (dictionary == nullptr) {
        root["status"] = "blocked";
        root["error"] = "dictionary pointer was null";
        return result;
    }

    root["status"] = "ok";
    if (auto description = observation.as_object().find("description");
        description != observation.as_object().end()) {
        root["description"] = description->second;
    }

    std::vector<std::pair<char const *, char const *>> numeric_fields = {
        {"Role", "role_value"},
        {"fs_free", "fs_free"},
        {"fs_used", "fs_used"},
        {"fs_size", "fs_size"},
        {"fs_quota", "fs_quota"},
        {"fs_reserve", "fs_reserve"},
    };
    std::vector<std::string> known_keys;
    known_keys.reserve(numeric_fields.size());

    for (auto const &[dictionary_key, output_key] : numeric_fields) {
        known_keys.emplace_back(dictionary_key);
        CFTypeRef const value = dictionary_lookup(dictionary, dictionary_key);
        std::optional<long long> const numeric_value = cf_number_to_long_long(value);
        if (numeric_value.has_value()) {
            root[output_key] = *numeric_value;
        } else {
            root[std::string(output_key) + "_missing"] = true;
            if (value != nullptr) {
                root[std::string(output_key) + "_raw"] = cf_type_to_json(value);
            }
        }
    }

    if (auto const role_value = root.find("role_value"); role_value != root.end()) {
        root["role_names"] = decode_known_role_names(role_value->second.int_or());
    } else {
        root["role_names"] = JsonValue::array();
    }

    root["extra_fields"] = copy_dictionary_extra_fields(dictionary, known_keys);
    return result;
}

auto raw_bytes_preview(std::uint8_t const *buffer, std::size_t length) -> JsonValue {
    JsonValue preview = JsonValue::object();
    auto &object = preview.as_object();
    object["buffer_length"] = static_cast<long long>(length);
    JsonValue bytes = JsonValue::array();
    std::size_t const preview_length = std::min<std::size_t>(length, 32);
    for (std::size_t index = 0; index < preview_length; ++index) {
        bytes.as_array().push_back(static_cast<long long>(buffer[index]));
    }
    object["leading_bytes"] = std::move(bytes);
    return preview;
}

auto raw_bytes_full(std::uint8_t const *buffer, std::size_t length) -> JsonValue {
    JsonValue bytes = JsonValue::array();
    if (buffer == nullptr) {
        return bytes;
    }
    for (std::size_t index = 0; index < length; ++index) {
        bytes.as_array().push_back(static_cast<long long>(buffer[index]));
    }
    return bytes;
}

auto raw_bytes_hex(std::uint8_t const *buffer, std::size_t length) -> std::string {
    if (buffer == nullptr) {
        return {};
    }
    std::ostringstream stream;
    for (std::size_t index = 0; index < length; ++index) {
        stream << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(buffer[index]);
    }
    return stream.str();
}

auto make_first_argument_variants(std::string const &device_name) -> JsonValue {
    JsonValue variants = JsonValue::array();
    auto &array = variants.as_array();

    JsonValue bsd_name = JsonValue::object();
    bsd_name.as_object()["kind"] = "bsd_name";
    bsd_name.as_object()["value"] = device_name;
    array.push_back(std::move(bsd_name));

    JsonValue device_path = JsonValue::object();
    device_path.as_object()["kind"] = "device_path";
    device_path.as_object()["value"] = "/dev/" + device_name;
    array.push_back(std::move(device_path));

    JsonValue mounts = gather_mounts_for_device(device_name);
    bool added_mounted_path = false;
    for (JsonValue const &mount : mounts.as_array()) {
        JsonValue mounted_path = JsonValue::object();
        mounted_path.as_object()["kind"] = "mounted_path";
        mounted_path.as_object()["value"] = mount.as_object().at("mount_on").string_or();
        array.push_back(std::move(mounted_path));
        added_mounted_path = true;
    }

    if (!added_mounted_path) {
        JsonValue unavailable = JsonValue::object();
        unavailable.as_object()["kind"] = "mounted_path";
        unavailable.as_object()["unavailable"] = true;
        unavailable.as_object()["reason"] = "no matching mountpoint found";
        array.push_back(std::move(unavailable));
    }

    return variants;
}

auto observe_cf_pointer(CFTypeRef value) -> JsonValue {
    JsonValue observation = JsonValue::object();
    auto &object = observation.as_object();
    object["pointer"] = pointer_json(value);
    if (value == nullptr) {
        object["status"] = "null";
        return observation;
    }

    object["status"] = "observed";
    object["type_id"] = static_cast<long long>(CFGetTypeID(value));
    CFStringRef description = CFCopyDescription(value);
    if (description != nullptr) {
        object["description"] = cf_string_to_std(description);
        CFRelease(description);
    }
    return observation;
}

auto registry_property(io_registry_entry_t entry, char const *key) -> CFTypeRef {
    CFStringRef cf_key = make_dictionary_key(key);
    if (cf_key == nullptr) {
        return nullptr;
    }
    CFTypeRef value = IORegistryEntryCreateCFProperty(entry, cf_key, kCFAllocatorDefault, 0);
    CFRelease(cf_key);
    return value;
}

auto registry_string_property(io_registry_entry_t entry, char const *key) -> std::string {
    CFTypeRef value = registry_property(entry, key);
    if (value == nullptr) {
        return {};
    }
    std::string string_value;
    if (CFGetTypeID(value) == CFStringGetTypeID()) {
        string_value = cf_string_to_std(static_cast<CFStringRef>(value));
    }
    CFRelease(value);
    return string_value;
}

auto registry_entry_name(io_registry_entry_t entry) -> std::string {
    io_name_t name {};
    if (IORegistryEntryGetName(entry, name) == KERN_SUCCESS) {
        return name;
    }
    return {};
}

auto is_ascii_digits(std::string const &value) -> bool {
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isdigit(character) != 0;
    });
}

auto container_device_candidates(std::string const &device_name) -> std::vector<std::string> {
    std::vector<std::string> candidates = {device_name};
    std::size_t const last_separator = device_name.rfind('s');
    if (last_separator == std::string::npos || last_separator == 0 || last_separator + 1 >= device_name.size()) {
        return candidates;
    }
    std::string const suffix = device_name.substr(last_separator + 1);
    if (!is_ascii_digits(suffix)) {
        return candidates;
    }
    std::string const parent_candidate = device_name.substr(0, last_separator);
    if (!parent_candidate.empty() && parent_candidate != device_name) {
        candidates.push_back(parent_candidate);
    }
    return candidates;
}

struct ContainerLookupResult {
    ScopedIoObject service;
    JsonValue detail = JsonValue::object();
};

auto match_container_service_by_bsd_name(std::string const &device_name) -> ContainerLookupResult {
    ContainerLookupResult result;
    auto &root = result.detail.as_object();
    root["status"] = "blocked";
    root["match_strategy"] = "container_bsd_name";
    root["input_device"] = device_name;
    JsonValue candidate_inputs = JsonValue::array();
    std::vector<std::string> const device_candidates = container_device_candidates(device_name);
    for (std::string const &candidate : device_candidates) {
        candidate_inputs.as_array().push_back(candidate);
    }
    root["candidate_device_names"] = candidate_inputs;

    io_iterator_t iterator = IO_OBJECT_NULL;
    CFMutableDictionaryRef matching = IOServiceMatching("AppleAPFSContainer");
    if (matching == nullptr) {
        root["error"] = "IOServiceMatching(AppleAPFSContainer) returned null";
        return result;
    }

    kern_return_t const status = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iterator);
    if (status != KERN_SUCCESS) {
        root["error"] = std::string("IOServiceGetMatchingServices failed: ") + mach_error_string(status);
        return result;
    }

    ScopedIoObject scoped_iterator(iterator);
    JsonValue candidates = JsonValue::array();
    while (io_service_t service = IOIteratorNext(iterator)) {
        ScopedIoObject scoped_service(service);
        JsonValue candidate = JsonValue::object();
        auto &candidate_object = candidate.as_object();
        candidate_object["service_name"] = registry_entry_name(service);
        candidate_object["bsd_name"] = registry_string_property(service, "BSD Name");
        io_registry_entry_t parent = IO_OBJECT_NULL;
        if (IORegistryEntryGetParentEntry(service, kIOServicePlane, &parent) == KERN_SUCCESS) {
            ScopedIoObject scoped_parent(parent);
            candidate_object["parent_service_name"] = registry_entry_name(parent);
            candidate_object["parent_bsd_name"] = registry_string_property(parent, "BSD Name");
            if (candidate_object["bsd_name"].string_or().empty()) {
                candidate_object["bsd_name"] = candidate_object["parent_bsd_name"];
            }
        }
        candidates.as_array().push_back(candidate);
        if (std::find(device_candidates.begin(),
                      device_candidates.end(),
                      candidate_object["bsd_name"].string_or()) != device_candidates.end()) {
            root["status"] = "ok";
            root["resolved_by"] = "direct_container_match";
            root["container_service_name"] = candidate_object["service_name"];
            root["container_bsd_name"] = candidate_object["bsd_name"];
            root["candidates"] = std::move(candidates);
            result.service.reset(scoped_service.release());
            return result;
        }
    }

    root["candidates"] = std::move(candidates);
    root["error"] = "no AppleAPFSContainer service matched the provided BSD name";
    return result;
}

auto walk_to_container_service(std::string const &device_name) -> ContainerLookupResult {
    ContainerLookupResult result;
    auto &root = result.detail.as_object();
    root["status"] = "blocked";
    root["match_strategy"] = "bsd_device_parent_walk";
    root["input_device"] = device_name;

    CFMutableDictionaryRef matching = IOBSDNameMatching(kIOMainPortDefault, 0, device_name.c_str());
    if (matching == nullptr) {
        root["error"] = "IOBSDNameMatching returned null";
        return result;
    }

    ScopedIoObject current(IOServiceGetMatchingService(kIOMainPortDefault, matching));
    if (!current.valid()) {
        root["error"] = "no IOService matched the provided BSD name";
        return result;
    }

    JsonValue visited = JsonValue::array();
    while (current.valid()) {
        JsonValue entry = JsonValue::object();
        auto &entry_object = entry.as_object();
        entry_object["service_name"] = registry_entry_name(current.get());
        entry_object["bsd_name"] = registry_string_property(current.get(), "BSD Name");
        entry_object["is_apfs_container"] = (IOObjectConformsTo(current.get(), "AppleAPFSContainer") != 0);
        visited.as_array().push_back(entry);
        if (entry_object["is_apfs_container"].bool_or(false)) {
            root["status"] = "ok";
            root["resolved_by"] = "ancestor_walk";
            root["container_service_name"] = entry_object["service_name"];
            root["container_bsd_name"] = entry_object["bsd_name"];
            root["visited"] = std::move(visited);
            result.service.reset(current.release());
            return result;
        }

        io_registry_entry_t parent = IO_OBJECT_NULL;
        kern_return_t const status = IORegistryEntryGetParentEntry(current.get(), kIOServicePlane, &parent);
        if (status != KERN_SUCCESS) {
            root["error"] = std::string("IORegistryEntryGetParentEntry failed: ") + mach_error_string(status);
            root["visited"] = std::move(visited);
            return result;
        }
        current.reset(parent);
    }

    root["visited"] = std::move(visited);
    root["error"] = "walked to the root of IOService without finding AppleAPFSContainer";
    return result;
}

auto resolve_apfs_container_service(std::string const &device_name) -> ContainerLookupResult {
    ContainerLookupResult direct = match_container_service_by_bsd_name(device_name);
    if (direct.service.valid()) {
        return direct;
    }

    ContainerLookupResult walked = walk_to_container_service(device_name);
    JsonValue detail = JsonValue::object();
    auto &root = detail.as_object();
    root["status"] = walked.service.valid() ? "ok" : "blocked";
    root["input_device"] = device_name;
    root["direct_container_match"] = std::move(direct.detail);
    root["bsd_device_walk"] = std::move(walked.detail);
    if (walked.service.valid()) {
        auto const &walk_object = root["bsd_device_walk"].as_object();
        if (auto it = walk_object.find("resolved_by"); it != walk_object.end()) {
            root["resolved_by"] = it->second;
        }
        if (auto it = walk_object.find("container_service_name"); it != walk_object.end()) {
            root["container_service_name"] = it->second;
        }
        if (auto it = walk_object.find("container_bsd_name"); it != walk_object.end()) {
            root["container_bsd_name"] = it->second;
        }
    } else {
        root["error"] = "could not resolve an AppleAPFSContainer service from the provided device";
    }
    walked.detail = std::move(detail);
    return walked;
}

auto apfs_statistics_process_container_json(std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";
    root["device"] = device_name;
    root["include_extended"] = false;

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["error"] = session.error;
        return result;
    }

    auto [function, error] =
        lookup_symbol<APFSStatisticsProcessContainerFn>(session, "APFSStatisticsProcessContainer");
    root["symbol_found"] = (function != nullptr);
    if (function == nullptr) {
        root["error"] = error;
        dlclose(session.handle);
        return result;
    }

    ContainerLookupResult container = resolve_apfs_container_service(device_name);
    root["container_resolution"] = container.detail;
    if (!container.service.valid()) {
        root["error"] = "unable to resolve container service for device";
        dlclose(session.handle);
        return result;
    }

    root["container_service_name"] = registry_entry_name(container.service.get());
    root["container_bsd_name"] = registry_string_property(container.service.get(), "BSD Name");

    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(
        kCFAllocatorDefault,
        0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    root["output_dictionary_observation_before"] = observe_cf_pointer(dictionary);
    if (dictionary == nullptr) {
        root["error"] = "CFDictionaryCreateMutable returned null";
        dlclose(session.handle);
        return result;
    }

    int const return_code = function(container.service.get(), 0, dictionary, nullptr);
    root["return_code"] = static_cast<long long>(return_code);
    std::string return_code_error;
    if (char const *error_text = mach_error_string(static_cast<mach_error_t>(return_code)); error_text != nullptr) {
        return_code_error = error_text;
    }
    if (return_code_error.empty() && return_code == -536870174) {
        return_code_error = "(iokit/common) not permitted";
    }
    if (!return_code_error.empty()) {
        root["return_code_error_string"] = return_code_error;
    }
    root["output_dictionary_observation_after"] = observe_cf_pointer(dictionary);
    if (return_code == 0) {
        root["status"] = "ok";
        root["statistics"] = cf_type_to_json(dictionary);
    } else if (return_code_error.find("not permitted") != std::string::npos) {
        root["status"] = "blocked";
        root["error"] = return_code_error;
        root["statistics"] = cf_type_to_json(dictionary);
    } else {
        root["status"] = "error";
        root["error"] = return_code_error;
        root["statistics"] = cf_type_to_json(dictionary);
    }

    CFRelease(dictionary);
    dlclose(session.handle);
    return result;
}

auto return_code_json(int return_code) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["return_code"] = static_cast<long long>(return_code);
    if (char const *error_text = mach_error_string(static_cast<mach_error_t>(return_code)); error_text != nullptr) {
        std::string const error_string = error_text;
        if (!error_string.empty()) {
            object["error_string"] = error_string;
        }
    }
    return json;
}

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

auto release_volume_create_keys(std::vector<VolumeCreateKeyResolution> &keys) -> void {
    for (VolumeCreateKeyResolution &key : keys) {
        if (key.owns_key && key.key != nullptr) {
            CFRelease(key.key);
        }
        key.key = nullptr;
        key.owns_key = false;
    }
}

auto resolve_volume_create_key(FrameworkSession const &session,
                               char const *symbol_name,
                               char const *fallback_literal) -> VolumeCreateKeyResolution {
    VolumeCreateKeyResolution result;
    result.symbol_name = symbol_name;
    result.fallback_literal = fallback_literal;

    JsonValue observation = JsonValue::object();
    auto &root = observation.as_object();
    root["symbol_name"] = symbol_name;
    root["fallback_literal"] = fallback_literal;

    dlerror();
    void *symbol = dlsym(session.handle, symbol_name);
    char const *error = dlerror();
    root["symbol_found"] = (symbol != nullptr && error == nullptr);
    if (symbol != nullptr && error == nullptr) {
        root["symbol_pointer"] = pointer_json(symbol);
        CFStringRef const exported_key = *reinterpret_cast<CFStringRef const *>(symbol);
        root["exported_value_pointer"] = pointer_json(exported_key);
        if (exported_key != nullptr && CFGetTypeID(exported_key) == CFStringGetTypeID()) {
            result.key = exported_key;
            result.owns_key = false;
            root["status"] = "ok";
            root["source"] = "exported_constant";
            root["value"] = cf_string_to_std(exported_key);
            result.observation = std::move(observation);
            return result;
        }
        root["exported_value_status"] = "not a CFStringRef";
    } else if (error != nullptr) {
        root["symbol_error"] = error;
    }

    result.key = CFStringCreateWithCString(kCFAllocatorDefault, fallback_literal, kCFStringEncodingUTF8);
    result.owns_key = true;
    root["status"] = (result.key != nullptr ? "fallback" : "blocked");
    root["source"] = "literal_fallback";
    root["fallback_is_runtime_verified"] = false;
    if (result.key != nullptr) {
        root["value"] = cf_string_to_std(result.key);
    } else {
        root["error"] = "CFStringCreateWithCString returned null";
    }
    result.observation = std::move(observation);
    return result;
}

auto resolve_volume_create_keys(FrameworkSession const &session) -> std::vector<VolumeCreateKeyResolution> {
    std::vector<VolumeCreateKeyResolution> keys;
    keys.push_back(resolve_volume_create_key(session, "kAPFSVolumeNameKey", "kAPFSVolumeNameKey"));
    keys.push_back(resolve_volume_create_key(session, "kAPFSVolumeRoleKey", "kAPFSVolumeRoleKey"));
    keys.push_back(resolve_volume_create_key(session, "kAPFSVolumeFSIndexKey", "kAPFSVolumeFSIndexKey"));
    keys.push_back(resolve_volume_create_key(
        session,
        "kAPFSVolumeGroupSiblingFSIndexKey",
        "kAPFSVolumeGroupSiblingFSIndexKey"));
    keys.push_back(resolve_volume_create_key(
        session,
        "kAPFSVolumeCreateSynchronousKey",
        "kAPFSVolumeCreateSynchronousKey"));
    keys.push_back(resolve_volume_create_key(
        session,
        "kAPFSVolumeNoAutomountAtCreateKey",
        "kAPFSVolumeNoAutomountAtCreateKey"));
    keys.push_back(resolve_volume_create_key(session, "kAPFSVolumeCaseSensitiveKey", "kAPFSVolumeCaseSensitiveKey"));
    return keys;
}

auto volume_create_key_observations(std::vector<VolumeCreateKeyResolution> const &keys) -> JsonValue {
    JsonValue observations = JsonValue::array();
    for (VolumeCreateKeyResolution const &key : keys) {
        observations.as_array().push_back(key.observation);
    }
    return observations;
}

auto find_volume_create_key(std::vector<VolumeCreateKeyResolution> const &keys,
                            char const *symbol_name) -> CFStringRef {
    for (VolumeCreateKeyResolution const &key : keys) {
        if (key.symbol_name == symbol_name) {
            return key.key;
        }
    }
    return nullptr;
}

auto set_dictionary_string(CFMutableDictionaryRef dictionary, CFStringRef key, char const *value) -> bool {
    if (dictionary == nullptr || key == nullptr) {
        return false;
    }
    CFStringRef cf_value = CFStringCreateWithCString(kCFAllocatorDefault, value, kCFStringEncodingUTF8);
    if (cf_value == nullptr) {
        return false;
    }
    CFDictionarySetValue(dictionary, key, cf_value);
    CFRelease(cf_value);
    return true;
}

auto set_dictionary_number(CFMutableDictionaryRef dictionary, CFStringRef key, long long value) -> bool {
    if (dictionary == nullptr || key == nullptr) {
        return false;
    }
    CFNumberRef cf_value = CFNumberCreate(kCFAllocatorDefault, kCFNumberLongLongType, &value);
    if (cf_value == nullptr) {
        return false;
    }
    CFDictionarySetValue(dictionary, key, cf_value);
    CFRelease(cf_value);
    return true;
}

auto set_dictionary_bool(CFMutableDictionaryRef dictionary, CFStringRef key, bool value) -> bool {
    if (dictionary == nullptr || key == nullptr) {
        return false;
    }
    CFDictionarySetValue(dictionary, key, value ? kCFBooleanTrue : kCFBooleanFalse);
    return true;
}

auto add_volume_create_candidate(std::vector<VolumeCreateKeyResolution> const &keys,
                                 char const *candidate_name,
                                 long long fsindex,
                                 std::optional<long long> sibling_fsindex) -> JsonValue {
    JsonValue candidate = JsonValue::object();
    auto &root = candidate.as_object();
    root["name"] = candidate_name;
    root["fsindex_candidate"] = fsindex;
    if (sibling_fsindex.has_value()) {
        root["group_sibling_fsindex_candidate"] = *sibling_fsindex;
    }

    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(
        kCFAllocatorDefault,
        0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    root["dictionary_observation_before"] = observe_cf_pointer(dictionary);
    if (dictionary == nullptr) {
        root["status"] = "blocked";
        root["error"] = "CFDictionaryCreateMutable returned null";
        return candidate;
    }

    JsonValue inserted = JsonValue::array();
    auto record_insert = [&inserted](char const *symbol_name, bool ok) {
        JsonValue item = JsonValue::object();
        item.as_object()["symbol_name"] = symbol_name;
        item.as_object()["inserted"] = ok;
        inserted.as_array().push_back(std::move(item));
    };

    record_insert("kAPFSVolumeNameKey",
                  set_dictionary_string(
                      dictionary,
                      find_volume_create_key(keys, "kAPFSVolumeNameKey"),
                      "apfs-poc-fsindex-dry-run"));
    record_insert("kAPFSVolumeRoleKey",
                  set_dictionary_number(dictionary, find_volume_create_key(keys, "kAPFSVolumeRoleKey"), 0));
    record_insert("kAPFSVolumeFSIndexKey",
                  set_dictionary_number(dictionary, find_volume_create_key(keys, "kAPFSVolumeFSIndexKey"), fsindex));
    if (sibling_fsindex.has_value()) {
        record_insert("kAPFSVolumeGroupSiblingFSIndexKey",
                      set_dictionary_number(
                          dictionary,
                          find_volume_create_key(keys, "kAPFSVolumeGroupSiblingFSIndexKey"),
                          *sibling_fsindex));
    }
    record_insert("kAPFSVolumeCreateSynchronousKey",
                  set_dictionary_bool(
                      dictionary,
                      find_volume_create_key(keys, "kAPFSVolumeCreateSynchronousKey"),
                      false));
    record_insert("kAPFSVolumeNoAutomountAtCreateKey",
                  set_dictionary_bool(
                      dictionary,
                      find_volume_create_key(keys, "kAPFSVolumeNoAutomountAtCreateKey"),
                      true));
    record_insert("kAPFSVolumeCaseSensitiveKey",
                  set_dictionary_bool(
                      dictionary,
                      find_volume_create_key(keys, "kAPFSVolumeCaseSensitiveKey"),
                      false));

    root["inserted_keys"] = std::move(inserted);
    root["dictionary_observation_after"] = observe_cf_pointer(dictionary);
    root["dictionary"] = cf_type_to_json(dictionary);
    root["status"] = "ok";
    CFRelease(dictionary);
    return candidate;
}

auto run_volume_create_fsindex_dry_run_case(FrameworkSession const &session,
                                            VolumeCreateApiKind api_kind,
                                            std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeCreateFsIndexDryRun);
    root["target_api"] = volume_create_api_name(api_kind);
    root["device"] = device_name;
    root["live_call_invoked"] = false;
    root["safety_boundary"] = "dry-run only; APFSVolumeCreate* is not called";
    root["abi_hypothesis"] = volume_create_fsindex_hypothesis_json(api_kind);

    auto [function, error] = lookup_symbol<APFSVolumeCreateFn>(session, volume_create_api_name(api_kind));
    root["create_symbol_found"] = (function != nullptr);
    if (function != nullptr) {
        root["create_symbol_pointer"] = pointer_json(reinterpret_cast<void const *>(function));
    } else {
        root["status"] = "blocked";
        root["error"] = error;
        return result;
    }

    std::vector<VolumeCreateKeyResolution> keys = resolve_volume_create_keys(session);
    root["key_constants"] = volume_create_key_observations(keys);

    JsonValue candidates = JsonValue::array();
    candidates.as_array().push_back(add_volume_create_candidate(keys, "fsindex-only-zero", 0, std::nullopt));
    candidates.as_array().push_back(add_volume_create_candidate(keys, "fsindex-with-sibling-zero-one", 1, 0));
    root["dictionary_candidates"] = std::move(candidates);
    root["status"] = "ok";
    release_volume_create_keys(keys);
    return result;
}

auto volume_info_first_argument_variants(std::string const &device_name) -> JsonValue {
    JsonValue variants = JsonValue::array();

    JsonValue bsd_name = JsonValue::object();
    bsd_name.as_object()["kind"] = "cfstring_bsd_name";
    bsd_name.as_object()["value"] = device_name;
    variants.as_array().push_back(std::move(bsd_name));

    JsonValue device_path = JsonValue::object();
    device_path.as_object()["kind"] = "cfstring_device_path";
    device_path.as_object()["value"] = "/dev/" + device_name;
    variants.as_array().push_back(std::move(device_path));

    JsonValue mounts = gather_mounts_for_device(device_name);
    bool added_mount = false;
    for (JsonValue const &mount : mounts.as_array()) {
        JsonValue mounted_path = JsonValue::object();
        mounted_path.as_object()["kind"] = "cfstring_mounted_path";
        mounted_path.as_object()["value"] = mount.as_object().at("mount_on").string_or();
        variants.as_array().push_back(std::move(mounted_path));
        added_mount = true;
    }

    if (!added_mount) {
        JsonValue unavailable = JsonValue::object();
        unavailable.as_object()["kind"] = "cfstring_mounted_path";
        unavailable.as_object()["unavailable"] = true;
        unavailable.as_object()["reason"] = "no matching mountpoint found";
        variants.as_array().push_back(std::move(unavailable));
    }

    return variants;
}

auto volume_info_second_argument_kinds() -> std::vector<VolumeInfoSecondArgKind> {
    return {
        VolumeInfoSecondArgKind::Null,
        VolumeInfoSecondArgKind::MutableDictionary,
        VolumeInfoSecondArgKind::MutableDictionaryOutSlot,
        VolumeInfoSecondArgKind::CfTypeOutSlot,
        VolumeInfoSecondArgKind::CfDictionaryOutSlot,
        VolumeInfoSecondArgKind::RawOutSlot,
    };
}

auto run_volume_info_cfstring_case(FrameworkSession const &session,
                                   VolumeInfoApiKind api_kind,
                                   std::string const &first_kind,
                                   std::string const &first_value,
                                   VolumeInfoSecondArgKind second_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);
    root["side_effect_boundary"] = "read-only APFSVolumeInfoForUnmountedDisk probe";

    auto [function, error] = lookup_symbol<APFSVolumeInfoObjectFn>(session, volume_info_api_name(api_kind));
    root["symbol_found"] = (function != nullptr);
    if (function == nullptr) {
        root["status"] = "blocked";
        root["error"] = error;
        return result;
    }
    root["symbol_pointer"] = pointer_json(reinterpret_cast<void const *>(function));

    CFStringRef first_argument =
        CFStringCreateWithCString(kCFAllocatorDefault, first_value.c_str(), kCFStringEncodingUTF8);
    root["first_argument_observation"] = observe_cf_pointer(first_argument);
    if (first_argument == nullptr) {
        root["status"] = "blocked";
        root["error"] = "CFStringCreateWithCString returned null";
        return result;
    }

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef mutable_dictionary_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFDictionaryRef cf_dictionary_slot = nullptr;
    void *raw_slot = nullptr;
    void *second_argument = nullptr;

    JsonValue second_storage = JsonValue::object();
    auto &storage = second_storage.as_object();
    storage["requested_kind"] = volume_info_second_arg_kind_name(second_kind);

    if (second_kind == VolumeInfoSecondArgKind::MutableDictionary ||
        second_kind == VolumeInfoSecondArgKind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        storage["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (second_kind) {
        case VolumeInfoSecondArgKind::Null:
            second_argument = nullptr;
            storage["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case VolumeInfoSecondArgKind::MutableDictionary:
            second_argument = mutable_dictionary;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            break;
        case VolumeInfoSecondArgKind::MutableDictionaryOutSlot:
            mutable_dictionary_slot = mutable_dictionary;
            second_argument = &mutable_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(mutable_dictionary_slot);
            break;
        case VolumeInfoSecondArgKind::CfTypeOutSlot:
            second_argument = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case VolumeInfoSecondArgKind::CfDictionaryOutSlot:
            second_argument = &cf_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(cf_dictionary_slot);
            break;
        case VolumeInfoSecondArgKind::RawOutSlot:
            second_argument = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
    }

    int const return_code = function(const_cast<void *>(static_cast<void const *>(first_argument)), second_argument);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);

    CFTypeRef observed = nullptr;
    switch (second_kind) {
        case VolumeInfoSecondArgKind::Null:
            storage["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case VolumeInfoSecondArgKind::MutableDictionary:
            storage["argument_pointer_after"] = pointer_json(mutable_dictionary);
            observed = mutable_dictionary;
            break;
        case VolumeInfoSecondArgKind::MutableDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(mutable_dictionary_slot);
            observed = mutable_dictionary_slot;
            break;
        case VolumeInfoSecondArgKind::CfTypeOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            observed = cf_type_slot;
            break;
        case VolumeInfoSecondArgKind::CfDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(cf_dictionary_slot);
            observed = cf_dictionary_slot;
            break;
        case VolumeInfoSecondArgKind::RawOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(raw_slot);
            observed = static_cast<CFTypeRef>(raw_slot);
            break;
    }

    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr && CFGetTypeID(observed) == CFDictionaryGetTypeID()) {
        storage["observed_dictionary"] = cf_type_to_json(observed);
    }
    root["second_arg_storage"] = std::move(second_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_dictionary != nullptr) {
        CFRelease(mutable_dictionary);
    }
    CFRelease(first_argument);
    return result;
}

auto run_volume_info_cfstring_subprocess(FrameworkSession const &session,
                                         VolumeInfoApiKind api_kind,
                                         std::string const &first_kind,
                                         std::string const &first_value,
                                         VolumeInfoSecondArgKind second_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        root["status"] = "error";
        root["error"] = std::string("pipe failed: ") + std::strerror(errno);
        return result;
    }

    pid_t const child = fork();
    if (child < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        root["status"] = "error";
        root["error"] = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }

    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);

        JsonValue child_result =
            run_volume_info_cfstring_case(session, api_kind, first_kind, first_value, second_kind);
        std::string output = child_result.to_string();
        output.push_back('\n');
        static_cast<void>(write(STDOUT_FILENO, output.data(), output.size()));
        _exit(0);
    }

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(bytes_read));
    }
    close(pipe_fds[0]);

    int wait_status = 0;
    if (waitpid(child, &wait_status, 0) < 0) {
        root["status"] = "error";
        root["error"] = std::string("waitpid failed: ") + std::strerror(errno);
        return result;
    }

    if (WIFEXITED(wait_status)) {
        root["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
        if (!output.empty()) {
            try {
                JsonValue parsed = parse_json(output);
                parsed.as_object()["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
                return parsed;
            } catch (std::exception const &exception) {
                root["status"] = "error";
                root["error"] = exception.what();
                root["child_stdout"] = output;
                return result;
            }
        }
        root["status"] = "error";
        root["error"] = "child exited without output";
        return result;
    }

    if (WIFSIGNALED(wait_status)) {
        root["status"] = "crashed";
        root["signal"] = static_cast<long long>(WTERMSIG(wait_status));
        std::string const name = signal_name(WTERMSIG(wait_status));
        if (!name.empty()) {
            root["signal_name"] = name;
        }
        return result;
    }

    root["status"] = "error";
    root["error"] = "child did not exit normally";
    return result;
}

auto run_volume_info_cfstring_readonly_case(FrameworkSession const &session,
                                            VolumeInfoApiKind api_kind,
                                            std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["device"] = device_name;
    root["safety_boundary"] = "read-only isolated APFSVolumeInfoForUnmountedDisk probes";
    root["abi_hypothesis"] = volume_info_cfstring_hypothesis_json(api_kind);

    JsonValue first_variants = volume_info_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;
    root["cases"] = JsonValue::array();

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            for (VolumeInfoSecondArgKind second_kind : volume_info_second_argument_kinds()) {
                JsonValue skipped = JsonValue::object();
                skipped.as_object()["status"] = "skipped";
                skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                skipped.as_object()["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);
                skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                root["cases"].as_array().push_back(std::move(skipped));
            }
            continue;
        }

        for (VolumeInfoSecondArgKind second_kind : volume_info_second_argument_kinds()) {
            root["cases"].as_array().push_back(run_volume_info_cfstring_subprocess(
                session,
                api_kind,
                variant_object.at("kind").string_or(),
                variant_object.at("value").string_or(),
                second_kind));
        }
    }

    bool any_ok = false;
    bool any_returned_without_crash = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned_without_crash = true;
        } else if (status == "error") {
            any_returned_without_crash = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned_without_crash ? "error" : "blocked");
    root["summary"] = any_ok
        ? "at least one CFString volume info probe returned success"
        : "CFString probes returned without process crash but did not produce success";
    return result;
}

struct ApiStringInputStorage {
    std::vector<char> c_string;
    CFStringRef cf_string = nullptr;

    ~ApiStringInputStorage() {
        if (cf_string != nullptr) {
            CFRelease(cf_string);
        }
    }
};

auto make_api_string_input(std::string const &value, bool as_cf_string, ApiStringInputStorage &storage) -> void * {
    if (!as_cf_string) {
        storage.c_string.assign(value.begin(), value.end());
        storage.c_string.push_back('\0');
        return storage.c_string.data();
    }

    storage.cf_string = CFStringCreateWithCString(kCFAllocatorDefault, value.c_str(), kCFStringEncodingUTF8);
    return const_cast<void *>(static_cast<void const *>(storage.cf_string));
}

auto payload_input_value(PayloadInputKind kind, std::string const &device_name) -> std::string {
    std::string value;
    switch (kind) {
        case PayloadInputKind::CStringBsdName:
        case PayloadInputKind::CFStringBsdName:
            return device_name;
        case PayloadInputKind::CStringDevicePath:
        case PayloadInputKind::CFStringDevicePath:
            return "/dev/" + device_name;
    }
    return {};
}

auto make_payload_input(PayloadInputKind kind, std::string const &device_name, ApiStringInputStorage &storage) -> void * {
    bool const as_cf_string = kind == PayloadInputKind::CFStringBsdName ||
                              kind == PayloadInputKind::CFStringDevicePath;
    return make_api_string_input(payload_input_value(kind, device_name), as_cf_string, storage);
}

auto firmlink_input_value(FirmlinkInputKind kind, std::string const &device_name) -> std::string {
    switch (kind) {
        case FirmlinkInputKind::CStringBsdName:
        case FirmlinkInputKind::CFStringBsdName:
            return device_name;
        case FirmlinkInputKind::CStringDevicePath:
        case FirmlinkInputKind::CFStringDevicePath:
            return "/dev/" + device_name;
    }
    return {};
}

auto make_firmlink_input(FirmlinkInputKind kind, std::string const &device_name, ApiStringInputStorage &storage)
    -> void * {
    bool const as_cf_string = kind == FirmlinkInputKind::CFStringBsdName ||
                              kind == FirmlinkInputKind::CFStringDevicePath;
    return make_api_string_input(firmlink_input_value(kind, device_name), as_cf_string, storage);
}

auto serialize_payload_bytes(JsonValue::Object &root, std::uint8_t const *payload, std::size_t length) -> void {
    root["payload_length"] = static_cast<long long>(length);
    root["payload_hex"] = raw_bytes_hex(payload, length);
    root["payload_bytes"] = raw_bytes_full(payload, length);
}

auto run_payload_get_capture_case(FrameworkSession const &session,
                                  PayloadApiKind api_kind,
                                  std::string const &device_name,
                                  PayloadInputKind input_kind,
                                  PayloadCallKind call_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = payload_input_kind_name(input_kind);
    root["input_value"] = payload_input_value(input_kind, device_name);
    root["call_kind"] = payload_call_kind_name(call_kind);
    root["full_payload_capture"] = true;

    void *symbol = dlsym(session.handle, payload_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    ApiStringInputStorage input_storage;
    void *input = make_payload_input(input_kind, device_name, input_storage);
    root["input_pointer"] = pointer_json(input);
    if (input == nullptr) {
        root["status"] = "blocked";
        root["error"] = "input construction returned null";
        return result;
    }

    int return_code = 0;
    void *payload_pointer = nullptr;
    std::size_t size_length = 4096;
    std::uint64_t u64_length = 4096;
    std::vector<std::uint8_t> buffer(4096, 0);
    CFTypeRef cf_payload = nullptr;

    switch (call_kind) {
        case PayloadCallKind::OutPointerSizeTLength: {
            auto function = reinterpret_cast<APFSVolumePayloadGetOutSizeFn>(symbol);
            return_code = function(input, &payload_pointer, &size_length);
            root["length_after"] = static_cast<long long>(size_length);
            root["payload_pointer"] = pointer_json(payload_pointer);
            if (return_code == 0 && payload_pointer != nullptr && size_length <= 65536) {
                serialize_payload_bytes(root, static_cast<std::uint8_t const *>(payload_pointer), size_length);
            }
            break;
        }
        case PayloadCallKind::OutPointerU64Length: {
            auto function = reinterpret_cast<APFSVolumePayloadGetOutU64Fn>(symbol);
            return_code = function(input, &payload_pointer, &u64_length);
            root["length_after"] = static_cast<long long>(u64_length);
            root["payload_pointer"] = pointer_json(payload_pointer);
            if (return_code == 0 && payload_pointer != nullptr && u64_length <= 65536) {
                serialize_payload_bytes(
                    root,
                    static_cast<std::uint8_t const *>(payload_pointer),
                    static_cast<std::size_t>(u64_length));
            }
            break;
        }
        case PayloadCallKind::BufferSizeTLength: {
            auto function = reinterpret_cast<APFSVolumePayloadGetBufferSizeFn>(symbol);
            return_code = function(input, buffer.data(), &size_length);
            root["length_after"] = static_cast<long long>(size_length);
            root["buffer_preview_after"] = raw_bytes_preview(buffer.data(), buffer.size());
            if (return_code == 0 && size_length <= buffer.size()) {
                serialize_payload_bytes(root, buffer.data(), size_length);
            }
            break;
        }
        case PayloadCallKind::BufferU64Length: {
            auto function = reinterpret_cast<APFSVolumePayloadGetBufferU64Fn>(symbol);
            return_code = function(input, buffer.data(), &u64_length);
            root["length_after"] = static_cast<long long>(u64_length);
            root["buffer_preview_after"] = raw_bytes_preview(buffer.data(), buffer.size());
            if (return_code == 0 && u64_length <= buffer.size()) {
                serialize_payload_bytes(root, buffer.data(), static_cast<std::size_t>(u64_length));
            }
            break;
        }
        case PayloadCallKind::CfTypeOutSlot: {
            auto function = reinterpret_cast<APFSVolumePayloadGetCfOutFn>(symbol);
            return_code = function(input, &cf_payload);
            root["cf_payload_observation"] = observe_cf_pointer(cf_payload);
            if (return_code == 0 && cf_payload != nullptr) {
                root["cf_payload"] = cf_type_to_json(cf_payload);
            }
            break;
        }
    }

    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    root["status"] = (return_code == 0 ? "ok" : "error");
    return result;
}

auto run_payload_get_capture_subprocess(FrameworkSession const &session,
                                        PayloadApiKind api_kind,
                                        std::string const &device_name,
                                        PayloadInputKind input_kind,
                                        PayloadCallKind call_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = payload_input_kind_name(input_kind);
    root["input_value"] = payload_input_value(input_kind, device_name);
    root["call_kind"] = payload_call_kind_name(call_kind);

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        root["status"] = "error";
        root["error"] = std::string("pipe failed: ") + std::strerror(errno);
        return result;
    }

    pid_t const child = fork();
    if (child < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        root["status"] = "error";
        root["error"] = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }

    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        JsonValue child_result = run_payload_get_capture_case(session, api_kind, device_name, input_kind, call_kind);
        std::string output = child_result.to_string();
        output.push_back('\n');
        static_cast<void>(write(STDOUT_FILENO, output.data(), output.size()));
        _exit(0);
    }

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(bytes_read));
    }
    close(pipe_fds[0]);

    int wait_status = 0;
    if (waitpid(child, &wait_status, 0) < 0) {
        root["status"] = "error";
        root["error"] = std::string("waitpid failed: ") + std::strerror(errno);
        return result;
    }

    if (WIFEXITED(wait_status)) {
        root["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
        if (!output.empty()) {
            try {
                JsonValue parsed = parse_json(output);
                parsed.as_object()["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
                return parsed;
            } catch (std::exception const &exception) {
                root["status"] = "error";
                root["error"] = exception.what();
                root["child_stdout"] = output;
                return result;
            }
        }
        root["status"] = "error";
        root["error"] = "child exited without output";
        return result;
    }

    if (WIFSIGNALED(wait_status)) {
        root["status"] = "crashed";
        root["signal"] = static_cast<long long>(WTERMSIG(wait_status));
        std::string const name = signal_name(WTERMSIG(wait_status));
        if (!name.empty()) {
            root["signal_name"] = name;
        }
        return result;
    }

    root["status"] = "error";
    root["error"] = "child did not exit normally";
    return result;
}

auto run_payload_get_capture(FrameworkSession const &session,
                             PayloadApiKind api_kind,
                             std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = payload_get_hypothesis_json(api_kind);
    root["full_payload_capture"] = true;
    root["cases"] = JsonValue::array();

    std::vector<PayloadInputKind> input_kinds = {
        PayloadInputKind::CStringBsdName,
        PayloadInputKind::CStringDevicePath,
        PayloadInputKind::CFStringBsdName,
        PayloadInputKind::CFStringDevicePath,
    };
    std::vector<PayloadCallKind> call_kinds = {
        PayloadCallKind::OutPointerSizeTLength,
        PayloadCallKind::OutPointerU64Length,
        PayloadCallKind::BufferSizeTLength,
        PayloadCallKind::BufferU64Length,
        PayloadCallKind::CfTypeOutSlot,
    };

    for (PayloadInputKind input_kind : input_kinds) {
        for (PayloadCallKind call_kind : call_kinds) {
            root["cases"].as_array().push_back(
                run_payload_get_capture_subprocess(session, api_kind, device_name, input_kind, call_kind));
        }
    }

    bool any_ok = false;
    bool any_returned = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned = true;
        } else if (status == "error") {
            any_returned = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one payload ABI candidate returned success"
                             : "payload ABI candidates did not return success";
    return result;
}

auto firmlink_output_kinds() -> std::vector<FirmlinkOutputKind> {
    return {
        FirmlinkOutputKind::Null,
        FirmlinkOutputKind::MutableDictionary,
        FirmlinkOutputKind::MutableDictionaryOutSlot,
        FirmlinkOutputKind::CfTypeOutSlot,
        FirmlinkOutputKind::CfArrayOutSlot,
        FirmlinkOutputKind::RawOutSlot,
    };
}

auto firmlink_input_kinds() -> std::vector<FirmlinkInputKind> {
    return {
        FirmlinkInputKind::CStringBsdName,
        FirmlinkInputKind::CStringDevicePath,
        FirmlinkInputKind::CFStringBsdName,
        FirmlinkInputKind::CFStringDevicePath,
    };
}

auto observe_firmlink_output(JsonValue::Object &storage,
                             FirmlinkOutputKind output_kind,
                             void *argument,
                             CFMutableDictionaryRef mutable_dictionary,
                             CFMutableDictionaryRef mutable_dictionary_slot,
                             CFTypeRef cf_type_slot,
                             CFArrayRef cf_array_slot,
                             void *raw_slot) -> void {
    CFTypeRef observed = nullptr;
    switch (output_kind) {
        case FirmlinkOutputKind::Null:
            storage["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case FirmlinkOutputKind::MutableDictionary:
            storage["argument_pointer_after"] = pointer_json(mutable_dictionary);
            observed = mutable_dictionary;
            break;
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(mutable_dictionary_slot);
            observed = mutable_dictionary_slot;
            break;
        case FirmlinkOutputKind::CfTypeOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            observed = cf_type_slot;
            break;
        case FirmlinkOutputKind::CfArrayOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(cf_array_slot);
            observed = cf_array_slot;
            break;
        case FirmlinkOutputKind::RawOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(raw_slot);
            observed = static_cast<CFTypeRef>(raw_slot);
            break;
    }

    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr) {
        CFTypeID const type_id = CFGetTypeID(observed);
        if (type_id == CFDictionaryGetTypeID() || type_id == CFArrayGetTypeID() ||
            type_id == CFStringGetTypeID() || type_id == CFBooleanGetTypeID() ||
            type_id == CFNumberGetTypeID() || type_id == CFDataGetTypeID()) {
            storage["observed_value"] = cf_type_to_json(observed);
        }
    }
}

auto run_firmlink_get_case(FrameworkSession const &session,
                           FirmlinkApiKind api_kind,
                           std::string const &device_name,
                           FirmlinkInputKind input_kind,
                           FirmlinkOutputKind output_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = firmlink_input_kind_name(input_kind);
    root["input_value"] = firmlink_input_value(input_kind, device_name);
    root["output_kind"] = firmlink_output_kind_name(output_kind);
    root["side_effect_boundary"] = "isolated read-only APFSContainerVolumeGroupGetFirmlinks probe";

    void *symbol = dlsym(session.handle, firmlink_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    ApiStringInputStorage input_storage;
    void *input = make_firmlink_input(input_kind, device_name, input_storage);
    root["input_pointer"] = pointer_json(input);
    if (input == nullptr) {
        root["status"] = "blocked";
        root["error"] = "input construction returned null";
        return result;
    }

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef mutable_dictionary_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFArrayRef cf_array_slot = nullptr;
    void *raw_slot = nullptr;
    void *output = nullptr;

    JsonValue output_storage = JsonValue::object();
    auto &storage = output_storage.as_object();
    storage["requested_kind"] = firmlink_output_kind_name(output_kind);

    if (output_kind == FirmlinkOutputKind::MutableDictionary ||
        output_kind == FirmlinkOutputKind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        storage["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (output_kind) {
        case FirmlinkOutputKind::Null:
            output = nullptr;
            storage["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case FirmlinkOutputKind::MutableDictionary:
            output = mutable_dictionary;
            storage["argument_pointer_before"] = pointer_json(output);
            break;
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            mutable_dictionary_slot = mutable_dictionary;
            output = &mutable_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(mutable_dictionary_slot);
            break;
        case FirmlinkOutputKind::CfTypeOutSlot:
            output = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case FirmlinkOutputKind::CfArrayOutSlot:
            output = &cf_array_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_array_slot);
            break;
        case FirmlinkOutputKind::RawOutSlot:
            output = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
    }

    auto function = reinterpret_cast<APFSFirmlinksGetFn>(symbol);
    int const return_code = function(input, output);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    observe_firmlink_output(storage,
                            output_kind,
                            output,
                            mutable_dictionary,
                            mutable_dictionary_slot,
                            cf_type_slot,
                            cf_array_slot,
                            raw_slot);
    root["output_storage"] = std::move(output_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_dictionary != nullptr) {
        CFRelease(mutable_dictionary);
    }
    return result;
}

auto run_firmlink_get_subprocess(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name,
                                 FirmlinkInputKind input_kind,
                                 FirmlinkOutputKind output_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = firmlink_input_kind_name(input_kind);
    root["input_value"] = firmlink_input_value(input_kind, device_name);
    root["output_kind"] = firmlink_output_kind_name(output_kind);

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        root["status"] = "error";
        root["error"] = std::string("pipe failed: ") + std::strerror(errno);
        return result;
    }

    pid_t const child = fork();
    if (child < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        root["status"] = "error";
        root["error"] = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }

    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        JsonValue child_result = run_firmlink_get_case(session, api_kind, device_name, input_kind, output_kind);
        std::string output = child_result.to_string();
        output.push_back('\n');
        static_cast<void>(write(STDOUT_FILENO, output.data(), output.size()));
        _exit(0);
    }

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(bytes_read));
    }
    close(pipe_fds[0]);

    int wait_status = 0;
    if (waitpid(child, &wait_status, 0) < 0) {
        root["status"] = "error";
        root["error"] = std::string("waitpid failed: ") + std::strerror(errno);
        return result;
    }

    if (WIFEXITED(wait_status)) {
        root["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
        if (!output.empty()) {
            try {
                JsonValue parsed = parse_json(output);
                parsed.as_object()["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
                return parsed;
            } catch (std::exception const &exception) {
                root["status"] = "error";
                root["error"] = exception.what();
                root["child_stdout"] = output;
                return result;
            }
        }
        root["status"] = "error";
        root["error"] = "child exited without output";
        return result;
    }

    if (WIFSIGNALED(wait_status)) {
        root["status"] = "crashed";
        root["signal"] = static_cast<long long>(WTERMSIG(wait_status));
        std::string const name = signal_name(WTERMSIG(wait_status));
        if (!name.empty()) {
            root["signal_name"] = name;
        }
        return result;
    }

    root["status"] = "error";
    root["error"] = "child did not exit normally";
    return result;
}

auto run_firmlink_stitch_dry_run(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = firmlink_hypothesis_json(api_kind);
    root["side_effect_boundary"] = "symbol resolution only; APFSContainerStitchVolumeGroup is not invoked";
    root["live_call_invoked"] = false;

    auto [function, error] = lookup_symbol<APFSStitchVolumeGroupFn>(session, firmlink_api_name(api_kind));
    root["symbol_found"] = (function != nullptr);
    if (function == nullptr) {
        root["status"] = "blocked";
        root["error"] = error;
        return result;
    }

    root["symbol_pointer"] = pointer_json(reinterpret_cast<void const *>(function));
    root["candidate_input"] = device_name;
    root["status"] = "ok";
    return result;
}

auto run_firmlink_readonly_dry_run(FrameworkSession const &session,
                                   FirmlinkApiKind api_kind,
                                   std::string const &device_name) -> JsonValue {
    if (api_kind == FirmlinkApiKind::StitchVolumeGroup) {
        return run_firmlink_stitch_dry_run(session, api_kind, device_name);
    }

    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = firmlink_hypothesis_json(api_kind);
    root["side_effect_boundary"] = "isolated read-only APFSContainerVolumeGroupGetFirmlinks probes";
    root["cases"] = JsonValue::array();

    for (FirmlinkInputKind input_kind : firmlink_input_kinds()) {
        for (FirmlinkOutputKind output_kind : firmlink_output_kinds()) {
            root["cases"].as_array().push_back(
                run_firmlink_get_subprocess(session, api_kind, device_name, input_kind, output_kind));
        }
    }

    bool any_ok = false;
    bool any_returned = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned = true;
        } else if (status == "error") {
            any_returned = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one firmlink ABI candidate returned success"
                             : "firmlink ABI candidates did not return success";
    return result;
}

auto record_stream_prepare_step(JsonValue &step,
                                void *stream_handle,
                                std::vector<std::uint8_t> const &slot_a,
                                std::vector<std::uint8_t> const &slot_b,
                                int return_code) -> void {
    auto &object = step.as_object();
    object["stream_handle_after"] = pointer_json(stream_handle);
    object["slot_a_after"] = raw_bytes_preview(slot_a.data(), slot_a.size());
    object["slot_b_after"] = raw_bytes_preview(slot_b.data(), slot_b.size());
    object["result"] = return_code_json(return_code);
}

auto run_stream_create_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = "stream-create";
    root["target_api"] = stream_api_name(api_kind);
    root["abi_hypothesis"] = stream_api_hypothesis_json(api_kind, ApfsApiScenario::StreamCreate);

    auto [prepare_fn, prepare_error] = lookup_symbol<APFSStreamCreatePrepareFn>(session, "APFSStreamCreatePrepare");
    auto [read_fn, read_error] = lookup_symbol<APFSStreamCreateReadFn>(session, "APFSStreamCreateRead");
    auto [estimate_fn, estimate_error] =
        lookup_symbol<APFSStreamCreateEstimateProgressFn>(session, "APFSStreamCreateEstimateProgress");
    auto [finish_fn, finish_error] = lookup_symbol<APFSStreamCreateFinishFn>(session, "APFSStreamCreateFinish");

    root["prepare_symbol_found"] = (prepare_fn != nullptr);
    root["read_symbol_found"] = (read_fn != nullptr);
    root["estimate_symbol_found"] = (estimate_fn != nullptr);
    root["finish_symbol_found"] = (finish_fn != nullptr);

    if (prepare_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = prepare_error;
        return result;
    }
    if ((api_kind == StreamApiKind::CreateRead || api_kind == StreamApiKind::CreateEstimateProgress) && read_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = read_error;
        return result;
    }
    if (api_kind == StreamApiKind::CreateEstimateProgress && estimate_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = estimate_error;
        return result;
    }
    if (api_kind == StreamApiKind::CreateFinish && finish_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = finish_error;
        return result;
    }

    StreamCreateScenarioState state;
    JsonValue prepare_step = JsonValue::object();
    prepare_step.as_object()["input_context_before"] = pointer_json(nullptr);
    prepare_step.as_object()["slot_a_before"] = raw_bytes_preview(state.state_slot_a.data(), state.state_slot_a.size());
    prepare_step.as_object()["slot_b_before"] = raw_bytes_preview(state.state_slot_b.data(), state.state_slot_b.size());
    prepare_step.as_object()["stream_handle_before"] = pointer_json(state.stream_handle);
    int const prepare_return =
        prepare_fn(nullptr, state.state_slot_a.data(), state.state_slot_b.data(), nullptr, &state.stream_handle);
    record_stream_prepare_step(prepare_step, state.stream_handle, state.state_slot_a, state.state_slot_b, prepare_return);
    root["prepare_step"] = std::move(prepare_step);
    if (prepare_return != 0) {
        root["status"] = "error";
        root["error"] = "APFSStreamCreatePrepare returned non-zero";
        return result;
    }
    if (state.stream_handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = "APFSStreamCreatePrepare did not populate a stream handle";
        return result;
    }

    if (api_kind == StreamApiKind::CreatePrepare) {
        root["status"] = "ok";
        return result;
    }

    JsonValue read_step = JsonValue::object();
    read_step.as_object()["stream_handle_before"] = pointer_json(state.stream_handle);
    read_step.as_object()["chunk_buffer_before"] =
        raw_bytes_preview(state.chunk_buffer.data(), state.chunk_buffer.size());
    read_step.as_object()["chunk_result_before"] =
        raw_bytes_preview(state.chunk_result.data(), state.chunk_result.size());
    int const read_return =
        read_fn(state.stream_handle,
                state.chunk_buffer.data(),
                static_cast<int>(state.chunk_buffer.size()),
                state.chunk_result.data());
    read_step.as_object()["chunk_result_after"] =
        raw_bytes_preview(state.chunk_result.data(), state.chunk_result.size());
    read_step.as_object()["result"] = return_code_json(read_return);
    root["read_step"] = std::move(read_step);
    if (read_return != 0) {
        root["status"] = "error";
        root["error"] = "APFSStreamCreateRead returned non-zero";
        return result;
    }

    if (api_kind == StreamApiKind::CreateRead) {
        root["status"] = "ok";
        return result;
    }

    if (api_kind == StreamApiKind::CreateEstimateProgress) {
        JsonValue estimate_step = JsonValue::object();
        estimate_step.as_object()["progress_before"] = state.progress;
        int const estimate_return = estimate_fn(state.stream_handle, &state.progress);
        estimate_step.as_object()["progress_after"] = state.progress;
        estimate_step.as_object()["result"] = return_code_json(estimate_return);
        root["estimate_step"] = std::move(estimate_step);
        root["status"] = (estimate_return == 0 ? "ok" : "error");
        if (estimate_return != 0) {
            root["error"] = "APFSStreamCreateEstimateProgress returned non-zero";
        }
        return result;
    }

    JsonValue finish_step = JsonValue::object();
    int const finish_return = finish_fn(state.stream_handle);
    finish_step.as_object()["result"] = return_code_json(finish_return);
    root["finish_step"] = std::move(finish_step);
    root["status"] = (finish_return == 0 ? "ok" : "error");
    if (finish_return != 0) {
        root["error"] = "APFSStreamCreateFinish returned non-zero";
    }
    return result;
}

auto run_stream_restore_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = "stream-restore";
    root["target_api"] = stream_api_name(api_kind);
    root["abi_hypothesis"] = stream_api_hypothesis_json(api_kind, ApfsApiScenario::StreamRestore);

    auto [prepare_fn, prepare_error] = lookup_symbol<APFSStreamRestorePrepareFn>(session, "APFSStreamRestorePrepare");
    auto [write_fn, write_error] = lookup_symbol<APFSStreamRestoreWriteFn>(session, "APFSStreamRestoreWrite");
    auto [finish_fn, finish_error] = lookup_symbol<APFSStreamRestoreFinishFn>(session, "APFSStreamRestoreFinish");

    root["prepare_symbol_found"] = (prepare_fn != nullptr);
    root["write_symbol_found"] = (write_fn != nullptr);
    root["finish_symbol_found"] = (finish_fn != nullptr);

    if (prepare_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = prepare_error;
        return result;
    }
    if (api_kind == StreamApiKind::RestoreWrite && write_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = write_error;
        return result;
    }
    if (api_kind == StreamApiKind::RestoreFinish && finish_fn == nullptr) {
        root["status"] = "blocked";
        root["error"] = finish_error;
        return result;
    }

    StreamRestoreScenarioState state;
    JsonValue prepare_step = JsonValue::object();
    prepare_step.as_object()["input_context_before"] = pointer_json(nullptr);
    prepare_step.as_object()["chunk_buffer_before"] =
        raw_bytes_preview(state.chunk_buffer.data(), state.chunk_buffer.size());
    prepare_step.as_object()["stream_handle_before"] = pointer_json(state.stream_handle);
    std::vector<std::uint8_t> empty_slot(0);
    int const prepare_return =
        prepare_fn(nullptr,
                   state.chunk_buffer.data(),
                   static_cast<std::uint64_t>(state.chunk_buffer.size()),
                   nullptr,
                   &state.stream_handle);
    record_stream_prepare_step(prepare_step, state.stream_handle, state.chunk_buffer, empty_slot, prepare_return);
    root["prepare_step"] = std::move(prepare_step);
    if (prepare_return != 0) {
        root["status"] = "error";
        root["error"] = "APFSStreamRestorePrepare returned non-zero";
        return result;
    }
    if (state.stream_handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = "APFSStreamRestorePrepare did not populate a stream handle";
        return result;
    }

    if (api_kind == StreamApiKind::RestorePrepare) {
        root["status"] = "ok";
        return result;
    }

    if (api_kind == StreamApiKind::RestoreWrite) {
        JsonValue write_step = JsonValue::object();
        write_step.as_object()["finished_before"] = static_cast<long long>(state.finished);
        int const write_return =
            write_fn(state.stream_handle,
                     state.chunk_buffer.data(),
                     static_cast<std::uint64_t>(state.chunk_buffer.size()),
                     &state.finished);
        write_step.as_object()["finished_after"] = static_cast<long long>(state.finished);
        write_step.as_object()["result"] = return_code_json(write_return);
        root["write_step"] = std::move(write_step);
        root["status"] = (write_return == 0 ? "ok" : "error");
        if (write_return != 0) {
            root["error"] = "APFSStreamRestoreWrite returned non-zero";
        }
        return result;
    }

    JsonValue finish_step = JsonValue::object();
    int const finish_return = finish_fn(state.stream_handle, 0);
    finish_step.as_object()["result"] = return_code_json(finish_return);
    root["finish_step"] = std::move(finish_step);
    root["status"] = (finish_return == 0 ? "ok" : "error");
    if (finish_return != 0) {
        root["error"] = "APFSStreamRestoreFinish returned non-zero";
    }
    return result;
}

auto run_apfs_api_case_inner(ProbeContext const &context) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["command"] = "__experimental-apfs-api";
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();

    std::optional<ApfsApiScenario> const scenario = parse_apfs_api_scenario(context.scenario_name);
    if (!scenario.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported apfs-api scenario";
        return result;
    }

    std::optional<StreamApiKind> const stream_api_kind = parse_stream_api_kind(context.api_name);
    std::optional<VolumeCreateApiKind> const volume_create_api_kind = parse_volume_create_api_kind(context.api_name);
    std::optional<VolumeInfoApiKind> const volume_info_api_kind = parse_volume_info_api_kind(context.api_name);
    std::optional<PayloadApiKind> const payload_api_kind = parse_payload_api_kind(context.api_name);
    std::optional<FirmlinkApiKind> const firmlink_api_kind = parse_firmlink_api_kind(context.api_name);
    if (!stream_api_kind.has_value() && !volume_create_api_kind.has_value() && !volume_info_api_kind.has_value() &&
        !payload_api_kind.has_value() && !firmlink_api_kind.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported apfs-api symbol";
        return result;
    }

    bool const matches_stream = stream_api_kind.has_value() && scenario_matches_stream_api(*scenario, *stream_api_kind);
    bool const matches_volume_create =
        volume_create_api_kind.has_value() && scenario_matches_volume_create_api(*scenario, *volume_create_api_kind);
    bool const matches_volume_info =
        volume_info_api_kind.has_value() && scenario_matches_volume_info_api(*scenario, *volume_info_api_kind);
    bool const matches_payload = payload_api_kind.has_value() && scenario_matches_payload_api(*scenario, *payload_api_kind);
    bool const matches_firmlink =
        firmlink_api_kind.has_value() && scenario_matches_firmlink_api(*scenario, *firmlink_api_kind);
    if (!matches_stream && !matches_volume_create && !matches_volume_info && !matches_payload && !matches_firmlink) {
        root["status"] = "error";
        root["error"] = "symbol does not match the requested scenario";
        return result;
    }

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = session.error;
        return result;
    }

    JsonValue runtime_result = JsonValue::object();
    if (matches_volume_create) {
        runtime_result = run_volume_create_fsindex_dry_run_case(session, *volume_create_api_kind, context.device_name);
    } else if (matches_volume_info) {
        runtime_result = run_volume_info_cfstring_readonly_case(session, *volume_info_api_kind, context.device_name);
    } else if (matches_payload) {
        runtime_result = run_payload_get_capture(session, *payload_api_kind, context.device_name);
    } else if (matches_firmlink) {
        runtime_result = run_firmlink_readonly_dry_run(session, *firmlink_api_kind, context.device_name);
    } else if (*scenario == ApfsApiScenario::StreamCreate) {
        runtime_result = run_stream_create_scenario_case(session, *stream_api_kind);
    } else {
        runtime_result = run_stream_restore_scenario_case(session, *stream_api_kind);
    }
    dlclose(session.handle);
    return runtime_result;
}

auto run_apfs_api_subprocess(ProbeContext const &context) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    root["device"] = context.device_name;

    std::string const executable = current_executable_path();
    if (executable.empty()) {
        root["status"] = "blocked";
        root["error"] = "current executable path could not be determined";
        return result;
    }

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        root["status"] = "error";
        root["error"] = std::string("pipe failed: ") + std::strerror(errno);
        return result;
    }

    pid_t const child = fork();
    if (child < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        root["status"] = "error";
        root["error"] = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }

    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);

        std::vector<char> executable_buffer(executable.begin(), executable.end());
        executable_buffer.push_back('\0');
        std::vector<char> api_buffer(context.api_name.begin(), context.api_name.end());
        api_buffer.push_back('\0');
        std::vector<char> device_buffer(context.device_name.begin(), context.device_name.end());
        device_buffer.push_back('\0');
        std::vector<char> scenario_buffer(context.scenario_name.begin(), context.scenario_name.end());
        scenario_buffer.push_back('\0');

        char arg0[] = "__experimental-apfs-api";
        char arg_name_flag[] = "--name";
        char arg_device_flag[] = "--device";
        char arg_scenario_flag[] = "--scenario";
        char *argv[] = {
            executable_buffer.data(),
            arg0,
            arg_name_flag,
            api_buffer.data(),
            arg_device_flag,
            device_buffer.data(),
            arg_scenario_flag,
            scenario_buffer.data(),
            nullptr
        };
        char *envp[] = {nullptr};
        execve(executable_buffer.data(), argv, envp);
        _exit(127);
    }

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(bytes_read));
    }
    close(pipe_fds[0]);

    int wait_status = 0;
    if (waitpid(child, &wait_status, 0) < 0) {
        root["status"] = "error";
        root["error"] = std::string("waitpid failed: ") + std::strerror(errno);
        return result;
    }

    root["child_stdout"] = output;
    if (WIFEXITED(wait_status)) {
        root["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
        root["status"] = "ok";
    } else if (WIFSIGNALED(wait_status)) {
        root["status"] = "crashed";
        root["signal"] = static_cast<long long>(WTERMSIG(wait_status));
        std::string const name = signal_name(WTERMSIG(wait_status));
        if (!name.empty()) {
            root["signal_name"] = name;
        }
    } else {
        root["status"] = "error";
        root["error"] = "child did not exit normally";
    }

    if (!output.empty()) {
        try {
            root["parsed_child_result"] = parse_json(output);
        } catch (std::exception const &exception) {
            root["child_parse_error"] = exception.what();
        }
    }

    return result;
}

auto call_apfs_two_arg_function(AbiApiKind api_kind, char const *first_argument, void *second_argument) -> int {
    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        throw std::runtime_error(session.error);
    }

    int return_code = 0;
    if (api_kind == AbiApiKind::ExtendedSpaceInfo) {
        auto [function, error] = lookup_symbol<APFSExtendedSpaceInfoFn>(session, kind_name(api_kind));
        if (function == nullptr) {
            dlclose(session.handle);
            throw std::runtime_error(error);
        }
        return_code = function(first_argument, static_cast<CFDictionaryRef>(second_argument));
    } else {
        auto [function, error] = lookup_symbol<APFSVolumeInfoForUnmountedDiskFn>(session, kind_name(api_kind));
        if (function == nullptr) {
            dlclose(session.handle);
            throw std::runtime_error(error);
        }
        return_code = function(first_argument, static_cast<CFDictionaryRef>(second_argument));
    }

    dlclose(session.handle);
    return return_code;
}

auto run_abi_matrix_case_inner(ProbeContext const &context) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["command"] = "__experimental-abi-matrix";
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["arg1_kind"] = context.first_argument_kind;
    root["arg1_value"] = context.first_argument_value;
    root["arg2_kind"] = context.second_argument_kind;
    root["timestamp_epoch_s"] = now_epoch_seconds();

    std::optional<AbiApiKind> const api_kind = parse_api_kind(context.api_name);
    if (!api_kind.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported api for abi matrix";
        return result;
    }

    std::optional<AbiArg2Kind> const arg2_kind = parse_second_arg_kind(context.second_argument_kind);
    if (!arg2_kind.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported second argument kind";
        return result;
    }

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = session.error;
        return result;
    }

    bool symbol_found = false;
    std::string symbol_error;
    if (*api_kind == AbiApiKind::ExtendedSpaceInfo) {
        auto [function, error] = lookup_symbol<APFSExtendedSpaceInfoFn>(session, context.api_name.c_str());
        symbol_found = (function != nullptr);
        symbol_error = error;
    } else {
        auto [function, error] = lookup_symbol<APFSVolumeInfoForUnmountedDiskFn>(session, context.api_name.c_str());
        symbol_found = (function != nullptr);
        symbol_error = error;
    }
    root["symbol_found"] = symbol_found;
    if (!symbol_found) {
        root["status"] = "blocked";
        root["error"] = symbol_error;
        dlclose(session.handle);
        return result;
    }
    dlclose(session.handle);

    char const *first_argument = context.first_argument_value.c_str();
    root["arg1_pointer"] = pointer_json(first_argument);

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef out_dictionary_slot = nullptr;
    CFTypeRef cf_type_out_slot = nullptr;
    CFDictionaryRef cf_dictionary_out_slot = nullptr;
    void *raw_out_pointer = nullptr;
    void *second_argument = nullptr;
    std::vector<std::uint8_t> raw_buffer_256(256, 0);
    std::vector<std::uint8_t> raw_buffer_512(512, 0);
    std::vector<std::uint8_t> raw_buffer_1024(1024, 0);
    void *raw_buffer_256_pointer = raw_buffer_256.data();
    void *raw_buffer_512_pointer = raw_buffer_512.data();
    void *raw_buffer_1024_pointer = raw_buffer_1024.data();
    RawBufferWithLength raw_buffer_256_with_length {raw_buffer_256.data(), raw_buffer_256.size()};
    RawBufferWithLength raw_buffer_512_with_length {raw_buffer_512.data(), raw_buffer_512.size()};
    RawBufferWithLength raw_buffer_1024_with_length {raw_buffer_1024.data(), raw_buffer_1024.size()};

    JsonValue arg2_storage = JsonValue::object();
    auto &arg2_storage_object = arg2_storage.as_object();
    arg2_storage_object["requested_kind"] = context.second_argument_kind;

    if (*arg2_kind == AbiArg2Kind::MutableDictionary || *arg2_kind == AbiArg2Kind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        arg2_storage_object["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (*arg2_kind) {
        case AbiArg2Kind::Null:
            second_argument = nullptr;
            arg2_storage_object["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case AbiArg2Kind::MutableDictionary:
            second_argument = mutable_dictionary;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            break;
        case AbiArg2Kind::MutableDictionaryOutSlot:
            out_dictionary_slot = mutable_dictionary;
            second_argument = &out_dictionary_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(out_dictionary_slot);
            break;
        case AbiArg2Kind::RawOutPointerSlot:
            second_argument = &raw_out_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_out_pointer);
            break;
        case AbiArg2Kind::CfTypeOutSlot:
            second_argument = &cf_type_out_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(cf_type_out_slot);
            break;
        case AbiArg2Kind::CfDictionaryOutSlot:
            second_argument = &cf_dictionary_out_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(cf_dictionary_out_slot);
            break;
        case AbiArg2Kind::RawBuffer256:
            second_argument = raw_buffer_256.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512:
            second_argument = raw_buffer_512.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024:
            second_argument = raw_buffer_1024.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256Slot:
            second_argument = &raw_buffer_256_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_256_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512Slot:
            second_argument = &raw_buffer_512_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_512_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024Slot:
            second_argument = &raw_buffer_1024_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_1024_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256WithLengthSlot:
            second_argument = &raw_buffer_256_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_256_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_256_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512WithLengthSlot:
            second_argument = &raw_buffer_512_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_512_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_512_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024WithLengthSlot:
            second_argument = &raw_buffer_1024_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_1024_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_1024_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
    }

    int return_code = 0;
    try {
        return_code = call_apfs_two_arg_function(*api_kind, first_argument, second_argument);
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = exception.what();
        root["arg2_storage"] = std::move(arg2_storage);
        return result;
    }

    root["status"] = (return_code == 0 ? "ok" : "error");
    root["return_code"] = static_cast<long long>(return_code);

    switch (*arg2_kind) {
        case AbiArg2Kind::Null:
            arg2_storage_object["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case AbiArg2Kind::MutableDictionary:
            arg2_storage_object["argument_pointer_after"] = pointer_json(mutable_dictionary);
            arg2_storage_object["cf_observation"] = observe_cf_pointer(mutable_dictionary);
            break;
        case AbiArg2Kind::MutableDictionaryOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(out_dictionary_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(out_dictionary_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    out_dictionary_slot,
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::RawOutPointerSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_out_pointer);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(static_cast<CFTypeRef>(raw_out_pointer));
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    static_cast<CFDictionaryRef>(raw_out_pointer),
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::CfTypeOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(cf_type_out_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(cf_type_out_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    static_cast<CFDictionaryRef>(cf_type_out_slot),
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::CfDictionaryOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(cf_dictionary_out_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(cf_dictionary_out_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    cf_dictionary_out_slot,
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::RawBuffer256:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_256_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_512_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_1024_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_256_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_256_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_512_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_512_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_1024_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_1024_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
    }

    root["arg2_storage"] = std::move(arg2_storage);
    return result;
}

auto run_experimental_subprocess(AbiCaseSpec const &spec) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["device"] = spec.device_name;
    root["api"] = spec.api_name;
    root["arg1_kind"] = spec.first_argument_kind;
    root["arg1_value"] = spec.first_argument_value;
    root["arg2_kind"] = spec.second_argument_name;

    std::string const executable = current_executable_path();
    if (executable.empty()) {
        root["status"] = "blocked";
        root["error"] = "could not resolve current executable path";
        return result;
    }

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        root["status"] = "error";
        root["error"] = std::string("pipe failed: ") + std::strerror(errno);
        return result;
    }

    pid_t const child = fork();
    if (child < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        root["status"] = "error";
        root["error"] = std::string("fork failed: ") + std::strerror(errno);
        return result;
    }

    if (child == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);

        std::vector<char> executable_buffer(executable.begin(), executable.end());
        executable_buffer.push_back('\0');
        std::vector<char> command_buffer {'a','p','f','s','-','p','o','c','\0'};
        std::vector<char> subcommand_buffer {'_','_','e','x','p','e','r','i','m','e','n','t','a','l','-','a','b','i','-','m','a','t','r','i','x','\0'};
        std::vector<char> api_flag_buffer {'-','-','a','p','i','\0'};
        std::vector<char> api_buffer(spec.api_name.begin(), spec.api_name.end());
        api_buffer.push_back('\0');
        std::vector<char> device_flag_buffer {'-','-','d','e','v','i','c','e','\0'};
        std::vector<char> device_buffer(spec.device_name.begin(), spec.device_name.end());
        device_buffer.push_back('\0');
        std::vector<char> arg1_kind_flag_buffer {'-','-','a','r','g','1','-','k','i','n','d','\0'};
        std::vector<char> arg1_kind_buffer(spec.first_argument_kind.begin(), spec.first_argument_kind.end());
        arg1_kind_buffer.push_back('\0');
        std::vector<char> arg1_value_flag_buffer {'-','-','a','r','g','1','-','v','a','l','u','e','\0'};
        std::vector<char> arg1_value_buffer(spec.first_argument_value.begin(), spec.first_argument_value.end());
        arg1_value_buffer.push_back('\0');
        std::vector<char> arg2_kind_flag_buffer {'-','-','a','r','g','2','-','k','i','n','d','\0'};
        std::vector<char> arg2_kind_buffer(spec.second_argument_name.begin(), spec.second_argument_name.end());
        arg2_kind_buffer.push_back('\0');

        char *argv[] = {
            command_buffer.data(),
            subcommand_buffer.data(),
            api_flag_buffer.data(),
            api_buffer.data(),
            device_flag_buffer.data(),
            device_buffer.data(),
            arg1_kind_flag_buffer.data(),
            arg1_kind_buffer.data(),
            arg1_value_flag_buffer.data(),
            arg1_value_buffer.data(),
            arg2_kind_flag_buffer.data(),
            arg2_kind_buffer.data(),
            nullptr
        };
        char *envp[] = {nullptr};
        execve(executable_buffer.data(), argv, envp);
        _exit(127);
    }

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(pipe_fds[0], buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(bytes_read));
    }
    close(pipe_fds[0]);

    int wait_status = 0;
    if (waitpid(child, &wait_status, 0) < 0) {
        root["status"] = "error";
        root["error"] = std::string("waitpid failed: ") + std::strerror(errno);
        return result;
    }

    root["child_stdout"] = output;
    if (WIFEXITED(wait_status)) {
        root["child_exit_code"] = static_cast<long long>(WEXITSTATUS(wait_status));
        root["status"] = "ok";
    } else if (WIFSIGNALED(wait_status)) {
        root["status"] = "crashed";
        root["signal"] = static_cast<long long>(WTERMSIG(wait_status));
        std::string const name = signal_name(WTERMSIG(wait_status));
        if (!name.empty()) {
            root["signal_name"] = name;
        }
    } else {
        root["status"] = "error";
        root["error"] = "child did not exit normally";
    }

    if (!output.empty()) {
        try {
            root["parsed_child_result"] = parse_json(output);
        } catch (std::exception const &exception) {
            root["child_parse_error"] = exception.what();
        }
    }

    return result;
}

auto run_experimental_abi_matrix(std::string const &device_name) -> JsonValue {
    JsonValue matrix = JsonValue::object();
    auto &root = matrix.as_object();
    root["status"] = "experimental";
    root["scope"] = "dual-axis";
    root["note"] =
        "Each matrix case runs in its own subprocess; observations may include CFGetTypeID and CFCopyDescription but do not traverse returned containers.";

    JsonValue first_argument_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_argument_variants;

    std::vector<AbiArg2Kind> second_argument_kinds = {
        AbiArg2Kind::Null,
        AbiArg2Kind::MutableDictionary,
        AbiArg2Kind::MutableDictionaryOutSlot,
        AbiArg2Kind::RawOutPointerSlot,
        AbiArg2Kind::CfTypeOutSlot,
        AbiArg2Kind::CfDictionaryOutSlot,
        AbiArg2Kind::RawBuffer256,
        AbiArg2Kind::RawBuffer512,
        AbiArg2Kind::RawBuffer1024,
        AbiArg2Kind::RawBuffer256Slot,
        AbiArg2Kind::RawBuffer512Slot,
        AbiArg2Kind::RawBuffer1024Slot,
        AbiArg2Kind::RawBuffer256WithLengthSlot,
        AbiArg2Kind::RawBuffer512WithLengthSlot,
        AbiArg2Kind::RawBuffer1024WithLengthSlot,
    };

    std::vector<AbiApiKind> api_kinds = {
        AbiApiKind::ExtendedSpaceInfo,
        AbiApiKind::VolumeInfoForUnmountedDisk,
    };

    JsonValue apis = JsonValue::array();
    for (AbiApiKind api_kind : api_kinds) {
        JsonValue api_result = JsonValue::object();
        auto &api_object = api_result.as_object();
        api_object["api"] = kind_name(api_kind);
        api_object["cases"] = JsonValue::array();

        for (JsonValue const &variant : first_argument_variants.as_array()) {
            auto const &variant_object = variant.as_object();
            if (variant_object.find("unavailable") != variant_object.end() && variant_object.at("unavailable").bool_or(false)) {
                for (AbiArg2Kind arg2_kind : second_argument_kinds) {
                    JsonValue skipped = JsonValue::object();
                    skipped.as_object()["api"] = kind_name(api_kind);
                    skipped.as_object()["arg1_kind"] = variant_object.at("kind").string_or();
                    skipped.as_object()["arg2_kind"] = second_arg_kind_name(arg2_kind);
                    skipped.as_object()["status"] = "skipped";
                    skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                    api_object["cases"].as_array().push_back(std::move(skipped));
                }
                continue;
            }

            for (AbiArg2Kind arg2_kind : second_argument_kinds) {
                AbiCaseSpec spec {
                    .device_name = device_name,
                    .api_kind = api_kind,
                    .api_name = kind_name(api_kind),
                    .first_argument_kind = variant_object.at("kind").string_or(),
                    .first_argument_value = variant_object.at("value").string_or(),
                    .second_argument_kind = arg2_kind,
                    .second_argument_name = second_arg_kind_name(arg2_kind),
                };
                api_object["cases"].as_array().push_back(run_experimental_subprocess(spec));
            }
        }

        apis.as_array().push_back(std::move(api_result));
    }

    root["apis"] = std::move(apis);
    return matrix;
}

auto readonly_api_probe_json(std::string const &device_name, bool permission_blocked) -> JsonValue {
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["device"] = device_name;
    root["attempted"] = !permission_blocked;
    root["stability"] = "mixed";
    root["summary"] = "Stable results currently come from APFSGetVolumeGroupID; other probes remain experimental.";

    if (permission_blocked) {
        root["status"] = "blocked";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("Skipped private API calls because the device node is not readable");
        root["blocked_reasons"] = std::move(blocked);
        return result;
    }

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("Failed to load APFS private framework for readonly API calls");
        blocked.as_array().emplace_back(session.error);
        root["blocked_reasons"] = std::move(blocked);
        return result;
    }

    root["status"] = "ok";
    root["blocked_reasons"] = JsonValue::array();

    auto [volume_role_fn, volume_role_error] = lookup_symbol<APFSVolumeRoleFn>(session, "APFSVolumeRole");
    JsonValue volume_role = JsonValue::object();
    auto &volume_role_object = volume_role.as_object();
    volume_role_object["symbol_found"] = (volume_role_fn != nullptr);
    if (volume_role_fn == nullptr) {
        volume_role_object["status"] = "blocked";
        volume_role_object["error"] = volume_role_error;
    } else {
        short role = 0;
        CFMutableArrayRef details = nullptr;
        int const return_code = volume_role_fn(device_name.c_str(), &role, &details);
        volume_role_object["status"] = (return_code == 0 ? "ok" : "error");
        volume_role_object["return_code"] = static_cast<long long>(return_code);
        volume_role_object["role_value"] = static_cast<long long>(role);
        volume_role_object["role_names"] = decode_apfs_role(role);
        if (details != nullptr) {
            volume_role_object["details"] = cf_type_to_json(details);
            CFRelease(details);
        } else {
            volume_role_object["details"] = JsonValue::array();
        }
    }
    root["volume_role"] = std::move(volume_role);

    auto [volume_group_id_fn, volume_group_id_error] =
        lookup_symbol<APFSGetVolumeGroupIDFn>(session, "APFSGetVolumeGroupID");
    JsonValue volume_group = JsonValue::object();
    auto &volume_group_object = volume_group.as_object();
    volume_group_object["symbol_found"] = (volume_group_id_fn != nullptr);
    if (volume_group_id_fn == nullptr) {
        volume_group_object["status"] = "blocked";
        volume_group_object["error"] = volume_group_id_error;
    } else {
        uuid_t volume_group_id {};
        int const return_code = volume_group_id_fn(device_name.c_str(), volume_group_id);
        volume_group_object["status"] = (return_code == 0 ? "ok" : "error");
        volume_group_object["return_code"] = static_cast<long long>(return_code);
        if (return_code == 0) {
            volume_group_object["uuid"] = uuid_to_string(volume_group_id);
        }
    }
    root["volume_group_id"] = std::move(volume_group);

    JsonValue experimental_abi_matrix = run_experimental_abi_matrix(device_name);
    auto const &matrix_apis = experimental_abi_matrix.as_object().at("apis").as_array();

    JsonValue extended_space_info_readonly = JsonValue::object();
    auto &extended_readonly_object = extended_space_info_readonly.as_object();
    extended_readonly_object["status"] = "blocked";
    extended_readonly_object["note"] =
        "Promotion path selects only known-success APFSExtendedSpaceInfo cases and extracts a typed readonly subset.";

    if (!matrix_apis.empty()) {
        auto const &extended_api_cases = matrix_apis.front().as_object().at("cases").as_array();
        for (JsonValue const &case_value : extended_api_cases) {
            auto const &case_object = case_value.as_object();
            if (case_object.at("status").string_or() != "ok") {
                continue;
            }
            if (case_object.at("arg1_kind").string_or() == "mounted_path") {
                continue;
            }
            if (case_object.at("arg2_kind").string_or() != "mutable_dictionary_out_slot" &&
                case_object.at("arg2_kind").string_or() != "raw_out_pointer_slot" &&
                case_object.at("arg2_kind").string_or() != "cf_type_out_slot" &&
                case_object.at("arg2_kind").string_or() != "cf_dictionary_out_slot") {
                continue;
            }
            auto const parsed_child_it = case_object.find("parsed_child_result");
            if (parsed_child_it == case_object.end()) {
                continue;
            }
            auto const &parsed_child = parsed_child_it->second.as_object();
            auto const arg2_storage_it = parsed_child.find("arg2_storage");
            if (arg2_storage_it == parsed_child.end()) {
                continue;
            }
            auto const &arg2_storage = arg2_storage_it->second.as_object();
            auto const observation_it = arg2_storage.find("slot_cf_observation");
            if (observation_it == arg2_storage.end()) {
                continue;
            }
            auto const typed_readonly_it = parsed_child.find("typed_readonly");
            if (typed_readonly_it == parsed_child.end()) {
                continue;
            }
            extended_space_info_readonly = typed_readonly_it->second;
            break;
        }
    }

    root["extended_space_info_readonly"] = std::move(extended_space_info_readonly);
    root["experimental_abi_matrix"] = std::move(experimental_abi_matrix);

    JsonValue reverse_abi_notes = JsonValue::object();
    auto &notes = reverse_abi_notes.as_object();
    notes["framework_analysis_mode"] = "dyld-shared-cache aware";
    notes["known_safe_api"] = "APFSGetVolumeGroupID";
    notes["known_partial_api"] = "APFSVolumeRole";
    notes["high_risk_experimental_apis"] = JsonValue::array();
    notes["high_risk_experimental_apis"].as_array().emplace_back("APFSExtendedSpaceInfo");
    notes["high_risk_experimental_apis"].as_array().emplace_back("APFSVolumeInfoForUnmountedDisk");
    notes["volume_role_inference"] =
        "role_value 64 maps to APFS_VOL_ROLE_DATA from APFSConstants.h";
    notes["current_abi_hypothesis"] =
        "First-argument and second-argument assumptions for APFSExtendedSpaceInfo and APFSVolumeInfoForUnmountedDisk remain under active recovery.";
    notes["next_research_focus"] =
        "Use the promoted APFSExtendedSpaceInfo readonly path while continuing isolated matrix work on APFSVolumeInfoForUnmountedDisk out-parameter recovery.";
    root["reverse_abi_notes"] = std::move(reverse_abi_notes);

    dlclose(session.handle);
    return result;
}

auto framework_probe_json() -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();

    object["requested_path"] = std::string(kFrameworkPath);
    object["compatibility_path"] = std::string(kFrameworkCompatPath);
    object["framework_dir"] = std::string(kFrameworkLinkPath);
    object["path_status"] = path_status_json(std::string(kFrameworkPath));
    object["compatibility_path_status"] = path_status_json(std::string(kFrameworkCompatPath));
    object["framework_dir_status"] = path_status_json(std::string(kFrameworkLinkPath));

    void *handle = dlopen(std::string(kFrameworkPath).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        object["dlopen_succeeded"] = false;
        char const *error = dlerror();
        object["dlopen_error"] = error != nullptr ? std::string(error) : "unknown dlopen failure";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("APFS private framework could not be loaded");
        if (error != nullptr) {
            blocked.as_array().emplace_back(std::string(error));
        }
        object["blocked_reasons"] = std::move(blocked);
        return json;
    }

    object["dlopen_succeeded"] = true;

    std::vector<std::string> candidate_symbols = {
        "APFSVolumeCreate",
        "APFSVolumeCreateForMSU",
        "APFSVolumeDelete",
        "APFSVolumeRole",
        "APFSVolumeRoleFind",
        "APFSVolumeInfoForUnmountedDisk",
        "APFSVolumePayloadGet",
        "APFSExtendedSpaceInfo",
        "APFSGetVolumeGroupID",
        "APFSContainerGetMinimalSize",
        "APFSContainerGetSpaceInfo",
        "APFSContainerStitchVolumeGroup",
        "APFSContainerVolumeGroupGetFirmlinks",
        "APFSContainerVolumeGroupGetSystemAndDataVolumes",
        "APFSStatistics",
        "APFSStatisticsProcessContainer",
        "kAPFSVolumeFSIndexKey",
        "kAPFSVolumeGroupSiblingFSIndexKey",
        "kAPFSVolumeNameKey",
        "kAPFSVolumeRoleKey"
    };

    JsonValue symbols = JsonValue::array();
    JsonValue blocked = JsonValue::array();
    bool found_any_symbol = false;
    long long found_count = 0;
    std::string loaded_image_path;

    for (auto const &symbol_name : candidate_symbols) {
        dlerror();
        void *symbol = dlsym(handle, symbol_name.c_str());
        char const *error = dlerror();

        JsonValue symbol_json = JsonValue::object();
        auto &symbol_object = symbol_json.as_object();
        symbol_object["name"] = symbol_name;
        symbol_object["found"] = (symbol != nullptr && error == nullptr);
        if (symbol != nullptr && error == nullptr) {
            found_any_symbol = true;
            ++found_count;
            if (loaded_image_path.empty()) {
                Dl_info info {};
                if (dladdr(symbol, &info) != 0 && info.dli_fname != nullptr) {
                    loaded_image_path = info.dli_fname;
                }
            }
        } else if (error != nullptr) {
            symbol_object["error"] = std::string(error);
        }

        symbols.as_array().push_back(std::move(symbol_json));
    }

    if (!found_any_symbol) {
        blocked.as_array().emplace_back("No candidate private APFS symbols were resolved");
    }

    object["candidate_symbols"] = std::move(symbols);
    object["candidate_symbol_count"] = static_cast<long long>(candidate_symbols.size());
    object["found_symbol_count"] = found_count;
    if (!loaded_image_path.empty()) {
        object["loaded_image_path"] = loaded_image_path;
    }
    bool const binary_missing_on_disk = !std::filesystem::exists(std::string(kFrameworkPath));
    object["binary_may_come_from_dyld_cache"] = (binary_missing_on_disk && found_any_symbol);
    object["blocked_reasons"] = std::move(blocked);

    dlclose(handle);
    return json;
}

auto sandbox_probe_json() -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["uid"] = static_cast<long long>(getuid());
    object["euid"] = static_cast<long long>(geteuid());
    object["gid"] = static_cast<long long>(getgid());
    object["egid"] = static_cast<long long>(getegid());

    JsonValue blocked = JsonValue::array();

    struct stat disk_stat {};
    if (stat("/dev/disk0", &disk_stat) == 0) {
        object["device_probe_access"] = "ok";
    } else {
        object["device_probe_access"] = "failed";
        blocked.as_array().emplace_back(std::string("stat(/dev/disk0): ") + std::strerror(errno));
    }

    object["blocked_reasons"] = std::move(blocked);
    return json;
}

auto gather_mounts_for_device(std::string const &device_name) -> JsonValue {
    int count = getfsstat(nullptr, 0, MNT_NOWAIT);
    JsonValue array = JsonValue::array();
    if (count <= 0) {
        return array;
    }

    std::vector<struct statfs> entries(static_cast<std::size_t>(count));
    int actual = getfsstat(entries.data(), static_cast<int>(entries.size() * sizeof(struct statfs)), MNT_NOWAIT);
    if (actual < 0) {
        return array;
    }

    std::string const expected_suffix = "/" + device_name;

    for (int index = 0; index < actual; ++index) {
        struct statfs const &entry = entries[static_cast<std::size_t>(index)];
        std::string from_name = entry.f_mntfromname;
        bool matches = false;

        if (from_name == device_name || from_name == "/dev/" + device_name) {
            matches = true;
        } else if (from_name.size() >= expected_suffix.size() &&
                   from_name.compare(from_name.size() - expected_suffix.size(), expected_suffix.size(), expected_suffix) == 0) {
            matches = true;
        }

        if (!matches) {
            continue;
        }

        JsonValue mount = JsonValue::object();
        auto &object = mount.as_object();
        object["mount_from"] = from_name;
        object["mount_on"] = std::string(entry.f_mntonname);
        object["fs_type"] = std::string(entry.f_fstypename);
        object["flags"] = static_cast<long long>(entry.f_flags);
        object["iosize"] = static_cast<long long>(entry.f_iosize);
        object["blocks"] = static_cast<long long>(entry.f_blocks);
        array.as_array().push_back(std::move(mount));
    }

    return array;
}

auto inspect_device_node(std::string const &device_name) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();

    std::filesystem::path raw_path = std::filesystem::path("/dev") / device_name;
    object["device_path"] = raw_path.string();
    object["exists"] = std::filesystem::exists(raw_path);
    object["readable"] = (access(raw_path.c_str(), R_OK) == 0);
    object["writable"] = (access(raw_path.c_str(), W_OK) == 0);

    struct stat device_stat {};
    if (stat(raw_path.c_str(), &device_stat) == 0) {
        object["stat_succeeded"] = true;
        object["mode"] = static_cast<long long>(device_stat.st_mode);
        object["inode"] = static_cast<long long>(device_stat.st_ino);
    } else {
        object["stat_succeeded"] = false;
        object["stat_error"] = std::string(std::strerror(errno));
    }

    return json;
}

}  // namespace

auto run_probe(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    root["status"] = "ok";
    root["blocked"] = false;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;
    root["framework_probe"] = framework_probe_json();
    root["sandbox_probe"] = sandbox_probe_json();

    JsonValue tools = JsonValue::object();
    tools.as_object()["slurpAPFSMeta"] =
        tool_status_json("/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta");
    tools.as_object()["apfs_stats"] =
        tool_status_json("/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs_stats");
    root["apple_tool_reference"] = std::move(tools);

    JsonValue blocked = JsonValue::array();
    JsonValue const &framework = root["framework_probe"];
    for (auto const &value : framework.as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(value);
    }
    JsonValue const &sandbox = root["sandbox_probe"];
    for (auto const &value : sandbox.as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(value);
    }

    if (!blocked.as_array().empty()) {
        root["status"] = "blocked";
        root["blocked"] = true;
        root["blocked_reasons"] = blocked;
    } else {
        root["blocked_reasons"] = JsonValue::array();
    }

    root["artifact_path"] = write_artifact(context.artifact_directory, "probe-latest.json", payload);
    return payload;
}

auto run_inspect(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    root["device"] = context.device_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    if (context.device_name.empty()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device name is empty";
        root["blocked_reasons"] = JsonValue::array();
        root["artifact_path"] = write_artifact(context.artifact_directory, "inspect-empty-device.json", payload);
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();

    JsonValue blocked = JsonValue::array();
    if (!std::filesystem::exists(std::filesystem::path("/dev") / context.device_name)) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device does not exist";
        blocked.as_array().emplace_back("Requested device node was not found");
        root["blocked_reasons"] = std::move(blocked);
        root["artifact_path"] = write_artifact(
            context.artifact_directory,
            "inspect-" + context.device_name + ".json",
            payload);
        return payload;
    }

    bool const permission_blocked = (access((std::filesystem::path("/dev") / context.device_name).c_str(), R_OK) != 0);
    if (permission_blocked) {
        blocked.as_array().emplace_back("Device node is not readable in the current execution context");
    }

    root["readonly_private_api"] = readonly_api_probe_json(context.device_name, permission_blocked);

    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    if (blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else {
        root["status"] = "blocked";
        root["blocked"] = true;
    }

    root["blocked_reasons"] = blocked;
    root["artifact_path"] =
        write_artifact(context.artifact_directory, "inspect-" + context.device_name + ".json", payload);
    return payload;
}

auto run_stats(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    root["device"] = context.device_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    if (context.device_name.empty()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device name is empty";
        root["blocked_reasons"] = JsonValue::array();
        root["artifact_path"] = write_artifact(context.artifact_directory, "stats-empty-device.json", payload);
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();
    root["apfs_statistics_process_container"] = apfs_statistics_process_container_json(context.device_name);

    JsonValue blocked = JsonValue::array();
    if (!std::filesystem::exists(std::filesystem::path("/dev") / context.device_name)) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "device does not exist";
        blocked.as_array().emplace_back("Requested device node was not found");
        root["blocked_reasons"] = std::move(blocked);
        root["artifact_path"] =
            write_artifact(context.artifact_directory, "stats-" + context.device_name + ".json", payload);
        return payload;
    }

    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    std::string const stats_status =
        root["apfs_statistics_process_container"].as_object().at("status").string_or("blocked");
    if (stats_status == "ok" && blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else if (stats_status == "error") {
        root["status"] = "error";
        root["blocked"] = false;
    } else {
        root["status"] = "blocked";
        root["blocked"] = true;
    }

    root["blocked_reasons"] = blocked;
    root["artifact_path"] =
        write_artifact(context.artifact_directory, "stats-" + context.device_name + ".json", payload);
    return payload;
}

auto run_apfs_api(ProbeContext const &context) -> JsonValue {
    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    root["timestamp_epoch_s"] = now_epoch_seconds();
    root["artifact_directory"] = context.artifact_directory;

    std::optional<ApfsApiScenario> const scenario = parse_apfs_api_scenario(context.scenario_name);
    if (!scenario.has_value()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "unsupported apfs-api scenario";
        root["blocked_reasons"] = JsonValue::array();
        root["artifact_path"] =
            write_artifact(context.artifact_directory, "apfs-api-invalid-scenario.json", payload);
        return payload;
    }

    std::optional<StreamApiKind> const stream_api_kind = parse_stream_api_kind(context.api_name);
    std::optional<VolumeCreateApiKind> const volume_create_api_kind = parse_volume_create_api_kind(context.api_name);
    std::optional<VolumeInfoApiKind> const volume_info_api_kind = parse_volume_info_api_kind(context.api_name);
    std::optional<PayloadApiKind> const payload_api_kind = parse_payload_api_kind(context.api_name);
    std::optional<FirmlinkApiKind> const firmlink_api_kind = parse_firmlink_api_kind(context.api_name);
    if (!stream_api_kind.has_value() && !volume_create_api_kind.has_value() && !volume_info_api_kind.has_value() &&
        !payload_api_kind.has_value() && !firmlink_api_kind.has_value()) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "unsupported apfs-api symbol";
        root["blocked_reasons"] = JsonValue::array();
        root["artifact_path"] = write_artifact(context.artifact_directory, "apfs-api-invalid-symbol.json", payload);
        return payload;
    }

    bool const matches_stream =
        stream_api_kind.has_value() && scenario_matches_stream_api(*scenario, *stream_api_kind);
    bool const matches_volume_create =
        volume_create_api_kind.has_value() && scenario_matches_volume_create_api(*scenario, *volume_create_api_kind);
    bool const matches_volume_info =
        volume_info_api_kind.has_value() && scenario_matches_volume_info_api(*scenario, *volume_info_api_kind);
    bool const matches_payload = payload_api_kind.has_value() && scenario_matches_payload_api(*scenario, *payload_api_kind);
    bool const matches_firmlink =
        firmlink_api_kind.has_value() && scenario_matches_firmlink_api(*scenario, *firmlink_api_kind);
    if (!matches_stream && !matches_volume_create && !matches_volume_info && !matches_payload && !matches_firmlink) {
        root["status"] = "error";
        root["blocked"] = false;
        root["error"] = "symbol does not match the requested scenario";
        root["blocked_reasons"] = JsonValue::array();
        root["artifact_path"] =
            write_artifact(context.artifact_directory, "apfs-api-invalid-combination.json", payload);
        return payload;
    }

    root["device_probe"] = inspect_device_node(context.device_name);
    root["mount_context"] = gather_mounts_for_device(context.device_name);
    root["framework_probe"] = framework_probe_json();
    if (matches_volume_create) {
        root["abi_hypothesis"] = volume_create_fsindex_hypothesis_json(*volume_create_api_kind);
    } else if (matches_volume_info) {
        root["abi_hypothesis"] = volume_info_cfstring_hypothesis_json(*volume_info_api_kind);
    } else if (matches_payload) {
        root["abi_hypothesis"] = payload_get_hypothesis_json(*payload_api_kind);
    } else if (matches_firmlink) {
        root["abi_hypothesis"] = firmlink_hypothesis_json(*firmlink_api_kind);
    } else {
        root["abi_hypothesis"] = stream_api_hypothesis_json(*stream_api_kind, *scenario);
    }
    root["runtime_case"] = run_apfs_api_subprocess(context);

    JsonValue blocked = JsonValue::array();
    for (auto const &reason : root["framework_probe"].as_object().at("blocked_reasons").as_array()) {
        blocked.as_array().push_back(reason);
    }

    std::string runtime_status = root["runtime_case"].as_object().at("status").string_or("error");
    if (runtime_status == "ok") {
        auto const parsed_it = root["runtime_case"].as_object().find("parsed_child_result");
        if (parsed_it != root["runtime_case"].as_object().end()) {
            runtime_status = parsed_it->second.as_object().at("status").string_or("error");
        }
    }

    if (runtime_status == "ok" && blocked.as_array().empty()) {
        root["status"] = "ok";
        root["blocked"] = false;
    } else if (runtime_status == "blocked") {
        root["status"] = "blocked";
        root["blocked"] = true;
    } else {
        root["status"] = "error";
        root["blocked"] = false;
    }

    root["blocked_reasons"] = blocked;
    root["artifact_path"] = write_artifact(
        context.artifact_directory,
        "apfs-api-" + context.api_name + "-" + context.device_name + "-" + context.scenario_name + ".json",
        payload);
    return payload;
}

auto run_experimental_abi_matrix_case(ProbeContext const &context) -> JsonValue {
    return run_abi_matrix_case_inner(context);
}

auto run_experimental_apfs_api_case(ProbeContext const &context) -> JsonValue {
    return run_apfs_api_case_inner(context);
}

}  // namespace apfs_poc
