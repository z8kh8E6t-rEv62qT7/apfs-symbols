#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto cf_string_to_std(CFStringRef value) -> std::string{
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

auto cf_uuid_to_string(CFUUIDRef value) -> std::string{
    if (value == nullptr) {
        return {};
    }
    CFStringRef string = CFUUIDCreateString(kCFAllocatorDefault, value);
    if (string == nullptr) {
        return {};
    }
    std::string result = cf_string_to_std(string);
    CFRelease(string);
    return result;
}

auto cf_uuid_to_bytes(CFUUIDRef value) -> std::array<std::uint8_t, 16>{
    CFUUIDBytes const uuid_bytes = CFUUIDGetUUIDBytes(value);
    return {
        static_cast<std::uint8_t>(uuid_bytes.byte0),
        static_cast<std::uint8_t>(uuid_bytes.byte1),
        static_cast<std::uint8_t>(uuid_bytes.byte2),
        static_cast<std::uint8_t>(uuid_bytes.byte3),
        static_cast<std::uint8_t>(uuid_bytes.byte4),
        static_cast<std::uint8_t>(uuid_bytes.byte5),
        static_cast<std::uint8_t>(uuid_bytes.byte6),
        static_cast<std::uint8_t>(uuid_bytes.byte7),
        static_cast<std::uint8_t>(uuid_bytes.byte8),
        static_cast<std::uint8_t>(uuid_bytes.byte9),
        static_cast<std::uint8_t>(uuid_bytes.byte10),
        static_cast<std::uint8_t>(uuid_bytes.byte11),
        static_cast<std::uint8_t>(uuid_bytes.byte12),
        static_cast<std::uint8_t>(uuid_bytes.byte13),
        static_cast<std::uint8_t>(uuid_bytes.byte14),
        static_cast<std::uint8_t>(uuid_bytes.byte15),
    };
}

