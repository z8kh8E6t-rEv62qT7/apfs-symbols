#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto source_artifact_mode_summary(std::string const &label,
                                  char const *mode_flag,
                                  SlurpTSourceArtifact const &source) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["label"] = label;
    root["mode_flag"] = mode_flag;
    root["artifact_path"] = source.artifact_path;
    root["artifact_status"] = source.summary.as_object().at("status").string_or("blocked");
    root["ready"] = source.ready;
    root["source_status"] = source.source_status;
    if (!source.error.empty()) {
        root["error"] = source.error;
    }
    if (!source.ready) {
        return summary;
    }

    root["output_directory"] = source.output_directory;
    root["output_format_kind"] = source.output_format_kind;
    root["block_size"] = static_cast<long long>(source.block_size);
    root["volume_uuid"] = source.volume_uuid;
    root["volume_name"] = source.volume_name;
    root["volume_xid"] = static_cast<long long>(source.volume_xid);
    root["root_tree_oid"] = static_cast<long long>(source.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(source.root_tree_paddr);
    root["first_valid_metadata_block"] = source.first_valid_metadata_block;

    std::string read_error;
    std::optional<std::string> const file_text = read_text_file(source.artifact_path, read_error);
    if (!file_text.has_value()) {
        root["artifact_read_error"] = read_error;
        return summary;
    }
    try {
        JsonValue const parsed = parse_json(*file_text);
        JsonValue const &child = parsed.as_object().at("runtime_case").as_object().at("parsed_child_result");
        JsonValue const &attempts = child.as_object().at("helper_attempts");
        root["helper_attempt_count"] = static_cast<long long>(attempts.as_array().size());
        root["generated_file_count_total"] = 0LL;
        root["timed_out_attempt_count"] = 0LL;
        root["helper_attempts"] = JsonValue::array();
        for (JsonValue const &attempt : attempts.as_array()) {
            JsonValue item = JsonValue::object();
            auto const &attempt_object = attempt.as_object();
            auto &item_object = item.as_object();
            item_object["label"] = attempt_object.at("label").string_or();
            item_object["status"] = attempt_object.at("status").string_or();
            item_object["timed_out"] = attempt_object.at("timed_out").bool_or(false);
            item_object["generated_file_count"] = attempt_object.at("generated_file_count").int_or();
            root["generated_file_count_total"] =
                root["generated_file_count_total"].int_or() + attempt_object.at("generated_file_count").int_or();
            if (attempt_object.at("timed_out").bool_or(false)) {
                root["timed_out_attempt_count"] = root["timed_out_attempt_count"].int_or() + 1;
            }
            root["helper_attempts"].as_array().push_back(std::move(item));
        }
        if (auto scan_it = child.as_object().find("metadata_scan"); scan_it != child.as_object().end()) {
            auto const &scan_object = scan_it->second.as_object();
            root["metadata_scan_status"] = scan_object.at("status").string_or("blocked");
            if (auto reason_it = scan_object.find("blocked_reason"); reason_it != scan_object.end()) {
                root["metadata_scan_blocked_reason"] = reason_it->second;
            }
            if (auto direct_it = scan_object.find("direct_root_tree_lookup"); direct_it != scan_object.end()) {
                auto const &direct_object = direct_it->second.as_object();
                JsonValue direct = JsonValue::object();
                auto &direct_summary = direct.as_object();
                direct_summary["status"] = direct_object.at("status").string_or("blocked");
                direct_summary["root_tree_match"] = direct_object.at("root_tree_match").bool_or(false);
                direct_summary["band_name"] = direct_object.at("band_name").string_or();
                direct_summary["offset"] = direct_object.at("offset").int_or();
                if (auto error_it = direct_object.find("error"); error_it != direct_object.end()) {
                    direct_summary["error"] = error_it->second;
                }
                root["direct_root_tree_lookup"] = std::move(direct);
            }
        }
    } catch (std::exception const &exception) {
        root["artifact_shape_error"] = exception.what();
    }
    return summary;
}

