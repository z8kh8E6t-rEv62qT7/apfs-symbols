#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_encrypted_root_tree_fsck_oracle(std::string const &device_name,
                                         std::string const &password_literal) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeFsckOracle);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    root["password_literal"] = password_literal;
    root["password_length"] = static_cast<long long>(password_literal.size());
    root["helper_path"] = std::string(kFsckApfsPath);
    root["safety_boundary"] = "Apple-signed fsck_apfs verify-only oracle; no repairs are requested";

    std::string const volume_raw_device = helper_raw_device_path(device_name);
    ApfsRootTreeLocation location = locate_apfs_root_tree_for_live_volume(device_name);
    root["target_volume"] = root_tree_location_to_json(location);

    std::string container_raw_device;
    if (location.status == "ok" && !location.container_device.empty()) {
        container_raw_device = helper_raw_device_path(location.container_device);
    } else {
        container_raw_device = helper_container_raw_device_path(device_name);
    }
    root["raw_device"] = volume_raw_device;
    root["resolved_container_raw_device"] = container_raw_device;

    JsonValue target_results = JsonValue::array();
    std::set<std::string> seen_raw_devices;
    auto append_target = [&](std::string const &kind, std::string const &raw_device) {
        if (raw_device.empty() || seen_raw_devices.count(raw_device) != 0) {
            return;
        }
        seen_raw_devices.insert(raw_device);
        target_results.as_array().push_back(run_fsck_oracle_target(kind, raw_device, password_literal));
    };
    append_target("volume_raw", volume_raw_device);
    append_target("container_raw", container_raw_device);
    root["oracle_targets"] = target_results;

    bool entitlement_path_reached_any = false;
    bool metadata_verified_any = false;
    bool crypto_io_entitlement_blocked_any = false;
    bool keybag_invalid_any = false;
    bool password_failure_any = false;
    for (JsonValue const &target : root["oracle_targets"].as_array()) {
        auto const &target_object = target.as_object();
        auto interpretation_it = target_object.find("oracle_interpretation");
        if (interpretation_it == target_object.end()) {
            continue;
        }
        auto const &interpretation = interpretation_it->second.as_object();
        entitlement_path_reached_any =
            entitlement_path_reached_any || interpretation.at("entitlement_path_reached").bool_or(false);
        metadata_verified_any = metadata_verified_any || interpretation.at("metadata_verified").bool_or(false);
        crypto_io_entitlement_blocked_any =
            crypto_io_entitlement_blocked_any || interpretation.at("crypto_io_entitlement_blocked").bool_or(false);
        keybag_invalid_any = keybag_invalid_any || interpretation.at("mentions_keybag_invalid").bool_or(false);
        password_failure_any = password_failure_any || interpretation.at("mentions_password_failure").bool_or(false);
    }

    JsonValue summary = JsonValue::object();
    auto &summary_object = summary.as_object();
    summary_object["entitlement_path_reached"] = entitlement_path_reached_any;
    summary_object["metadata_verified"] = metadata_verified_any;
    summary_object["crypto_io_entitlement_blocked"] =
        crypto_io_entitlement_blocked_any && !entitlement_path_reached_any;
    summary_object["keybag_invalid"] = keybag_invalid_any;
    summary_object["password_or_key_failure"] = password_failure_any && !entitlement_path_reached_any;
    if (metadata_verified_any) {
        summary_object["classification"] = "metadata_verified";
    } else if (entitlement_path_reached_any && keybag_invalid_any) {
        summary_object["classification"] = "entitlement_path_reached_keybag_invalid";
    } else if (entitlement_path_reached_any) {
        summary_object["classification"] = "entitlement_path_reached_without_full_metadata_verification";
    } else if (summary_object["crypto_io_entitlement_blocked"].bool_or(false)) {
        summary_object["classification"] = "crypto_io_entitlement_blocked";
    } else if (summary_object["password_or_key_failure"].bool_or(false)) {
        summary_object["classification"] = "password_or_key_failure_before_entitlement_path";
    } else {
        summary_object["classification"] = "no_positive_oracle_signal";
    }
    root["oracle_interpretation"] = summary;

    if (metadata_verified_any || entitlement_path_reached_any) {
        root["status"] = "ok";
    } else {
        root["status"] = "blocked";
        if (summary_object["crypto_io_entitlement_blocked"].bool_or(false)) {
            root["error"] = "fsck_apfs was blocked before reaching encrypted key-structure checks";
        } else if (summary_object["password_or_key_failure"].bool_or(false)) {
            root["error"] = "fsck_apfs reported password or key failure before encrypted metadata verification";
        } else {
            root["error"] = "fsck_apfs did not provide a positive encrypted-volume oracle signal";
        }
    }
    return result;
}

