#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_unlock_record_list_subprocess(FrameworkSession const &session,
                                       std::string const &first_kind,
                                       std::string const &first_value,
                                       UnlockListOutputKind output_kind,
                                       std::vector<UnlockRecordCandidate> &candidates,
                                       std::set<std::string> &seen_descriptions) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["target_api"] = "APFSVolumeListCFUUIDsOfUnlockRecords";
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["output_kind"] = unlock_list_output_kind_name(output_kind);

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
        std::vector<UnlockRecordCandidate> child_candidates;
        std::set<std::string> child_seen;
        JsonValue child_result =
            run_unlock_record_list_case(session, first_kind, first_value, output_kind, child_candidates, child_seen);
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
                if (parsed.as_object().find("candidate_uuid_strings") != parsed.as_object().end()) {
                    for (JsonValue const &value : parsed.as_object().at("candidate_uuid_strings").as_array()) {
                        std::string const uuid_string = value.string_or();
                        if (uuid_string.empty() || !seen_descriptions.insert(uuid_string).second) {
                            continue;
                        }
                        uuid_t parsed_uuid {};
                        if (uuid_parse(uuid_string.c_str(), parsed_uuid) != 0) {
                            continue;
                        }
                        UnlockRecordCandidate candidate;
                        candidate.kind = UnlockRecordKind::ListedUnlockRecordUuidBytes;
                        candidate.bytes.assign(parsed_uuid, parsed_uuid + 16);
                        candidate.description = uuid_string;
                        candidate.source =
                            std::string("APFSVolumeListCFUUIDsOfUnlockRecords:") + unlock_list_output_kind_name(output_kind);
                        candidates.push_back(candidate);
                    }
                }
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

auto discover_unlock_record_candidates(FrameworkSession const &session,
                                       std::string const &device_name,
                                       std::vector<UnlockRecordCandidate> &candidates) -> JsonValue{
    JsonValue discovery = JsonValue::object();
    auto &root = discovery.as_object();
    root["target_api"] = "APFSVolumeListCFUUIDsOfUnlockRecords";
    root["device"] = device_name;
    root["safety_boundary"] = "isolated read-only listing probe used only to discover candidate UUID-shaped unlock records";
    root["cases"] = JsonValue::array();

    JsonValue first_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;

    std::set<std::string> seen_descriptions;
    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            for (UnlockListOutputKind output_kind : unlock_list_output_kinds()) {
                JsonValue skipped = JsonValue::object();
                skipped.as_object()["status"] = "skipped";
                skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                skipped.as_object()["output_kind"] = unlock_list_output_kind_name(output_kind);
                skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                root["cases"].as_array().push_back(std::move(skipped));
            }
            continue;
        }

        for (UnlockListOutputKind output_kind : unlock_list_output_kinds()) {
            root["cases"].as_array().push_back(run_unlock_record_list_subprocess(
                session,
                variant_object.at("kind").string_or(),
                variant_object.at("value").string_or(),
                output_kind,
                candidates,
                seen_descriptions));
        }
    }

    JsonValue candidate_summaries = JsonValue::array();
    for (UnlockRecordCandidate const &candidate : candidates) {
        JsonValue item = JsonValue::object();
        item.as_object()["kind"] = unlock_record_kind_name(candidate.kind);
        item.as_object()["description"] = candidate.description;
        item.as_object()["source"] = candidate.source;
        item.as_object()["bytes_preview"] = raw_bytes_preview(candidate.bytes.data(), candidate.bytes.size());
        candidate_summaries.as_array().push_back(std::move(item));
    }
    root["candidates"] = std::move(candidate_summaries);
    root["candidate_count"] = static_cast<long long>(candidates.size());
    root["status"] = candidates.empty() ? "error" : "ok";
    root["summary"] = candidates.empty()
        ? "read-only CFUUID listing probe did not yield any candidate unlock-record UUIDs"
        : "read-only CFUUID listing probe yielded candidate unlock-record UUIDs";
    return discovery;
}

auto unlock_state_output_kinds() -> std::vector<UnlockStateOutputKind>{
    return {
        UnlockStateOutputKind::ByteSlot,
        UnlockStateOutputKind::U32Slot,
        UnlockStateOutputKind::U64Slot,
        UnlockStateOutputKind::RawOutSlot,
        UnlockStateOutputKind::CfTypeOutSlot,
        UnlockStateOutputKind::CfDictionaryOutSlot,
    };
}

