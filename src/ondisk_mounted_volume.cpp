#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto mounted_apfs_volume_to_json(MountedApfsVolume const &volume) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["device"] = volume.device_name;
    object["mount_from"] = volume.mount_from;
    object["mount_on"] = volume.mount_on;
    object["uuid_resolved"] = volume.uuid_resolved;
    if (volume.uuid_resolved) {
        object["uuid"] = volume.uuid;
    }
    if (!volume.uuid_error.empty()) {
        object["uuid_error"] = volume.uuid_error;
    }
    return json;
}

auto mounted_apfs_volumes_to_json(std::vector<MountedApfsVolume> const &volumes) -> JsonValue {
    JsonValue json = JsonValue::array();
    for (MountedApfsVolume const &volume : volumes) {
        json.as_array().push_back(mounted_apfs_volume_to_json(volume));
    }
    return json;
}

auto list_mounted_apfs_volumes() -> std::vector<MountedApfsVolume> {
    int count = getfsstat(nullptr, 0, MNT_NOWAIT);
    if (count <= 0) {
        return {};
    }

    std::vector<struct statfs> entries(static_cast<std::size_t>(count));
    int actual = getfsstat(entries.data(), static_cast<int>(entries.size() * sizeof(struct statfs)), MNT_NOWAIT);
    if (actual <= 0) {
        return {};
    }

    std::vector<MountedApfsVolume> volumes;
    volumes.reserve(static_cast<std::size_t>(actual));

    struct VolumeUuidBuffer {
        std::uint32_t length = 0;
        std::uint8_t uuid[16] {};
    };

    for (int index = 0; index < actual; ++index) {
        struct statfs const &entry = entries[static_cast<std::size_t>(index)];
        if (std::string_view(entry.f_fstypename) != "apfs") {
            continue;
        }

        MountedApfsVolume volume;
        volume.mount_from = entry.f_mntfromname;
        volume.mount_on = entry.f_mntonname;
        if (volume.mount_from.rfind("/dev/", 0) == 0 && volume.mount_from.size() > 5) {
            volume.device_name = volume.mount_from.substr(5);
        } else {
            volume.device_name = volume.mount_from;
        }

        struct attrlist attributes {};
        attributes.bitmapcount = ATTR_BIT_MAP_COUNT;
        attributes.volattr = ATTR_VOL_INFO | ATTR_VOL_UUID;

        VolumeUuidBuffer buffer {};
        if (getattrlist(volume.mount_on.c_str(), &attributes, &buffer, sizeof(buffer), 0) == 0) {
            volume.uuid = bytes_to_uuid(buffer.uuid);
            volume.uuid_resolved = true;
        } else {
            volume.uuid_error = std::strerror(errno);
        }

        volumes.push_back(std::move(volume));
    }

    return volumes;
}

auto device_basename(std::string const &value) -> std::string {
    if (value.rfind("/dev/", 0) == 0) {
        return value.substr(5);
    }
    return std::filesystem::path(value).filename().string();
}

auto disk_device_prefix_size(std::string const &base) -> std::optional<std::size_t> {
    if (base.rfind("rdisk", 0) == 0) {
        return 5;
    }
    if (base.rfind("disk", 0) == 0) {
        return 4;
    }
    return std::nullopt;
}

auto consume_decimal_digits(std::string const &value, std::size_t &index) -> bool {
    std::size_t const start = index;
    while (index < value.size() && value[index] >= '0' && value[index] <= '9') {
        ++index;
    }
    return index > start;
}

auto is_disk_device_name(std::string const &base) -> bool {
    std::optional<std::size_t> const prefix_size = disk_device_prefix_size(base);
    if (!prefix_size.has_value()) {
        return false;
    }

    std::size_t index = *prefix_size;
    if (!consume_decimal_digits(base, index)) {
        return false;
    }
    while (index < base.size()) {
        if (base[index] != 's') {
            return false;
        }
        ++index;
        if (!consume_decimal_digits(base, index)) {
            return false;
        }
    }
    return true;
}

