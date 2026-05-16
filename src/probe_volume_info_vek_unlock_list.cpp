#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_volume_info_cfstring_case(FrameworkSession const &session,
                                   VolumeInfoApiKind api_kind,
                                   std::string const &first_kind,
                                   std::string const &first_value,
                                   VolumeInfoSecondArgKind second_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);
    root["side_effect_boundary"] = "read-only APFSVolumeInfoForUnmountedDisk probe";

    auto [function, error] = lookup_symbol<APFSVolumeInfoObjectFn>(session, volume_info_api_name(api_kind));
    root["symbol_found"] = (function != nullptr);
    if (function == nullptr) {
        root["status"] = "blocked";
        root["error"] = error;
        return result;
    }
    root["symbol_pointer"] = pointer_json(reinterpret_cast<void const *>(function));

    CFStringRef first_argument =
        CFStringCreateWithCString(kCFAllocatorDefault, first_value.c_str(), kCFStringEncodingUTF8);
    root["first_argument_observation"] = observe_cf_pointer(first_argument);
    if (first_argument == nullptr) {
        root["status"] = "blocked";
        root["error"] = "CFStringCreateWithCString returned null";
        return result;
    }

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef mutable_dictionary_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFDictionaryRef cf_dictionary_slot = nullptr;
    void *raw_slot = nullptr;
    void *second_argument = nullptr;

    JsonValue second_storage = JsonValue::object();
    auto &storage = second_storage.as_object();
    storage["requested_kind"] = volume_info_second_arg_kind_name(second_kind);

    if (second_kind == VolumeInfoSecondArgKind::MutableDictionary ||
        second_kind == VolumeInfoSecondArgKind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        storage["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (second_kind) {
        case VolumeInfoSecondArgKind::Null:
            second_argument = nullptr;
            storage["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case VolumeInfoSecondArgKind::MutableDictionary:
            second_argument = mutable_dictionary;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            break;
        case VolumeInfoSecondArgKind::MutableDictionaryOutSlot:
            mutable_dictionary_slot = mutable_dictionary;
            second_argument = &mutable_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(mutable_dictionary_slot);
            break;
        case VolumeInfoSecondArgKind::CfTypeOutSlot:
            second_argument = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case VolumeInfoSecondArgKind::CfDictionaryOutSlot:
            second_argument = &cf_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(cf_dictionary_slot);
            break;
        case VolumeInfoSecondArgKind::RawOutSlot:
            second_argument = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(second_argument);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
    }

    int const return_code = function(const_cast<void *>(static_cast<void const *>(first_argument)), second_argument);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);

    CFTypeRef observed = nullptr;
    switch (second_kind) {
        case VolumeInfoSecondArgKind::Null:
            storage["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case VolumeInfoSecondArgKind::MutableDictionary:
            storage["argument_pointer_after"] = pointer_json(mutable_dictionary);
            observed = mutable_dictionary;
            break;
        case VolumeInfoSecondArgKind::MutableDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(mutable_dictionary_slot);
            observed = mutable_dictionary_slot;
            break;
        case VolumeInfoSecondArgKind::CfTypeOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            observed = cf_type_slot;
            break;
        case VolumeInfoSecondArgKind::CfDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(cf_dictionary_slot);
            observed = cf_dictionary_slot;
            break;
        case VolumeInfoSecondArgKind::RawOutSlot:
            storage["argument_pointer_after"] = pointer_json(second_argument);
            storage["slot_value_after"] = pointer_json(raw_slot);
            observed = static_cast<CFTypeRef>(raw_slot);
            break;
    }

    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr && CFGetTypeID(observed) == CFDictionaryGetTypeID()) {
        storage["observed_dictionary"] = cf_type_to_json(observed);
    }
    root["second_arg_storage"] = std::move(second_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_dictionary != nullptr) {
        CFRelease(mutable_dictionary);
    }
    CFRelease(first_argument);
    return result;
}

auto run_volume_info_cfstring_subprocess(FrameworkSession const &session,
                                         VolumeInfoApiKind api_kind,
                                         std::string const &first_kind,
                                         std::string const &first_value,
                                         VolumeInfoSecondArgKind second_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);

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

        JsonValue child_result =
            run_volume_info_cfstring_case(session, api_kind, first_kind, first_value, second_kind);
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