auto run_encrypted_root_tree_slurp_source_path_survey(std::string const &device_name,
                                                      std::string const &artifact_directory) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["artifact_directory"] = artifact_directory;
    root["safety_boundary"] =
        "read-only source-path survey; slurpAPFSMeta is inspected statically and existing artifacts are summarized, but no helper subprocess reads a device";
    root["status"] = "running";

    JsonValue slurp = helper_survey_entry(
        "slurpAPFSMeta",
        std::string(kSlurpApfsMetaPath),
        {},
        "decrypted_metadata_output_candidate",
        "metadata_helper_without_crypto_io_entitlement",
        false);
    slurp.as_object()["usage_probe_skipped"] = true;
    slurp.as_object()["usage_probe_skip_reason"] =
        "source-path survey is strictly static and must not execute slurpAPFSMeta";
    if (auto static_hints = slurp.as_object().find("static_usage_hint_lines");
        static_hints != slurp.as_object().end()) {
        slurp.as_object()["usage_summary"] = static_hints->second;
    }
    root["slurp_helper"] = slurp;

    JsonValue source_modes = JsonValue::array();
    SlurpTSourceArtifact source_v = load_slurp_v_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_upper_t = load_slurp_t_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_lower_t = load_slurp_lower_t_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_upper_t_unknown =
        load_slurp_upper_t_unknown_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_lower_t_unknown =
        load_slurp_lower_t_unknown_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_g = load_slurp_g_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_upper_g = load_slurp_upper_g_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_g_unknown = load_slurp_g_unknown_source_artifact(device_name, artifact_directory);
    SlurpTSourceArtifact source_upper_g_unknown =
        load_slurp_upper_g_unknown_source_artifact(device_name, artifact_directory);
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -v", "-v", source_v));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -T", "-T", source_upper_t));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -t", "-t", source_lower_t));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -T + -U", "-T -U", source_upper_t_unknown));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -t + -U", "-t -U", source_lower_t_unknown));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -t -g", "-t -g", source_g));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -T -g", "-T -g", source_upper_g));
    source_modes.as_array().push_back(source_artifact_mode_summary("slurp -t -U -g", "-t -U -g", source_g_unknown));
    source_modes.as_array().push_back(
        source_artifact_mode_summary("slurp -T -U -g", "-T -U -g", source_upper_g_unknown));
    root["existing_source_artifacts"] = std::move(source_modes);

    JsonValue candidate_modes = JsonValue::array();
    auto add_candidate = [&](char const *flag,
                             char const *status,
                             char const *reason,
                             char const *next_action) {
        JsonValue candidate = JsonValue::object();
        auto &object = candidate.as_object();
        object["mode_flag"] = flag;
        object["status"] = status;
        object["reason"] = reason;
        object["next_action"] = next_action;
        candidate_modes.as_array().push_back(std::move(candidate));
    };
    add_candidate("-v",
                  source_v.ready ? "already_probed" : "artifact_missing",
                  "existing metadata-only helper probe path",
                  source_v.ready ? "compare only as a baseline" : "run encrypted-root-tree-slurp-v-helper-probe if a baseline is needed");
    add_candidate("-T",
                  source_upper_t.ready ? "already_probed" : "artifact_missing",
                  "existing tree-focused helper probe path with the richest current-view result so far",
                  source_upper_t.ready ? "continue index/current-view and private namespace analysis" : "run encrypted-root-tree-slurp-t-helper-probe before analysis");
    add_candidate("-t",
                  source_lower_t.ready ? "already_probed" : "artifact_missing",
                  "existing whole-volume helper probe path with fewer unresolved references but a sparse current view",
                  source_lower_t.ready ? "compare private namespace structure against -T" : "run encrypted-root-tree-slurp-lower-t-helper-probe before analysis");
    add_candidate("-T -U",
                  source_upper_t_unknown.ready ? "already_probed" : "artifact_missing",
                  "allow-unknown variant of the main-fs helper probe path",
                  source_upper_t_unknown.ready ? "compare against plain -T" : "run encrypted-root-tree-slurp-upper-t-helper-probe-allow-unknown before analysis");
    add_candidate("-t -U",
                  source_lower_t_unknown.ready ? "already_probed" : "artifact_missing",
                  "allow-unknown variant of the whole-volume helper probe path",
                  source_lower_t_unknown.ready ? "compare against plain -t" : "run encrypted-root-tree-slurp-t-helper-probe-allow-unknown before analysis");
    add_candidate("-t -g",
                  source_g.ready ? "already_probed" : "artifact_missing",
                  "whole-volume sparse-dmg acquisition candidate",
                  source_g.ready ? "compare in encrypted-root-tree-slurp-acquisition-cross-source-study" : "run encrypted-root-tree-slurp-g-helper-probe");
    add_candidate("-T -g",
                  source_upper_g.ready ? "already_probed" : "artifact_missing",
                  "main-fs sparse-dmg acquisition candidate",
                  source_upper_g.ready ? "compare in encrypted-root-tree-slurp-acquisition-cross-source-study" : "run encrypted-root-tree-slurp-upper-g-helper-probe");
    add_candidate("-t -U -g",
                  source_g_unknown.ready ? "already_probed" : "artifact_missing",
                  "whole-volume allow-unknown sparse-dmg acquisition candidate",
                  source_g_unknown.ready ? "compare in encrypted-root-tree-slurp-acquisition-cross-source-study" : "run encrypted-root-tree-slurp-g-helper-probe-allow-unknown");
    add_candidate("-T -U -g",
                  source_upper_g_unknown.ready ? "already_probed" : "artifact_missing",
                  "main-fs allow-unknown sparse-dmg acquisition candidate",
                  source_upper_g_unknown.ready ? "compare in encrypted-root-tree-slurp-acquisition-cross-source-study" : "run encrypted-root-tree-slurp-upper-g-helper-probe-allow-unknown");
    add_candidate("-t -s / -T -s / -r",
                  "reconnaissance_only",
                  "stdout and safe raw-output probes are capped signal sources rather than fsroot index inputs",
                  "run the matching recon scenario, then summarize it in encrypted-root-tree-slurp-acquisition-cross-source-study");
    root["candidate_source_paths"] = std::move(candidate_modes);

    JsonValue conclusion = JsonValue::object();
    auto &conclusion_object = conclusion.as_object();
    conclusion_object["status"] = "ok";
    conclusion_object["preferred_next_analysis"] =
        "run acquisition cross-source study after any newly selected helper acquisition probes finish";
    conclusion_object["helper_execution_needed"] = true;
    conclusion_object["summary"] =
        "Additional slurpAPFSMeta -g, stdout, and safe raw-output acquisition probes are now modeled as auditable candidates.";
    root["conclusion"] = std::move(conclusion);
    root["status"] = "ok";
    return result;
}

