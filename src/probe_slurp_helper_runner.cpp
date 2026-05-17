#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto scan_slurp_output_for_metadata_block(std::filesystem::path const &root_path,
                                          ApfsRootTreeLocation const &location,
                                          SlurpHelperOutputMode output_mode) -> JsonValue{
    JsonValue scan = JsonValue::object();
    auto &root = scan.as_object();
    root["output_root"] = root_path.string();
    root["expected_root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    root["expected_subtype_raw"] = 0x0000000eLL;
    root["block_size"] = static_cast<long long>(location.block_size);
    root["helper_output_mode"] = slurp_helper_output_mode_name(output_mode);
    root["located_decrypted_metadata_block"] = false;
    root["root_tree_match"] = false;
    root["blocked_reason"] = JsonValue();
    root["files_scanned"] = 0LL;
    root["blocks_scanned"] = 0LL;
    root["bytes_scanned"] = 0LL;

    if (location.block_size == 0 || location.block_size > 1024 * 1024) {
        root["status"] = "blocked";
        root["error"] = "invalid block size for slurp output scan";
        return scan;
    }
    if (!std::filesystem::exists(root_path)) {
        root["status"] = "blocked";
        root["error"] = "slurp output directory does not exist";
        return scan;
    }

    JsonValue sparsebundle_analysis = sparsebundle_analysis_json(root_path, location.block_size);
    root["sparsebundle_analysis"] = sparsebundle_analysis;
    JsonValue linear_image_analysis = JsonValue::object();
    JsonValue direct_root_lookup = JsonValue::object();
    if (sparsebundle_analysis.as_object().at("status").string_or() == "ok") {
        direct_root_lookup = direct_sparsebundle_root_tree_lookup(sparsebundle_analysis, location);
    } else if (output_mode == SlurpHelperOutputMode::SparseDmg ||
               output_mode == SlurpHelperOutputMode::RawOutputRecon) {
        linear_image_analysis = linear_image_analysis_json(root_path, location.block_size);
        root["linear_image_analysis"] = linear_image_analysis;
        direct_root_lookup = direct_linear_root_tree_lookup(linear_image_analysis, location);
    } else {
        direct_root_lookup.as_object()["status"] = "blocked";
        direct_root_lookup.as_object()["error"] = sparsebundle_analysis.as_object().at("error").string_or(
            "no sparsebundle direct root lookup is available");
    }
    root["direct_root_tree_lookup"] = direct_root_lookup;

    std::vector<std::uint8_t> block(static_cast<std::size_t>(location.block_size));
    std::error_code ec;
    constexpr std::uint64_t kMaxBlocksToScan = 262144;
    bool found_any_metadata = false;
    bool found_root_tree = false;
    JsonValue first_metadata = JsonValue::object();
    JsonValue root_tree_candidate = JsonValue::object();

    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator() &&
         static_cast<std::uint64_t>(root["blocks_scanned"].int_or()) < kMaxBlocksToScan &&
         !found_root_tree;
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) {
            continue;
        }
        std::uint64_t const file_size = it->file_size(ec);
        if (ec || file_size < location.block_size) {
            continue;
        }
        root["files_scanned"] = root["files_scanned"].int_or() + 1;

        std::ifstream stream(it->path(), std::ios::binary);
        if (!stream) {
            continue;
        }
        std::uint64_t offset = 0;
        while (offset + location.block_size <= file_size &&
               static_cast<std::uint64_t>(root["blocks_scanned"].int_or()) < kMaxBlocksToScan) {
            stream.read(reinterpret_cast<char *>(block.data()), static_cast<std::streamsize>(block.size()));
            if (stream.gcount() != static_cast<std::streamsize>(block.size())) {
                break;
            }
            JsonValue verification = verify_apfs_btree_root_block(block, location.root_tree_oid, 0x0000000eU);
            bool checksum_valid = false;
            if (auto verification_it = verification.as_object().find("verification");
                verification_it != verification.as_object().end()) {
                auto const &verification_object = verification_it->second.as_object();
                if (auto checksum_it = verification_object.find("checksum_valid");
                    checksum_it != verification_object.end()) {
                    checksum_valid = checksum_it->second.bool_or(false);
                }
            }

            if (checksum_valid && !found_any_metadata) {
                found_any_metadata = true;
                auto &metadata_object = first_metadata.as_object();
                metadata_object["path"] = it->path().string();
                metadata_object["relative_path"] = std::filesystem::relative(it->path(), root_path, ec).string();
                metadata_object["offset"] = static_cast<long long>(offset);
                metadata_object["sha256"] = sha256_hex(block.data(), block.size());
                metadata_object["preview_hex"] = raw_bytes_hex(block.data(), std::min<std::size_t>(block.size(), 64));
                metadata_object["verification"] = verification;
            }

            if (verification.as_object().at("status").string_or() == "ok") {
                found_root_tree = true;
                auto &candidate_object = root_tree_candidate.as_object();
                candidate_object["path"] = it->path().string();
                candidate_object["relative_path"] = std::filesystem::relative(it->path(), root_path, ec).string();
                candidate_object["offset"] = static_cast<long long>(offset);
                candidate_object["sha256"] = sha256_hex(block.data(), block.size());
                candidate_object["preview_hex"] = raw_bytes_hex(block.data(), std::min<std::size_t>(block.size(), 64));
                candidate_object["verification"] = verification;
                break;
            }

            offset += location.block_size;
            root["blocks_scanned"] = root["blocks_scanned"].int_or() + 1;
            root["bytes_scanned"] = root["bytes_scanned"].int_or() + static_cast<long long>(location.block_size);
        }
    }

    JsonValue metadata_presence_signal = JsonValue::object();
    auto &presence = metadata_presence_signal.as_object();
    presence["located_any_checksum_valid_metadata_block"] = found_any_metadata || found_root_tree;
    presence["root_tree_match"] = found_root_tree;
    presence["first_valid_metadata_block"] = found_any_metadata ? first_metadata : JsonValue();
    root["metadata_presence_signal"] = std::move(metadata_presence_signal);
    root["located_decrypted_metadata_block"] = found_any_metadata || found_root_tree;
    root["root_tree_match"] = found_root_tree;
    if (found_any_metadata) {
        root["first_decrypted_metadata_candidate"] = std::move(first_metadata);
    }
    if (found_root_tree) {
        root["root_tree_candidate"] = std::move(root_tree_candidate);
    }
    root["scan_limit_blocks"] = static_cast<long long>(kMaxBlocksToScan);
    root["scan_limit_reached"] =
        static_cast<std::uint64_t>(root["blocks_scanned"].int_or()) >= kMaxBlocksToScan;
    bool const direct_root_match = direct_root_lookup.as_object().at("status").string_or() == "ok";
    if (direct_root_match && !found_root_tree) {
        root["root_tree_candidate"] = direct_root_lookup;
        root["root_tree_match"] = true;
        found_root_tree = true;
    }

    if (ec) {
        root["status"] = "error";
        root["error"] = ec.message();
    } else if (found_root_tree) {
        root["status"] = "ok";
    } else {
        root["status"] = "blocked";
        bool const unsupported_output =
            output_mode == SlurpHelperOutputMode::SparseDmg &&
            !found_any_metadata &&
            linear_image_analysis.as_object().find("status") != linear_image_analysis.as_object().end();
        root["blocked_reason"] = unsupported_output
            ? "unsupported_helper_output_format"
            : "target_root_tree_not_decrypted_or_not_present_in_slurp_output";
        if (auto error_it = direct_root_lookup.as_object().find("error");
            error_it != direct_root_lookup.as_object().end()) {
            root["error"] = error_it->second;
        } else if (found_any_metadata) {
            root["error"] =
                "slurp output contains checksum-valid APFS metadata, but not the target fsroot root block";
        } else {
            root["error"] = "no decrypted APFS metadata block was located in slurp output";
        }
    }
    return scan;
}

