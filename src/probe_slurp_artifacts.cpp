#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto slurp_helper_artifact_path(std::string const &device_name,
                                std::string const &artifact_directory,
                                ApfsApiScenario helper_scenario) -> std::filesystem::path{
    return std::filesystem::path(artifact_directory) /
           slurp_helper_artifact_filename(device_name, helper_scenario);
}

auto slurp_fsroot_index_artifact_path(std::string const &device_name,
                                      std::string const &artifact_directory,
                                      ApfsApiScenario index_scenario) -> std::filesystem::path{
    return std::filesystem::path(artifact_directory) /
           ("apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-" + device_name + "-" +
            apfs_api_scenario_name(index_scenario) + ".json");
}

auto load_slurp_source_artifact(std::string const &device_name,
                                std::string const &artifact_directory,
                                ApfsApiScenario helper_scenario,
                                char const *label) -> SlurpTSourceArtifact{
    SlurpTSourceArtifact source;
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    source.artifact_path = slurp_helper_artifact_path(device_name, artifact_directory, helper_scenario).string();
    root["artifact_path"] = source.artifact_path;
    root["status"] = "blocked";
    root["source_label"] = label;

    if (!std::filesystem::exists(source.artifact_path)) {
        source.error = std::string("source ") + label + " artifact does not exist";
        root["error"] = source.error;
        source.summary = std::move(summary);
        return source;
    }

    std::string read_error;
    std::optional<std::string> const file_text = read_text_file(source.artifact_path, read_error);
    if (!file_text.has_value()) {
        source.error = read_error.empty() ? std::string("failed to read source ") + label + " artifact" : read_error;
        root["error"] = source.error;
        source.summary = std::move(summary);
        return source;
    }

    try {
        JsonValue const parsed = parse_json(*file_text);
        auto const &parsed_object = parsed.as_object();
        auto runtime_case_it = parsed_object.find("runtime_case");
        if (runtime_case_it == parsed_object.end()) {
            source.error = std::string("source ") + label + " artifact has no runtime_case";
            root["error"] = source.error;
            source.summary = std::move(summary);
            return source;
        }
        auto const &runtime_case = runtime_case_it->second.as_object();
        auto child_it = runtime_case.find("parsed_child_result");
        if (child_it == runtime_case.end()) {
            source.error = std::string("source ") + label + " artifact has no parsed_child_result";
            root["error"] = source.error;
            source.summary = std::move(summary);
            return source;
        }

        JsonValue const &child = child_it->second;
        auto const &child_object = child.as_object();
        if (auto status_it = child_object.find("status"); status_it != child_object.end()) {
            source.source_status = status_it->second.string_or("blocked");
        } else {
            source.source_status = "blocked";
        }
        root["source_status"] = source.source_status;
        if (auto error_it = child_object.find("error"); error_it != child_object.end()) {
            root["source_error"] = error_it->second;
        }
        if (auto reason_it = child_object.find("blocked_reason"); reason_it != child_object.end()) {
            root["source_blocked_reason"] = reason_it->second;
        }

        auto target_volume_it = child_object.find("target_volume");
        if (target_volume_it == child_object.end()) {
            source.error = std::string("source ") + label + " artifact is unavailable before target volume resolution";
            root["error"] = source.error;
            source.summary = std::move(summary);
            return source;
        }

        JsonValue const &target_volume = target_volume_it->second;
        auto const &target_volume_object = target_volume.as_object();
        if (auto mounted_device_it = target_volume_object.find("mounted_device");
            mounted_device_it != target_volume_object.end()) {
            source.mounted_device = mounted_device_it->second.string_or();
        }
        if (auto mount_path_it = target_volume_object.find("mount_path");
            mount_path_it != target_volume_object.end()) {
            source.mount_path = mount_path_it->second.string_or();
        }
        if (auto container_device_it = target_volume_object.find("container_device");
            container_device_it != target_volume_object.end()) {
            source.container_device = container_device_it->second.string_or();
        }
        if (auto container_path_it = target_volume_object.find("container_path");
            container_path_it != target_volume_object.end()) {
            source.container_path = container_path_it->second.string_or();
        }
        if (auto output_it = child_object.find("output_directory"); output_it != child_object.end()) {
            source.output_directory = output_it->second.string_or();
        }
        if (auto output_kind_it = child_object.find("helper_output_mode"); output_kind_it != child_object.end()) {
            source.output_format_kind = output_kind_it->second.string_or();
        } else {
            source.output_format_kind = "sparsebundle";
        }
        if (auto block_size_it = target_volume_object.find("block_size"); block_size_it != target_volume_object.end()) {
            source.block_size = static_cast<std::uint64_t>(block_size_it->second.int_or());
        }
        if (auto volume_oid_it = target_volume_object.find("selected_volume_oid");
            volume_oid_it != target_volume_object.end()) {
            source.selected_volume_oid = static_cast<std::uint64_t>(volume_oid_it->second.int_or());
        }
        if (auto volume_xid_it = target_volume_object.find("volume_xid"); volume_xid_it != target_volume_object.end()) {
            source.volume_xid = static_cast<std::uint64_t>(volume_xid_it->second.int_or());
        }
        if (auto root_tree_oid_it = target_volume_object.find("root_tree_oid");
            root_tree_oid_it != target_volume_object.end()) {
            source.root_tree_oid = static_cast<std::uint64_t>(root_tree_oid_it->second.int_or());
        }
        if (auto root_tree_paddr_it = target_volume_object.find("root_tree_paddr");
            root_tree_paddr_it != target_volume_object.end()) {
            source.root_tree_paddr = static_cast<std::uint64_t>(root_tree_paddr_it->second.int_or());
        }
        if (auto volume_uuid_it = target_volume_object.find("volume_uuid");
            volume_uuid_it != target_volume_object.end()) {
            source.volume_uuid = volume_uuid_it->second.string_or();
        }
        if (auto volume_name_it = target_volume_object.find("volume_name");
            volume_name_it != target_volume_object.end()) {
            source.volume_name = volume_name_it->second.string_or();
        }
        if (auto diagnostics_it = target_volume.as_object().find("diagnostics");
            diagnostics_it != target_volume.as_object().end()) {
            auto const &diagnostics = diagnostics_it->second.as_object();
            if (auto lookup_it = diagnostics.find("volume_superblock_lookup"); lookup_it != diagnostics.end()) {
                source.volume_superblock_paddr =
                    static_cast<std::uint64_t>(lookup_it->second.as_object().at("paddr").int_or());
            }
            if (auto volume_superblock_it = diagnostics.find("volume_superblock");
                volume_superblock_it != diagnostics.end()) {
                source.omap_paddr =
                    static_cast<std::uint64_t>(volume_superblock_it->second.as_object().at("omap_paddr").int_or());
                source.incompatible_features =
                    static_cast<std::uint64_t>(volume_superblock_it->second.as_object()
                                                   .at("incompatible_features")
                                                   .int_or());
            }
            if (auto volume_omap_it = diagnostics.find("volume_omap"); volume_omap_it != diagnostics.end()) {
                if (auto header_it = volume_omap_it->second.as_object().find("header");
                    header_it != volume_omap_it->second.as_object().end()) {
                    source.omap_oid =
                        static_cast<std::uint64_t>(header_it->second.as_object().at("oid").int_or());
                }
            }
        }

        auto metadata_signal_it = child.as_object().find("metadata_presence_signal");
        if (metadata_signal_it != child.as_object().end()) {
            auto first_valid_it = metadata_signal_it->second.as_object().find("first_valid_metadata_block");
            if (first_valid_it != metadata_signal_it->second.as_object().end()) {
                source.first_valid_metadata_block = first_valid_it->second;
            }
        }
    } catch (std::exception const &exception) {
        source.error = std::string("source ") + label + " artifact shape is incomplete: " + exception.what();
        root["error"] = source.error;
        source.summary = std::move(summary);
        return source;
    }

    root["source_status"] = source.source_status;
    root["mounted_device"] = source.mounted_device;
    root["mount_path"] = source.mount_path;
    root["container_device"] = source.container_device;
    root["container_path"] = source.container_path;
    root["output_directory"] = source.output_directory;
    root["output_format_kind"] = source.output_format_kind;
    root["block_size"] = static_cast<long long>(source.block_size);
    root["volume_uuid"] = source.volume_uuid;
    root["volume_name"] = source.volume_name;
    root["volume_xid"] = static_cast<long long>(source.volume_xid);
    root["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(source.root_tree_paddr);
    root["volume_superblock_paddr"] = static_cast<long long>(source.volume_superblock_paddr);
    root["omap_paddr"] = static_cast<long long>(source.omap_paddr);
    root["incompatible_features"] = static_cast<long long>(source.incompatible_features);
    if (source.output_directory.empty() || !std::filesystem::exists(source.output_directory)) {
        source.error = std::string("source ") + label + " output_directory is missing or unreadable";
        root["error"] = source.error;
        source.summary = std::move(summary);
        return source;
    }

    root["status"] = "ok";
    source.ready = true;
    source.summary = std::move(summary);
    return source;
}

auto load_slurp_t_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
                                      "slurp -T");
}