auto unlock_record_arg_kinds() -> std::vector<UnlockRecordArgKind>{
    return {
        UnlockRecordArgKind::ListedUuidBytes,
        UnlockRecordArgKind::ListedUuidString,
        UnlockRecordArgKind::ListedCfUuid,
        UnlockRecordArgKind::ZeroUuidBytes,
    };
}

auto unlock_record_output_kinds() -> std::vector<UnlockRecordOutputKind>{
    return {
        UnlockRecordOutputKind::ByteSlot,
        UnlockRecordOutputKind::U32Slot,
        UnlockRecordOutputKind::U64Slot,
        UnlockRecordOutputKind::RawOutSlot,
        UnlockRecordOutputKind::CfTypeOutSlot,
        UnlockRecordOutputKind::CfDataOutSlot,
        UnlockRecordOutputKind::CfDictionaryOutSlot,
        UnlockRecordOutputKind::MutableData,
        UnlockRecordOutputKind::MutableDataOutSlot,
    };
}

auto make_unlock_record_argument(UnlockRecordArgKind arg_kind,
                                 UnlockRecordCandidate const &candidate,
                                 UnlockRecordArgumentStorage &storage,
                                 std::string &description) -> void const *{
    switch (arg_kind) {
        case UnlockRecordArgKind::ListedUuidBytes:
            storage.byte_storage = candidate.bytes;
            description = candidate.description;
            return storage.byte_storage.data();
        case UnlockRecordArgKind::ListedUuidString:
            storage.string_storage.assign(candidate.description.begin(), candidate.description.end());
            storage.string_storage.push_back('\0');
            storage.cf_string = CFStringCreateWithCString(
                kCFAllocatorDefault,
                candidate.description.c_str(),
                kCFStringEncodingUTF8);
            description = candidate.description;
            return storage.string_storage.data();
        case UnlockRecordArgKind::ListedCfUuid:
            if (candidate.description.empty()) {
                description = "candidate description is empty";
                return nullptr;
            }
            if (storage.cf_string == nullptr) {
                storage.cf_string = CFStringCreateWithCString(
                    kCFAllocatorDefault,
                    candidate.description.c_str(),
                    kCFStringEncodingUTF8);
            }
            if (storage.cf_string == nullptr) {
                description = "CFStringCreateWithCString returned null";
                return nullptr;
            }
            storage.cf_uuid = CFUUIDCreateFromString(kCFAllocatorDefault, storage.cf_string);
            description = candidate.description;
            return storage.cf_uuid;
        case UnlockRecordArgKind::ZeroUuidBytes:
            storage.byte_storage.assign(16, 0);
            description = "00000000-0000-0000-0000-000000000000";
            return storage.byte_storage.data();
    }
    description = "unknown";
    return nullptr;
}