auto scan_output_for_apfs_signal_sample(std::filesystem::path const &root_path,
                                        std::uint64_t block_size,
                                        std::uint64_t max_blocks) -> JsonValue{
    JsonValue scan = JsonValue::object();
    auto &root = scan.as_object();
    root["status"] = "blocked";
    root["output_root"] = root_path.string();
    root["block_size"] = static_cast<long long>(block_size);
    root["scan_limit_blocks"] = static_cast<long long>(max_blocks);
    root["scanned_block_count"] = 0LL;
    root["checksum_valid_object_count"] = 0LL;
    root["fs_tree_object_signal_count"] = 0LL;
    root["first_checksum_valid_object"] = JsonValue();
    root["first_fs_tree_object"] = JsonValue();

    if (block_size == 0 || block_size > 1024 * 1024) {
        root["error"] = "invalid block size for output signal scan";
        return scan;
    }
    std::optional<std::filesystem::path> image_path = find_largest_regular_file(root_path, block_size);
    if (!image_path.has_value()) {
        root["blocked_reason"] = "raw_output_target_rejected_or_requires_real_device";
        root["error"] = "no generated regular file was available for APFS signal scanning";
        return scan;
    }
    root["image_path"] = image_path->string();
    root["file_probe"] = generated_file_probe(*image_path);

    std::error_code ec;
    std::uintmax_t const image_size = std::filesystem::file_size(*image_path, ec);
    if (ec || image_size < block_size) {
        root["error"] = ec ? ec.message() : "generated file is smaller than one APFS block";
        return scan;
    }
    root["image_size"] = static_cast<long long>(image_size);

    std::ifstream stream(*image_path, std::ios::binary);
    if (!stream) {
        root["status"] = "error";
        root["error"] = "failed to open generated file";
        return scan;
    }
    std::vector<std::uint8_t> block(static_cast<std::size_t>(block_size));
    std::uint64_t blocks_to_scan =
        std::min<std::uint64_t>(max_blocks, static_cast<std::uint64_t>(image_size / block_size));
    for (std::uint64_t index = 0; index < blocks_to_scan; ++index) {
        stream.read(reinterpret_cast<char *>(block.data()), static_cast<std::streamsize>(block.size()));
        if (stream.gcount() != static_cast<std::streamsize>(block.size())) {
            break;
        }
        root["scanned_block_count"] = root["scanned_block_count"].int_or() + 1;
        JsonValue probe = probe_apfs_object_block(block);
        if (!probe_checksum_valid(probe)) {
            continue;
        }
        root["checksum_valid_object_count"] = root["checksum_valid_object_count"].int_or() + 1;
        if (root["first_checksum_valid_object"].is_null()) {
            JsonValue hit = JsonValue::object();
            hit.as_object()["block_index"] = static_cast<long long>(index);
            hit.as_object()["offset"] = static_cast<long long>(index * block_size);
            hit.as_object()["sha256"] = sha256_hex(block.data(), block.size());
            hit.as_object()["object_probe"] = probe;
            root["first_checksum_valid_object"] = hit;
        }
        bool const is_fs_tree =
            probe_type_is_btree(probe) && probe_object_header_field(probe, "subtype_name") == "fs_tree";
        if (is_fs_tree) {
            root["fs_tree_object_signal_count"] = root["fs_tree_object_signal_count"].int_or() + 1;
            if (root["first_fs_tree_object"].is_null()) {
                JsonValue hit = JsonValue::object();
                hit.as_object()["block_index"] = static_cast<long long>(index);
                hit.as_object()["offset"] = static_cast<long long>(index * block_size);
                hit.as_object()["sha256"] = sha256_hex(block.data(), block.size());
                hit.as_object()["object_probe"] = std::move(probe);
                root["first_fs_tree_object"] = std::move(hit);
            }
        }
    }

    if (root["checksum_valid_object_count"].int_or() > 0) {
        root["status"] = "ok";
    } else {
        root["blocked_reason"] = "raw_output_target_rejected_or_requires_real_device";
        root["error"] = "generated output did not expose checksum-valid APFS object signal in the capped sample";
    }
    return scan;
}