auto is_disk_partition_device_name(std::string const &base) -> bool {
    std::optional<std::size_t> const prefix_size = disk_device_prefix_size(base);
    if (!prefix_size.has_value()) {
        return false;
    }

    std::size_t index = *prefix_size;
    if (!consume_decimal_digits(base, index)) {
        return false;
    }
    bool saw_partition_separator = false;
    while (index < base.size()) {
        if (base[index] != 's') {
            return false;
        }
        ++index;
        if (!consume_decimal_digits(base, index)) {
            return false;
        }
        saw_partition_separator = true;
    }
    return saw_partition_separator;
}

auto disk_aliases(std::string const &value) -> std::set<std::string> {
    std::set<std::string> aliases;
    std::string const base = device_basename(value);
    if (base.empty()) {
        return aliases;
    }
    aliases.insert(base);
    if (base.rfind("rdisk", 0) == 0) {
        aliases.insert("disk" + base.substr(5));
    } else if (base.rfind("disk", 0) == 0) {
        aliases.insert("rdisk" + base.substr(4));
    }
    return aliases;
}

auto raw_disk_alias(std::string const &base) -> std::optional<std::string> {
    if (!is_disk_device_name(base)) {
        return std::nullopt;
    }
    if (base.rfind("rdisk", 0) == 0) {
        return base;
    }
    if (base.rfind("disk", 0) == 0) {
        return "rdisk" + base.substr(4);
    }
    return std::nullopt;
}

auto resolve_raw_partition_alias(std::string const &raw_base) -> std::optional<ResolvedPath> {
    if (!is_disk_partition_device_name(raw_base) || raw_base.rfind("rdisk", 0) != 0) {
        return std::nullopt;
    }

    std::string const path = "/dev/" + raw_base;
    struct stat path_stat {};
    if (::stat(path.c_str(), &path_stat) != 0 || !S_ISCHR(path_stat.st_mode)) {
        return std::nullopt;
    }

    ResolvedPath resolved;
    resolved.input = raw_base.substr(1);
    resolved.path = path;
    resolved.exists = true;
    resolved.readable = (access(path.c_str(), R_OK) == 0);
    resolved.raw_candidate = true;
    resolved.is_character_device = true;
    return resolved;
}

auto raw_volume_device_for_reverse_resolve(std::string const &input,
                                           ResolvedPath const &resolved) -> std::optional<ResolvedPath> {
    std::set<std::string> aliases = disk_aliases(input);
    std::set<std::string> const resolved_aliases = disk_aliases(resolved.path);
    aliases.insert(resolved_aliases.begin(), resolved_aliases.end());

    for (std::string const &alias : aliases) {
        if (!is_disk_partition_device_name(alias)) {
            continue;
        }
        std::optional<std::string> const raw_alias = raw_disk_alias(alias);
        if (!raw_alias.has_value()) {
            continue;
        }
        std::optional<ResolvedPath> const raw_resolved = resolve_raw_partition_alias(*raw_alias);
        if (raw_resolved.has_value()) {
            return raw_resolved;
        }
    }
    return std::nullopt;
}

auto mounted_volume_matches_input(MountedApfsVolume const &volume,
                                  std::string const &input,
                                  ResolvedPath const &resolved) -> bool {
    std::set<std::string> input_aliases = disk_aliases(input);
    std::set<std::string> resolved_aliases = disk_aliases(resolved.path);
    input_aliases.insert(resolved_aliases.begin(), resolved_aliases.end());
    if (input_aliases.empty()) {
        return false;
    }

    for (std::string const &candidate : {volume.device_name, volume.mount_from}) {
        std::set<std::string> volume_aliases = disk_aliases(candidate);
        for (std::string const &alias : volume_aliases) {
            if (input_aliases.find(alias) != input_aliases.end()) {
                return true;
            }
        }
    }
    return false;
}

auto mounted_volume_for_input(std::vector<MountedApfsVolume> const &volumes,
                              std::string const &input,
                              ResolvedPath const &resolved) -> std::optional<MountedApfsVolume> {
    for (MountedApfsVolume const &volume : volumes) {
        if (mounted_volume_matches_input(volume, input, resolved)) {
            return volume;
        }
    }
    return std::nullopt;
}

auto string_set_to_json(std::set<std::string> const &values) -> JsonValue {
    JsonValue json = JsonValue::array();
    for (std::string const &value : values) {
        json.as_array().emplace_back(value);
    }
    return json;
}