auto run_volume_info_cfstring_readonly_case(FrameworkSession const &session,
                                            VolumeInfoApiKind api_kind,
                                            std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeInfoCfStringReadonly);
    root["target_api"] = volume_info_api_name(api_kind);
    root["device"] = device_name;
    root["safety_boundary"] = "read-only isolated APFSVolumeInfoForUnmountedDisk probes";
    root["abi_hypothesis"] = volume_info_cfstring_hypothesis_json(api_kind);

    JsonValue first_variants = volume_info_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;
    root["cases"] = JsonValue::array();

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            for (VolumeInfoSecondArgKind second_kind : volume_info_second_argument_kinds()) {
                JsonValue skipped = JsonValue::object();
                skipped.as_object()["status"] = "skipped";
                skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
                skipped.as_object()["second_arg_kind"] = volume_info_second_arg_kind_name(second_kind);
                skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                root["cases"].as_array().push_back(std::move(skipped));
            }
            continue;
        }

        for (VolumeInfoSecondArgKind second_kind : volume_info_second_argument_kinds()) {
            root["cases"].as_array().push_back(run_volume_info_cfstring_subprocess(
                session,
                api_kind,
                variant_object.at("kind").string_or(),
                variant_object.at("value").string_or(),
                second_kind));
        }
    }

    bool any_ok = false;
    bool any_returned_without_crash = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned_without_crash = true;
        } else if (status == "error") {
            any_returned_without_crash = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned_without_crash ? "error" : "blocked");
    root["summary"] = any_ok
        ? "at least one CFString volume info probe returned success"
        : "CFString probes returned without process crash but did not produce success";
    return result;
}

auto make_api_string_input(std::string const &value, bool as_cf_string, ApiStringInputStorage &storage) -> void *{
    if (!as_cf_string) {
        storage.c_string.assign(value.begin(), value.end());
        storage.c_string.push_back('\0');
        return storage.c_string.data();
    }

    storage.cf_string = CFStringCreateWithCString(kCFAllocatorDefault, value.c_str(), kCFStringEncodingUTF8);
    return const_cast<void *>(static_cast<void const *>(storage.cf_string));
}

auto payload_input_value(PayloadInputKind kind, std::string const &device_name) -> std::string{
    std::string value;
    switch (kind) {
        case PayloadInputKind::CStringBsdName:
        case PayloadInputKind::CFStringBsdName:
            return device_name;
        case PayloadInputKind::CStringDevicePath:
        case PayloadInputKind::CFStringDevicePath:
            return "/dev/" + device_name;
    }
    return {};
}

auto make_payload_input(PayloadInputKind kind, std::string const &device_name, ApiStringInputStorage &storage) -> void *{
    bool const as_cf_string = kind == PayloadInputKind::CFStringBsdName ||
                              kind == PayloadInputKind::CFStringDevicePath;
    return make_api_string_input(payload_input_value(kind, device_name), as_cf_string, storage);
}

auto run_vek_state_case(FrameworkSession const &session,
                        VekStateApiKind api_kind,
                        std::string const &first_kind,
                        std::string const &first_value) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeVekStateReadonly);
    root["target_api"] = vek_state_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["side_effect_boundary"] = "isolated read-only APFSVolumeGetVEKState probe";

    void *symbol = dlsym(session.handle, vek_state_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    std::vector<char> input_storage(first_value.begin(), first_value.end());
    input_storage.push_back('\0');
    root["input_pointer"] = pointer_json(input_storage.data());

    std::uint8_t state_a = 0xaaU;
    std::uint8_t state_b = 0xaaU;
    root["state_a_before"] = static_cast<long long>(state_a);
    root["state_b_before"] = static_cast<long long>(state_b);

    auto function = reinterpret_cast<APFSVolumeGetVEKStateFn>(symbol);
    int const return_code = function(input_storage.data(), &state_a, &state_b);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    root["state_a_after"] = static_cast<long long>(state_a);
    root["state_b_after"] = static_cast<long long>(state_b);

    JsonValue interpretation = JsonValue::object();
    auto &interpretation_object = interpretation.as_object();
    interpretation_object["state_a_bit0"] = (state_a & 0x01U) != 0;
    interpretation_object["state_b_bit0"] = (state_b & 0x01U) != 0;
    interpretation_object["slurpAPFSMeta_candidate_selected_for_decryption"] =
        ((state_a & 0x01U) != 0) && ((state_b & 0x01U) == 0);
    interpretation_object["notes"] =
        "This mirrors slurpAPFSMeta's observed post-call predicate: bit0(state_a) && !bit0(state_b).";
    root["interpretation"] = std::move(interpretation);
    root["status"] = (return_code == 0 ? "ok" : "error");
    return result;
}