auto slurp_helper_artifact_filename(std::string const &device_name, ApfsApiScenario scenario) -> std::string{
    return "apfs-api-APFSVolumeUnlockUnlockRecordWithOptions-" + device_name + "-" +
           apfs_api_scenario_name(scenario) + ".json";
}

auto regular_file_count_under(std::filesystem::path const &root_path) -> std::size_t{
    if (!std::filesystem::exists(root_path)) {
        return 0;
    }
    std::error_code ec;
    std::size_t count = 0;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            ++count;
        }
    }
    return count;
}

auto parse_slurp_ascii_integer_after(std::string_view line, std::string_view key) -> std::optional<long long>{
    std::size_t const start = line.find(key);
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    std::size_t pos = start + key.size();
    std::size_t end = pos;
    while (end < line.size() && std::isdigit(static_cast<unsigned char>(line[end]))) {
        ++end;
    }
    if (end == pos) {
        return std::nullopt;
    }
    long long value = 0;
    for (std::size_t index = pos; index < end; ++index) {
        value = value * 10 + static_cast<long long>(line[index] - '0');
    }
    return value;
}

auto stdout_recon_apfs_signal(std::string const &stdout_text,
                              std::size_t stdout_bytes,
                              SlurpStdoutReconTarget target) -> JsonValue{
    SlurpStdoutReconCollector collector(target);
    collector.observe(stdout_text.data(), stdout_text.size());
    JsonValue signal = collector.finish();
    signal.as_object()["reported_stdout_bytes"] = static_cast<long long>(stdout_bytes);
    if (stdout_bytes > stdout_text.size()) {
        signal.as_object()["truncated_data_frame_count"] =
            signal.as_object()["truncated_data_frame_count"].int_or() + 1;
    }
    return signal;
}