auto safe_filename_component(std::string value) -> std::string{
    for (char &character : value) {
        bool const safe =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '_' || character == '-' || character == '.';
        if (!safe) {
            character = '_';
        }
    }
    return value.empty() ? "device" : value;
}

auto generated_file_probe(std::filesystem::path const &path,
                          std::size_t max_bytes) -> JsonValue{
    JsonValue probe = JsonValue::object();
    auto &root = probe.as_object();
    root["path"] = path.string();
    root["status"] = "blocked";

    std::error_code ec;
    std::uintmax_t const file_size = std::filesystem::file_size(path, ec);
    if (ec || file_size == 0) {
        root["error"] = ec ? ec.message() : "file is empty";
        return probe;
    }

    std::size_t const read_size = static_cast<std::size_t>(
        std::min<std::uintmax_t>(file_size, static_cast<std::uintmax_t>(max_bytes)));
    std::vector<std::uint8_t> bytes(read_size);
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        root["error"] = "failed to open file";
        return probe;
    }
    stream.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
        root["error"] = "failed to read requested file prefix";
        return probe;
    }

    root["status"] = "ok";
    root["bytes_read"] = static_cast<long long>(bytes.size());
    root["prefix_sha256"] = sha256_hex(bytes.data(), bytes.size());
    root["prefix_preview_hex"] = raw_bytes_hex(bytes.data(), std::min<std::size_t>(bytes.size(), 64));
    if (bytes.size() >= 4) {
        std::string magic(reinterpret_cast<char const *>(bytes.data()), 4);
        root["prefix_magic_ascii"] = magic;
    }
    if (bytes.size() >= 4096) {
        std::vector<std::uint8_t> block(bytes.begin(), bytes.begin() + 4096);
        root["first_block_object_probe"] = probe_apfs_object_block(block);
    }
    return probe;
}