auto run_vek_state_subprocess(FrameworkSession const &session,
                              VekStateApiKind api_kind,
                              std::string const &first_kind,
                              std::string const &first_value) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeVekStateReadonly);
    root["target_api"] = vek_state_api_name(api_kind);
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;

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

        JsonValue child_result = run_vek_state_case(session, api_kind, first_kind, first_value);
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

auto run_vek_state_readonly_case(FrameworkSession const &session,
                                 VekStateApiKind api_kind,
                                 std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeVekStateReadonly);
    root["target_api"] = vek_state_api_name(api_kind);
    root["device"] = device_name;
    root["safety_boundary"] = "read-only isolated APFSVolumeGetVEKState probes";
    root["abi_hypothesis"] = vek_state_hypothesis_json(api_kind);

    JsonValue first_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_variants;
    root["cases"] = JsonValue::array();

    for (JsonValue const &variant : first_variants.as_array()) {
        auto const &variant_object = variant.as_object();
        if (variant_object.find("unavailable") != variant_object.end() &&
            variant_object.at("unavailable").bool_or(false)) {
            JsonValue skipped = JsonValue::object();
            skipped.as_object()["status"] = "skipped";
            skipped.as_object()["first_arg_kind"] = variant_object.at("kind").string_or();
            skipped.as_object()["reason"] = variant_object.at("reason").string_or();
            root["cases"].as_array().push_back(std::move(skipped));
            continue;
        }

        root["cases"].as_array().push_back(run_vek_state_subprocess(
            session,
            api_kind,
            variant_object.at("kind").string_or(),
            variant_object.at("value").string_or()));
    }

    bool any_ok = false;
    bool any_returned_without_crash = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned_without_crash = true;
        } else if (status == "error") {
            any_returned_without_crash = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned_without_crash ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one APFSVolumeGetVEKState probe returned success"
                             : "APFSVolumeGetVEKState probes returned without process crash but did not produce success";
    return result;
}

auto unlock_record_kinds() -> std::vector<UnlockRecordKind>{
    return {
        UnlockRecordKind::Null,
        UnlockRecordKind::EmptyCString,
        UnlockRecordKind::ZeroUuidBytes,
        UnlockRecordKind::MountedVolumeUuidBytes,
    };
}

auto unlock_passphrase_kinds() -> std::vector<UnlockPassphraseKind>{
    return {
        UnlockPassphraseKind::Null,
        UnlockPassphraseKind::EmptyCfData,
    };
}

auto try_extract_unlock_record_blob_from_case(JsonValue const &case_result,
                                              std::string const &candidate_description) -> std::optional<RetrievedUnlockRecordBlob>{
    auto const &object = case_result.as_object();
    if (object.at("status").string_or() != "ok") {
        return std::nullopt;
    }
    if (object.find("candidate_description") == object.end() ||
        object.at("candidate_description").string_or() != candidate_description) {
        return std::nullopt;
    }
    if (object.find("output_storage") == object.end()) {
        return std::nullopt;
    }
    auto const &storage = object.at("output_storage").as_object();
    if (storage.find("record_bytes") == storage.end()) {
        return std::nullopt;
    }
    RetrievedUnlockRecordBlob blob;
    for (JsonValue const &byte : storage.at("record_bytes").as_array()) {
        blob.bytes.push_back(static_cast<std::uint8_t>(byte.int_or()));
    }
    if (storage.find("record_classification") != storage.end()) {
        blob.classification = storage.at("record_classification");
    }
    blob.source_output_kind = object.find("output_kind") != object.end() ? object.at("output_kind").string_or() : "";
    return blob;
}

auto make_passphrase_input(UnlockPassphraseKind kind,
                           std::string const &password_literal,
                           std::string &description) -> CFDataRef{
    switch (kind) {
        case UnlockPassphraseKind::Null:
            description = "null";
            return nullptr;
        case UnlockPassphraseKind::EmptyCfData:
            description = "empty cfdata";
            return make_empty_cfdata();
        case UnlockPassphraseKind::PasswordLiteralCfData:
            description = "password literal cfdata";
            return CFDataCreate(kCFAllocatorDefault,
                                reinterpret_cast<std::uint8_t const *>(password_literal.data()),
                                static_cast<CFIndex>(password_literal.size()));
    }
    description = "unknown";
    return nullptr;
}