auto run_slurp_helper_probe(std::string const &device_name,
                            std::string const &password_literal,
                            std::string const &artifact_directory,
                            SlurpHelperProbeConfig const &config) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(config.scenario);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["password_literal"] = password_literal;
    root["password_length"] = static_cast<long long>(password_literal.size());
    root["helper_path"] = std::string(kSlurpApfsMetaPath);
    root["helper_mode_flag"] = config.primary_mode_flag;
    root["append_unknown_password_flag"] = config.append_unknown_password_flag;
    root["helper_output_mode"] = slurp_helper_output_mode_name(config.output_mode);
    root["artifact_directory"] = artifact_directory;
    root["slurp_output_parent_directory_explicit"] =
        config.slurp_output_parent_directory.has_value();
    std::filesystem::path const output_parent =
        config.slurp_output_parent_directory.has_value()
            ? std::filesystem::path(*config.slurp_output_parent_directory)
            : std::filesystem::path("/private/tmp");
    root["slurp_output_parent_directory"] = output_parent.string();
    root["safety_boundary"] = "Apple-signed slurpAPFSMeta subprocess reads encrypted metadata for the requested test volume";
    root["status"] = "running";
    root["phase"] = "locate_target_started";
    root["timeout_enabled"] = config.timeout.has_value();
    if (config.timeout.has_value()) {
        root["timeout_seconds"] = static_cast<long long>(config.timeout->count());
    }
    root["helper_capture_limit"] = static_cast<long long>(config.capture_limit);
    root["helper_attempts"] = JsonValue::array();

    SlurpProbeCheckpointWriter checkpoint {
        .device_name = device_name,
        .password_literal = password_literal,
        .password_literal_provided = true,
        .artifact_directory = artifact_directory,
        .scenario = config.scenario,
        .checkpoint_enabled = config.checkpoint_enabled,
    };
    checkpoint.append_phase(result, "locate_target_started", "running");

    std::filesystem::path output_root;
    if (slurp_output_uses_directory(config.output_mode)) {
        output_root =
            output_parent /
            ("apfs-poc-slurp-" + safe_filename_component(device_name) + "-" +
             std::to_string(getpid()) + "-" + std::to_string(now_epoch_seconds()));
        std::error_code ec;
        std::filesystem::create_directories(output_root, ec);
        root["output_directory"] = output_root.string();
        if (ec) {
            root["status"] = "error";
            root["error"] = std::string("failed to create slurp output directory: ") + ec.message();
            checkpoint.append_phase(result, "output_dir_created", "error", root["error"].string_or());
            return result;
        }
        checkpoint.append_phase(result, "output_dir_created", "running", output_root.string());
    } else {
        root["output_directory"] = JsonValue();
        checkpoint.append_phase(result,
                                "stdout_recon_configured",
                                "running",
                                "helper stdout will be captured with a fixed byte cap; no output directory is used");
    }

    ApfsRootTreeLocation location = locate_apfs_root_tree_for_live_volume(device_name);
    root["target_volume"] = root_tree_location_to_json(location);
    if (location.status != "ok") {
        root["status"] = location.status == "error" ? "error" : "blocked";
        root["error"] = location.error;
        checkpoint.append_phase(result, "locate_target_finished", root["status"].string_or("blocked"), location.error);
        return result;
    }
    checkpoint.append_phase(result, "locate_target_ok", "running", "resolved target volume, container, and root tree OID");

    struct SlurpAttemptSummary {
        std::string label;
        std::filesystem::path output_dir;
        std::filesystem::path output_target;
        std::size_t generated_file_count = 0;
        bool timed_out = false;
        JsonValue stdout_recon = JsonValue();
    };

    std::vector<SlurpAttemptSummary> attempt_summaries;
    auto run_attempt = [&](std::string const &label, std::string const &slurp_device) -> SlurpAttemptSummary {
        SlurpAttemptSummary summary;
        summary.label = label;
        if (slurp_output_uses_directory(config.output_mode)) {
            summary.output_dir = output_root / label;
            std::error_code mkdir_error;
            std::filesystem::create_directories(summary.output_dir, mkdir_error);
            if (mkdir_error) {
                JsonValue attempt = JsonValue::object();
                auto &attempt_object = attempt.as_object();
                attempt_object["label"] = label;
                attempt_object["device_argument"] = slurp_device;
                attempt_object["output_directory"] = summary.output_dir.string();
                attempt_object["status"] = "error";
                attempt_object["error"] =
                    std::string("failed to create slurp attempt output directory: ") + mkdir_error.message();
                root["helper_attempts"].as_array().push_back(std::move(attempt));
                checkpoint.append_phase(result, "output_dir_created", "error", mkdir_error.message());
                return summary;
            }
            if (config.output_mode == SlurpHelperOutputMode::SparseDmg) {
                summary.output_target = summary.output_dir / "slurp-output.sparseimage";
            } else if (config.output_mode == SlurpHelperOutputMode::RawOutputRecon) {
                summary.output_target = summary.output_dir / "slurp-output.raw";
            }
        }

        JsonValue attempt = JsonValue::object();
        auto &attempt_object = attempt.as_object();
        attempt_object["label"] = label;
        attempt_object["device_argument"] = slurp_device;
        if (slurp_output_uses_directory(config.output_mode)) {
            attempt_object["output_directory"] = summary.output_dir.string();
            if (!summary.output_target.empty()) {
                attempt_object["output_target_path"] = summary.output_target.string();
            }
        }

        std::vector<std::string> args = {
            "-d",
            slurp_device,
            config.primary_mode_flag,
        };
        if (config.output_mode == SlurpHelperOutputMode::StdoutRecon) {
            args.push_back("-s");
        }
        if (config.append_unknown_password_flag) {
            args.push_back("-U");
        }
        if (config.output_mode == SlurpHelperOutputMode::SparseDmg) {
            args.push_back("-g");
            args.push_back(summary.output_target.string());
        } else if (config.output_mode == SlurpHelperOutputMode::RawOutputRecon) {
            args.push_back("-r");
            args.push_back(summary.output_target.string());
        }
        args.push_back("-p");
        args.push_back(password_literal);
        if (config.output_mode == SlurpHelperOutputMode::Sparsebundle) {
            args.push_back("-o");
            args.push_back(summary.output_dir.string());
        }
        std::optional<SlurpStdoutReconCollector> stdout_recon_collector;
        std::function<void(char const *, std::size_t)> stdout_observer;
        if (config.output_mode == SlurpHelperOutputMode::StdoutRecon) {
            stdout_recon_collector.emplace(SlurpStdoutReconTarget {
                .enabled = true,
                .root_tree_oid = location.root_tree_oid,
                .root_tree_paddr = location.root_tree_paddr,
                .block_size = location.block_size == 0 ? 4096 : location.block_size,
                .window_blocks = 256,
            });
            stdout_observer = [&stdout_recon_collector](char const *chunk, std::size_t length) {
                if (stdout_recon_collector.has_value()) {
                    stdout_recon_collector->observe(chunk, length);
                }
            };
        }
        checkpoint.append_phase(result, "helper_started", "running", label + " using -d " + slurp_device);
        ExternalCommandResult helper = run_external_command(std::string(kSlurpApfsMetaPath),
                                                            args,
                                                            std::nullopt,
                                                            std::nullopt,
                                                            "{password_fd}",
                                                            config.capture_limit,
                                                            config.timeout,
                                                            stdout_recon_collector.has_value()
                                                                ? &stdout_observer
                                                                : nullptr);
        summary.timed_out = helper.timed_out;
        if (slurp_output_uses_directory(config.output_mode)) {
            summary.generated_file_count = regular_file_count_under(summary.output_dir);
        } else {
            summary.stdout_recon = stdout_recon_collector.has_value()
                ? stdout_recon_collector->finish()
                : stdout_recon_apfs_signal(helper.stdout_text, helper.stdout_bytes);
        }

        attempt_object["status"] = helper.timed_out ? "timeout" : "finished";
        attempt_object["timed_out"] = helper.timed_out;
        attempt_object["terminated"] = helper.terminated;
        attempt_object["generated_file_count"] = static_cast<long long>(summary.generated_file_count);
        attempt_object["helper_run"] = helper_command_json(std::string(kSlurpApfsMetaPath), args, helper);
        if (slurp_output_uses_directory(config.output_mode)) {
            attempt_object["output_dir_listing"] = generated_file_listing(summary.output_dir);
        } else {
            attempt_object["stdout_recon"] = summary.stdout_recon;
        }
        root["helper_attempts"].as_array().push_back(std::move(attempt));
        checkpoint.append_phase(result,
                                "helper_finished_or_timeout",
                                helper.timed_out ? "timeout" : "running",
                                slurp_output_uses_directory(config.output_mode)
                                    ? label + " generated " + std::to_string(summary.generated_file_count) + " regular files"
                                    : label + " captured " + std::to_string(helper.stdout_bytes) + " stdout bytes");
        return summary;
    };

    attempt_summaries.push_back(run_attempt("primary", device_name));
    if (config.output_mode == SlurpHelperOutputMode::StdoutRecon) {
        SlurpAttemptSummary const &primary = attempt_summaries.front();
        root["stdout_recon"] = primary.stdout_recon;
        root["generated_files"] = JsonValue();
        auto const &recon_object = primary.stdout_recon.as_object();
        bool const target_match =
            recon_object.find("target_root_tree_match") != recon_object.end() &&
            recon_object.at("target_root_tree_match").bool_or(false);
        bool const target_captured =
            recon_object.find("target_root_tree_frame_captured") != recon_object.end() &&
            recon_object.at("target_root_tree_frame_captured").bool_or(false);
        bool const target_seen =
            recon_object.find("target_root_tree_frame_seen") != recon_object.end() &&
            recon_object.at("target_root_tree_frame_seen").bool_or(false);
        root["status"] = target_match ? "ok" : "blocked";
        if (!target_match) {
            root["targeted_success_required"] = true;
            if (target_captured || target_seen) {
                root["blocked_reason"] = "stdout_recon_target_root_tree_not_parseable";
                root["error"] =
                    "slurpAPFSMeta stdout reconnaissance captured the target root tree frame, but it was not a checksum-valid APFS fsroot root block";
            } else {
                root["blocked_reason"] = "stdout_recon_target_root_tree_frame_not_seen";
                root["error"] = primary.timed_out
                    ? "slurpAPFSMeta stdout reconnaissance timed out before the target root tree frame was captured"
                    : "slurpAPFSMeta stdout reconnaissance finished before the target root tree frame was captured";
            }
        }
        checkpoint.append_phase(result,
                                "stdout_recon_finished",
                                root["status"].string_or(),
                                root.find("error") == root.end() ? std::string() : root["error"].string_or(),
                                primary.stdout_recon);
        return result;
    }

    if (config.output_mode == SlurpHelperOutputMode::RawOutputRecon) {
        SlurpAttemptSummary const &primary = attempt_summaries.front();
        JsonValue signal = scan_output_for_apfs_signal_sample(primary.output_dir,
                                                              location.block_size == 0 ? 4096 : location.block_size);
        root["raw_output_recon"] = signal;
        root["generated_files"] = generated_file_listing(output_root);
        root["status"] = signal.as_object().at("status").string_or("blocked");
        if (root["status"].string_or() != "ok") {
            root["blocked_reason"] = signal.as_object().find("blocked_reason") == signal.as_object().end()
                ? JsonValue("raw_output_target_rejected_or_requires_real_device")
                : signal.as_object().at("blocked_reason");
            root["error"] = signal.as_object().find("error") == signal.as_object().end()
                ? JsonValue("raw-output helper run did not generate a supported temporary output")
                : signal.as_object().at("error");
        }
        checkpoint.append_phase(result,
                                "raw_output_recon_finished",
                                root["status"].string_or(),
                                root.find("error") == root.end() ? std::string() : root["error"].string_or(),
                                signal);
        return result;
    }

    bool const primary_needs_fallback =
        attempt_summaries.front().timed_out || attempt_summaries.front().generated_file_count == 0;
    if (config.allow_container_fallback && primary_needs_fallback) {
        if (!location.container_device.empty()) {
            root["fallback_note"] =
                "focused fallback tries slurpAPFSMeta with the resolved container device and the same volume mode flags";
            attempt_summaries.push_back(run_attempt("container_fallback", location.container_device));
        } else {
            JsonValue skipped = JsonValue::object();
            skipped.as_object()["label"] = "container_fallback";
            skipped.as_object()["status"] = "blocked";
            skipped.as_object()["error"] = "resolved target volume did not include a container device";
            root["helper_attempts"].as_array().push_back(std::move(skipped));
            checkpoint.append_phase(result,
                                    "helper_finished_or_timeout",
                                    "blocked",
                                    "container fallback unavailable because container_device is empty");
        }
    }

    root["metadata_scans"] = JsonValue::array();
    JsonValue selected_scan = JsonValue::object();
    selected_scan.as_object()["status"] = "blocked";
    selected_scan.as_object()["error"] = "slurp helper did not generate files to scan";
    bool metadata_scan_attempted = false;
    for (SlurpAttemptSummary const &attempt : attempt_summaries) {
        if (attempt.generated_file_count == 0) {
            continue;
        }
        metadata_scan_attempted = true;
        checkpoint.append_phase(result, "metadata_scan_started", "running", attempt.label);
        JsonValue scan = scan_slurp_output_for_metadata_block(attempt.output_dir, location, config.output_mode);
        scan.as_object()["attempt_label"] = attempt.label;
        root["metadata_scans"].as_array().push_back(scan);
        selected_scan = scan;
        checkpoint.append_phase(result,
                                "metadata_scan_finished",
                                scan.as_object().at("status").string_or("blocked"),
                                attempt.label);
        if (scan.as_object().at("status").string_or() == "ok") {
            break;
        }
    }

    root["metadata_scan"] = selected_scan;
    auto const &selected_scan_object = root["metadata_scan"].as_object();
    if (auto it = selected_scan_object.find("sparsebundle_analysis"); it != selected_scan_object.end()) {
        root["sparsebundle_analysis"] = it->second;
    }
    if (auto it = selected_scan_object.find("direct_root_tree_lookup"); it != selected_scan_object.end()) {
        root["direct_root_tree_lookup"] = it->second;
    }
    if (auto it = selected_scan_object.find("metadata_presence_signal"); it != selected_scan_object.end()) {
        root["metadata_presence_signal"] = it->second;
    }
    root["generated_files"] = generated_file_listing(output_root);
    root["status"] = root["metadata_scan"].as_object().at("status").string_or("blocked");
    if (auto blocked_reason_it = root["metadata_scan"].as_object().find("blocked_reason");
        blocked_reason_it != root["metadata_scan"].as_object().end()) {
        root["blocked_reason"] = blocked_reason_it->second;
    }
    if (root["status"].string_or() != "ok") {
        root["error"] = root["metadata_scan"].as_object().find("error") == root["metadata_scan"].as_object().end()
            ? JsonValue("slurp helper output did not contain a parseable decrypted metadata block")
            : root["metadata_scan"].as_object().at("error");
    }
    if (!metadata_scan_attempted) {
        checkpoint.append_phase(result, "metadata_scan_started", "blocked", "no generated helper files to scan");
        checkpoint.append_phase(result, "metadata_scan_finished", "blocked", root["error"].string_or());
    }
    std::string final_message;
    if (auto error_it = root.find("error"); error_it != root.end()) {
        final_message = error_it->second.string_or();
    }
    std::string const final_phase = metadata_scan_attempted ? "metadata_scan_finished" :
        (root["status"].string_or() == "ok" ? "metadata_scan_finished" : "helper_finished_or_timeout");
    checkpoint.append_phase(result,
                            final_phase,
                            root["status"].string_or(),
                            final_message);
    return result;
}