auto load_slurp_v_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
                                      "slurp -v");
}

auto load_slurp_lower_t_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
                                      "slurp -t");
}

auto load_slurp_upper_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
                                      "slurp -T + -U");
}

auto load_slurp_lower_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
                                      "slurp -t + -U");
}

auto load_slurp_g_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
                                      "slurp -t -g");
}

auto load_slurp_upper_g_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
                                      "slurp -T -g");
}

auto load_slurp_g_unknown_source_artifact(std::string const &device_name,
                                          std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
                                      "slurp -t -U -g");
}

auto load_slurp_upper_g_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact{
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
                                      "slurp -T -U -g");
}

auto load_slurp_source_for_public_source(std::string const &device_name,
                                         std::string const &artifact_directory,
                                         SlurpAnalyzeSource source) -> SlurpTSourceArtifact{
    auto const *descriptor = find_slurp_analyze_source_descriptor(source);
    if (descriptor == nullptr || !descriptor->helper_scenario.has_value()) {
        SlurpTSourceArtifact artifact;
        artifact.error = "public slurp source has no helper artifact";
        artifact.summary.as_object()["status"] = "blocked";
        artifact.summary.as_object()["source_label"] =
            std::string(descriptor == nullptr ? std::string_view("unknown") : descriptor->label);
        artifact.summary.as_object()["error"] = artifact.error;
        return artifact;
    }
    return load_slurp_source_artifact(device_name,
                                      artifact_directory,
                                      *descriptor->helper_scenario,
                                      descriptor->label.data());
}

