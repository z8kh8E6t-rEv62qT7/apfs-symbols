#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto registry_property(io_registry_entry_t entry, char const *key) -> CFTypeRef{
    CFStringRef cf_key = make_dictionary_key(key);
    if (cf_key == nullptr) {
        return nullptr;
    }
    CFTypeRef value = IORegistryEntryCreateCFProperty(entry, cf_key, kCFAllocatorDefault, 0);
    CFRelease(cf_key);
    return value;
}

auto registry_string_property(io_registry_entry_t entry, char const *key) -> std::string{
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

auto registry_entry_name(io_registry_entry_t entry) -> std::string{
    io_name_t name {};
    if (IORegistryEntryGetName(entry, name) == KERN_SUCCESS) {
        return name;
    }
    return {};
}

auto is_ascii_digits(std::string const &value) -> bool{
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isdigit(character) != 0;
    });
}

auto container_device_candidates(std::string const &device_name) -> std::vector<std::string>{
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

auto match_container_service_by_bsd_name(std::string const &device_name) -> ContainerLookupResult{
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

auto walk_to_container_service(std::string const &device_name) -> ContainerLookupResult{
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

auto resolve_apfs_container_service(std::string const &device_name) -> ContainerLookupResult{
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

auto apfs_statistics_process_container_json(std::string const &device_name) -> JsonValue{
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

auto return_code_json(int return_code) -> JsonValue{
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

auto release_volume_create_keys(std::vector<VolumeCreateKeyResolution> &keys) -> void{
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
                               char const *fallback_literal) -> VolumeCreateKeyResolution{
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

auto resolve_volume_create_keys(FrameworkSession const &session) -> std::vector<VolumeCreateKeyResolution>{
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

auto volume_create_key_observations(std::vector<VolumeCreateKeyResolution> const &keys) -> JsonValue{
    JsonValue observations = JsonValue::array();
    for (VolumeCreateKeyResolution const &key : keys) {
        observations.as_array().push_back(key.observation);
    }
    return observations;
}

auto find_volume_create_key(std::vector<VolumeCreateKeyResolution> const &keys,
                            char const *symbol_name) -> CFStringRef{
    for (VolumeCreateKeyResolution const &key : keys) {
        if (key.symbol_name == symbol_name) {
            return key.key;
        }
    }
    return nullptr;
}

auto set_dictionary_string(CFMutableDictionaryRef dictionary, CFStringRef key, char const *value) -> bool{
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

auto set_dictionary_number(CFMutableDictionaryRef dictionary, CFStringRef key, long long value) -> bool{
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

auto set_dictionary_bool(CFMutableDictionaryRef dictionary, CFStringRef key, bool value) -> bool{
    if (dictionary == nullptr || key == nullptr) {
        return false;
    }
    CFDictionarySetValue(dictionary, key, value ? kCFBooleanTrue : kCFBooleanFalse);
    return true;
}

auto add_volume_create_candidate(std::vector<VolumeCreateKeyResolution> const &keys,
                                 char const *candidate_name,
                                 long long fsindex,
                                 std::optional<long long> sibling_fsindex) -> JsonValue{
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
                                            std::string const &device_name) -> JsonValue{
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

auto volume_info_first_argument_variants(std::string const &device_name) -> JsonValue{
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

auto volume_info_second_argument_kinds() -> std::vector<VolumeInfoSecondArgKind>{
    return {
        VolumeInfoSecondArgKind::Null,
        VolumeInfoSecondArgKind::MutableDictionary,
        VolumeInfoSecondArgKind::MutableDictionaryOutSlot,
        VolumeInfoSecondArgKind::CfTypeOutSlot,
        VolumeInfoSecondArgKind::CfDictionaryOutSlot,
        VolumeInfoSecondArgKind::RawOutSlot,
    };
}


}  // namespace apfs_poc::probe_internal