auto run_encrypted_root_tree_live_bridge(FrameworkSession const &session,
                                         UnlockApiKind api_kind,
                                         std::string const &device_name,
                                         std::string const &password_literal) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeLiveBridge);
    root["target_api"] = unlock_api_name(api_kind);
    root["device"] = device_name;
    root["password_literal"] = password_literal;
    root["password_length"] = static_cast<long long>(password_literal.size());
    root["abi_hypothesis"] = encrypted_root_tree_bridge_hypothesis_json(api_kind);
    root["safety_boundary"] =
        "isolated subprocess may call live unlock APIs and slurpAPFSMeta-derived crypto I/O selectors for one root metadata block";

    ApfsRootTreeLocation location = locate_apfs_root_tree_for_live_volume(device_name);
    root["target_volume"] = root_tree_location_to_json(location);
    if (location.status != "ok") {
        root["status"] = location.status == "error" ? "error" : "blocked";
        root["error"] = location.error;
        return result;
    }

    JsonValue vek_before = run_vek_state_case(session, VekStateApiKind::VolumeGetVEKState, "bsd_name", device_name);
    root["vek_state_before"] = vek_before;

    std::vector<UnlockRecordCandidate> listed_candidates;
    JsonValue discovery = discover_unlock_record_candidates(session, device_name, listed_candidates);
    root["unlock_record_candidate_discovery"] = discovery;
    root["unlock_record_summary"] = locate_first_listed_unlock_candidate(discovery, listed_candidates);
    if (listed_candidates.empty()) {
        root["status"] = "blocked";
        root["error"] = "no unlock-record UUID candidates were discovered";
        return result;
    }

    UnlockRecordCandidate const &candidate = listed_candidates.front();
    JsonValue retrieval = retrieve_unlock_record_blob_for_candidate(
        session,
        device_name,
        "bsd_name",
        device_name,
        candidate);
    root["unlock_record_blob"] = retrieval;

    JsonValue live_unlock = JsonValue::object();
    live_unlock.as_object()["primary"] = run_unlock_probe_subprocess(
        session,
        ApfsApiScenario::EncryptedRootTreeLiveBridge,
        api_kind,
        device_name,
        "bsd_name",
        device_name,
        candidate.kind,
        candidate,
        std::nullopt,
        password_literal,
        UnlockPassphraseKind::PasswordLiteralCfData,
        UnlockOptionsKind::Null);

    JsonValue vek_after_primary = run_vek_state_case(session, VekStateApiKind::VolumeGetVEKState, "bsd_name", device_name);
    live_unlock.as_object()["vek_state_after_primary"] = vek_after_primary;
    bool const primary_selected = selected_for_decryption(vek_after_primary);

    if (!primary_selected && retrieval.as_object().at("status").string_or() == "ok") {
        RetrievedUnlockRecordBlob blob;
        for (JsonValue const &byte : retrieval.as_object().at("blob_bytes").as_array()) {
            blob.bytes.push_back(static_cast<std::uint8_t>(byte.int_or()));
        }
        blob.classification = retrieval.as_object().at("blob_classification");
        blob.source_output_kind = retrieval.as_object().at("selected_output_kind").string_or();
        live_unlock.as_object()["record_blob_fallback"] = run_unlock_probe_subprocess(
            session,
            ApfsApiScenario::EncryptedRootTreeLiveBridge,
            api_kind,
            device_name,
            "bsd_name",
            device_name,
            UnlockRecordKind::RetrievedUnlockRecordBlob,
            candidate,
            blob,
            password_literal,
            UnlockPassphraseKind::PasswordLiteralCfData,
            UnlockOptionsKind::Null);
    } else {
        JsonValue skipped = JsonValue::object();
        skipped.as_object()["status"] = "skipped";
        skipped.as_object()["reason"] = primary_selected ? "primary_unlock_selected_for_decryption"
                                                         : "unlock record blob retrieval unavailable";
        live_unlock.as_object()["record_blob_fallback"] = std::move(skipped);
    }

    JsonValue vek_after = run_vek_state_case(session, VekStateApiKind::VolumeGetVEKState, "bsd_name", device_name);
    root["vek_state_after"] = vek_after;
    root["live_unlock"] = live_unlock;

    JsonValue crypto_io = slurp_crypto_io_callsite_recovery_json();
    root["crypto_io"] = crypto_io;
    JsonValue crypto_read = run_slurp_like_crypto_root_read(location);
    root["crypto_read"] = crypto_read;
    root["root_tree_bridge"] = make_root_tree_bridge_result_from_crypto_read(location, crypto_io, crypto_read);
    root["status"] = root["root_tree_bridge"].as_object().at("status").string_or("blocked");
    if (root["status"].string_or() == "blocked") {
        root["error"] = root["root_tree_bridge"].as_object().at("error");
    } else {
        root.erase("error");
    }
    return result;
}