auto run_unlock_record_state_case(FrameworkSession const &session,
                                  std::string const &device_name,
                                  std::string const &first_kind,
                                  std::string const &first_value,
                                  UnlockRecordCandidate const &candidate,
                                  UnlockRecordArgKind record_arg_kind,
                                  UnlockStateOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordStateReadonly);
    root["target_api"] = "APFSVolumeUnlockGetUnlockRecordState";
    root["device"] = device_name;
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
    root["output_kind"] = unlock_state_output_kind_name(output_kind);
    root["candidate_description"] = candidate.description;
    root["candidate_source"] = candidate.source;
    root["side_effect_boundary"] = "isolated readonly unlock-record state probe";

    void *symbol = dlsym(session.handle, "APFSVolumeUnlockGetUnlockRecordState");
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

    UnlockRecordArgumentStorage record_storage;
    std::string record_description;
    void const *record_argument = make_unlock_record_argument(record_arg_kind, candidate, record_storage, record_description);
    root["record_argument_pointer"] = pointer_json(record_argument);
    root["record_argument_description"] = record_description;
    if (record_argument == nullptr) {
        root["status"] = "blocked";
        root["error"] = "record argument construction failed";
        return result;
    }

    if (!record_storage.byte_storage.empty()) {
        root["record_argument_bytes_preview"] =
            raw_bytes_preview(record_storage.byte_storage.data(), record_storage.byte_storage.size());
    }
    if (!record_storage.string_storage.empty()) {
        root["record_argument_string"] = std::string(record_storage.string_storage.data());
    }
    if (record_storage.cf_uuid != nullptr) {
        root["record_argument_cf_uuid"] = cf_uuid_to_string(record_storage.cf_uuid);
    }

    std::uint8_t byte_slot = 0xaaU;
    std::uint32_t u32_slot = 0xaaaaaaaaU;
    std::uint64_t u64_slot = 0xaaaaaaaaaaaaaaaaULL;
    void *raw_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFDictionaryRef cf_dictionary_slot = nullptr;
    void *output = nullptr;

    JsonValue output_storage = JsonValue::object();
    auto &storage = output_storage.as_object();
    storage["requested_kind"] = unlock_state_output_kind_name(output_kind);

    switch (output_kind) {
        case UnlockStateOutputKind::ByteSlot:
            output = &byte_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(byte_slot);
            break;
        case UnlockStateOutputKind::U32Slot:
            output = &u32_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(u32_slot);
            break;
        case UnlockStateOutputKind::U64Slot:
            output = &u64_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(u64_slot);
            break;
        case UnlockStateOutputKind::RawOutSlot:
            output = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
        case UnlockStateOutputKind::CfTypeOutSlot:
            output = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case UnlockStateOutputKind::CfDictionaryOutSlot:
            output = &cf_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_dictionary_slot);
            break;
    }

    auto function = reinterpret_cast<APFSVolumeUnlockGetUnlockRecordStateFn>(symbol);
    int const return_code = function(device_storage.data(), record_argument, output);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);

    switch (output_kind) {
        case UnlockStateOutputKind::ByteSlot:
            storage["value_after"] = static_cast<long long>(byte_slot);
            break;
        case UnlockStateOutputKind::U32Slot:
            storage["value_after"] = static_cast<long long>(u32_slot);
            break;
        case UnlockStateOutputKind::U64Slot:
            storage["value_after"] = static_cast<long long>(u64_slot);
            break;
        case UnlockStateOutputKind::RawOutSlot:
            storage["slot_value_after"] = pointer_json(raw_slot);
            storage["observed_cf"] = observe_cf_pointer(static_cast<CFTypeRef>(raw_slot));
            break;
        case UnlockStateOutputKind::CfTypeOutSlot:
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            storage["observed_cf"] = observe_cf_pointer(cf_type_slot);
            if (cf_type_slot != nullptr) {
                storage["observed_value"] = cf_type_to_json(cf_type_slot);
            }
            break;
        case UnlockStateOutputKind::CfDictionaryOutSlot:
            storage["slot_value_after"] = pointer_json(cf_dictionary_slot);
            storage["observed_cf"] = observe_cf_pointer(cf_dictionary_slot);
            if (cf_dictionary_slot != nullptr) {
                storage["observed_value"] = cf_type_to_json(cf_dictionary_slot);
            }
            break;
    }

    root["output_storage"] = std::move(output_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");
    return result;
}