auto unlock_options_kinds() -> std::vector<UnlockOptionsKind>{
    return {
        UnlockOptionsKind::Null,
        UnlockOptionsKind::EmptyDictionary,
    };
}

auto make_unlock_record_input(UnlockRecordKind kind,
                              std::string const &device_name,
                              std::optional<UnlockRecordCandidate> const &listed_candidate,
                              std::vector<std::uint8_t> &byte_storage,
                              std::string &description) -> void const *{
    switch (kind) {
        case UnlockRecordKind::Null:
            description = "null pointer";
            return nullptr;
        case UnlockRecordKind::EmptyCString:
            byte_storage.assign(1, 0);
            description = "empty cstring";
            return byte_storage.data();
        case UnlockRecordKind::ZeroUuidBytes:
            byte_storage.assign(16, 0);
            description = "16 zero bytes";
            return byte_storage.data();
        case UnlockRecordKind::MountedVolumeUuidBytes: {
            std::optional<std::array<std::uint8_t, 16>> const mounted_uuid = mounted_volume_uuid_bytes_for_device(device_name);
            if (!mounted_uuid.has_value()) {
                description = "mounted volume UUID unavailable";
                return nullptr;
            }
            byte_storage.assign(mounted_uuid->begin(), mounted_uuid->end());
            uuid_t uuid_value {};
            std::copy(byte_storage.begin(), byte_storage.end(), uuid_value);
            description = uuid_to_string(uuid_value);
            return byte_storage.data();
        }
        case UnlockRecordKind::ListedUnlockRecordUuidBytes:
            if (!listed_candidate.has_value() || listed_candidate->bytes.empty()) {
                description = "listed unlock record UUID unavailable";
                return nullptr;
            }
            byte_storage = listed_candidate->bytes;
            description = listed_candidate->description;
            return byte_storage.data();
        case UnlockRecordKind::RetrievedUnlockRecordBlob:
            description = "retrieved unlock-record blob must be supplied by caller";
            return nullptr;
    }
    description = "unknown";
    return nullptr;
}

auto make_empty_cfdata() -> CFDataRef{
    std::uint8_t const zero = 0;
    return CFDataCreate(kCFAllocatorDefault, &zero, 0);
}

auto unlock_list_output_kinds() -> std::vector<UnlockListOutputKind>{
    return {
        UnlockListOutputKind::MutableArray,
        UnlockListOutputKind::MutableArrayOutSlot,
        UnlockListOutputKind::CfTypeOutSlot,
        UnlockListOutputKind::CfArrayOutSlot,
        UnlockListOutputKind::RawOutSlot,
    };
}

auto extract_uuid_candidates_from_cf_value(CFTypeRef value,
                                           std::string const &source,
                                           std::vector<UnlockRecordCandidate> &candidates,
                                           std::set<std::string> &seen_descriptions) -> JsonValue{
    JsonValue extracted = JsonValue::array();
    if (value == nullptr) {
        return extracted;
    }

    if (CFGetTypeID(value) == CFUUIDGetTypeID()) {
        std::string const uuid_string = cf_uuid_to_string(static_cast<CFUUIDRef>(value));
        if (!uuid_string.empty() && seen_descriptions.insert(uuid_string).second) {
            UnlockRecordCandidate candidate;
            candidate.kind = UnlockRecordKind::ListedUnlockRecordUuidBytes;
            std::array<std::uint8_t, 16> const bytes = cf_uuid_to_bytes(static_cast<CFUUIDRef>(value));
            candidate.bytes.assign(bytes.begin(), bytes.end());
            candidate.description = uuid_string;
            candidate.source = source;
            candidates.push_back(candidate);
        }
        extracted.as_array().push_back(uuid_string);
        return extracted;
    }

    if (CFGetTypeID(value) == CFStringGetTypeID()) {
        std::string const uuid_string = cf_string_to_std(static_cast<CFStringRef>(value));
        uuid_t parsed_uuid {};
        if (uuid_parse(uuid_string.c_str(), parsed_uuid) == 0 && seen_descriptions.insert(uuid_string).second) {
            UnlockRecordCandidate candidate;
            candidate.kind = UnlockRecordKind::ListedUnlockRecordUuidBytes;
            candidate.bytes.assign(parsed_uuid, parsed_uuid + 16);
            candidate.description = uuid_string;
            candidate.source = source;
            candidates.push_back(candidate);
        }
        extracted.as_array().push_back(uuid_string);
        return extracted;
    }

    if (CFGetTypeID(value) == CFArrayGetTypeID()) {
        CFArrayRef const array = static_cast<CFArrayRef>(value);
        CFIndex const count = CFArrayGetCount(array);
        for (CFIndex index = 0; index < count; ++index) {
            CFTypeRef const item = static_cast<CFTypeRef>(CFArrayGetValueAtIndex(array, index));
            JsonValue nested = extract_uuid_candidates_from_cf_value(item, source, candidates, seen_descriptions);
            for (JsonValue const &nested_value : nested.as_array()) {
                extracted.as_array().push_back(nested_value);
            }
        }
        return extracted;
    }

    return extracted;
}