auto mounted_volume_fallback_diagnostics(std::vector<MountedApfsVolume> const &volumes,
                                         std::optional<MountedApfsVolume> const &matched_volume,
                                         std::optional<ResolvedPath> const &raw_volume_resolved,
                                         std::string const &input,
                                         ResolvedPath const &resolved) -> JsonValue {
    JsonValue diagnostics = JsonValue::object();
    auto &object = diagnostics.as_object();
    std::set<std::string> aliases = disk_aliases(input);
    std::set<std::string> const resolved_aliases = disk_aliases(resolved.path);
    aliases.insert(resolved_aliases.begin(), resolved_aliases.end());

    object["source"] = "mounted_apfs_volume_table";
    object["live_raw_volume_device"] = raw_volume_resolved.has_value();
    if (raw_volume_resolved.has_value()) {
        object["reverse_resolve_device"] = describe_resolved_path(*raw_volume_resolved);
    }
    object["input_aliases"] = string_set_to_json(aliases);
    object["mounted_apfs_volume_count"] = static_cast<long long>(volumes.size());
    object["mounted_apfs_volumes"] = mounted_apfs_volumes_to_json(volumes);

    if (!raw_volume_resolved.has_value()) {
        object["status"] = "not_live_raw_apfs_volume_device";
        return diagnostics;
    }
    if (!matched_volume.has_value()) {
        object["status"] = "no_matching_mounted_apfs_volume";
        return diagnostics;
    }

    object["matched_volume"] = mounted_apfs_volume_to_json(*matched_volume);
    object["status"] = matched_volume->uuid_resolved ? "matched_volume_uuid_resolved" : "matched_volume_uuid_unresolved";
    return diagnostics;
}

auto summarize_vek_state_case(JsonValue const &case_value) -> JsonValue {
    JsonValue summary = JsonValue::object();
    auto &object = summary.as_object();
    auto const &case_object = case_value.as_object();

    if (auto it = case_object.find("first_arg_kind"); it != case_object.end()) {
        object["first_arg_kind"] = it->second;
    }
    if (auto it = case_object.find("first_arg_value"); it != case_object.end()) {
        object["first_arg_value"] = it->second;
    }
    if (auto it = case_object.find("status"); it != case_object.end()) {
        object["status"] = it->second;
    }
    if (auto it = case_object.find("return_code"); it != case_object.end()) {
        object["return_code"] = it->second;
    }
    if (auto it = case_object.find("reason"); it != case_object.end()) {
        object["reason"] = it->second;
    }
    if (auto result_it = case_object.find("result"); result_it != case_object.end()) {
        auto const &result_object = result_it->second.as_object();
        if (auto error_it = result_object.find("error_string"); error_it != result_object.end()) {
            object["error_string"] = error_it->second;
        }
    }
    if (auto it = case_object.find("state_a_after"); it != case_object.end()) {
        object["state_a_after"] = it->second;
    }
    if (auto it = case_object.find("state_b_after"); it != case_object.end()) {
        object["state_b_after"] = it->second;
    }
    if (auto interpretation_it = case_object.find("interpretation"); interpretation_it != case_object.end()) {
        auto const &interpretation = interpretation_it->second.as_object();
        if (auto bit_it = interpretation.find("state_a_bit0"); bit_it != interpretation.end()) {
            object["state_a_bit0"] = bit_it->second;
        }
        if (auto bit_it = interpretation.find("state_b_bit0"); bit_it != interpretation.end()) {
            object["state_b_bit0"] = bit_it->second;
        }
        if (auto selected_it = interpretation.find("slurpAPFSMeta_candidate_selected_for_decryption");
            selected_it != interpretation.end()) {
            object["selected_for_decryption"] = selected_it->second;
        }
    }
    return summary;
}