auto run_unlock_record_state_subprocess(FrameworkSession const &session,
                                        std::string const &device_name,
                                        std::string const &first_kind,
                                        std::string const &first_value,
                                        UnlockRecordCandidate const &candidate,
                                        UnlockRecordArgKind record_arg_kind,
                                        UnlockStateOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["target_api"] = "APFSVolumeUnlockGetUnlockRecordState";
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
    root["output_kind"] = unlock_state_output_kind_name(output_kind);
    root["candidate_description"] = candidate.description;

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
        JsonValue child_result = run_unlock_record_state_case(
            session,
            device_name,
            first_kind,
            first_value,
            candidate,
            record_arg_kind,
            output_kind);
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

auto run_unlock_record_state_readonly_case(FrameworkSession const &session,
                                           std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordStateReadonly);
    root["target_api"] = "APFSVolumeUnlockGetUnlockRecordState";
    root["device"] = device_name;
    root["abi_hypothesis"] = unlock_record_state_hypothesis_json(UnlockApiKind::VolumeUnlockGetUnlockRecordState);
    root["safety_boundary"] = "isolated subprocess probes using discovered unlock-record UUID candidates only";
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
                    for (UnlockStateOutputKind output_kind : unlock_state_output_kinds()) {
                        JsonValue skipped = JsonValue::object();
                        skipped.as_object()["status"] = "skipped";
                        skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                        skipped.as_object()["candidate_description"] = candidate.description;
                        skipped.as_object()["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
                        skipped.as_object()["output_kind"] = unlock_state_output_kind_name(output_kind);
                        skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                        root["cases"].as_array().push_back(std::move(skipped));
                    }
                }
            }
            continue;
        }

        for (UnlockRecordCandidate const &candidate : listed_candidates) {
            for (UnlockRecordArgKind record_arg_kind : unlock_record_arg_kinds()) {
                for (UnlockStateOutputKind output_kind : unlock_state_output_kinds()) {
                    root["cases"].as_array().push_back(run_unlock_record_state_subprocess(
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
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
        } else if (status == "error") {
            any_error = true;
        } else if (status == "crashed") {
            any_crash = true;
        }
    }
    root["status"] = any_ok ? "ok" : ((any_error || any_crash) ? "error" : "blocked");
    root["summary"] = any_ok
        ? "at least one unlock-record state probe returned success"
        : "unlock-record state probes returned errors or crashes, but no success";
    return result;
}

auto serialize_unlock_record_output(JsonValue::Object &storage,
                                    CFTypeRef observed,
                                    std::uint8_t const *raw_bytes,
                                    std::size_t raw_length,
                                    std::optional<std::string> const &record_uuid_hint) -> void{
    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr) {
        storage["observed_value"] = cf_type_to_json(observed);
        if (CFGetTypeID(observed) == CFDataGetTypeID()) {
            CFDataRef const data = static_cast<CFDataRef>(observed);
            CFIndex const length = CFDataGetLength(data);
            UInt8 const *bytes = CFDataGetBytePtr(data);
            storage["record_length"] = static_cast<long long>(length);
            storage["record_preview"] = raw_bytes_preview(bytes, static_cast<std::size_t>(length));
            storage["record_hex"] = raw_bytes_hex(bytes, static_cast<std::size_t>(length));
            storage["record_bytes"] = raw_bytes_full(bytes, static_cast<std::size_t>(length));
            storage["record_classification"] =
                classify_unlock_record_blob(bytes, static_cast<std::size_t>(length), record_uuid_hint);
        }
    }
    if (raw_bytes != nullptr && raw_length > 0) {
        storage["raw_buffer_length"] = static_cast<long long>(raw_length);
        storage["raw_buffer_preview"] = raw_bytes_preview(raw_bytes, raw_length);
        storage["raw_buffer_hex"] = raw_bytes_hex(raw_bytes, raw_length);
        storage["raw_buffer_bytes"] = raw_bytes_full(raw_bytes, raw_length);
        if (storage.find("record_classification") == storage.end()) {
            storage["raw_buffer_classification"] = classify_unlock_record_blob(raw_bytes, raw_length, record_uuid_hint);
        }
    }
}

auto run_unlock_record_readonly_case(FrameworkSession const &session,
                                     std::string const &device_name,
                                     std::string const &first_kind,
                                     std::string const &first_value,
                                     UnlockRecordCandidate const &candidate,
                                     UnlockRecordArgKind record_arg_kind,
                                     UnlockRecordOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordReadonly);
    root["target_api"] = "APFSVolumeGetUnlockRecord";
    root["device"] = device_name;
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
    root["output_kind"] = unlock_record_output_kind_name(output_kind);
    root["candidate_description"] = candidate.description;
    root["candidate_source"] = candidate.source;
    root["side_effect_boundary"] = "isolated readonly unlock-record retrieval probe";

    void *symbol = dlsym(session.handle, "APFSVolumeGetUnlockRecord");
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

    UnlockRecordArgumentStorage record_storage;
    std::string record_description;
    void const *record_argument = make_unlock_record_argument(record_arg_kind, candidate, record_storage, record_description);
    root["record_argument_pointer"] = pointer_json(record_argument);
    root["record_argument_description"] = record_description;
    if (record_argument == nullptr) {
        root["status"] = "blocked";
        root["error"] = "record argument construction failed";
        return result;
    }
    if (!record_storage.byte_storage.empty()) {
        root["record_argument_bytes_preview"] =
            raw_bytes_preview(record_storage.byte_storage.data(), record_storage.byte_storage.size());
    }
    if (!record_storage.string_storage.empty()) {
        root["record_argument_string"] = std::string(record_storage.string_storage.data());
    }
    if (record_storage.cf_uuid != nullptr) {
        root["record_argument_cf_uuid"] = cf_uuid_to_string(record_storage.cf_uuid);
    }

    std::uint8_t byte_slot = 0xaaU;
    std::uint32_t u32_slot = 0xaaaaaaaaU;
    std::uint64_t u64_slot = 0xaaaaaaaaaaaaaaaaULL;
    void *raw_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFDataRef cf_data_slot = nullptr;
    CFDictionaryRef cf_dictionary_slot = nullptr;
    CFMutableDataRef mutable_data = nullptr;
    CFMutableDataRef mutable_data_slot = nullptr;
    void *output = nullptr;

    JsonValue output_storage = JsonValue::object();
    auto &storage = output_storage.as_object();
    storage["requested_kind"] = unlock_record_output_kind_name(output_kind);

    if (output_kind == UnlockRecordOutputKind::MutableData ||
        output_kind == UnlockRecordOutputKind::MutableDataOutSlot) {
        mutable_data = CFDataCreateMutable(kCFAllocatorDefault, 0);
        storage["allocated_mutable_data"] = pointer_json(mutable_data);
    }

    switch (output_kind) {
        case UnlockRecordOutputKind::ByteSlot:
            output = &byte_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(byte_slot);
            break;
        case UnlockRecordOutputKind::U32Slot:
            output = &u32_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(u32_slot);
            break;
        case UnlockRecordOutputKind::U64Slot:
            output = &u64_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["value_before"] = static_cast<long long>(u64_slot);
            break;
        case UnlockRecordOutputKind::RawOutSlot:
            output = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
        case UnlockRecordOutputKind::CfTypeOutSlot:
            output = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case UnlockRecordOutputKind::CfDataOutSlot:
            output = &cf_data_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_data_slot);
            break;
        case UnlockRecordOutputKind::CfDictionaryOutSlot:
            output = &cf_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_dictionary_slot);
            break;
        case UnlockRecordOutputKind::MutableData:
            output = mutable_data;
            storage["argument_pointer_before"] = pointer_json(output);
            break;
        case UnlockRecordOutputKind::MutableDataOutSlot:
            mutable_data_slot = mutable_data;
            output = &mutable_data_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(mutable_data_slot);
            break;
    }

    auto function = reinterpret_cast<APFSVolumeGetUnlockRecordFn>(symbol);
    int const return_code = function(device_storage.data(), record_argument, output);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    std::optional<std::string> const record_uuid_hint =
        (record_arg_kind == UnlockRecordArgKind::ListedUuidBytes || record_arg_kind == UnlockRecordArgKind::ListedUuidString ||
         record_arg_kind == UnlockRecordArgKind::ListedCfUuid)
            ? std::optional<std::string>(candidate.description)
            : std::nullopt;

    switch (output_kind) {
        case UnlockRecordOutputKind::ByteSlot:
            storage["value_after"] = static_cast<long long>(byte_slot);
            break;
        case UnlockRecordOutputKind::U32Slot:
            storage["value_after"] = static_cast<long long>(u32_slot);
            break;
        case UnlockRecordOutputKind::U64Slot:
            storage["value_after"] = static_cast<long long>(u64_slot);
            break;
        case UnlockRecordOutputKind::RawOutSlot:
            storage["slot_value_after"] = pointer_json(raw_slot);
            serialize_unlock_record_output(
                storage,
                static_cast<CFTypeRef>(raw_slot),
                static_cast<std::uint8_t const *>(raw_slot),
                256,
                record_uuid_hint);
            break;
        case UnlockRecordOutputKind::CfTypeOutSlot:
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            serialize_unlock_record_output(storage, cf_type_slot, nullptr, 0, record_uuid_hint);
            break;
        case UnlockRecordOutputKind::CfDataOutSlot:
            storage["slot_value_after"] = pointer_json(cf_data_slot);
            serialize_unlock_record_output(storage, cf_data_slot, nullptr, 0, record_uuid_hint);
            break;
        case UnlockRecordOutputKind::CfDictionaryOutSlot:
            storage["slot_value_after"] = pointer_json(cf_dictionary_slot);
            serialize_unlock_record_output(storage, cf_dictionary_slot, nullptr, 0, record_uuid_hint);
            break;
        case UnlockRecordOutputKind::MutableData:
            serialize_unlock_record_output(storage, mutable_data, nullptr, 0, record_uuid_hint);
            break;
        case UnlockRecordOutputKind::MutableDataOutSlot:
            storage["slot_value_after"] = pointer_json(mutable_data_slot);
            serialize_unlock_record_output(storage, mutable_data_slot, nullptr, 0, record_uuid_hint);
            break;
    }

    root["output_storage"] = std::move(output_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_data != nullptr) {
        CFRelease(mutable_data);
    }
    return result;
}


}  // namespace apfs_poc::probe_internal
