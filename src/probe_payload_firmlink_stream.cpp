#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto firmlink_input_value(FirmlinkInputKind kind, std::string const &device_name) -> std::string{
    switch (kind) {
        case FirmlinkInputKind::CStringBsdName:
        case FirmlinkInputKind::CFStringBsdName:
            return device_name;
        case FirmlinkInputKind::CStringDevicePath:
        case FirmlinkInputKind::CFStringDevicePath:
            return "/dev/" + device_name;
    }
    return {};
}

auto make_firmlink_input(FirmlinkInputKind kind, std::string const &device_name, ApiStringInputStorage &storage)
    -> void *{
    bool const as_cf_string = kind == FirmlinkInputKind::CFStringBsdName ||
                              kind == FirmlinkInputKind::CFStringDevicePath;
    return make_api_string_input(firmlink_input_value(kind, device_name), as_cf_string, storage);
}

auto serialize_payload_bytes(JsonValue::Object &root, std::uint8_t const *payload, std::size_t length) -> void{
    root["payload_length"] = static_cast<long long>(length);
    root["payload_hex"] = raw_bytes_hex(payload, length);
    root["payload_bytes"] = raw_bytes_full(payload, length);
}

auto run_payload_get_capture_case(FrameworkSession const &session,
                                  PayloadApiKind api_kind,
                                  std::string const &device_name,
                                  PayloadInputKind input_kind,
                                  PayloadCallKind call_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = payload_input_kind_name(input_kind);
    root["input_value"] = payload_input_value(input_kind, device_name);
    root["call_kind"] = payload_call_kind_name(call_kind);
    root["full_payload_capture"] = true;

    void *symbol = dlsym(session.handle, payload_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    ApiStringInputStorage input_storage;
    void *input = make_payload_input(input_kind, device_name, input_storage);
    root["input_pointer"] = pointer_json(input);
    if (input == nullptr) {
        root["status"] = "blocked";
        root["error"] = "input construction returned null";
        return result;
    }

    int return_code = 0;
    void *payload_pointer = nullptr;
    std::size_t size_length = 4096;
    std::uint64_t u64_length = 4096;
    std::vector<std::uint8_t> buffer(4096, 0);
    CFTypeRef cf_payload = nullptr;

    switch (call_kind) {
        case PayloadCallKind::OutPointerSizeTLength: {
            auto function = reinterpret_cast<APFSVolumePayloadGetOutSizeFn>(symbol);
            return_code = function(input, &payload_pointer, &size_length);
            root["length_after"] = static_cast<long long>(size_length);
            root["payload_pointer"] = pointer_json(payload_pointer);
            if (return_code == 0 && payload_pointer != nullptr && size_length <= 65536) {
                serialize_payload_bytes(root, static_cast<std::uint8_t const *>(payload_pointer), size_length);
            }
            break;
        }
        case PayloadCallKind::OutPointerU64Length: {
            auto function = reinterpret_cast<APFSVolumePayloadGetOutU64Fn>(symbol);
            return_code = function(input, &payload_pointer, &u64_length);
            root["length_after"] = static_cast<long long>(u64_length);
            root["payload_pointer"] = pointer_json(payload_pointer);
            if (return_code == 0 && payload_pointer != nullptr && u64_length <= 65536) {
                serialize_payload_bytes(
                    root,
                    static_cast<std::uint8_t const *>(payload_pointer),
                    static_cast<std::size_t>(u64_length));
            }
            break;
        }
        case PayloadCallKind::BufferSizeTLength: {
            auto function = reinterpret_cast<APFSVolumePayloadGetBufferSizeFn>(symbol);
            return_code = function(input, buffer.data(), &size_length);
            root["length_after"] = static_cast<long long>(size_length);
            root["buffer_preview_after"] = raw_bytes_preview(buffer.data(), buffer.size());
            if (return_code == 0 && size_length <= buffer.size()) {
                serialize_payload_bytes(root, buffer.data(), size_length);
            }
            break;
        }
        case PayloadCallKind::BufferU64Length: {
            auto function = reinterpret_cast<APFSVolumePayloadGetBufferU64Fn>(symbol);
            return_code = function(input, buffer.data(), &u64_length);
            root["length_after"] = static_cast<long long>(u64_length);
            root["buffer_preview_after"] = raw_bytes_preview(buffer.data(), buffer.size());
            if (return_code == 0 && u64_length <= buffer.size()) {
                serialize_payload_bytes(root, buffer.data(), static_cast<std::size_t>(u64_length));
            }
            break;
        }
        case PayloadCallKind::CfTypeOutSlot: {
            auto function = reinterpret_cast<APFSVolumePayloadGetCfOutFn>(symbol);
            return_code = function(input, &cf_payload);
            root["cf_payload_observation"] = observe_cf_pointer(cf_payload);
            if (return_code == 0 && cf_payload != nullptr) {
                root["cf_payload"] = cf_type_to_json(cf_payload);
            }
            break;
        }
    }

    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    root["status"] = (return_code == 0 ? "ok" : "error");
    return result;
}

auto run_payload_get_capture_subprocess(FrameworkSession const &session,
                                        PayloadApiKind api_kind,
                                        std::string const &device_name,
                                        PayloadInputKind input_kind,
                                        PayloadCallKind call_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = payload_input_kind_name(input_kind);
    root["input_value"] = payload_input_value(input_kind, device_name);
    root["call_kind"] = payload_call_kind_name(call_kind);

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
        JsonValue child_result = run_payload_get_capture_case(session, api_kind, device_name, input_kind, call_kind);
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

auto run_payload_get_capture(FrameworkSession const &session,
                             PayloadApiKind api_kind,
                             std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumePayloadGetCapture);
    root["target_api"] = payload_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = payload_get_hypothesis_json(api_kind);
    root["full_payload_capture"] = true;
    root["cases"] = JsonValue::array();

    std::vector<PayloadInputKind> input_kinds = {
        PayloadInputKind::CStringBsdName,
        PayloadInputKind::CStringDevicePath,
        PayloadInputKind::CFStringBsdName,
        PayloadInputKind::CFStringDevicePath,
    };
    std::vector<PayloadCallKind> call_kinds = {
        PayloadCallKind::OutPointerSizeTLength,
        PayloadCallKind::OutPointerU64Length,
        PayloadCallKind::BufferSizeTLength,
        PayloadCallKind::BufferU64Length,
        PayloadCallKind::CfTypeOutSlot,
    };

    for (PayloadInputKind input_kind : input_kinds) {
        for (PayloadCallKind call_kind : call_kinds) {
            root["cases"].as_array().push_back(
                run_payload_get_capture_subprocess(session, api_kind, device_name, input_kind, call_kind));
        }
    }

    bool any_ok = false;
    bool any_returned = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned = true;
        } else if (status == "error") {
            any_returned = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one payload ABI candidate returned success"
                             : "payload ABI candidates did not return success";
    return result;
}

auto firmlink_output_kinds() -> std::vector<FirmlinkOutputKind>{
    return {
        FirmlinkOutputKind::Null,
        FirmlinkOutputKind::MutableDictionary,
        FirmlinkOutputKind::MutableDictionaryOutSlot,
        FirmlinkOutputKind::CfTypeOutSlot,
        FirmlinkOutputKind::CfArrayOutSlot,
        FirmlinkOutputKind::RawOutSlot,
    };
}

auto firmlink_input_kinds() -> std::vector<FirmlinkInputKind>{
    return {
        FirmlinkInputKind::CStringBsdName,
        FirmlinkInputKind::CStringDevicePath,
        FirmlinkInputKind::CFStringBsdName,
        FirmlinkInputKind::CFStringDevicePath,
    };
}

auto observe_firmlink_output(JsonValue::Object &storage,
                             FirmlinkOutputKind output_kind,
                             void *argument,
                             CFMutableDictionaryRef mutable_dictionary,
                             CFMutableDictionaryRef mutable_dictionary_slot,
                             CFTypeRef cf_type_slot,
                             CFArrayRef cf_array_slot,
                             void *raw_slot) -> void{
    CFTypeRef observed = nullptr;
    switch (output_kind) {
        case FirmlinkOutputKind::Null:
            storage["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case FirmlinkOutputKind::MutableDictionary:
            storage["argument_pointer_after"] = pointer_json(mutable_dictionary);
            observed = mutable_dictionary;
            break;
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(mutable_dictionary_slot);
            observed = mutable_dictionary_slot;
            break;
        case FirmlinkOutputKind::CfTypeOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(cf_type_slot);
            observed = cf_type_slot;
            break;
        case FirmlinkOutputKind::CfArrayOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(cf_array_slot);
            observed = cf_array_slot;
            break;
        case FirmlinkOutputKind::RawOutSlot:
            storage["argument_pointer_after"] = pointer_json(argument);
            storage["slot_value_after"] = pointer_json(raw_slot);
            observed = static_cast<CFTypeRef>(raw_slot);
            break;
    }

    storage["observed_cf"] = observe_cf_pointer(observed);
    if (observed != nullptr) {
        CFTypeID const type_id = CFGetTypeID(observed);
        if (type_id == CFDictionaryGetTypeID() || type_id == CFArrayGetTypeID() ||
            type_id == CFStringGetTypeID() || type_id == CFBooleanGetTypeID() ||
            type_id == CFNumberGetTypeID() || type_id == CFDataGetTypeID()) {
            storage["observed_value"] = cf_type_to_json(observed);
        }
    }
}

auto run_firmlink_get_case(FrameworkSession const &session,
                           FirmlinkApiKind api_kind,
                           std::string const &device_name,
                           FirmlinkInputKind input_kind,
                           FirmlinkOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = firmlink_input_kind_name(input_kind);
    root["input_value"] = firmlink_input_value(input_kind, device_name);
    root["output_kind"] = firmlink_output_kind_name(output_kind);
    root["side_effect_boundary"] = "isolated read-only APFSContainerVolumeGroupGetFirmlinks probe";

    void *symbol = dlsym(session.handle, firmlink_api_name(api_kind));
    root["symbol_found"] = (symbol != nullptr);
    if (symbol == nullptr) {
        root["status"] = "blocked";
        root["error"] = "symbol not found";
        return result;
    }
    root["symbol_pointer"] = pointer_json(symbol);

    ApiStringInputStorage input_storage;
    void *input = make_firmlink_input(input_kind, device_name, input_storage);
    root["input_pointer"] = pointer_json(input);
    if (input == nullptr) {
        root["status"] = "blocked";
        root["error"] = "input construction returned null";
        return result;
    }

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef mutable_dictionary_slot = nullptr;
    CFTypeRef cf_type_slot = nullptr;
    CFArrayRef cf_array_slot = nullptr;
    void *raw_slot = nullptr;
    void *output = nullptr;

    JsonValue output_storage = JsonValue::object();
    auto &storage = output_storage.as_object();
    storage["requested_kind"] = firmlink_output_kind_name(output_kind);

    if (output_kind == FirmlinkOutputKind::MutableDictionary ||
        output_kind == FirmlinkOutputKind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        storage["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (output_kind) {
        case FirmlinkOutputKind::Null:
            output = nullptr;
            storage["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case FirmlinkOutputKind::MutableDictionary:
            output = mutable_dictionary;
            storage["argument_pointer_before"] = pointer_json(output);
            break;
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            mutable_dictionary_slot = mutable_dictionary;
            output = &mutable_dictionary_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(mutable_dictionary_slot);
            break;
        case FirmlinkOutputKind::CfTypeOutSlot:
            output = &cf_type_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_type_slot);
            break;
        case FirmlinkOutputKind::CfArrayOutSlot:
            output = &cf_array_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(cf_array_slot);
            break;
        case FirmlinkOutputKind::RawOutSlot:
            output = &raw_slot;
            storage["argument_pointer_before"] = pointer_json(output);
            storage["slot_value_before"] = pointer_json(raw_slot);
            break;
    }

    auto function = reinterpret_cast<APFSFirmlinksGetFn>(symbol);
    int const return_code = function(input, output);
    root["result"] = return_code_json(return_code);
    root["return_code"] = static_cast<long long>(return_code);
    observe_firmlink_output(storage,
                            output_kind,
                            output,
                            mutable_dictionary,
                            mutable_dictionary_slot,
                            cf_type_slot,
                            cf_array_slot,
                            raw_slot);
    root["output_storage"] = std::move(output_storage);
    root["status"] = (return_code == 0 ? "ok" : "error");

    if (mutable_dictionary != nullptr) {
        CFRelease(mutable_dictionary);
    }
    return result;
}

auto run_firmlink_get_subprocess(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name,
                                 FirmlinkInputKind input_kind,
                                 FirmlinkOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["input_kind"] = firmlink_input_kind_name(input_kind);
    root["input_value"] = firmlink_input_value(input_kind, device_name);
    root["output_kind"] = firmlink_output_kind_name(output_kind);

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
        JsonValue child_result = run_firmlink_get_case(session, api_kind, device_name, input_kind, output_kind);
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

auto run_firmlink_stitch_dry_run(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = firmlink_hypothesis_json(api_kind);
    root["side_effect_boundary"] = "symbol resolution only; APFSContainerStitchVolumeGroup is not invoked";
    root["live_call_invoked"] = false;

    auto [function, error] = lookup_symbol<APFSStitchVolumeGroupFn>(session, firmlink_api_name(api_kind));
    root["symbol_found"] = (function != nullptr);
    if (function == nullptr) {
        root["status"] = "blocked";
        root["error"] = error;
        return result;
    }

    root["symbol_pointer"] = pointer_json(reinterpret_cast<void const *>(function));
    root["candidate_input"] = device_name;
    root["status"] = "ok";
    return result;
}

auto run_firmlink_readonly_dry_run(FrameworkSession const &session,
                                   FirmlinkApiKind api_kind,
                                   std::string const &device_name) -> JsonValue{
    if (api_kind == FirmlinkApiKind::StitchVolumeGroup) {
        return run_firmlink_stitch_dry_run(session, api_kind, device_name);
    }

    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["target_api"] = firmlink_api_name(api_kind);
    root["device"] = device_name;
    root["abi_hypothesis"] = firmlink_hypothesis_json(api_kind);
    root["side_effect_boundary"] = "isolated read-only APFSContainerVolumeGroupGetFirmlinks probes";
    root["cases"] = JsonValue::array();

    for (FirmlinkInputKind input_kind : firmlink_input_kinds()) {
        for (FirmlinkOutputKind output_kind : firmlink_output_kinds()) {
            root["cases"].as_array().push_back(
                run_firmlink_get_subprocess(session, api_kind, device_name, input_kind, output_kind));
        }
    }

    bool any_ok = false;
    bool any_returned = false;
    for (JsonValue const &case_result : root["cases"].as_array()) {
        std::string const status = case_result.as_object().at("status").string_or();
        if (status == "ok") {
            any_ok = true;
            any_returned = true;
        } else if (status == "error") {
            any_returned = true;
        }
    }
    root["status"] = any_ok ? "ok" : (any_returned ? "error" : "blocked");
    root["summary"] = any_ok ? "at least one firmlink ABI candidate returned success"
                             : "firmlink ABI candidates did not return success";
    return result;
}

auto record_stream_prepare_step(JsonValue &step,
                                void *stream_handle,
                                std::vector<std::uint8_t> const &slot_a,
                                std::vector<std::uint8_t> const &slot_b,
                                int return_code) -> void{
    auto &object = step.as_object();
    object["stream_handle_after"] = pointer_json(stream_handle);
    object["slot_a_after"] = raw_bytes_preview(slot_a.data(), slot_a.size());
    object["slot_b_after"] = raw_bytes_preview(slot_b.data(), slot_b.size());
    object["result"] = return_code_json(return_code);
}


}  // namespace apfs_poc::probe_internal