auto run_unlock_record_readonly_matrix(FrameworkSession const &session,
                                       std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordReadonly);
    root["target_api"] = "APFSVolumeGetUnlockRecord";
    root["device"] = device_name;
    root["abi_hypothesis"] = unlock_record_hypothesis_json(UnlockApiKind::VolumeGetUnlockRecord);
    root["matrix_shape"] = "wide: (bsd_name | device_path | mounted_path) x (listed_uuid_bytes | listed_uuid_string | listed_cfuuid | zero_uuid_bytes) x output_kind";
    root["safety_boundary"] = "isolated subprocess probes using discovered unlock-record UUID candidates and full artifact capture";
    root["cases"] = JsonValue::array();

    std::vector<UnlockRecordCandidate> listed_candidates;
    root["unlock_record_candidate_discovery"] = discover_unlock_record_candidates(session, device_name, listed_candidates);
    if (listed_candidates.empty()) {
        root["status"] = "blocked";
        root["error"] = "no unlock-record UUID candidates were discovered";
        return result;
    }

    JsonValue first_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            for (UnlockRecordCandidate const &candidate : listed_candidates) {
                for (UnlockRecordArgKind record_arg_kind : unlock_record_arg_kinds()) {
                    for (UnlockRecordOutputKind output_kind : unlock_record_output_kinds()) {
                        JsonValue skipped = JsonValue::object();
                        skipped.as_object()["status"] = "skipped";
                        skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                        skipped.as_object()["candidate_description"] = candidate.description;
                        skipped.as_object()["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
                        skipped.as_object()["output_kind"] = unlock_record_output_kind_name(output_kind);
                        skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                        root["cases"].as_array().push_back(std::move(skipped));
                    }
                }
            }
            continue;
        }

        for (UnlockRecordCandidate const &candidate : listed_candidates) {
            for (UnlockRecordArgKind record_arg_kind : unlock_record_arg_kinds()) {
                for (UnlockRecordOutputKind output_kind : unlock_record_output_kinds()) {
                    root["cases"].as_array().push_back(run_unlock_record_readonly_subprocess(
                        session,
                        device_name,
                        variant_object.at("kind").string_or(),
                        variant_object.at("value").string_or(),
                        candidate,
                        record_arg_kind,
                        output_kind));
                }
            }
        }
    }

    bool any_ok = false;
    bool any_error = false;
    bool any_crash = false;
    JsonValue return_code_summary = JsonValue::array();
    for (JsonValue const &case_result : root["cases"].as_array()) {
        auto const &case_object = case_result.as_object();
        std::string const status = case_object.at("status").string_or();
        if (status == "ok") {
            any_ok = true;
        } else if (status == "error") {
            any_error = true;
        } else if (status == "crashed") {
            any_crash = true;
        }

        JsonValue item = JsonValue::object();
        item.as_object()["status"] = status;
        if (case_object.find("first_arg_kind") != case_object.end()) {
            item.as_object()["first_arg_kind"] = case_object.at("first_arg_kind");
        }
        if (case_object.find("record_arg_kind") != case_object.end()) {
            item.as_object()["record_arg_kind"] = case_object.at("record_arg_kind");
        }
        if (case_object.find("output_kind") != case_object.end()) {
            item.as_object()["output_kind"] = case_object.at("output_kind");
        }
        if (case_object.find("candidate_description") != case_object.end()) {
            item.as_object()["candidate_description"] = case_object.at("candidate_description");
        }
        if (case_object.find("return_code") != case_object.end()) {
            item.as_object()["return_code"] = case_object.at("return_code");
        }
        if (case_object.find("result") != case_object.end()) {
            auto const &result_object = case_object.at("result").as_object();
            if (result_object.find("error_string") != result_object.end()) {
                item.as_object()["error_string"] = result_object.at("error_string");
            }
        }
        if (case_object.find("signal_name") != case_object.end()) {
            item.as_object()["signal_name"] = case_object.at("signal_name");
        }
        return_code_summary.as_array().push_back(std::move(item));
    }

    root["status"] = any_ok ? "ok" : ((any_error || any_crash) ? "error" : "blocked");
    root["summary"] = any_ok
        ? "at least one unlock-record retrieval probe returned success"
        : "unlock-record retrieval probes returned errors or crashes, but no success";
    root["return_code_summary"] = std::move(return_code_summary);
    return result;
}