auto load_slurp_fsroot_index_for_public_source(std::string const &device_name,
                                               std::string const &artifact_directory,
                                               SlurpTSourceArtifact const &source,
                                               SlurpAnalyzeSource public_source) -> SlurpFsrootIndexArtifact{
    auto const *descriptor = find_slurp_analyze_source_descriptor(public_source);
    if (descriptor == nullptr || !descriptor->index_scenario.has_value()) {
        SlurpFsrootIndexArtifact index;
        index.error = "public slurp source has no fsroot index scenario";
        index.summary.as_object()["status"] = "blocked";
        index.summary.as_object()["source_label"] =
            std::string(descriptor == nullptr ? std::string_view("unknown") : descriptor->label);
        index.summary.as_object()["error"] = index.error;
        return index;
    }
    return load_slurp_fsroot_index_artifact(device_name,
                                            artifact_directory,
                                            source,
                                            *descriptor->index_scenario,
                                            descriptor->label.data());
}

auto load_slurp_fsroot_index_artifact(std::string const &device_name,
                                      std::string const &artifact_directory,
                                      SlurpTSourceArtifact const &source,
                                      ApfsApiScenario index_scenario,
                                      char const *label) -> SlurpFsrootIndexArtifact{
    SlurpFsrootIndexArtifact index;
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    index.artifact_path = slurp_fsroot_index_artifact_path(device_name, artifact_directory, index_scenario).string();
    root["artifact_path"] = index.artifact_path;
    root["status"] = "blocked";
    root["source_label"] = label;

    if (!std::filesystem::exists(index.artifact_path)) {
        index.error = "fsroot index artifact does not exist";
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    std::string read_error;
    std::optional<std::string> file_text = read_text_file(index.artifact_path, read_error);
    if (!file_text.has_value()) {
        index.error = read_error.empty() ? "failed to read fsroot index artifact" : read_error;
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    try {
        JsonValue const parsed = parse_json(*file_text);
        JsonValue const &child = parsed.as_object().at("runtime_case").as_object().at("parsed_child_result");
        JsonValue const &fsroot_index = child.as_object().at("fsroot_index");
        index.index = fsroot_index;
        long long const format_version = fsroot_index.as_object().at("format_version").int_or();
        std::string const storage_mode = fsroot_index.as_object().at("storage_mode").string_or();
        index.available = fsroot_index.as_object().at("status").string_or() == "ok" &&
                          format_version == 4 &&
                          storage_mode == "sidecar_ndjson";
        root["index_status"] = fsroot_index.as_object().at("status");
        root["format_version"] = format_version;
        root["storage_mode"] = storage_mode;
        root["source_output_directory"] = fsroot_index.as_object().at("source_output_directory");
        root["source_volume_uuid"] = fsroot_index.as_object().at("source_volume_uuid");
        root["source_volume_xid"] = fsroot_index.as_object().at("source_volume_xid");
        root["source_root_tree_oid"] = fsroot_index.as_object().at("source_root_tree_oid");
        root["source_block_size"] = fsroot_index.as_object().at("source_block_size");

        bool const output_directory_matches =
            fsroot_index.as_object().at("source_output_directory").string_or() == source.output_directory;
        bool const volume_uuid_matches =
            fsroot_index.as_object().at("source_volume_uuid").string_or() == source.volume_uuid;
        bool const volume_xid_matches =
            static_cast<std::uint64_t>(fsroot_index.as_object().at("source_volume_xid").int_or()) == source.volume_xid;
        bool const root_tree_oid_matches =
            static_cast<std::uint64_t>(fsroot_index.as_object().at("source_root_tree_oid").int_or()) == source.root_tree_oid;
        bool const block_size_matches =
            static_cast<std::uint64_t>(fsroot_index.as_object().at("source_block_size").int_or()) == source.block_size;

        root["output_directory_matches"] = output_directory_matches;
        root["volume_uuid_matches"] = volume_uuid_matches;
        root["volume_xid_matches"] = volume_xid_matches;
        root["root_tree_oid_matches"] = root_tree_oid_matches;
        root["block_size_matches"] = block_size_matches;

        bool sidecars_exist = false;
        try {
            auto const &sidecars = fsroot_index.as_object().at("sidecars").as_object();
            sidecars_exist =
                std::filesystem::exists(sidecars.at("node_versions").string_or()) &&
                std::filesystem::exists(sidecars.at("inode_versions").string_or()) &&
                std::filesystem::exists(sidecars.at("directory_versions").string_or());
        } catch (...) {
            sidecars_exist = false;
        }
        std::string source_match_error;
        bool const band_manifest_matches = index.available &&
            slurp_fsroot_index_matches_source(fsroot_index,
                                              slurp_fsroot_input_from_source(device_name, source),
                                              source_match_error);
        root["sidecars_exist"] = sidecars_exist;
        root["band_manifest_matches"] = band_manifest_matches;
        if (!source_match_error.empty()) {
            root["band_manifest_error"] = source_match_error;
        }

        index.matches_source = index.available &&
                               sidecars_exist &&
                               output_directory_matches &&
                               volume_uuid_matches &&
                               volume_xid_matches &&
                               root_tree_oid_matches &&
                               block_size_matches &&
                               band_manifest_matches;
        root["matches_source"] = index.matches_source;
    } catch (std::exception const &exception) {
        index.error = std::string("fsroot index artifact shape is incomplete: ") + exception.what();
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    root["status"] = index.matches_source ? "ok" : "blocked";
    if (!index.matches_source) {
        root["error"] = index.available
            ? std::string("fsroot index artifact does not match the current ") + label + " source output"
            : "fsroot index artifact is not ready";
    }
    index.summary = std::move(summary);
    return index;
}

auto load_slurp_t_fsroot_index_artifact(std::string const &device_name,
                                        std::string const &artifact_directory,
                                        SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact{
    return load_slurp_fsroot_index_artifact(device_name,
                                            artifact_directory,
                                            source,
                                            ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
                                            "slurp -T");
}

auto load_slurp_lower_t_fsroot_index_artifact(std::string const &device_name,
                                              std::string const &artifact_directory,
                                              SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact{
    return load_slurp_fsroot_index_artifact(device_name,
                                            artifact_directory,
                                            source,
                                            ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
                                            "slurp -t");
}

auto load_slurp_fsroot_index_artifact_without_source(std::string const &device_name,
                                                     std::string const &artifact_directory,
                                                     ApfsApiScenario index_scenario,
                                                     char const *label) -> SlurpFsrootIndexArtifact{
    SlurpFsrootIndexArtifact index;
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    index.artifact_path = slurp_fsroot_index_artifact_path(device_name, artifact_directory, index_scenario).string();
    root["artifact_path"] = index.artifact_path;
    root["status"] = "blocked";
    root["source_label"] = label;
    root["source_artifact_available"] = false;

    if (!std::filesystem::exists(index.artifact_path)) {
        index.error = "fsroot index artifact does not exist";
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    std::string read_error;
    std::optional<std::string> file_text = read_text_file(index.artifact_path, read_error);
    if (!file_text.has_value()) {
        index.error = read_error.empty() ? "failed to read fsroot index artifact" : read_error;
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    try {
        JsonValue const parsed = parse_json(*file_text);
        JsonValue const &child = parsed.as_object().at("runtime_case").as_object().at("parsed_child_result");
        JsonValue const &fsroot_index = child.as_object().at("fsroot_index");
        index.index = fsroot_index;
        index.available = fsroot_index.as_object().at("status").string_or() == "ok" &&
                          fsroot_index.as_object().at("format_version").int_or() == 4 &&
                          fsroot_index.as_object().at("storage_mode").string_or() == "sidecar_ndjson";
        index.matches_source = false;
        root["index_status"] = fsroot_index.as_object().at("status");
        root["format_version"] = fsroot_index.as_object().at("format_version");
        root["storage_mode"] = fsroot_index.as_object().at("storage_mode");
        root["source_output_directory"] = fsroot_index.as_object().at("source_output_directory");
        root["source_volume_uuid"] = fsroot_index.as_object().at("source_volume_uuid");
        root["source_volume_xid"] = fsroot_index.as_object().at("source_volume_xid");
        root["source_root_tree_oid"] = fsroot_index.as_object().at("source_root_tree_oid");
        root["source_block_size"] = fsroot_index.as_object().at("source_block_size");
        root["matches_source"] = index.matches_source;
        root["reuse_mode"] = "blocked_without_source_artifact";
        root["error"] = "source artifact is required to validate v4 fsroot index band manifest";
    } catch (std::exception const &exception) {
        index.error = std::string("fsroot index artifact shape is incomplete: ") + exception.what();
        root["error"] = index.error;
        index.summary = std::move(summary);
        return index;
    }

    root["status"] = "blocked";
    index.error = root["error"].string_or("source artifact is required to validate fsroot index");
    index.summary = std::move(summary);
    return index;
}

auto load_slurp_upper_t_unknown_fsroot_index_artifact(std::string const &device_name,
                                                      std::string const &artifact_directory,
                                                      SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact{
    return load_slurp_fsroot_index_artifact(device_name,
                                            artifact_directory,
                                            source,
                                            ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
                                            "slurp -T + -U");
}

auto load_slurp_t_unknown_fsroot_index_artifact(std::string const &device_name,
                                                std::string const &artifact_directory,
                                                SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact{
    return load_slurp_fsroot_index_artifact(device_name,
                                            artifact_directory,
                                            source,
                                            ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
                                            "slurp -t + -U");
}

auto load_json_child_result(std::filesystem::path const &path,
                            JsonValue &child,
                            std::string &error) -> bool{
    if (!std::filesystem::exists(path)) {
        error = "artifact does not exist";
        return false;
    }
    std::string read_error;
    std::optional<std::string> const file_text = read_text_file(path, read_error);
    if (!file_text.has_value()) {
        error = read_error.empty() ? "failed to read artifact" : read_error;
        return false;
    }
    try {
        JsonValue parsed = parse_json(*file_text);
        child = parsed.as_object().at("runtime_case").as_object().at("parsed_child_result");
        return true;
    } catch (std::exception const &exception) {
        error = std::string("artifact shape is incomplete: ") + exception.what();
        return false;
    }
}

auto compact_selected_root_summary(JsonValue const &selected_root) -> JsonValue{
    JsonValue compact = JsonValue::object();
    auto &root = compact.as_object();
    try {
        auto const &selected = selected_root.as_object();
        if (auto source_it = selected.find("root_source"); source_it != selected.end()) {
            root["root_source"] = source_it->second;
        }
        char const *fields[] = {
            "status",
            "reachable_node_count",
            "reachable_leaf_node_count",
            "reachable_leaf_paddr_count",
            "duplicate_node_references",
            "unresolved_child_reference_count",
            "missing_from_index_child_reference_count",
            "same_oid_branch_overlay_count",
            "alternate_child_resolution_count",
            "filtered_inode_version_count",
            "filtered_drec_version_count",
            "selected_inode_count",
            "selected_drec_count",
            "flat_paths_status",
            "flat_path_item_count",
        };
        for (char const *field : fields) {
            if (auto it = selected.find(field); it != selected.end()) {
                root[field] = it->second;
            }
        }
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = std::string("selected root summary shape is incomplete: ") + exception.what();
    }
    return compact;
}

auto current_view_summary_from_child(JsonValue const &child) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    try {
        auto const &child_object = child.as_object();
        auto current_view_it = child_object.find("fsroot_current_view");
        if (current_view_it == child_object.end()) {
            root["status"] = "blocked";
            root["error"] = "fsroot_current_view is missing";
            return summary;
        }
        auto const &current_view = current_view_it->second.as_object();
        root["status"] = json_string_field(current_view_it->second, "status", "blocked");
        if (auto root_count_it = current_view.find("candidate_root_count"); root_count_it != current_view.end()) {
            root["candidate_root_count"] = root_count_it->second;
        }
        if (auto selected_it = current_view.find("selected_root"); selected_it != current_view.end()) {
            root["selected_root"] = compact_selected_root_summary(selected_it->second);
        }
        if (auto filtering_it = current_view.find("filtering_diagnostics"); filtering_it != current_view.end()) {
            auto const &filtering = filtering_it->second.as_object();
            if (auto unresolved_it = filtering.find("unresolved_child_reference_count");
                unresolved_it != filtering.end()) {
                root["unresolved_child_reference_count"] = unresolved_it->second;
            }
            if (auto leaf_it = filtering.find("reachable_leaf_paddr_count"); leaf_it != filtering.end()) {
                root["reachable_leaf_paddr_count"] = leaf_it->second;
            }
        }
        auto flat_paths_it = current_view.find("filtered_flat_paths");
        if (flat_paths_it == current_view.end()) {
            flat_paths_it = current_view.find("flat_paths");
        }
        if (flat_paths_it != current_view.end()) {
            auto const &flat_paths = flat_paths_it->second.as_object();
            root["flat_paths_status"] = json_string_field(flat_paths_it->second, "status", "blocked");
            if (auto count_it = flat_paths.find("item_count"); count_it != flat_paths.end()) {
                root["flat_path_item_count"] = count_it->second;
            } else if (auto items_it = flat_paths.find("items"); items_it != flat_paths.end()) {
                root["flat_path_item_count"] = static_cast<long long>(items_it->second.as_array().size());
            }
        }
        if (auto error_it = current_view.find("error"); error_it != current_view.end()) {
            root["error"] = error_it->second;
        }
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = std::string("fsroot_current_view summary shape is incomplete: ") + exception.what();
    }
    return summary;
}

auto private_namespace_summary_from_child(JsonValue const &child) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    try {
        auto const &child_object = child.as_object();
        auto study_it = child_object.find("fsroot_private_namespace_study");
        if (study_it == child_object.end()) {
            root["status"] = "blocked";
            root["error"] = "fsroot_private_namespace_study is missing";
            return summary;
        }
        auto const &study = study_it->second.as_object();
        root["status"] = json_string_field(study_it->second, "status", "blocked");
        if (auto selected_it = study.find("selected_root"); selected_it != study.end()) {
            root["selected_root"] = compact_selected_root_summary(selected_it->second);
        }
        if (auto classification_it = study.find("unresolved_child_classification");
            classification_it != study.end()) {
            auto const &classification = classification_it->second.as_object();
            if (auto it = classification.find("attempted_missing_child_count"); it != classification.end()) {
                root["attempted_missing_child_count"] = it->second;
            }
            if (auto it = classification.find("unique_missing_child_count"); it != classification.end()) {
                root["unique_missing_child_count"] = it->second;
            }
            if (auto it = classification.find("present_as_branch_child_value_count");
                it != classification.end()) {
                root["present_as_branch_child_value_count"] = it->second;
            }
            if (auto it = classification.find("present_as_sparse_oid_count"); it != classification.end()) {
                root["present_as_sparse_oid_count"] = it->second;
            }
            if (auto it = classification.find("present_as_sparse_paddr_count"); it != classification.end()) {
                root["present_as_sparse_paddr_count"] = it->second;
            }
        }
        if (auto conclusion_it = study.find("conclusion"); conclusion_it != study.end()) {
            root["conclusion"] = conclusion_it->second;
            auto const &conclusion = conclusion_it->second.as_object();
            if (auto class_it = conclusion.find("classification"); class_it != conclusion.end()) {
                root["classification"] = class_it->second;
            }
        }
        if (auto error_it = study.find("error"); error_it != study.end()) {
            root["error"] = error_it->second;
        }
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = std::string("fsroot_private_namespace_study summary shape is incomplete: ") +
                        exception.what();
    }
    return summary;
}

auto read_analysis_artifact_summary(std::string const &device_name,
                                    std::string const &artifact_directory,
                                    std::optional<ApfsApiScenario> scenario,
                                    char const *kind) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["kind"] = kind;
    root["status"] = "blocked";
    if (!scenario.has_value()) {
        root["error"] = "no scenario is defined for this source mode";
        return summary;
    }
    std::filesystem::path const path = slurp_fsroot_index_artifact_path(device_name, artifact_directory, *scenario);
    root["artifact_path"] = path.string();
    JsonValue child = JsonValue::object();
    std::string error;
    if (!load_json_child_result(path, child, error)) {
        root["error"] = error;
        return summary;
    }
    if (std::string(kind) == "current_view") {
        summary = current_view_summary_from_child(child);
    } else if (std::string(kind) == "private_namespace") {
        summary = private_namespace_summary_from_child(child);
    } else {
        root["status"] = json_string_field(child, "status", "blocked");
    }
    summary.as_object()["kind"] = kind;
    summary.as_object()["artifact_path"] = path.string();
    return summary;
}

auto selected_root_field(JsonValue const &summary, char const *field, long long fallback) -> long long{
    try {
        auto const &object = summary.as_object();
        auto selected_it = object.find("selected_root");
        if (selected_it == object.end()) {
            return fallback;
        }
        auto const &selected = selected_it->second.as_object();
        auto direct_it = selected.find(field);
        if (direct_it != selected.end()) {
            return direct_it->second.int_or(fallback);
        }
        auto source_it = selected.find("root_source");
        if (source_it == selected.end()) {
            return fallback;
        }
        std::string const field_name = field;
        if (field_name == "root_oid") {
            return json_int_field(source_it->second, "source_oid", fallback);
        }
        if (field_name == "root_xid") {
            return json_int_field(source_it->second, "source_xid", fallback);
        }
        return json_int_field(source_it->second, field, fallback);
    } catch (...) {
        return fallback;
    }
}

auto make_delta_json(std::string const &left_label,
                     std::string const &right_label,
                     long long left,
                     long long right) -> JsonValue{
    JsonValue delta = JsonValue::object();
    auto &root = delta.as_object();
    root["left"] = left_label;
    root["right"] = right_label;
    root["left_value"] = left;
    root["right_value"] = right;
    root["delta"] = right - left;
    return delta;
}

auto source_index_metrics(JsonValue const &index_json) -> JsonValue{
    JsonValue metrics = JsonValue::object();
    auto &root = metrics.as_object();
    try {
        root["status"] = json_string_field(index_json, "status", "blocked");
        if (auto scan_it = index_json.as_object().find("scan_summary"); scan_it != index_json.as_object().end()) {
            root["scan_summary"] = scan_it->second;
            auto const &scan = scan_it->second.as_object();
            if (auto node_it = scan.find("valid_fs_tree_node_count"); node_it != scan.end()) {
                root["valid_fs_tree_node_count"] = node_it->second;
            }
            if (auto leaf_it = scan.find("valid_fs_tree_leaf_node_count"); leaf_it != scan.end()) {
                root["valid_fs_tree_leaf_node_count"] = leaf_it->second;
            }
            if (auto btree_it = scan.find("valid_fs_tree_btree_node_count"); btree_it != scan.end()) {
                root["valid_fs_tree_btree_node_count"] = btree_it->second;
            }
            if (auto root_it = scan.find("valid_fs_tree_root_node_count"); root_it != scan.end()) {
                root["valid_fs_tree_root_node_count"] = root_it->second;
                root["candidate_root_count_from_index"] = root_it->second;
            }
        }
        if (auto counts_it = index_json.as_object().find("record_counts"); counts_it != index_json.as_object().end()) {
            auto const &counts = counts_it->second.as_object();
            if (auto nodes_it = counts.find("node_versions"); nodes_it != counts.end()) {
                root["node_version_count"] = nodes_it->second;
            }
            if (auto inodes_it = counts.find("inode_versions"); inodes_it != counts.end()) {
                root["inode_version_count"] = inodes_it->second;
            }
            if (auto drecs_it = counts.find("directory_versions"); drecs_it != counts.end()) {
                root["drec_version_count"] = drecs_it->second;
            }
        }
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = std::string("fsroot index metrics shape is incomplete: ") + exception.what();
    }
    return metrics;
}


}  // namespace apfs_poc::probe_internal
