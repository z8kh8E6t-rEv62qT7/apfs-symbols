#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto make_first_argument_variants(std::string const &device_name) -> JsonValue{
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

auto observe_cf_pointer(CFTypeRef value) -> JsonValue{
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


}  // namespace apfs_poc::probe_internal