auto generated_file_listing(std::filesystem::path const &root_path, std::size_t max_entries) -> JsonValue{
    JsonValue listing = JsonValue::object();
    auto &root = listing.as_object();
    root["root"] = root_path.string();
    root["exists"] = std::filesystem::exists(root_path);
    root["entries"] = JsonValue::array();
    if (!std::filesystem::exists(root_path)) {
        root["status"] = "blocked";
        root["error"] = "output directory does not exist";
        return listing;
    }

    std::error_code ec;
    std::size_t total_entries = 0;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        ++total_entries;
        if (root["entries"].as_array().size() >= max_entries) {
            continue;
        }
        JsonValue entry = JsonValue::object();
        auto &object = entry.as_object();
        object["path"] = it->path().string();
        object["relative_path"] = std::filesystem::relative(it->path(), root_path, ec).string();
        object["is_regular_file"] = it->is_regular_file(ec);
        object["is_directory"] = it->is_directory(ec);
        if (it->is_regular_file(ec)) {
            object["size"] = static_cast<long long>(it->file_size(ec));
            object["file_probe"] = generated_file_probe(it->path());
        }
        root["entries"].as_array().push_back(std::move(entry));
    }
    if (ec) {
        root["status"] = "error";
        root["error"] = ec.message();
    } else {
        root["status"] = "ok";
    }
    root["total_entries"] = static_cast<long long>(total_entries);
    root["entries_truncated"] = total_entries > max_entries;
    return listing;
}

auto cf_error_description(CFErrorRef error) -> std::string{
    if (error == nullptr) {
        return {};
    }
    CFStringRef description = CFCopyDescription(error);
    if (description == nullptr) {
        return {};
    }
    std::string result = cf_string_to_std(description);
    CFRelease(description);
    return result;
}

auto find_sparsebundle_root(std::filesystem::path const &root_path) -> std::optional<std::filesystem::path>{
    if (root_path.extension() == ".sparsebundle" && std::filesystem::is_directory(root_path)) {
        return root_path;
    }
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec) && it->path().extension() == ".sparsebundle") {
            return it->path();
        }
    }
    return std::nullopt;
}

auto plist_integer_value(std::filesystem::path const &plist_path,
                         char const *key,
                         JsonValue &diagnostics) -> std::optional<long long>{
    auto &root = diagnostics.as_object();
    root["plist_path"] = plist_path.string();
    root["key"] = key;
    std::error_code ec;
    std::uintmax_t const file_size = std::filesystem::file_size(plist_path, ec);
    if (ec) {
        root["status"] = "error";
        root["error"] = ec.message();
        return std::nullopt;
    }
    if (file_size == 0 || file_size > static_cast<std::uintmax_t>(std::numeric_limits<CFIndex>::max())) {
        root["status"] = "blocked";
        root["error"] = "plist size is invalid for CFDataCreate";
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file_size));
    std::ifstream stream(plist_path, std::ios::binary);
    if (!stream) {
        root["status"] = "error";
        root["error"] = "failed to open plist";
        return std::nullopt;
    }
    stream.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
        root["status"] = "error";
        root["error"] = "failed to read complete plist";
        return std::nullopt;
    }

    CFDataRef data = CFDataCreate(kCFAllocatorDefault, bytes.data(), static_cast<CFIndex>(bytes.size()));
    if (data == nullptr) {
        root["status"] = "error";
        root["error"] = "CFDataCreate failed";
        return std::nullopt;
    }
    CFPropertyListFormat format = kCFPropertyListXMLFormat_v1_0;
    CFErrorRef error = nullptr;
    CFPropertyListRef plist =
        CFPropertyListCreateWithData(kCFAllocatorDefault, data, kCFPropertyListImmutable, &format, &error);
    CFRelease(data);
    if (plist == nullptr) {
        root["status"] = "error";
        root["error"] = cf_error_description(error);
        if (error != nullptr) {
            CFRelease(error);
        }
        return std::nullopt;
    }
    if (error != nullptr) {
        CFRelease(error);
    }

    std::optional<long long> value;
    if (CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
        value = cf_number_to_long_long(dictionary_lookup(static_cast<CFDictionaryRef>(plist), key));
    }
    CFRelease(plist);
    if (!value.has_value()) {
        root["status"] = "blocked";
        root["error"] = "plist key is missing or is not an integer";
        return std::nullopt;
    }

    root["status"] = "ok";
    root["value"] = *value;
    return value;
}