auto run_configured_slurp_helper_probe(std::string const &device_name,
                                       std::string const &password_literal,
                                       std::string const &artifact_directory,
                                       ApfsApiScenario scenario,
                                       char const *primary_mode_flag,
                                       bool allow_container_fallback,
                                       bool append_unknown_password_flag,
                                       SlurpHelperOutputMode output_mode,
                                       std::size_t capture_limit,
                                       std::optional<std::chrono::seconds> timeout,
                                       std::optional<std::string> slurp_output_parent_directory,
                                       bool checkpoint_enabled) -> JsonValue{
    return run_slurp_helper_probe(device_name,
                                  password_literal,
                                  artifact_directory,
                                  SlurpHelperProbeConfig {
                                      .scenario = scenario,
                                      .primary_mode_flag = primary_mode_flag,
                                      .allow_container_fallback = allow_container_fallback,
                                      .append_unknown_password_flag = append_unknown_password_flag,
                                      .output_mode = output_mode,
                                      .capture_limit = capture_limit,
                                      .timeout = timeout,
                                      .slurp_output_parent_directory = std::move(slurp_output_parent_directory),
                                      .checkpoint_enabled = checkpoint_enabled,
                                  });
}

auto run_encrypted_root_tree_slurp_helper_probe(std::string const &device_name,
                                                std::string const &password_literal,
                                                std::string const &artifact_directory,
                                                std::optional<std::chrono::seconds> timeout,
                                                std::optional<std::string> slurp_output_parent_directory,
                                                bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe,
                                             "-v",
                                             true,
                                             false,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_v_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout,
                                                  std::optional<std::string> slurp_output_parent_directory,
                                                  bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
                                             "-v",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_t_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout,
                                                  std::optional<std::string> slurp_output_parent_directory,
                                                  bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
                                             "-T",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_upper_t_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    std::optional<std::string> slurp_output_parent_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
                                             "-T",
                                             false,
                                             true,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_lower_t_helper_probe(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout,
                                                        std::optional<std::string> slurp_output_parent_directory,
                                                        bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
                                             "-t",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_t_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    std::optional<std::string> slurp_output_parent_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
                                             "-t",
                                             false,
                                             true,
                                             SlurpHelperOutputMode::Sparsebundle,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_stdout_recon(std::string const &device_name,
                                                std::string const &password_literal,
                                                std::string const &artifact_directory,
                                                std::optional<std::chrono::seconds> timeout,
                                                std::optional<std::string> slurp_output_parent_directory,
                                                bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon,
                                             "-v",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::StdoutRecon,
                                             1024 * 1024,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_g_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout,
                                                  std::optional<std::string> slurp_output_parent_directory,
                                                  bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
                                             "-t",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::SparseDmg,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_upper_g_helper_probe(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout,
                                                        std::optional<std::string> slurp_output_parent_directory,
                                                        bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
                                             "-T",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::SparseDmg,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_g_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    std::optional<std::string> slurp_output_parent_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
                                             "-t",
                                             false,
                                             true,
                                             SlurpHelperOutputMode::SparseDmg,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_upper_g_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout,
    std::optional<std::string> slurp_output_parent_directory,
    bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
                                             "-T",
                                             false,
                                             true,
                                             SlurpHelperOutputMode::SparseDmg,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_stdout_lower_t_recon(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout,
                                                        std::optional<std::string> slurp_output_parent_directory,
                                                        bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
                                             "-t",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::StdoutRecon,
                                             1024 * 1024,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_stdout_upper_t_recon(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout,
                                                        std::optional<std::string> slurp_output_parent_directory,
                                                        bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
                                             "-T",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::StdoutRecon,
                                             1024 * 1024,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}

auto run_encrypted_root_tree_slurp_raw_output_recon(std::string const &device_name,
                                                    std::string const &password_literal,
                                                    std::string const &artifact_directory,
                                                    std::optional<std::chrono::seconds> timeout,
                                                    std::optional<std::string> slurp_output_parent_directory,
                                                    bool checkpoint_enabled) -> JsonValue{
    return run_configured_slurp_helper_probe(device_name,
                                             password_literal,
                                             artifact_directory,
                                             ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
                                             "-t",
                                             false,
                                             false,
                                             SlurpHelperOutputMode::RawOutputRecon,
                                             kExternalCaptureLimit,
                                             timeout,
                                             std::move(slurp_output_parent_directory),
                                             checkpoint_enabled);
}


}  // namespace apfs_poc::probe_internal