auto cf_type_to_json(CFTypeRef value) -> JsonValue{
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

    if (type_id == CFUUIDGetTypeID()) {
        return cf_uuid_to_string(static_cast<CFUUIDRef>(value));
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

auto open_framework_session() -> FrameworkSession{
    FrameworkSession session;
    session.handle = dlopen(std::string(kFrameworkPath).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (session.handle == nullptr) {
        char const *error = dlerror();
        session.error = error != nullptr ? std::string(error) : "unknown dlopen failure";
    }
    return session;
}

auto uuid_to_string(uuid_t value) -> std::string{
    uuid_string_t buffer {};
    uuid_unparse_lower(value, buffer);
    return buffer;
}

auto volume_uuid_bytes_for_mountpoint(std::string const &mount_path) -> std::optional<std::array<std::uint8_t, 16>>{
    struct attrlist attributes {};
    attributes.bitmapcount = ATTR_BIT_MAP_COUNT;
    attributes.volattr = ATTR_VOL_INFO | ATTR_VOL_UUID;

    struct VolumeUuidBuffer {
        std::uint32_t length = 0;
        std::uint8_t uuid[16] {};
    } buffer {};

    if (getattrlist(mount_path.c_str(), &attributes, &buffer, sizeof(buffer), 0) != 0) {
        return std::nullopt;
    }

    std::array<std::uint8_t, 16> bytes {};
    std::copy(std::begin(buffer.uuid), std::end(buffer.uuid), bytes.begin());
    return bytes;
}

auto mounted_volume_uuid_bytes_for_device(std::string const &device_name) -> std::optional<std::array<std::uint8_t, 16>>{
    int count = getfsstat(nullptr, 0, MNT_NOWAIT);
    if (count <= 0) {
        return std::nullopt;
    }

    std::vector<struct statfs> entries(static_cast<std::size_t>(count));
    int actual = getfsstat(entries.data(), static_cast<int>(entries.size() * sizeof(struct statfs)), MNT_NOWAIT);
    if (actual <= 0) {
        return std::nullopt;
    }

    std::string const expected_suffix = "/" + device_name;
    for (int index = 0; index < actual; ++index) {
        struct statfs const &entry = entries[static_cast<std::size_t>(index)];
        std::string const mount_from = entry.f_mntfromname;
        bool matches = false;
        if (mount_from == device_name || mount_from == "/dev/" + device_name) {
            matches = true;
        } else if (mount_from.size() >= expected_suffix.size() &&
                   mount_from.compare(mount_from.size() - expected_suffix.size(), expected_suffix.size(), expected_suffix) == 0) {
            matches = true;
        }
        if (!matches) {
            continue;
        }
        return volume_uuid_bytes_for_mountpoint(entry.f_mntonname);
    }

    return std::nullopt;
}

auto decode_apfs_role(short role) -> JsonValue{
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

auto kind_name(AbiApiKind kind) -> char const *{
    switch (kind) {
        case AbiApiKind::ExtendedSpaceInfo:
            return "APFSExtendedSpaceInfo";
        case AbiApiKind::VolumeInfoForUnmountedDisk:
            return "APFSVolumeInfoForUnmountedDisk";
    }
    return "unknown";
}

auto second_arg_kind_name(AbiArg2Kind kind) -> char const *{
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

auto parse_api_kind(std::string const &name) -> std::optional<AbiApiKind>{
    if (name == "APFSExtendedSpaceInfo") {
        return AbiApiKind::ExtendedSpaceInfo;
    }
    if (name == "APFSVolumeInfoForUnmountedDisk") {
        return AbiApiKind::VolumeInfoForUnmountedDisk;
    }
    return std::nullopt;
}

auto parse_second_arg_kind(std::string const &name) -> std::optional<AbiArg2Kind>{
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

auto stream_api_name(StreamApiKind api_kind) -> char const *{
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

auto parse_stream_api_kind(std::string const &name) -> std::optional<StreamApiKind>{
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

auto volume_create_api_name(VolumeCreateApiKind api_kind) -> char const *{
    switch (api_kind) {
        case VolumeCreateApiKind::Create:
            return "APFSVolumeCreate";
        case VolumeCreateApiKind::CreateForMSU:
            return "APFSVolumeCreateForMSU";
    }
    return "unknown";
}

auto parse_volume_create_api_kind(std::string const &name) -> std::optional<VolumeCreateApiKind>{
    if (name == "APFSVolumeCreate") {
        return VolumeCreateApiKind::Create;
    }
    if (name == "APFSVolumeCreateForMSU") {
        return VolumeCreateApiKind::CreateForMSU;
    }
    return std::nullopt;
}

auto volume_info_api_name(VolumeInfoApiKind api_kind) -> char const *{
    switch (api_kind) {
        case VolumeInfoApiKind::InfoForUnmountedDisk:
            return "APFSVolumeInfoForUnmountedDisk";
    }
    return "unknown";
}

auto parse_volume_info_api_kind(std::string const &name) -> std::optional<VolumeInfoApiKind>{
    if (name == "APFSVolumeInfoForUnmountedDisk") {
        return VolumeInfoApiKind::InfoForUnmountedDisk;
    }
    return std::nullopt;
}

auto payload_api_name(PayloadApiKind api_kind) -> char const *{
    switch (api_kind) {
        case PayloadApiKind::VolumePayloadGet:
            return "APFSVolumePayloadGet";
    }
    return "unknown";
}

auto parse_payload_api_kind(std::string const &name) -> std::optional<PayloadApiKind>{
    if (name == "APFSVolumePayloadGet") {
        return PayloadApiKind::VolumePayloadGet;
    }
    return std::nullopt;
}

auto vek_state_api_name(VekStateApiKind api_kind) -> char const *{
    switch (api_kind) {
        case VekStateApiKind::VolumeGetVEKState:
            return "APFSVolumeGetVEKState";
    }
    return "unknown";
}

auto parse_vek_state_api_kind(std::string const &name) -> std::optional<VekStateApiKind>{
    if (name == "APFSVolumeGetVEKState") {
        return VekStateApiKind::VolumeGetVEKState;
    }
    return std::nullopt;
}

auto unlock_api_name(UnlockApiKind api_kind) -> char const *{
    switch (api_kind) {
        case UnlockApiKind::VolumeGetUnlockRecord:
            return "APFSVolumeGetUnlockRecord";
        case UnlockApiKind::VolumeUnlockUnlockRecordWithOptions:
            return "APFSVolumeUnlockUnlockRecordWithOptions";
        case UnlockApiKind::VolumeUnlockGetUnlockRecordState:
            return "APFSVolumeUnlockGetUnlockRecordState";
    }
    return "unknown";
}

auto parse_unlock_api_kind(std::string const &name) -> std::optional<UnlockApiKind>{
    if (name == "APFSVolumeGetUnlockRecord") {
        return UnlockApiKind::VolumeGetUnlockRecord;
    }
    if (name == "APFSVolumeUnlockUnlockRecordWithOptions") {
        return UnlockApiKind::VolumeUnlockUnlockRecordWithOptions;
    }
    if (name == "APFSVolumeUnlockGetUnlockRecordState") {
        return UnlockApiKind::VolumeUnlockGetUnlockRecordState;
    }
    return std::nullopt;
}

auto firmlink_api_name(FirmlinkApiKind api_kind) -> char const *{
    switch (api_kind) {
        case FirmlinkApiKind::GetFirmlinks:
            return "APFSContainerVolumeGroupGetFirmlinks";
        case FirmlinkApiKind::StitchVolumeGroup:
            return "APFSContainerStitchVolumeGroup";
    }
    return "unknown";
}

auto parse_firmlink_api_kind(std::string const &name) -> std::optional<FirmlinkApiKind>{
    if (name == "APFSContainerVolumeGroupGetFirmlinks") {
        return FirmlinkApiKind::GetFirmlinks;
    }
    if (name == "APFSContainerStitchVolumeGroup") {
        return FirmlinkApiKind::StitchVolumeGroup;
    }
    return std::nullopt;
}

auto scenario_matches_stream_api(ApfsApiScenario scenario, StreamApiKind api_kind) -> bool{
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
        case ApfsApiScenario::VolumeVekStateReadonly:
            return false;
        case ApfsApiScenario::VolumeUnlockDryRun:
            return false;
        case ApfsApiScenario::VolumeUnlockRecordReadonly:
            return false;
        case ApfsApiScenario::VolumeUnlockRecordStateReadonly:
            return false;
        case ApfsApiScenario::VolumeUnlockLiveProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeLiveBridge:
            return false;
        case ApfsApiScenario::EncryptedHelperPathSurvey:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy:
            return false;
        case ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy:
            return false;
        case ApfsApiScenario::EncryptedVolumeDirectoryStructure:
            return false;
        case ApfsApiScenario::EncryptedRootTreeFsckOracle:
            return false;
        case ApfsApiScenario::FirmlinkReadonlyDryRun:
            return false;
    }
    return false;
}

auto scenario_matches_volume_create_api(ApfsApiScenario scenario, VolumeCreateApiKind api_kind) -> bool{
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumeCreateFsIndexDryRun;
}

auto scenario_matches_volume_info_api(ApfsApiScenario scenario, VolumeInfoApiKind api_kind) -> bool{
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumeInfoCfStringReadonly;
}

auto scenario_matches_payload_api(ApfsApiScenario scenario, PayloadApiKind api_kind) -> bool{
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumePayloadGetCapture;
}

auto scenario_matches_vek_state_api(ApfsApiScenario scenario, VekStateApiKind api_kind) -> bool{
    (void)api_kind;
    return scenario == ApfsApiScenario::VolumeVekStateReadonly;
}

auto scenario_matches_unlock_api(ApfsApiScenario scenario, UnlockApiKind api_kind) -> bool{
    if (api_kind == UnlockApiKind::VolumeGetUnlockRecord) {
        return scenario == ApfsApiScenario::VolumeUnlockRecordReadonly;
    }
    if (api_kind == UnlockApiKind::VolumeUnlockUnlockRecordWithOptions) {
        return apfs_api_scenario_matches_unlock_with_options(scenario);
    }
    if (api_kind == UnlockApiKind::VolumeUnlockGetUnlockRecordState) {
        return scenario == ApfsApiScenario::VolumeUnlockRecordStateReadonly;
    }
    return false;
}

auto scenario_matches_firmlink_api(ApfsApiScenario scenario, FirmlinkApiKind api_kind) -> bool{
    (void)api_kind;
    return scenario == ApfsApiScenario::FirmlinkReadonlyDryRun;
}

auto append_arg_layout(JsonValue &layout,
                       long long index,
                       char const *name,
                       char const *kind,
                       char const *source,
                       char const *notes) -> void{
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

auto stream_api_hypothesis_json(StreamApiKind api_kind, ApfsApiScenario scenario) -> JsonValue{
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

auto volume_create_fsindex_hypothesis_json(VolumeCreateApiKind api_kind) -> JsonValue{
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

auto volume_info_second_arg_kind_name(VolumeInfoSecondArgKind kind) -> char const *{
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

auto volume_info_cfstring_hypothesis_json(VolumeInfoApiKind api_kind) -> JsonValue{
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

auto payload_input_kind_name(PayloadInputKind kind) -> char const *{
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

auto payload_call_kind_name(PayloadCallKind kind) -> char const *{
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

auto payload_get_hypothesis_json(PayloadApiKind api_kind) -> JsonValue{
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


}  // namespace apfs_poc::probe_internal