auto slurp_helper_output_mode_name(SlurpHelperOutputMode mode) -> char const *{
    switch (mode) {
        case SlurpHelperOutputMode::Sparsebundle:
            return "sparsebundle";
        case SlurpHelperOutputMode::SparseDmg:
            return "sparse_dmg";
        case SlurpHelperOutputMode::StdoutRecon:
            return "stdout_recon";
        case SlurpHelperOutputMode::RawOutputRecon:
            return "raw_output_recon";
    }
    return "unknown";
}

auto slurp_output_uses_directory(SlurpHelperOutputMode mode) -> bool{
    return mode != SlurpHelperOutputMode::StdoutRecon;
}

auto sparsebundle_analysis_json(std::filesystem::path const &root_path,
                                std::uint64_t block_size) -> JsonValue{
    JsonValue analysis = JsonValue::object();
    auto &root = analysis.as_object();
    root["status"] = "blocked";
    root["output_root"] = root_path.string();
    root["block_size"] = static_cast<long long>(block_size);

    std::optional<std::filesystem::path> sparsebundle_root = find_sparsebundle_root(root_path);
    if (!sparsebundle_root.has_value()) {
        root["error"] = "no sparsebundle directory found in slurp output";
        return analysis;
    }
    root["sparsebundle_path"] = sparsebundle_root->string();
    std::filesystem::path const info_plist_path = *sparsebundle_root / "Info.plist";
    root["info_plist_path"] = info_plist_path.string();
    if (!std::filesystem::exists(info_plist_path)) {
        root["error"] = "sparsebundle Info.plist is missing";
        return analysis;
    }

    JsonValue plist_diagnostics = JsonValue::object();
    std::optional<long long> band_size_value = plist_integer_value(info_plist_path, "band-size", plist_diagnostics);
    root["info_plist_band_size"] = plist_diagnostics;
    if (!band_size_value.has_value() || *band_size_value <= 0) {
        root["error"] = "sparsebundle band-size is unavailable";
        return analysis;
    }
    if (block_size == 0 || static_cast<std::uint64_t>(*band_size_value) % block_size != 0) {
        root["band_size"] = *band_size_value;
        root["error"] = "sparsebundle band-size is not aligned to APFS block size";
        return analysis;
    }

    std::uint64_t const band_size = static_cast<std::uint64_t>(*band_size_value);
    std::uint64_t const blocks_per_band = band_size / block_size;
    root["band_size"] = static_cast<long long>(band_size);
    root["blocks_per_band"] = static_cast<long long>(blocks_per_band);
    root["bands_path"] = (*sparsebundle_root / "bands").string();
    root["status"] = "ok";
    return analysis;
}

