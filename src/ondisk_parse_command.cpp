#include "ondisk_internal.h"

#include "artifact_writer.h"

namespace apfs_poc {
namespace { using namespace ondisk_internal; }

auto run_parse_ondisk(ProbeContext const &context) -> JsonValue {
    auto const started_at = std::chrono::steady_clock::now();
    auto const artifact_name =
        "parse-ondisk-" + ondisk_internal::sanitize_file_component(context.device_name) + ".json";
    auto const artifact_path = artifact_path_for(context.artifact_directory, artifact_name);

    JsonValue payload = JsonValue::object();
    auto &root = payload.as_object();
    root["command"] = context.command_name;
    if (!context.subcommand_name.empty()) {
        root["subcommand"] = context.subcommand_name;
    }
    root["device"] = context.device_name;
    root["timestamp_epoch_s"] = static_cast<long long>(std::time(nullptr));
    root["artifact_directory"] = context.artifact_directory;
    root["artifact_path"] = artifact_path;
    root["parser_mode"] = "ondisk-2A";
    root["status"] = "error";
    root["blocked"] = false;
    root["partial"] = false;
    root["timeout_enabled"] = context.timeout.has_value();
    if (context.timeout.has_value()) {
        root["timeout_seconds"] = static_cast<long long>(context.timeout->count());
    }
    root["checkpoint_enabled"] = context.checkpoint_enabled;
    root["max_traversal_nodes_enabled"] = context.max_traversal_nodes.has_value();
    root["max_traversal_nodes"] = context.max_traversal_nodes.has_value()
                                      ? JsonValue(static_cast<long long>(*context.max_traversal_nodes))
                                      : JsonValue();
    root["max_checkpoint_descriptor_blocks_enabled"] = context.max_checkpoint_descriptor_blocks.has_value();
    root["max_checkpoint_descriptor_blocks"] = context.max_checkpoint_descriptor_blocks.has_value()
                                                   ? JsonValue(static_cast<long long>(*context.max_checkpoint_descriptor_blocks))
                                                   : JsonValue();
    root["max_omap_depth_enabled"] = true;
    root["max_omap_depth"] = static_cast<long long>(context.max_omap_depth);
    root["blocked_reasons"] = JsonValue::array();
    root["diagnostics"] = JsonValue::object();
    root["diagnostics"].as_object()["current_phase"] = "initializing";
    root["diagnostics"].as_object()["stage_log"] = JsonValue::array();
    root["diagnostics"].as_object()["current_omap_lookup"] = JsonValue::object();
    root["diagnostics"].as_object()["last_omap_lookup_result"] = JsonValue::object();
    root["diagnostics"].as_object()["omap_lookup_summary"] = JsonValue::object();
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["event_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["started_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["read_started_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["read_ok_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["select_started_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["selected_entry_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["selected_child_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["leaf_value_decode_started_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["leaf_value_decode_ok_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["resolved_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["error_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["omap_depth_cap_hit_count"] = 0;
    root["diagnostics"].as_object()["omap_lookup_summary"].as_object()["logged_event_count"] = 0;

    auto elapsed_ms = [&started_at]() -> long long {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now() - started_at)
            .count();
    };
    std::optional<std::chrono::steady_clock::time_point> const deadline =
        context.timeout.has_value()
            ? std::optional<std::chrono::steady_clock::time_point>(started_at + *context.timeout)
            : std::nullopt;
    auto timeout_reached_for_parse = [&deadline]() -> bool {
        return deadline_reached(deadline);
    };

    DiagnosticCheckpoint checkpoint = [&](std::string const &phase,
                                          std::string const &status,
                                          std::string const &message,
                                          JsonValue const &details) {
        root["status"] = "running";
        root["diagnostics"].as_object()["current_phase"] = phase;
        JsonValue entry = JsonValue::object();
        auto &entry_object = entry.as_object();
        entry_object["phase"] = phase;
        entry_object["status"] = status;
        entry_object["elapsed_ms"] = elapsed_ms();
        entry_object["message"] = message;
        if (!details.is_null()) {
            entry_object["details"] = details;
        }
        root["diagnostics"].as_object()["stage_log"].as_array().push_back(std::move(entry));
        if (context.checkpoint_enabled) {
            write_json_artifact(context.artifact_directory, artifact_name, payload);
        }
    };

    std::uint64_t last_logged_omap_started_oid = 0;
    std::uint64_t last_logged_omap_read_started_oid = 0;
    std::uint64_t last_logged_omap_read_started_block = 0;
    std::uint64_t last_logged_omap_terminal_oid = 0;
    std::string last_logged_omap_terminal_status;
    auto last_logged_omap_read_started_at = started_at - kOmapProgressReadStartedInterval;
    auto last_omap_artifact_write_at = started_at - kOmapProgressWriteInterval;

    auto record_omap_progress = [&](std::string const &phase,
                                    std::string const &status,
                                    std::string const &message,
                                    OmapLookupProgress const &progress) {
        JsonValue details = omap_lookup_progress_to_json(progress);
        auto &details_object = details.as_object();
        details_object["phase"] = phase;
        details_object["status"] = status;
        details_object["message"] = message;
        details_object["elapsed_ms"] = elapsed_ms();

        auto &diagnostics = root["diagnostics"].as_object();
        diagnostics["current_phase"] = phase;
        diagnostics["current_omap_lookup"] = details;
        auto &summary = diagnostics["omap_lookup_summary"].as_object();
        summary["event_count"] = summary["event_count"].int_or(0) + 1;
        if (status == "started") {
            summary["started_count"] = summary["started_count"].int_or(0) + 1;
        } else if (status == "read_started") {
            summary["read_started_count"] = summary["read_started_count"].int_or(0) + 1;
        } else if (status == "read_ok") {
            summary["read_ok_count"] = summary["read_ok_count"].int_or(0) + 1;
        } else if (status == "select_started") {
            summary["select_started_count"] = summary["select_started_count"].int_or(0) + 1;
        } else if (status == "selected_entry") {
            summary["selected_entry_count"] = summary["selected_entry_count"].int_or(0) + 1;
        } else if (status == "selected_child") {
            summary["selected_child_count"] = summary["selected_child_count"].int_or(0) + 1;
        } else if (status == "leaf_value_decode_started") {
            summary["leaf_value_decode_started_count"] = summary["leaf_value_decode_started_count"].int_or(0) + 1;
        } else if (status == "leaf_value_decode_ok") {
            summary["leaf_value_decode_ok_count"] = summary["leaf_value_decode_ok_count"].int_or(0) + 1;
        } else if (status == "resolved") {
            summary["resolved_count"] = summary["resolved_count"].int_or(0) + 1;
            diagnostics["last_omap_lookup_result"] = details;
        } else if (status == "error") {
            summary["error_count"] = summary["error_count"].int_or(0) + 1;
            if (message.find("OMAP lookup exceeded traversal depth") != std::string::npos) {
                summary["omap_depth_cap_hit_count"] =
                    summary["omap_depth_cap_hit_count"].int_or(0) + 1;
                diagnostics["omap_depth_cap_hit"] = true;
                diagnostics["omap_depth_limit"] = static_cast<long long>(context.max_omap_depth);
            }
            diagnostics["last_omap_lookup_result"] = details;
        }

        bool log_event = false;
        if (status == "started" &&
            (last_logged_omap_started_oid == 0 ||
             progress.target_oid >= last_logged_omap_started_oid + kOmapProgressStartedInterval ||
             progress.target_oid + kOmapProgressStartedInterval <= last_logged_omap_started_oid)) {
            last_logged_omap_started_oid = progress.target_oid;
            log_event = true;
        } else if (status == "read_started") {
            auto const now = std::chrono::steady_clock::now();
            bool const changed_target_or_block =
                progress.target_oid != last_logged_omap_read_started_oid ||
                progress.current_omap_physical_block != last_logged_omap_read_started_block;
            if (changed_target_or_block && now - last_logged_omap_read_started_at >= kOmapProgressReadStartedInterval) {
                last_logged_omap_read_started_oid = progress.target_oid;
                last_logged_omap_read_started_block = progress.current_omap_physical_block;
                last_logged_omap_read_started_at = now;
                log_event = true;
            }
        } else if ((status == "resolved" || status == "error") &&
                   (progress.target_oid != last_logged_omap_terminal_oid ||
                    status != last_logged_omap_terminal_status)) {
            last_logged_omap_terminal_oid = progress.target_oid;
            last_logged_omap_terminal_status = status;
            log_event = status == "error" || summary["resolved_count"].int_or(0) == 1 ||
                        (summary["resolved_count"].int_or(0) % static_cast<long long>(kOmapProgressStartedInterval) == 0);
        }

        if (log_event) {
            summary["logged_event_count"] = summary["logged_event_count"].int_or(0) + 1;
            last_omap_artifact_write_at = std::chrono::steady_clock::now();
            checkpoint(phase, status, message, details);
            return;
        }

        auto const now = std::chrono::steady_clock::now();
        if (context.checkpoint_enabled && now - last_omap_artifact_write_at >= kOmapProgressWriteInterval) {
            last_omap_artifact_write_at = now;
            write_json_artifact(context.artifact_directory, artifact_name, payload);
        }
    };

    auto finish = [&](std::string const &status) -> JsonValue {
        root["status"] = status;
        root["diagnostics"].as_object()["current_phase"] = "completed";
        write_json_artifact(context.artifact_directory, artifact_name, payload);
        return payload;
    };
    auto finish_timeout = [&](std::string const &phase,
                              std::string const &message) -> JsonValue {
        root["status"] = "blocked";
        root["blocked"] = true;
        root["partial"] = true;
        root["timeout_exceeded"] = true;
        root["blocked_reason"] = "timeout_exceeded";
        root["error"] = "timeout_exceeded";
        root["blocked_reasons"].as_array().emplace_back("timeout_exceeded");
        JsonValue timeout_details = make_diagnostic_details({
            {"phase", phase},
            {"elapsed_ms", elapsed_ms()},
            {"timeout_seconds", context.timeout.has_value() ? static_cast<long long>(context.timeout->count()) : 0LL},
        });
        auto &diagnostics = root["diagnostics"].as_object();
        diagnostics["timeout"] = timeout_details;
        diagnostics["current_phase"] = phase;
        JsonValue entry = JsonValue::object();
        auto &entry_object = entry.as_object();
        entry_object["phase"] = phase;
        entry_object["status"] = "blocked";
        entry_object["elapsed_ms"] = elapsed_ms();
        entry_object["message"] = message;
        entry_object["details"] = timeout_details;
        diagnostics["stage_log"].as_array().push_back(std::move(entry));
        return finish("blocked");
    };
    auto check_timeout = [&](std::string const &phase) -> bool {
        if (!timeout_reached_for_parse()) {
            return false;
        }
        root["diagnostics"].as_object()["timeout_pending_phase"] = phase;
        return true;
    };

    checkpoint("initializing", "started", "parse-ondisk initialized", JsonValue::object());
    if (check_timeout("initializing")) {
        return finish_timeout("initializing", "ondisk parse timeout exceeded");
    }
    root["notes"] = JsonValue::object();
    root["notes"].as_object()["scope"] =
        "Reads APFS container metadata from disk or image, discovers the latest checkpoint superblock, parses omap and volume superblocks, and traverses omap/fsroot/extentref/snapmeta tree skeletons.";
    root["notes"].as_object()["unsupported"] = JsonValue::array();
    root["notes"].as_object()["unsupported"].as_array().emplace_back(
        "tree-backed checkpoint descriptor areas are detected but not traversed");
    root["notes"].as_object()["unsupported"].as_array().emplace_back(
        "extentref and snapshot metadata leaf payload decoding is not implemented yet");
    root["notes"].as_object()["unsupported"].as_array().emplace_back(
        "encrypted metadata objects are not decrypted by the prototype");
    root["notes"].as_object()["unsupported"].as_array().emplace_back(
        "live VEK state integration is best-effort and only resolves mounted APFS volumes that can be matched by volume UUID");

    ResolvedPath const resolved = resolve_path(context.device_name);
    root["resolved_path"] = describe_resolved_path(resolved);
    checkpoint("resolve_path",
               resolved.exists ? "ok" : "error",
               resolved.exists ? "input path resolved" : resolved.error,
               make_diagnostic_details({{"resolved_path", describe_resolved_path(resolved)}}));
    if (!resolved.exists) {
        root["error"] = resolved.error;
        return finish("error");
    }
    if (!resolved.readable) {
        root["status"] = "blocked";
        root["blocked"] = true;
        root["error"] = "resolved path is not readable in the current execution context";
        root["blocked_reasons"].as_array().emplace_back("raw device or image path is not readable");
        checkpoint("readability",
                   "blocked",
                   "resolved path is not readable in the current execution context",
                   make_diagnostic_details({{"resolved_path", describe_resolved_path(resolved)}}));
        return finish("blocked");
    }

    checkpoint("open_input", "started", "opening resolved path read-only", JsonValue::object());
    auto [input_handle, open_error] = open_readonly(resolved.path);
    if (!input_handle.valid()) {
        root["error"] = "failed to open resolved path: " + open_error;
        checkpoint("open_input", "error", root["error"].string_or(), JsonValue::object());
        return finish("error");
    }
    checkpoint("open_input", "ok", "resolved path opened read-only", JsonValue::object());

    bool volume_via_container_mode = false;
    std::optional<std::uint64_t> selected_volume_oid;
    ContainerParseContext parse_context;
    checkpoint("initial_probe", "started", "reading initial probe block", JsonValue::object());
    BlockReadResult const initial_probe = block_read(input_handle, 0, kInitialProbeSize);
    if (!initial_probe.ok) {
        JsonValue input_probe = JsonValue::object();
        input_probe.as_object()["status"] = "initial_read_failed";
        input_probe.as_object()["initial_read_error"] = initial_probe.error;
        root["input_probe"] = input_probe;
        checkpoint("initial_probe", "error", initial_probe.error, JsonValue::object());

        std::vector<MountedApfsVolume> const mounted_apfs_volumes = list_mounted_apfs_volumes();
        std::optional<MountedApfsVolume> const mounted_volume =
            mounted_volume_for_input(mounted_apfs_volumes, context.device_name, resolved);
        std::optional<ResolvedPath> const raw_volume_resolved =
            raw_volume_device_for_reverse_resolve(context.device_name, resolved);
        root["input_probe"].as_object()["mounted_volume_uuid_fallback"] =
            mounted_volume_fallback_diagnostics(mounted_apfs_volumes,
                                                mounted_volume,
                                                raw_volume_resolved,
                                                context.device_name,
                                                resolved);
        checkpoint("mounted_volume_uuid_fallback",
                   "checked",
                   "mounted-volume UUID fallback evaluated",
                   root["input_probe"].as_object()["mounted_volume_uuid_fallback"]);

        if (raw_volume_resolved.has_value() && mounted_volume.has_value() &&
            mounted_volume->uuid_resolved) {
            volume_via_container_mode = true;
            root["parser_mode"] = "ondisk-2A-volume-via-container";
            root["input_probe"].as_object()["status"] = "fallback_from_mounted_volume_uuid";
            root["input_probe"].as_object()["source"] = "mounted_apfs_volume_table";
            root["input_probe"].as_object()["mounted_device"] = mounted_volume->device_name;
            root["input_probe"].as_object()["mounted_path"] = mounted_volume->mount_on;
            root["input_probe"].as_object()["mounted_volume_uuid"] = mounted_volume->uuid;

            std::string reverse_error;
            if (!enter_volume_via_container(mounted_volume->uuid,
                                            *raw_volume_resolved,
                                            root,
                                            selected_volume_oid,
                                            parse_context,
                                            reverse_error,
                                            &checkpoint,
                                            deadline,
                                            context.max_traversal_nodes,
                                            context.max_checkpoint_descriptor_blocks,
                                            context.max_omap_depth)) {
                root["error"] = reverse_error;
                checkpoint("volume_container_reverse_resolve", "blocked", reverse_error, JsonValue::object());
                if (reverse_error == "timeout_exceeded") {
                    return finish_timeout("volume_container_reverse_resolve", "ondisk parse timeout exceeded");
                }
                return finish("blocked");
            }
            checkpoint("selected_container",
                       "ok",
                       "volume resolved through container",
                       make_diagnostic_details({{"container_path", parse_context.resolved.path},
                                                {"selected_volume_oid", static_cast<long long>(*selected_volume_oid)}}));
        } else {
            root["error"] = "failed to read initial probe block: " + initial_probe.error;
            checkpoint("mounted_volume_uuid_fallback",
                       "blocked",
                       "mounted-volume UUID fallback could not run",
                       root["input_probe"].as_object()["mounted_volume_uuid_fallback"]);
            return finish("error");
        }
    } else {
        checkpoint("initial_probe",
                   "ok",
                   "initial probe block read",
                   make_diagnostic_details({{"bytes_read", static_cast<long long>(initial_probe.bytes.size())}}));
    }

    JsonValue input_probe = JsonValue::object();
    if (root.find("input_probe") == root.end()) {
        input_probe.as_object()["signature"] =
            initial_probe.bytes.size() >= 36 ? std::string(reinterpret_cast<char const *>(initial_probe.bytes.data() + 32), 4) : "";
        root["input_probe"] = input_probe;
    }

    std::string parse_error;
    std::optional<NxSuperblock> const initial_superblock =
        volume_via_container_mode ? std::nullopt : try_parse_nx_superblock(initial_probe.bytes, parse_error);
    if (!volume_via_container_mode && initial_superblock.has_value()) {
        std::string context_error;
        checkpoint("container_context",
                   "started",
                   "parsing input as APFS container",
                   make_diagnostic_details({{"container_path", resolved.path}}));
        if (!parse_container_context(resolved,
                                     std::optional<ReadHandle>(std::move(input_handle)),
                                     parse_context,
                                     context_error,
                                     deadline,
                                     context.max_traversal_nodes,
                                     context.max_checkpoint_descriptor_blocks,
                                     context.max_omap_depth)) {
            root["error"] = context_error;
            if (parse_context.initial_superblock.header.oid != 0) {
                root["initial_superblock"] = nx_superblock_to_json(parse_context.initial_superblock);
            }
            checkpoint("container_context", "error", context_error, JsonValue::object());
            if (context_error == "timeout_exceeded") {
                return finish_timeout("container_context", "ondisk parse timeout exceeded");
            }
            return finish("error");
        }
        checkpoint("container_context",
                   "ok",
                   "input container context parsed",
                   make_diagnostic_details({{"container_uuid", parse_context.selected_superblock.uuid},
                                            {"volume_oid_count",
                                             static_cast<long long>(parse_context.selected_superblock.volume_oids.size())}}));
    } else if (!volume_via_container_mode) {
        std::string volume_parse_error;
        std::optional<VolumeSuperblock> input_volume_superblock =
            try_parse_volume_superblock(initial_probe.bytes, volume_parse_error);
        if (!input_volume_superblock.has_value()) {
            root["error"] = "failed to parse block 0 as APFS container or volume superblock: container=" + parse_error +
                            "; volume=" + volume_parse_error;
            checkpoint("input_probe_parse", "error", root["error"].string_or(), JsonValue::object());
            return finish("error");
        }

        volume_via_container_mode = true;
        root["parser_mode"] = "ondisk-2A-volume-via-container";
        root["input_volume_superblock"] = volume_superblock_to_json(*input_volume_superblock);
        checkpoint("input_probe_parse",
                   "volume_superblock",
                   "input probe parsed as APFS volume superblock",
                   make_diagnostic_details({{"target_volume_uuid", input_volume_superblock->uuid},
                                            {"volume_name", input_volume_superblock->volume_name}}));

        std::string reverse_error;
        if (!enter_volume_via_container(input_volume_superblock->uuid,
                                        resolved,
                                        root,
                                        selected_volume_oid,
                                        parse_context,
                                        reverse_error,
                                        &checkpoint,
                                        deadline,
                                        context.max_traversal_nodes,
                                        context.max_checkpoint_descriptor_blocks,
                                        context.max_omap_depth)) {
            root["error"] = reverse_error;
            checkpoint("volume_container_reverse_resolve", "blocked", reverse_error, JsonValue::object());
            if (reverse_error == "timeout_exceeded") {
                return finish_timeout("volume_container_reverse_resolve", "ondisk parse timeout exceeded");
            }
            return finish("blocked");
        }
        checkpoint("selected_container",
                   "ok",
                   "volume resolved through container",
                   make_diagnostic_details({{"container_path", parse_context.resolved.path},
                                            {"selected_volume_oid", static_cast<long long>(*selected_volume_oid)}}));
    }

    root["initial_superblock"] = nx_superblock_to_json(parse_context.initial_superblock);
    root["checkpoint_descriptor_scan"] = std::move(parse_context.checkpoint_descriptor_scan);
    root["selected_superblock"] = nx_superblock_to_json(parse_context.selected_superblock);
    if (parse_context.selected_checkpoint_map.has_value()) {
        root["selected_checkpoint_map"] = checkpoint_map_to_json(*parse_context.selected_checkpoint_map);
    }
    root["container_omap"] = omap_to_json(parse_context.container_omap);
    root["container_omap_tree"] = tree_summary_to_json(parse_context.container_omap_tree);
    checkpoint("selected_container",
               "ok",
               "selected container metadata attached",
               make_diagnostic_details({{"container_path", parse_context.resolved.path},
                                        {"container_uuid", parse_context.selected_superblock.uuid}}));

    ReadHandle const &handle = parse_context.handle;
    NxSuperblock const &selected_superblock = parse_context.selected_superblock;

    std::vector<MountedApfsVolume> const mounted_apfs_volumes = list_mounted_apfs_volumes();
    root["mounted_apfs_volumes"] = mounted_apfs_volumes_to_json(mounted_apfs_volumes);

    JsonValue volumes = JsonValue::array();
    for (std::uint64_t volume_oid : selected_superblock.volume_oids) {
        if (check_timeout("volume_superblock")) {
            root["volumes"] = std::move(volumes);
            return finish_timeout("volume_superblock", "ondisk parse timeout exceeded");
        }
        if (volume_via_container_mode && selected_volume_oid.has_value() && volume_oid != *selected_volume_oid) {
            continue;
        }
        checkpoint("volume_superblock",
                   "started",
                   "reading volume superblock",
                   make_diagnostic_details({{"volume_oid", static_cast<long long>(volume_oid)}}));

        JsonValue volume_json = JsonValue::object();
        auto &volume_object = volume_json.as_object();
        volume_object["volume_oid"] = static_cast<long long>(volume_oid);

        OmapLookupResult volume_lookup;
        VolumeSuperblock volume_superblock;
        std::string volume_error;
        bool const volume_loaded =
            read_volume_superblock_from_container(parse_context,
                                                  volume_oid,
                                                  volume_lookup,
                                                  volume_superblock,
                                                  volume_error,
                                                  deadline,
                                                  context.max_omap_depth);
        volume_object["container_omap_lookup"] = lookup_result_to_json(volume_lookup);

        if (!volume_loaded) {
            if (volume_error == "timeout_exceeded") {
                volumes.as_array().push_back(std::move(volume_json));
                root["volumes"] = std::move(volumes);
                return finish_timeout("volume_superblock", "ondisk parse timeout exceeded");
            }
            volume_object["status"] = volume_lookup.found ? "error" : "blocked";
            volume_object["error"] = volume_error;
            volumes.as_array().push_back(std::move(volume_json));
            checkpoint("volume_superblock",
                       volume_lookup.found ? "error" : "blocked",
                       volume_error,
                       make_diagnostic_details({{"volume_oid", static_cast<long long>(volume_oid)}}));
            continue;
        }
        volume_object["status"] = "ok";
        volume_object["superblock"] = volume_superblock_to_json(volume_superblock);
        checkpoint("volume_superblock",
                   "ok",
                   "volume superblock loaded",
                   make_diagnostic_details({{"volume_oid", static_cast<long long>(volume_oid)},
                                            {"volume_uuid", volume_superblock.uuid},
                                            {"volume_name", volume_superblock.volume_name}}));

        JsonValue device_resolution = JsonValue::object();
        auto &device_resolution_object = device_resolution.as_object();
        device_resolution_object["volume_uuid"] = volume_superblock.uuid;
        auto mounted_volume_it =
            std::find_if(mounted_apfs_volumes.begin(),
                         mounted_apfs_volumes.end(),
                         [&](MountedApfsVolume const &mounted_volume) {
                             return mounted_volume.uuid_resolved && mounted_volume.uuid == volume_superblock.uuid;
                         });
        if (mounted_volume_it != mounted_apfs_volumes.end()) {
            device_resolution_object["status"] = "resolved";
            device_resolution_object["device"] = mounted_volume_it->device_name;
            device_resolution_object["mount_from"] = mounted_volume_it->mount_from;
            device_resolution_object["mount_on"] = mounted_volume_it->mount_on;
            volume_object["vek_state_probe"] = summarize_vek_state_probe(observe_volume_vek_state(mounted_volume_it->device_name));
        } else {
            device_resolution_object["status"] = "unresolved";
            device_resolution_object["reason"] = "no mounted APFS volume matched this on-disk volume UUID";
            JsonValue unresolved_probe = JsonValue::object();
            unresolved_probe.as_object()["status"] = "unresolved";
            unresolved_probe.as_object()["reason"] = "VEK state probing requires a resolved mounted volume device";
            volume_object["vek_state_probe"] = std::move(unresolved_probe);
        }
        volume_object["device_resolution"] = std::move(device_resolution);

        checkpoint("volume_omap",
                   "started",
                   "reading volume object map",
                   make_diagnostic_details({{"volume_oid", static_cast<long long>(volume_oid)},
                                            {"omap_paddr", static_cast<long long>(volume_superblock.omap_paddr)}}));
        BlockReadResult const volume_omap_block = read_block(handle, selected_superblock.block_size, volume_superblock.omap_paddr);
        if (!volume_omap_block.ok) {
            volume_object["status"] = "error";
            volume_object["error"] = "failed to read volume object map: " + volume_omap_block.error;
            volumes.as_array().push_back(std::move(volume_json));
            checkpoint("volume_omap", "error", volume_object["error"].string_or(), JsonValue::object());
            continue;
        }

        std::optional<OmapDescriptor> const volume_omap = try_parse_omap_descriptor(volume_omap_block.bytes, parse_error);
        if (!volume_omap.has_value()) {
            volume_object["status"] = "error";
            volume_object["error"] = "failed to parse volume object map: " + parse_error;
            volumes.as_array().push_back(std::move(volume_json));
            checkpoint("volume_omap", "error", volume_object["error"].string_or(), JsonValue::object());
            continue;
        }
        volume_object["volume_omap"] = omap_to_json(*volume_omap);
        checkpoint("volume_omap",
                   "ok",
                   "volume object map parsed",
                   make_diagnostic_details({{"btree_paddr", static_cast<long long>(volume_omap->btree_paddr)}}));

        TreeSummary volume_omap_tree {
            .name = "volume_omap_btree",
            .child_mode = "physical_block",
            .root_identifier = volume_omap->header.oid,
            .traversal_xid = volume_omap->header.xid,
            .expected_subtype = kObjectTypeOmap,
            .error = "",
        };
        checkpoint("volume_omap_tree.traverse",
                   "started",
                   "traversing volume object map tree",
                   make_diagnostic_details({{"root_physical_block", static_cast<long long>(volume_omap->btree_paddr)}}));
        TraversalProgressCallback volume_omap_progress = [&](TraversalProgress const &progress) {
            checkpoint("volume_omap_tree.traverse",
                       "progress",
                       "volume object map tree traversal progress",
                       traversal_progress_to_json(progress));
        };
        volume_omap_tree = traverse_tree(handle,
                                         selected_superblock.block_size,
                                         std::move(volume_omap_tree),
                                         TraversalNode {.physical_block = volume_omap->btree_paddr, .object_flags = 0},
                                         ChildReferenceMode::Physical,
                                         std::nullopt,
                                         &volume_omap_progress,
                                         nullptr,
                                         deadline,
                                         context.max_traversal_nodes,
                                         context.max_omap_depth);
        if (volume_omap_tree.error == "timeout_exceeded") {
            volume_object["volume_omap_tree"] = tree_summary_to_json(volume_omap_tree);
            volumes.as_array().push_back(std::move(volume_json));
            root["volumes"] = std::move(volumes);
            return finish_timeout("volume_omap_tree.traverse", "ondisk parse timeout exceeded");
        }
        volume_object["volume_omap_tree"] = tree_summary_to_json(volume_omap_tree);
        checkpoint("volume_omap_tree.traverse",
                   volume_omap_tree.status,
                   volume_omap_tree.status == "ok" ? "volume object map tree traversed" : volume_omap_tree.error,
                   traversal_progress_to_json(TraversalProgress {
                       .summary = volume_omap_tree,
                       .pending_nodes = 0,
                       .current_physical_block = volume_omap_tree.root_physical_block,
                   }));

        OmapSearchState const volume_omap_state {
            .omap_root_paddr = volume_omap->btree_paddr,
            .lookup_xid = volume_superblock.header.xid,
            .cache = std::make_shared<OmapCache>(),
        };

        bool parse_timed_out = false;
        auto append_tree = [&](char const *name,
                               std::uint64_t tree_reference,
                               std::uint32_t expected_subtype,
                               RootReferenceMode root_mode,
                               ChildReferenceMode child_mode) {
            if (parse_timed_out || check_timeout(name)) {
                parse_timed_out = true;
                return;
            }
            std::string const tree_name = name;
            bool const is_volume_root_tree =
                volume_via_container_mode && std::string_view(name) == "root_tree";
            JsonValue tree_json = JsonValue::object();
            auto &tree_object = tree_json.as_object();
            tree_object["tree_reference"] = static_cast<long long>(tree_reference);
            tree_object["expected_subtype_raw"] = static_cast<long long>(expected_subtype);
            tree_object["expected_subtype_name"] = object_type_name(expected_subtype);
            tree_object["root_mode"] = (root_mode == RootReferenceMode::Physical) ? "physical_block" : "omap_resolved_oid";
            tree_object["child_mode"] = (child_mode == ChildReferenceMode::Physical) ? "physical_block" : "omap_resolved_oid";
            if (tree_reference == 0) {
                tree_object["status"] = "absent";
                volume_object[name] = std::move(tree_json);
                checkpoint(tree_name + ".lookup", "absent", "tree reference is zero", JsonValue::object());
                return;
            }

            TraversalNode root_node;
            JsonValue tree_lookup_json = JsonValue::object();
            if (root_mode == RootReferenceMode::OmapResolvedOid) {
                checkpoint(tree_name + ".lookup",
                           "started",
                           "resolving tree root through volume OMAP",
                           make_diagnostic_details({{"tree_reference", static_cast<long long>(tree_reference)}}));
                OmapLookupProgressCallback lookup_omap_progress =
                    [&](std::string const &status,
                        std::string const &message,
                        OmapLookupProgress const &progress) {
                        record_omap_progress(tree_name + ".lookup.omap_lookup", status, message, progress);
                    };
                OmapLookupProgressCallback const *lookup_omap_progress_ptr =
                    volume_via_container_mode ? &lookup_omap_progress : nullptr;
                OmapLookupResult const tree_lookup =
                    lookup_omap_entry(handle,
                                      selected_superblock.block_size,
                                      volume_omap_state,
                                      tree_reference,
                                      lookup_omap_progress_ptr,
                                      deadline,
                                      context.max_omap_depth);
                tree_lookup_json = lookup_result_to_json(tree_lookup);
                if (tree_lookup.error == "timeout_exceeded") {
                    parse_timed_out = true;
                    tree_object["status"] = "blocked";
                    tree_object["lookup"] = std::move(tree_lookup_json);
                    volume_object[name] = std::move(tree_json);
                    checkpoint(tree_name + ".lookup", "blocked", "timeout_exceeded", JsonValue::object());
                    return;
                }
                if (!tree_lookup.found || tree_lookup.paddr == 0) {
                    tree_object["status"] = "blocked";
                    tree_object["lookup"] = std::move(tree_lookup_json);
                    volume_object[name] = std::move(tree_json);
                    checkpoint(tree_name + ".lookup",
                               "blocked",
                               "tree root lookup did not resolve",
                               make_diagnostic_details({{"tree_reference", static_cast<long long>(tree_reference)}}));
                    return;
                }
                root_node.physical_block = tree_lookup.paddr;
                root_node.object_flags = tree_lookup.object_flags;
                checkpoint(tree_name + ".lookup",
                           "ok",
                           "tree root resolved through volume OMAP",
                           make_diagnostic_details({{"tree_reference", static_cast<long long>(tree_reference)},
                                                    {"root_physical_block", static_cast<long long>(root_node.physical_block)},
                                                    {"object_flags", static_cast<long long>(root_node.object_flags)}}));
            } else {
                tree_lookup_json.as_object()["found"] = true;
                tree_lookup_json.as_object()["paddr"] = static_cast<long long>(tree_reference);
                root_node.physical_block = tree_reference;
                checkpoint(tree_name + ".lookup",
                           "ok",
                           "tree root uses physical block reference",
                           make_diagnostic_details({{"root_physical_block", static_cast<long long>(root_node.physical_block)}}));
            }

            TreeSummary summary {
                .name = name,
                .child_mode = "object_id_via_volume_omap",
                .root_identifier = tree_reference,
                .traversal_xid = volume_superblock.header.xid,
                .expected_subtype = expected_subtype,
                .error = "",
            };
            bool const encrypted =
                root_node.object_flags != 0 && (root_node.object_flags & 0x00000004U) != 0;
            if (is_volume_root_tree && !encrypted) {
                summary.status = "ok";
                summary.root_physical_block = root_node.physical_block;
                tree_json = tree_summary_to_json(summary);
                tree_json.as_object()["summary_skipped"] = true;
                tree_json.as_object()["summary_skip_reason"] = "volume_via_container_flat_paths_single_pass";
                checkpoint(tree_name + ".traverse",
                           "skipped",
                           "tree summary traversal skipped for volume flat path single pass",
                           make_diagnostic_details({{"root_physical_block", static_cast<long long>(root_node.physical_block)},
                                                    {"summary_skip_reason",
                                                     "volume_via_container_flat_paths_single_pass"}}));
            } else {
                checkpoint(tree_name + ".traverse",
                           "started",
                           "traversing tree summary",
                           make_diagnostic_details({{"root_physical_block", static_cast<long long>(root_node.physical_block)}}));
                TraversalProgressCallback tree_progress = [&](TraversalProgress const &progress) {
                    checkpoint(tree_name + ".traverse",
                               "progress",
                               "tree summary traversal progress",
                               traversal_progress_to_json(progress));
                };
                OmapLookupProgressCallback tree_omap_progress =
                    [&](std::string const &status,
                        std::string const &message,
                        OmapLookupProgress const &progress) {
                        checkpoint(tree_name + ".traverse.omap_lookup",
                                   status,
                                   message,
                                   omap_lookup_progress_to_json(progress));
                    };
                summary = traverse_tree(handle,
                                        selected_superblock.block_size,
                                        std::move(summary),
                                        root_node,
                                        child_mode,
                                        volume_omap_state,
                                        &tree_progress,
                                        volume_via_container_mode ? &tree_omap_progress : nullptr,
                                        deadline,
                                        context.max_traversal_nodes,
                                        context.max_omap_depth);
                checkpoint(tree_name + ".traverse",
                           summary.status,
                           summary.status == "ok" ? "tree summary traversal completed" : summary.error,
                           traversal_progress_to_json(TraversalProgress {
                               .summary = summary,
                               .pending_nodes = 0,
                               .current_physical_block = summary.root_physical_block,
                           }));
                tree_json = tree_summary_to_json(summary);
                if (summary.error == "timeout_exceeded") {
                    parse_timed_out = true;
                }
            }
            tree_json.as_object()["tree_reference"] = static_cast<long long>(tree_reference);
            tree_json.as_object()["expected_subtype_raw"] = static_cast<long long>(expected_subtype);
            tree_json.as_object()["expected_subtype_name"] = object_type_name(expected_subtype);
            tree_json.as_object()["root_mode"] = (root_mode == RootReferenceMode::Physical) ? "physical_block" : "omap_resolved_oid";
            tree_json.as_object()["child_mode"] = (child_mode == ChildReferenceMode::Physical) ? "physical_block" : "omap_resolved_oid";
            tree_json.as_object()["lookup"] = std::move(tree_lookup_json);
            if (is_volume_root_tree && summary.status == "ok") {
                if (!encrypted) {
                    bool const hashed_names =
                        (volume_superblock.incompatible_features &
                         (kApfsIncompatCaseInsensitive | kApfsIncompatNormalizationInsensitive)) != 0;
                    checkpoint("root_tree.collect_fsroot_records",
                               "started",
                               "collecting fsroot inode and directory records",
                               make_diagnostic_details({{"hashed_names", hashed_names}}));
                    FsrootCollectProgressCallback collect_progress =
                        [&](TraversalProgress const &progress, FsrootDecodedRecords const &records) {
                            checkpoint("root_tree.collect_fsroot_records",
                                       "progress",
                                       "fsroot record collection progress",
                                       fsroot_collect_progress_to_json(progress, records));
                        };
                    OmapLookupProgressCallback collect_omap_progress =
                        [&](std::string const &status,
                            std::string const &message,
                            OmapLookupProgress const &progress) {
                            record_omap_progress("root_tree.collect_fsroot_records.omap_lookup",
                                                 status,
                                                 message,
                                                 progress);
                        };
                    FsrootDecodedRecords records =
                        collect_fsroot_records(handle,
                                               selected_superblock.block_size,
                                               root_node,
                                               child_mode,
                                               volume_omap_state,
                                               hashed_names,
                                               expected_subtype,
                                               &collect_progress,
                                               &collect_omap_progress,
                                               deadline,
                                               context.max_traversal_nodes,
                                               context.max_omap_depth);
                    checkpoint("root_tree.collect_fsroot_records",
                               records.partial ? "partial" : records.status,
                               records.partial ? records.partial_reason
                                               : (records.status == "ok" ? "fsroot records collected" : records.error),
                               make_diagnostic_details({{"decoded_inode_count",
                                                        static_cast<long long>(records.inodes.size())},
                                                       {"decoded_drec_count",
                                                        static_cast<long long>(records.directory_records.size())},
                                                       {"skipped_record_count",
                                                        static_cast<long long>(records.skipped_record_count)},
                                                       {"partial", records.partial},
                                                       {"partial_reason", records.partial ? JsonValue(records.partial_reason) : JsonValue()},
                                                       {"traversal_node_cap_hit", records.traversal_node_cap_hit},
                                                       {"traversal_node_limit_enabled", records.traversal_node_limit_enabled},
                                                       {"traversal_node_limit",
                                                        records.traversal_node_limit_enabled
                                                            ? JsonValue(static_cast<long long>(records.traversal_node_limit))
                                                            : JsonValue()},
                                                       {"visited_nodes", static_cast<long long>(records.visited_nodes)}}));
                    if (records.error == "timeout_exceeded") {
                        parse_timed_out = true;
                        FlatPathList flat_paths = build_flat_path_list(records, volume_superblock);
                        tree_json.as_object()["flat_paths"] = flat_path_list_to_json(flat_paths);
                        volume_object[name] = std::move(tree_json);
                        return;
                    }
                    checkpoint("root_tree.build_flat_path_list",
                               "started",
                               "building flat path list",
                               make_diagnostic_details({{"decoded_inode_count",
                                                        static_cast<long long>(records.inodes.size())},
                                                       {"decoded_drec_count",
                                                        static_cast<long long>(records.directory_records.size())}}));
                    FlatPathList flat_paths = build_flat_path_list(records, volume_superblock);
                    checkpoint("root_tree.build_flat_path_list",
                               flat_paths.partial ? "partial" : flat_paths.status,
                               flat_paths.partial ? flat_paths.partial_reason
                                                  : (flat_paths.status == "ok" ? "flat path list built" : flat_paths.error),
                               make_diagnostic_details({{"item_count", static_cast<long long>(flat_paths.items.size())},
                                                        {"decoded_inode_count",
                                                         static_cast<long long>(flat_paths.decoded_inode_count)},
                                                        {"decoded_drec_count",
                                                         static_cast<long long>(flat_paths.decoded_drec_count)},
                                                        {"partial", flat_paths.partial},
                                                        {"partial_reason",
                                                         flat_paths.partial ? JsonValue(flat_paths.partial_reason) : JsonValue()},
                                                        {"traversal_node_cap_hit", flat_paths.traversal_node_cap_hit},
                                                        {"traversal_node_limit_enabled", flat_paths.traversal_node_limit_enabled},
                                                        {"traversal_node_limit",
                                                         flat_paths.traversal_node_limit_enabled
                                                             ? JsonValue(static_cast<long long>(flat_paths.traversal_node_limit))
                                                             : JsonValue()},
                                                        {"visited_nodes", static_cast<long long>(flat_paths.visited_nodes)}}));
                    tree_json.as_object()["flat_paths"] = flat_path_list_to_json(flat_paths);
                    root["directory_structure"] =
                        directory_structure_from_flat_path_list_impl(flat_paths,
                                                                     "parse_ondisk_unencrypted_volume",
                                                                     volume_superblock,
                                                                     volume_oid,
                                                                     selected_superblock.block_size,
                                                                     root_node.physical_block);
                }
            }
            volume_object[name] = std::move(tree_json);
        };

        append_tree("root_tree",
                    volume_superblock.root_tree_oid,
                    kObjectTypeFsTree,
                    RootReferenceMode::OmapResolvedOid,
                    ChildReferenceMode::OmapResolvedOid);
        if (parse_timed_out) {
            volumes.as_array().push_back(std::move(volume_json));
            root["volumes"] = std::move(volumes);
            return finish_timeout("root_tree", "ondisk parse timeout exceeded");
        }
        append_tree("extentref_tree",
                    volume_superblock.extentref_tree_oid,
                    kObjectTypeExtentRefTree,
                    RootReferenceMode::Physical,
                    ChildReferenceMode::Physical);
        if (parse_timed_out) {
            volumes.as_array().push_back(std::move(volume_json));
            root["volumes"] = std::move(volumes);
            return finish_timeout("extentref_tree", "ondisk parse timeout exceeded");
        }
        append_tree("snap_meta_tree",
                    volume_superblock.snap_meta_tree_oid,
                    kObjectTypeSnapMetaTree,
                    RootReferenceMode::Physical,
                    ChildReferenceMode::Physical);
        if (parse_timed_out) {
            volumes.as_array().push_back(std::move(volume_json));
            root["volumes"] = std::move(volumes);
            return finish_timeout("snap_meta_tree", "ondisk parse timeout exceeded");
        }

        volume_object["metadata_crypto_assessment"] = build_metadata_crypto_assessment(volume_object);

        volumes.as_array().push_back(std::move(volume_json));
    }
    root["volumes"] = std::move(volumes);

    checkpoint("finalize", "ok", "parse-ondisk completed", JsonValue::object());
    return finish("ok");
}


}  // namespace apfs_poc