auto run_unlock_record_list_case(FrameworkSession const &session,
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
    root["side_effect_boundary"] = "isolated read-only unlock-record UUID listing probe";

    void *symbol = dlsym(session.handle, "APFSVolumeListCFUUIDsOfUnlockRecords");
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    std::vector<char> input_storage(first_value.begin(), first_value.end());
    input_storage.push_back('\0');
    root["input_pointer"] = pointer_json(input_storage.data());

    CFMutableArrayRef mutable_array = nullptr;
    CFMutableArrayRef mutable_array_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFArrayRef cf_array_slot = nullptr;
    void *raw_slot = nullptr;
    void *output = nullptr;

    JsonValue output_storage = JsonValue::object();
    auto &storage = output_storage.as_object();
    storage["requested_kind"] = unlock_list_output_kind_name(output_kind);

    if (output_kind == UnlockListOutputKind::MutableArray || output_kind == UnlockListOutputKind::MutableArrayOutSlot) {
        mutable_array = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
        storage["allocated_array"] = pointer_json(mutable_array);
    }

    switch (output_kind) {
        case UnlockListOutputKind::MutableArray:
            output = mutable_array;
            storage["argument_pointer_before"] = pointer_json(output);
            break;
        case UnlockListOutputKind::MutableArrayOutSlot:
            mutable_array_slot = mutable_array;
            output = &mutable_array_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(mutable_array_slot);
            break;
        case UnlockListOutputKind::CfTypeOutSlot:
            output = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case UnlockListOutputKind::CfArrayOutSlot:
            output = &cf_array_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_array_slot);
            break;
        case UnlockListOutputKind::RawOutSlot:
            output = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
    }

    auto function = reinterpret_cast<APFSVolumeListCFUUIDsOfUnlockRecordsFn>(symbol);
    int const return_code = function(input_storage.data(), output);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);

    CFTypeRef observed = nullptr;
    switch (output_kind) {
        case UnlockListOutputKind::MutableArray:
            observed = mutable_array;
            storage["argument_pointer_after"] = pointer_json(mutable_array);
            break;
        case UnlockListOutputKind::MutableArrayOutSlot:
            observed = mutable_array_slot;
            storage["argument_pointer_after"] = pointer_json(output);
            storage["slot_value_after"] = pointer_json(mutable_array_slot);
            break;
        case UnlockListOutputKind::CfTypeOutSlot:
            observed = cf_type_slot;
            storage["argument_pointer_after"] = pointer_json(output);
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            break;
        case UnlockListOutputKind::CfArrayOutSlot:
            observed = cf_array_slot;
            storage["argument_pointer_after"] = pointer_json(output);
            storage["slot_value_after"] = pointer_json(cf_array_slot);
            break;
        case UnlockListOutputKind::RawOutSlot:
            observed = static_cast<CFTypeRef>(raw_slot);
            storage["argument_pointer_after"] = pointer_json(output);
            storage["slot_value_after"] = pointer_json(raw_slot);
            break;
    }

    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr) {
        storage["observed_value"] = cf_type_to_json(observed);
        root["candidate_uuid_strings"] = extract_uuid_candidates_from_cf_value(
            observed,
            std::string("APFSVolumeListCFUUIDsOfUnlockRecords:") + unlock_list_output_kind_name(output_kind),
            candidates,
            seen_descriptions);
    } else {
        root["candidate_uuid_strings"] = JsonValue::array();
    }

    root["output_storage"] = std::move(output_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_array != nullptr) {
        CFRelease(mutable_array);
    }
    return result;
}


}  // namespace apfs_poc::probe_internal