auto read_sparsebundle_block(JsonValue const &sparsebundle_analysis,
                             std::uint64_t paddr,
                             std::uint64_t block_size) -> SparsebundleBlockRead{
    SparsebundleBlockRead read;
    read.paddr = paddr;
    read.block_size = block_size;

    auto const &analysis = sparsebundle_analysis.as_object();
    if (analysis.at("status").string_or() != "ok") {
        read.error = "sparsebundle analysis did not resolve band geometry";
        return read;
    }
    std::uint64_t const blocks_per_band = static_cast<std::uint64_t>(analysis.at("blocks_per_band").int_or());
    if (block_size == 0 || blocks_per_band == 0) {
        read.error = "invalid sparsebundle geometry";
        return read;
    }

    read.band_index = paddr / blocks_per_band;
    read.block_index_in_band = paddr % blocks_per_band;
    read.offset = read.block_index_in_band * block_size;
    std::ostringstream band_name_stream;
    band_name_stream << std::hex << std::nouppercase << read.band_index;
    read.band_name = band_name_stream.str();
    read.band_path = std::filesystem::path(analysis.at("bands_path").string_or()) / read.band_name;

    if (!std::filesystem::exists(read.band_path)) {
        read.error = "direct block band file is missing";
        return read;
    }

    std::error_code ec;
    read.band_file_size = std::filesystem::file_size(read.band_path, ec);
    if (ec) {
        read.error = ec.message();
        return read;
    }
    if (read.offset + block_size > read.band_file_size) {
        read.error = "direct block offset is outside the sparsebundle band file";
        return read;
    }

    read.bytes.resize(static_cast<std::size_t>(block_size));
    std::ifstream stream(read.band_path, std::ios::binary);
    if (!stream) {
        read.error = "failed to open sparsebundle band file";
        return read;
    }
    stream.seekg(static_cast<std::streamoff>(read.offset));
    stream.read(reinterpret_cast<char *>(read.bytes.data()), static_cast<std::streamsize>(read.bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(read.bytes.size())) {
        read.error = "failed to read sparsebundle block";
        read.bytes.clear();
        return read;
    }

    read.ok = true;
    return read;
}

auto sparsebundle_block_mapping_json(SparsebundleBlockRead const &read) -> JsonValue{
    JsonValue mapping = JsonValue::object();
    auto &root = mapping.as_object();
    root["paddr"] = static_cast<long long>(read.paddr);
    root["block_size"] = static_cast<long long>(read.block_size);
    root["band_index"] = static_cast<long long>(read.band_index);
    root["band_name"] = read.band_name;
    root["band_path"] = read.band_path.string();
    root["block_index_in_band"] = static_cast<long long>(read.block_index_in_band);
    root["offset"] = static_cast<long long>(read.offset);
    root["band_file_size"] = static_cast<long long>(read.band_file_size);
    return mapping;
}

auto find_largest_regular_file(std::filesystem::path const &root_path,
                               std::uint64_t block_size) -> std::optional<std::filesystem::path>{
    std::error_code ec;
    if (std::filesystem::is_regular_file(root_path, ec)) {
        std::uintmax_t const size = std::filesystem::file_size(root_path, ec);
        if (!ec && size >= block_size) {
            return root_path;
        }
    }
    if (!std::filesystem::exists(root_path, ec) || !std::filesystem::is_directory(root_path, ec)) {
        return std::nullopt;
    }

    std::optional<std::filesystem::path> best_path;
    std::uintmax_t best_size = 0;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) {
            continue;
        }
        std::uintmax_t const size = it->file_size(ec);
        if (ec || size < block_size || size <= best_size) {
            continue;
        }
        best_path = it->path();
        best_size = size;
    }
    return best_path;
}

auto linear_image_analysis_json(std::filesystem::path const &root_path,
                                std::uint64_t block_size) -> JsonValue{
    JsonValue analysis = JsonValue::object();
    auto &root = analysis.as_object();
    root["status"] = "blocked";
    root["output_root"] = root_path.string();
    root["block_size"] = static_cast<long long>(block_size);

    if (block_size == 0) {
        root["error"] = "invalid block size";
        return analysis;
    }
    std::optional<std::filesystem::path> image_path = find_largest_regular_file(root_path, block_size);
    if (!image_path.has_value()) {
        root["blocked_reason"] = "unsupported_helper_output_format";
        root["error"] = "no readable linear block image was found";
        return analysis;
    }

    std::error_code ec;
    std::uintmax_t const image_size = std::filesystem::file_size(*image_path, ec);
    if (ec || image_size < block_size) {
        root["blocked_reason"] = "unsupported_helper_output_format";
        root["image_path"] = image_path->string();
        root["error"] = ec ? ec.message() : "linear block image is smaller than one APFS block";
        return analysis;
    }

    root["status"] = "ok";
    root["output_format"] = "linear_block_image";
    root["image_path"] = image_path->string();
    root["image_size"] = static_cast<long long>(image_size);
    root["block_count"] = static_cast<long long>(image_size / block_size);
    root["file_probe"] = generated_file_probe(*image_path);
    return analysis;
}

