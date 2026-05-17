#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_stream_create_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue{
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

auto run_stream_restore_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue{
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

auto run_apfs_api_case_inner(ProbeContext const &context) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["command"] = "internal";
    root["subcommand"] = "api-case";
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
    if (apfs_api_scenario_requires_password_literal(*scenario) &&
        !context.password_literal_provided) {
        root["status"] = "error";
        root["error"] = std::string(apfs_api_scenario_name(*scenario)) + " requires --password-literal";
        return result;
    }

    std::optional<StreamApiKind> const stream_api_kind = parse_stream_api_kind(context.api_name);
    std::optional<VolumeCreateApiKind> const volume_create_api_kind = parse_volume_create_api_kind(context.api_name);
    std::optional<VolumeInfoApiKind> const volume_info_api_kind = parse_volume_info_api_kind(context.api_name);
    std::optional<PayloadApiKind> const payload_api_kind = parse_payload_api_kind(context.api_name);
    std::optional<VekStateApiKind> const vek_state_api_kind = parse_vek_state_api_kind(context.api_name);
    std::optional<UnlockApiKind> const unlock_api_kind = parse_unlock_api_kind(context.api_name);
    std::optional<FirmlinkApiKind> const firmlink_api_kind = parse_firmlink_api_kind(context.api_name);
    if (!stream_api_kind.has_value() && !volume_create_api_kind.has_value() && !volume_info_api_kind.has_value() &&
        !payload_api_kind.has_value() && !vek_state_api_kind.has_value() && !unlock_api_kind.has_value() &&
        !firmlink_api_kind.has_value()) {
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
    bool const matches_vek_state =
        vek_state_api_kind.has_value() && scenario_matches_vek_state_api(*scenario, *vek_state_api_kind);
    bool const matches_unlock = unlock_api_kind.has_value() && scenario_matches_unlock_api(*scenario, *unlock_api_kind);
    bool const matches_firmlink =
        firmlink_api_kind.has_value() && scenario_matches_firmlink_api(*scenario, *firmlink_api_kind);
    if (!matches_stream && !matches_volume_create && !matches_volume_info && !matches_payload &&
        !matches_vek_state && !matches_unlock && !matches_firmlink) {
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
    } else if (matches_vek_state) {
        runtime_result = run_vek_state_readonly_case(session, *vek_state_api_kind, context.device_name);
    } else if (matches_unlock) {
        if (*scenario == ApfsApiScenario::VolumeUnlockLiveProbe) {
            runtime_result = run_unlock_live_probe(session, *unlock_api_kind, context.device_name, context.password_literal);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeLiveBridge) {
            runtime_result =
                run_encrypted_root_tree_live_bridge(session, *unlock_api_kind, context.device_name, context.password_literal);
        } else if (*scenario == ApfsApiScenario::EncryptedHelperPathSurvey) {
            runtime_result =
                run_encrypted_helper_path_survey(context.device_name,
                                                 context.password_literal,
                                                 context.password_literal_provided);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_helper_probe(context.device_name,
                                                           context.password_literal,
                                                           context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_v_helper_probe(context.device_name,
                                                             context.password_literal,
                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_helper_probe(context.device_name,
                                                             context.password_literal,
                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_helper_probe_allow_unknown(context.device_name,
                                                                           context.password_literal,
                                                                           context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_t_helper_probe_allow_unknown(context.device_name,
                                                                                 context.password_literal,
                                                                                 context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon) {
            runtime_result =
                run_encrypted_root_tree_slurp_stdout_recon(context.device_name,
                                                           context.password_literal,
                                                           context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_g_helper_probe(context.device_name,
                                                             context.password_literal,
                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_g_helper_probe(context.device_name,
                                                                   context.password_literal,
                                                                   context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown) {
            runtime_result =
                run_encrypted_root_tree_slurp_g_helper_probe_allow_unknown(context.device_name,
                                                                           context.password_literal,
                                                                           context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_g_helper_probe_allow_unknown(context.device_name,
                                                                                 context.password_literal,
                                                                                 context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon) {
            runtime_result =
                run_encrypted_root_tree_slurp_stdout_lower_t_recon(context.device_name,
                                                                   context.password_literal,
                                                                   context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon) {
            runtime_result =
                run_encrypted_root_tree_slurp_stdout_upper_t_recon(context.device_name,
                                                                   context.password_literal,
                                                                   context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon) {
            runtime_result =
                run_encrypted_root_tree_slurp_raw_output_recon(context.device_name,
                                                               context.password_literal,
                                                               context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_helper_probe(context.device_name,
                                                                   context.password_literal,
                                                                   context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_fsroot_index_build(context.device_name,
                                                                         context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_harvest(context.device_name,
                                                                          context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_provenance(context.device_name,
                                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_fsroot_current_view(context.device_name,
                                                                          context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_lower_t_fsroot_private_namespace_study(context.device_name,
                                                                                    context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_index_build(context.device_name,
                                                                                 context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_current_view(context.device_name,
                                                                                  context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_private_namespace_study(context.device_name,
                                                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_address_study(context.device_name,
                                                              context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_unknown_fsroot_index_build(context.device_name,
                                                                           context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_unknown_fsroot_current_view(context.device_name,
                                                                            context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_unknown_fsroot_private_namespace_study(context.device_name,
                                                                                       context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_fsroot_index_build(context.device_name,
                                                                   context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_fsroot_leaf_harvest(context.device_name,
                                                                    context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_fsroot_leaf_provenance(context.device_name,
                                                                       context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_fsroot_current_view(context.device_name,
                                                                    context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_t_fsroot_private_namespace_study(context.device_name,
                                                                               context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey) {
            runtime_result =
                run_encrypted_root_tree_slurp_source_path_survey(context.device_name,
                                                                 context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_fsroot_cross_source_study(context.device_name,
                                                                        context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy) {
            runtime_result =
                run_encrypted_root_tree_slurp_acquisition_cross_source_study(context.device_name,
                                                                             context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedVolumeDirectoryStructure) {
            runtime_result =
                run_encrypted_volume_directory_structure(context.device_name,
                                                        context.password_literal,
                                                        context.password_literal_provided,
                                                        context.artifact_directory);
        } else if (*scenario == ApfsApiScenario::EncryptedRootTreeFsckOracle) {
            runtime_result = run_encrypted_root_tree_fsck_oracle(context.device_name, context.password_literal);
        } else if (*scenario == ApfsApiScenario::VolumeUnlockRecordReadonly) {
            runtime_result = run_unlock_record_readonly_matrix(session, context.device_name);
        } else if (*scenario == ApfsApiScenario::VolumeUnlockRecordStateReadonly) {
            runtime_result = run_unlock_record_state_readonly_case(session, context.device_name);
        } else {
            runtime_result = run_unlock_dry_run_case(session, *unlock_api_kind, context.device_name);
        }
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

auto run_apfs_api_subprocess(ProbeContext const &context) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["api"] = context.api_name;
    root["scenario"] = context.scenario_name;
    root["device"] = context.device_name;
    if (context.password_literal_provided) {
        root["password_literal"] = context.password_literal;
        root["password_literal_provided"] = true;
    }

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
        std::vector<char> password_flag_buffer {'-','-','p','a','s','s','w','o','r','d','-','l','i','t','e','r','a','l','\0'};
        std::vector<char> password_buffer(context.password_literal.begin(), context.password_literal.end());
        password_buffer.push_back('\0');

        char arg0[] = "internal";
        char arg1[] = "api-case";
        char arg_name_flag[] = "--symbol";
        char arg_device_flag[] = "--device";
        char arg_scenario_flag[] = "--scenario";
        std::vector<char *> argv_storage = {
            executable_buffer.data(),
            arg0,
            arg1,
            arg_name_flag,
            api_buffer.data(),
            arg_device_flag,
            device_buffer.data(),
            arg_scenario_flag,
            scenario_buffer.data(),
        };
        if (context.password_literal_provided) {
            argv_storage.push_back(password_flag_buffer.data());
            argv_storage.push_back(password_buffer.data());
        }
        argv_storage.push_back(nullptr);
        char *envp[] = {nullptr};
        execve(executable_buffer.data(), argv_storage.data(), envp);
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
            if (WIFEXITED(wait_status)) {
                root["status"] = root["parsed_child_result"].as_object().at("status").string_or("error");
            }
        } catch (std::exception const &exception) {
            root["child_parse_error"] = exception.what();
        }
    }

    return result;
}

auto call_apfs_two_arg_function(AbiApiKind api_kind, char const *first_argument, void *second_argument) -> int{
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


}  // namespace apfs_poc::probe_internal