auto run_unlock_probe_case(FrameworkSession const &session,
                           ApfsApiScenario scenario,
                           UnlockApiKind api_kind,
                           std::string const &device_name,
                           std::string const &first_kind,
                           std::string const &first_value,
                           UnlockRecordKind unlock_record_kind,
                           std::optional<UnlockRecordCandidate> const &listed_candidate,
                           std::optional<RetrievedUnlockRecordBlob> const &retrieved_blob,
                           std::string const &password_literal,
                           UnlockPassphraseKind passphrase_kind,
                           UnlockOptionsKind options_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(scenario);
    root["target_api"] = unlock_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["unlock_record_kind"] = unlock_record_kind_name(unlock_record_kind);
    root["unlock_delivery_mode"] = unlock_record_kind == UnlockRecordKind::RetrievedUnlockRecordBlob
        ? "record_blob"
        : "uuid_identifier";
    root["passphrase_kind"] = unlock_passphrase_kind_name(passphrase_kind);
    root["options_kind"] = unlock_options_kind_name(options_kind);
    root["side_effect_boundary"] = scenario == ApfsApiScenario::VolumeUnlockLiveProbe
        ? "isolated live unlock probe using a supplied password literal and discovered unlock-record UUID candidates"
        : "isolated invalid-input unlock probe using only null, empty, or synthetic UUID-shaped placeholders";
    root["live_call_invoked"] = true;

    void *symbol = dlsym(session.handle, unlock_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    std::vector<char> device_storage(first_value.begin(), first_value.end());
    device_storage.push_back('\0');
    root["device_pointer"] = pointer_json(device_storage.data());

    std::vector<std::uint8_t> unlock_record_storage;
    std::string unlock_record_description;
    void const *unlock_record = nullptr;
    if (unlock_record_kind == UnlockRecordKind::RetrievedUnlockRecordBlob) {
        if (!retrieved_blob.has_value() || retrieved_blob->bytes.empty()) {
            root["status"] = "blocked";
            root["error"] = "retrieved unlock-record blob unavailable";
            return result;
        }
        unlock_record_storage = retrieved_blob->bytes;
        unlock_record_description = listed_candidate.has_value() ? listed_candidate->description : "retrieved unlock-record blob";
        unlock_record = unlock_record_storage.data();
        root["retrieved_blob_classification"] = retrieved_blob->classification;
    } else {
        unlock_record = make_unlock_record_input(
            unlock_record_kind,
            first_kind == "mounted_path" ? device_name : first_value,
            listed_candidate,
            unlock_record_storage,
            unlock_record_description);
    }
    root["unlock_record_pointer"] = pointer_json(unlock_record);
    root["unlock_record_description"] = unlock_record_description;
    if ((unlock_record_kind == UnlockRecordKind::MountedVolumeUuidBytes ||
         unlock_record_kind == UnlockRecordKind::ListedUnlockRecordUuidBytes ||
         unlock_record_kind == UnlockRecordKind::RetrievedUnlockRecordBlob) &&
        unlock_record == nullptr) {
        root["status"] = "blocked";
        root["error"] = unlock_record_description;
        return result;
    }
    if (!unlock_record_storage.empty()) {
        root["unlock_record_bytes_preview"] =
            raw_bytes_preview(unlock_record_storage.data(), unlock_record_storage.size());
        if (unlock_record_storage.size() == 16) {
            uuid_t uuid_value {};
            std::copy(unlock_record_storage.begin(), unlock_record_storage.end(), uuid_value);
            root["unlock_record_uuid_string"] = uuid_to_string(uuid_value);
        } else if (unlock_record_kind == UnlockRecordKind::RetrievedUnlockRecordBlob) {
            root["unlock_record_blob_hex"] = raw_bytes_hex(unlock_record_storage.data(), unlock_record_storage.size());
            root["unlock_record_blob_bytes"] = raw_bytes_full(unlock_record_storage.data(), unlock_record_storage.size());
        } else if (unlock_record_kind == UnlockRecordKind::EmptyCString) {
            root["unlock_record_value"] = "";
        }
    }
    if (listed_candidate.has_value()) {
        root["unlock_record_source"] = listed_candidate->source;
    }

    std::string passphrase_description;
    CFDataRef passphrase = make_passphrase_input(passphrase_kind, password_literal, passphrase_description);
    root["passphrase_pointer"] = pointer_json(passphrase);
    root["passphrase_observation"] = observe_cf_pointer(passphrase);
    root["passphrase_description"] = passphrase_description;
    if (passphrase != nullptr) {
        root["passphrase_length"] = static_cast<long long>(CFDataGetLength(passphrase));
    }
    if (passphrase_kind == UnlockPassphraseKind::PasswordLiteralCfData) {
        root["password_literal"] = password_literal;
    }

    CFMutableDictionaryRef options = nullptr;
    if (options_kind == UnlockOptionsKind::EmptyDictionary) {
        options = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
    }
    root["options_pointer"] = pointer_json(options);
    root["options_observation"] = observe_cf_pointer(options);

    auto function = reinterpret_cast<APFSVolumeUnlockUnlockRecordWithOptionsFn>(symbol);
    int const return_code = function(device_storage.data(), unlock_record, passphrase, options);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (options != nullptr) {
        CFRelease(options);
    }
    if (passphrase != nullptr) {
        CFRelease(passphrase);
    }
    return result;
}

auto run_unlock_probe_subprocess(FrameworkSession const &session,
                                 ApfsApiScenario scenario,
                                 UnlockApiKind api_kind,
                                 std::string const &device_name,
                                 std::string const &first_kind,
                                 std::string const &first_value,
                                 UnlockRecordKind unlock_record_kind,
                                 std::optional<UnlockRecordCandidate> const &listed_candidate,
                                 std::optional<RetrievedUnlockRecordBlob> const &retrieved_blob,
                                 std::string const &password_literal,
                                 UnlockPassphraseKind passphrase_kind,
                                 UnlockOptionsKind options_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(scenario);
    root["target_api"] = unlock_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["unlock_record_kind"] = unlock_record_kind_name(unlock_record_kind);
    root["unlock_delivery_mode"] = unlock_record_kind == UnlockRecordKind::RetrievedUnlockRecordBlob
        ? "record_blob"
        : "uuid_identifier";
    root["passphrase_kind"] = unlock_passphrase_kind_name(passphrase_kind);
    root["options_kind"] = unlock_options_kind_name(options_kind);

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

        JsonValue child_result = run_unlock_probe_case(
            session,
            scenario,
            api_kind,
            device_name,
            first_kind,
            first_value,
            unlock_record_kind,
            listed_candidate,
            retrieved_blob,
            password_literal,
            passphrase_kind,
            options_kind);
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

auto run_unlock_dry_run_case(FrameworkSession const &session,
                             UnlockApiKind api_kind,
                             std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockDryRun);
    root["target_api"] = unlock_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = unlock_hypothesis_json(api_kind);
    root["safety_boundary"] =
        "isolated subprocess probes that call the unlock API only with null, empty, or synthetic UUID-shaped placeholders";
    root["cases"] = JsonValue::array();

    std::vector<UnlockRecordCandidate> listed_candidates;
    root["unlock_record_candidate_discovery"] = discover_unlock_record_candidates(session, device_name, listed_candidates);

    JsonValue first_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            for (UnlockRecordKind unlock_record_kind : unlock_record_kinds()) {
                for (UnlockPassphraseKind passphrase_kind : unlock_passphrase_kinds()) {
                    for (UnlockOptionsKind options_kind : unlock_options_kinds()) {
                        JsonValue skipped = JsonValue::object();
                        skipped.as_object()["status"] = "skipped";
                        skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                        skipped.as_object()["unlock_record_kind"] = unlock_record_kind_name(unlock_record_kind);
                        skipped.as_object()["passphrase_kind"] = unlock_passphrase_kind_name(passphrase_kind);
                        skipped.as_object()["options_kind"] = unlock_options_kind_name(options_kind);
                        skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                        root["cases"].as_array().push_back(std::move(skipped));
                    }
                }
            }
            continue;
        }

        for (UnlockRecordKind unlock_record_kind : unlock_record_kinds()) {
            for (UnlockPassphraseKind passphrase_kind : unlock_passphrase_kinds()) {
                for (UnlockOptionsKind options_kind : unlock_options_kinds()) {
                    root["cases"].as_array().push_back(run_unlock_probe_subprocess(
                        session,
                        ApfsApiScenario::VolumeUnlockDryRun,
                        api_kind,
                        device_name,
                        variant_object.at("kind").string_or(),
                        variant_object.at("value").string_or(),
                        unlock_record_kind,
                        std::nullopt,
                        std::nullopt,
                        "",
                        passphrase_kind,
                        options_kind));
                }
            }
        }
    }

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            continue;
        }

        for (UnlockRecordCandidate const &candidate : listed_candidates) {
            for (UnlockPassphraseKind passphrase_kind : unlock_passphrase_kinds()) {
                for (UnlockOptionsKind options_kind : unlock_options_kinds()) {
                    root["cases"].as_array().push_back(run_unlock_probe_subprocess(
                        session,
                        ApfsApiScenario::VolumeUnlockDryRun,
                        api_kind,
                        device_name,
                        variant_object.at("kind").string_or(),
                        variant_object.at("value").string_or(),
                        candidate.kind,
                        candidate,
                        std::nullopt,
                        "",
                        passphrase_kind,
                        options_kind));
                }
            }
        }
    }

    bool any_ok = false;
    bool any_error = false;
    bool any_crash = false;
    JsonValue per_unlock_record_kind = JsonValue::object();
    bool saw_protection_failure_with_mounted_uuid = false;
    bool saw_invalid_host_with_zero_uuid = false;
    bool saw_null_unlock_record_crash = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        auto const &case_object = case_result.as_object();
        std::string const status = case_object.at("status").string_or();
        std::string const unlock_record_kind = case_object.find("unlock_record_kind") != case_object.end()
            ? case_object.at("unlock_record_kind").string_or("unknown")
            : "unknown";
        auto &kind_summary = per_unlock_record_kind.as_object()[unlock_record_kind];
        if (kind_summary.is_null()) {
            kind_summary = JsonValue::object();
            kind_summary.as_object()["ok"] = 0;
            kind_summary.as_object()["error"] = 0;
            kind_summary.as_object()["crashed"] = 0;
            kind_summary.as_object()["blocked"] = 0;
            kind_summary.as_object()["return_codes"] = JsonValue::array();
        }

        if (status == "ok") {
            any_ok = true;
            kind_summary.as_object()["ok"] = kind_summary.as_object().at("ok").int_or() + 1;
        } else if (status == "error") {
            any_error = true;
            kind_summary.as_object()["error"] = kind_summary.as_object().at("error").int_or() + 1;
        } else if (status == "crashed") {
            any_crash = true;
            kind_summary.as_object()["crashed"] = kind_summary.as_object().at("crashed").int_or() + 1;
        } else if (status == "blocked") {
            kind_summary.as_object()["blocked"] = kind_summary.as_object().at("blocked").int_or() + 1;
        }

        if (case_object.find("return_code") != case_object.end()) {
            JsonValue return_code_summary = JsonValue::object();
            return_code_summary.as_object()["return_code"] = case_object.at("return_code");
            if (case_object.find("result") != case_object.end()) {
                auto const &result_object = case_object.at("result").as_object();
                if (result_object.find("error_string") != result_object.end()) {
                    return_code_summary.as_object()["error_string"] = result_object.at("error_string");
                }
            }
            if (case_object.find("first_arg_kind") != case_object.end()) {
                return_code_summary.as_object()["first_arg_kind"] = case_object.at("first_arg_kind");
            }
            if (case_object.find("passphrase_kind") != case_object.end()) {
                return_code_summary.as_object()["passphrase_kind"] = case_object.at("passphrase_kind");
            }
            if (case_object.find("options_kind") != case_object.end()) {
                return_code_summary.as_object()["options_kind"] = case_object.at("options_kind");
            }
            kind_summary.as_object().at("return_codes").as_array().push_back(std::move(return_code_summary));
        }

        if (unlock_record_kind == "mounted_volume_uuid_bytes" &&
            case_object.find("return_code") != case_object.end() &&
            case_object.at("return_code").int_or() == 2) {
            saw_protection_failure_with_mounted_uuid = true;
        }
        if (unlock_record_kind == "zero_uuid_bytes" &&
            case_object.find("return_code") != case_object.end() &&
            case_object.at("return_code").int_or() == 22) {
            saw_invalid_host_with_zero_uuid = true;
        }
        if (unlock_record_kind == "null" && status == "crashed") {
            saw_null_unlock_record_crash = true;
        }
    }

    root["status"] = any_ok ? "ok" : ((any_error || any_crash) ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one invalid-input unlock probe unexpectedly returned success"
                             : "invalid-input unlock probes produced return codes or crashes, but no success";
    root["unlock_record_analysis"] = JsonValue::object();
    root["unlock_record_analysis"].as_object()["per_kind"] = std::move(per_unlock_record_kind);
    root["unlock_record_analysis"].as_object()["saw_null_unlock_record_crash"] = saw_null_unlock_record_crash;
    root["unlock_record_analysis"].as_object()["saw_invalid_host_with_zero_uuid"] = saw_invalid_host_with_zero_uuid;
    root["unlock_record_analysis"].as_object()["saw_protection_failure_with_mounted_volume_uuid"] =
        saw_protection_failure_with_mounted_uuid;
    root["unlock_record_analysis"].as_object()["interpretation"] =
        saw_protection_failure_with_mounted_uuid
            ? "A UUID-shaped unlock-record buffer derived from the mounted volume crosses a different validation boundary than empty-string or zero-UUID placeholders."
            : "No UUID-shaped candidate produced a distinct validation boundary beyond the simpler placeholder cases.";
    return result;
}


}  // namespace apfs_poc::probe_internal