auto read_linear_image_block(JsonValue const &linear_image_analysis,
                             std::uint64_t paddr,
                             std::uint64_t block_size) -> LinearImageBlockRead{
    LinearImageBlockRead read;
    read.paddr = paddr;
    read.block_size = block_size;

    auto const &analysis = linear_image_analysis.as_object();
    if (analysis.at("status").string_or() != "ok") {
        read.error = "linear image analysis did not resolve a readable image";
        return read;
    }
    read.image_path = analysis.at("image_path").string_or();
    read.offset = paddr * block_size;
    std::error_code ec;
    read.image_size = std::filesystem::file_size(read.image_path, ec);
    if (ec) {
        read.error = ec.message();
        return read;
    }
    if (read.offset + block_size > read.image_size) {
        read.error = "direct block offset is outside the linear image";
        return read;
    }

    read.bytes.resize(static_cast<std::size_t>(block_size));
    std::ifstream stream(read.image_path, std::ios::binary);
    if (!stream) {
        read.error = "failed to open linear image";
        return read;
    }
    stream.seekg(static_cast<std::streamoff>(read.offset));
    stream.read(reinterpret_cast<char *>(read.bytes.data()), static_cast<std::streamsize>(read.bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(read.bytes.size())) {
        read.error = "failed to read linear image block";
        read.bytes.clear();
        return read;
    }

    read.ok = true;
    return read;
}

auto direct_linear_root_tree_lookup(JsonValue const &linear_image_analysis,
                                    ApfsRootTreeLocation const &location) -> JsonValue{
    JsonValue lookup = JsonValue::object();
    auto &root = lookup.as_object();
    root["status"] = "blocked";
    root["root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(location.root_tree_paddr);
    root["block_size"] = static_cast<long long>(location.block_size);

    LinearImageBlockRead const read =
        read_linear_image_block(linear_image_analysis, location.root_tree_paddr, location.block_size);
    root["paddr"] = static_cast<long long>(read.paddr);
    root["offset"] = static_cast<long long>(read.offset);
    root["image_path"] = read.image_path.string();
    root["image_size"] = static_cast<long long>(read.image_size);
    if (!read.ok) {
        root["blocked_reason"] = "unsupported_helper_output_format";
        root["error"] = read.error;
        return lookup;
    }

    root["candidate_sha256"] = sha256_hex(read.bytes.data(), read.bytes.size());
    root["candidate_preview_hex"] = raw_bytes_hex(read.bytes.data(), std::min<std::size_t>(read.bytes.size(), 64));
    JsonValue verification = verify_apfs_btree_root_block(read.bytes, location.root_tree_oid, 0x0000000eU);
    root["verification"] = verification;
    root["root_tree_match"] = verification.as_object().at("status").string_or() == "ok";
    if (root["root_tree_match"].bool_or(false)) {
        root["status"] = "ok";
    } else {
        root["blocked_reason"] = "target_root_tree_not_decrypted_or_not_present_in_slurp_output";
        if (auto error_it = verification.as_object().find("error"); error_it != verification.as_object().end()) {
            root["error"] = error_it->second;
        } else {
            root["error"] = "direct linear image block did not verify as the target fsroot tree root";
        }
    }
    return lookup;
}

auto direct_sparsebundle_root_tree_lookup(JsonValue const &sparsebundle_analysis,
                                          ApfsRootTreeLocation const &location) -> JsonValue{
    JsonValue lookup = JsonValue::object();
    auto &root = lookup.as_object();
    root["status"] = "blocked";
    root["root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(location.root_tree_paddr);
    root["block_size"] = static_cast<long long>(location.block_size);

    SparsebundleBlockRead const read = read_sparsebundle_block(
        sparsebundle_analysis,
        location.root_tree_paddr,
        location.block_size);
    JsonValue mapping = sparsebundle_block_mapping_json(read);
    for (auto const &[key, value] : mapping.as_object()) {
        root[key] = value;
    }
    if (!read.ok) {
        root["error"] = read.error;
        return lookup;
    }

    root["candidate_sha256"] = sha256_hex(read.bytes.data(), read.bytes.size());
    root["candidate_preview_hex"] = raw_bytes_hex(read.bytes.data(), std::min<std::size_t>(read.bytes.size(), 64));
    JsonValue verification = verify_apfs_btree_root_block(read.bytes, location.root_tree_oid, 0x0000000eU);
    root["verification"] = verification;
    root["root_tree_match"] = verification.as_object().at("status").string_or() == "ok";
    if (root["root_tree_match"].bool_or(false)) {
        root["status"] = "ok";
    } else {
        root["blocked_reason"] = "target_root_tree_not_decrypted_or_not_present_in_slurp_output";
        if (auto error_it = verification.as_object().find("error"); error_it != verification.as_object().end()) {
            root["error"] = error_it->second;
        } else {
            root["error"] = "direct sparsebundle block did not verify as the target fsroot tree root";
        }
    }
    return lookup;
}


}  // namespace apfs_poc::probe_internal