auto summarize_vek_state_probe(JsonValue const &probe) -> JsonValue {
    JsonValue summary = JsonValue::object();
    auto &object = summary.as_object();
    auto const &probe_object = probe.as_object();

    object["status"] = probe_object.find("status") != probe_object.end() ? probe_object.at("status") : JsonValue("blocked");
    if (auto it = probe_object.find("device"); it != probe_object.end()) {
        object["device"] = it->second;
    }
    if (auto it = probe_object.find("target_api"); it != probe_object.end()) {
        object["target_api"] = it->second;
    }
    if (auto it = probe_object.find("summary"); it != probe_object.end()) {
        object["summary"] = it->second;
    }
    if (auto it = probe_object.find("error"); it != probe_object.end()) {
        object["error"] = it->second;
    }

    bool selected_for_decryption = false;
    long long successful_case_count = 0;
    JsonValue cases = JsonValue::array();
    if (auto cases_it = probe_object.find("cases"); cases_it != probe_object.end()) {
        for (JsonValue const &case_value : cases_it->second.as_array()) {
            JsonValue case_summary = summarize_vek_state_case(case_value);
            auto const &case_object = case_summary.as_object();
            if (case_object.find("status") != case_object.end() && case_object.at("status").string_or() == "ok") {
                successful_case_count++;
                if (case_object.find("selected_for_decryption") != case_object.end() &&
                    case_object.at("selected_for_decryption").bool_or(false)) {
                    selected_for_decryption = true;
                }
            }
            cases.as_array().push_back(std::move(case_summary));
        }
    }

    object["successful_case_count"] = successful_case_count;
    object["selected_for_decryption"] = selected_for_decryption;
    object["cases"] = std::move(cases);
    return summary;
}

auto build_metadata_crypto_assessment(JsonValue::Object const &volume_object) -> JsonValue {
    JsonValue assessment = JsonValue::object();
    auto &object = assessment.as_object();

    bool root_tree_omap_encrypted = false;
    bool root_tree_blocked_as_encrypted = false;
    if (auto root_tree_it = volume_object.find("root_tree"); root_tree_it != volume_object.end()) {
        auto const &root_tree = root_tree_it->second.as_object();
        if (auto lookup_it = root_tree.find("lookup"); lookup_it != root_tree.end()) {
            auto const &lookup = lookup_it->second.as_object();
            if (auto flags_it = lookup.find("object_flags_decoded"); flags_it != lookup.end()) {
                root_tree_omap_encrypted = flags_it->second.as_object().find("encrypted") != flags_it->second.as_object().end() &&
                                           flags_it->second.as_object().at("encrypted").bool_or(false);
            }
        }
        root_tree_blocked_as_encrypted =
            root_tree.find("error") != root_tree.end() &&
            root_tree.at("error").string_or() == "tree root appears to be metadata-encrypted on disk";
    }

    bool vek_selected_for_decryption = false;
    bool vek_state_observed = false;
    if (auto vek_it = volume_object.find("vek_state_probe"); vek_it != volume_object.end()) {
        auto const &vek = vek_it->second.as_object();
        vek_state_observed = vek.find("status") != vek.end() && vek.at("status").string_or() == "ok";
        vek_selected_for_decryption =
            vek.find("selected_for_decryption") != vek.end() && vek.at("selected_for_decryption").bool_or(false);
    }

    object["root_tree_omap_encrypted"] = root_tree_omap_encrypted;
    object["root_tree_blocked_as_encrypted"] = root_tree_blocked_as_encrypted;
    object["vek_state_observed"] = vek_state_observed;
    object["vek_selected_for_decryption"] = vek_selected_for_decryption;
    object["metadata_encryption_indicated"] =
        root_tree_omap_encrypted || root_tree_blocked_as_encrypted || vek_selected_for_decryption;

    if (root_tree_omap_encrypted && vek_selected_for_decryption) {
        object["summary"] =
            "On-disk tree metadata is flagged encrypted and live VEK state selects this volume for slurpAPFSMeta decryption.";
    } else if (root_tree_omap_encrypted) {
        object["summary"] = "On-disk tree metadata is flagged encrypted, but live VEK state did not resolve to a decryption-selected volume.";
    } else if (vek_selected_for_decryption) {
        object["summary"] = "Live VEK state selects this volume for slurpAPFSMeta decryption, even though the current tree probe did not surface an encrypted root-tree flag.";
    } else {
        object["summary"] = "No combined metadata-encryption signal was established from the current on-disk and live-state probes.";
    }

    return assessment;
}


}  // namespace apfs_poc::ondisk_internal
