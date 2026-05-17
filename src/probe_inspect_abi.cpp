#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_abi_matrix_case_inner(ProbeContext const &context) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["command"] = "api";
    root["subcommand"] = "abi-matrix";
    root["device"] = context.device_name;
    root["api"] = context.api_name;
    root["arg1_kind"] = context.first_argument_kind;
    root["arg1_value"] = context.first_argument_value;
    root["arg2_kind"] = context.second_argument_kind;
    root["timestamp_epoch_s"] = now_epoch_seconds();

    std::optional<AbiApiKind> const api_kind = parse_api_kind(context.api_name);
    if (!api_kind.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported api for abi matrix";
        return result;
    }

    std::optional<AbiArg2Kind> const arg2_kind = parse_second_arg_kind(context.second_argument_kind);
    if (!arg2_kind.has_value()) {
        root["status"] = "error";
        root["error"] = "unsupported second argument kind";
        return result;
    }

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        root["error"] = session.error;
        return result;
    }

    bool symbol_found = false;
    std::string symbol_error;
    if (*api_kind == AbiApiKind::ExtendedSpaceInfo) {
        auto [function, error] = lookup_symbol<APFSExtendedSpaceInfoFn>(session, context.api_name.c_str());
        symbol_found = (function != nullptr);
        symbol_error = error;
    } else {
        auto [function, error] = lookup_symbol<APFSVolumeInfoForUnmountedDiskFn>(session, context.api_name.c_str());
        symbol_found = (function != nullptr);
        symbol_error = error;
    }
    root["symbol_found"] = symbol_found;
    if (!symbol_found) {
        root["status"] = "blocked";
        root["error"] = symbol_error;
        dlclose(session.handle);
        return result;
    }
    dlclose(session.handle);

    char const *first_argument = context.first_argument_value.c_str();
    root["arg1_pointer"] = pointer_json(first_argument);

    CFMutableDictionaryRef mutable_dictionary = nullptr;
    CFMutableDictionaryRef out_dictionary_slot = nullptr;
    CFTypeRef cf_type_out_slot = nullptr;
    CFDictionaryRef cf_dictionary_out_slot = nullptr;
    void *raw_out_pointer = nullptr;
    void *second_argument = nullptr;
    std::vector<std::uint8_t> raw_buffer_256(256, 0);
    std::vector<std::uint8_t> raw_buffer_512(512, 0);
    std::vector<std::uint8_t> raw_buffer_1024(1024, 0);
    void *raw_buffer_256_pointer = raw_buffer_256.data();
    void *raw_buffer_512_pointer = raw_buffer_512.data();
    void *raw_buffer_1024_pointer = raw_buffer_1024.data();
    RawBufferWithLength raw_buffer_256_with_length {raw_buffer_256.data(), raw_buffer_256.size()};
    RawBufferWithLength raw_buffer_512_with_length {raw_buffer_512.data(), raw_buffer_512.size()};
    RawBufferWithLength raw_buffer_1024_with_length {raw_buffer_1024.data(), raw_buffer_1024.size()};

    JsonValue arg2_storage = JsonValue::object();
    auto &arg2_storage_object = arg2_storage.as_object();
    arg2_storage_object["requested_kind"] = context.second_argument_kind;

    if (*arg2_kind == AbiArg2Kind::MutableDictionary || *arg2_kind == AbiArg2Kind::MutableDictionaryOutSlot) {
        mutable_dictionary = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            0,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        arg2_storage_object["allocated_dictionary"] = pointer_json(mutable_dictionary);
    }

    switch (*arg2_kind) {
        case AbiArg2Kind::Null:
            second_argument = nullptr;
            arg2_storage_object["argument_pointer_before"] = pointer_json(nullptr);
            break;
        case AbiArg2Kind::MutableDictionary:
            second_argument = mutable_dictionary;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            break;
        case AbiArg2Kind::MutableDictionaryOutSlot:
            out_dictionary_slot = mutable_dictionary;
            second_argument = &out_dictionary_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(out_dictionary_slot);
            break;
        case AbiArg2Kind::RawOutPointerSlot:
            second_argument = &raw_out_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_out_pointer);
            break;
        case AbiArg2Kind::CfTypeOutSlot:
            second_argument = &cf_type_out_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(cf_type_out_slot);
            break;
        case AbiArg2Kind::CfDictionaryOutSlot:
            second_argument = &cf_dictionary_out_slot;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(cf_dictionary_out_slot);
            break;
        case AbiArg2Kind::RawBuffer256:
            second_argument = raw_buffer_256.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512:
            second_argument = raw_buffer_512.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024:
            second_argument = raw_buffer_1024.data();
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256Slot:
            second_argument = &raw_buffer_256_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_256_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512Slot:
            second_argument = &raw_buffer_512_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_512_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024Slot:
            second_argument = &raw_buffer_1024_pointer;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_1024_pointer);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256WithLengthSlot:
            second_argument = &raw_buffer_256_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_256_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_256_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512WithLengthSlot:
            second_argument = &raw_buffer_512_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_512_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_512_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024WithLengthSlot:
            second_argument = &raw_buffer_1024_with_length;
            arg2_storage_object["argument_pointer_before"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_before"] = pointer_json(raw_buffer_1024_with_length.buffer);
            arg2_storage_object["length_before"] = static_cast<long long>(raw_buffer_1024_with_length.length);
            arg2_storage_object["buffer_preview_before"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
    }

    int return_code = 0;
    try {
        return_code = call_apfs_two_arg_function(*api_kind, first_argument, second_argument);
    } catch (std::exception const &exception) {
        root["status"] = "blocked";
        root["error"] = exception.what();
        root["arg2_storage"] = std::move(arg2_storage);
        return result;
    }

    root["status"] = (return_code == 0 ? "ok" : "error");
    root["return_code"] = static_cast<long long>(return_code);
    if (return_code != 0) {
        root["error"] = "APFS two-argument probe returned non-zero";
    }

    switch (*arg2_kind) {
        case AbiArg2Kind::Null:
            arg2_storage_object["argument_pointer_after"] = pointer_json(nullptr);
            break;
        case AbiArg2Kind::MutableDictionary:
            arg2_storage_object["argument_pointer_after"] = pointer_json(mutable_dictionary);
            arg2_storage_object["cf_observation"] = observe_cf_pointer(mutable_dictionary);
            break;
        case AbiArg2Kind::MutableDictionaryOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(out_dictionary_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(out_dictionary_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    out_dictionary_slot,
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::RawOutPointerSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_out_pointer);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(static_cast<CFTypeRef>(raw_out_pointer));
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    static_cast<CFDictionaryRef>(raw_out_pointer),
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::CfTypeOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(cf_type_out_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(cf_type_out_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    static_cast<CFDictionaryRef>(cf_type_out_slot),
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::CfDictionaryOutSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(cf_dictionary_out_slot);
            arg2_storage_object["slot_cf_observation"] = observe_cf_pointer(cf_dictionary_out_slot);
            if (*api_kind == AbiApiKind::ExtendedSpaceInfo && return_code == 0) {
                root["typed_readonly"] = extract_extended_space_info_fields(
                    cf_dictionary_out_slot,
                    context.first_argument_kind,
                    context.first_argument_value,
                    context.second_argument_kind);
            }
            break;
        case AbiArg2Kind::RawBuffer256:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_256_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_512_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024Slot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_1024_pointer);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
        case AbiArg2Kind::RawBuffer256WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_256_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_256_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_256.data(), raw_buffer_256.size());
            break;
        case AbiArg2Kind::RawBuffer512WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_512_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_512_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_512.data(), raw_buffer_512.size());
            break;
        case AbiArg2Kind::RawBuffer1024WithLengthSlot:
            arg2_storage_object["argument_pointer_after"] = pointer_json(second_argument);
            arg2_storage_object["slot_value_after"] = pointer_json(raw_buffer_1024_with_length.buffer);
            arg2_storage_object["length_after"] = static_cast<long long>(raw_buffer_1024_with_length.length);
            arg2_storage_object["buffer_preview_after"] = raw_bytes_preview(raw_buffer_1024.data(), raw_buffer_1024.size());
            break;
    }

    root["arg2_storage"] = std::move(arg2_storage);
    return result;
}

auto run_experimental_subprocess(AbiCaseSpec const &spec) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["device"] = spec.device_name;
    root["api"] = spec.api_name;
    root["arg1_kind"] = spec.first_argument_kind;
    root["arg1_value"] = spec.first_argument_value;
    root["arg2_kind"] = spec.second_argument_name;

    std::string const executable = current_executable_path();
    if (executable.empty()) {
        root["status"] = "blocked";
        root["error"] = "could not resolve current executable path";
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
        std::vector<char> command_buffer {'a','p','i','\0'};
        std::vector<char> subcommand_buffer {'a','b','i','-','m','a','t','r','i','x','\0'};
        std::vector<char> api_flag_buffer {'-','-','s','y','m','b','o','l','\0'};
        std::vector<char> api_buffer(spec.api_name.begin(), spec.api_name.end());
        api_buffer.push_back('\0');
        std::vector<char> device_flag_buffer {'-','-','d','e','v','i','c','e','\0'};
        std::vector<char> device_buffer(spec.device_name.begin(), spec.device_name.end());
        device_buffer.push_back('\0');
        std::vector<char> arg1_kind_flag_buffer {'-','-','a','r','g','1','-','k','i','n','d','\0'};
        std::vector<char> arg1_kind_buffer(spec.first_argument_kind.begin(), spec.first_argument_kind.end());
        arg1_kind_buffer.push_back('\0');
        std::vector<char> arg1_value_flag_buffer {'-','-','a','r','g','1','-','v','a','l','u','e','\0'};
        std::vector<char> arg1_value_buffer(spec.first_argument_value.begin(), spec.first_argument_value.end());
        arg1_value_buffer.push_back('\0');
        std::vector<char> arg2_kind_flag_buffer {'-','-','a','r','g','2','-','k','i','n','d','\0'};
        std::vector<char> arg2_kind_buffer(spec.second_argument_name.begin(), spec.second_argument_name.end());
        arg2_kind_buffer.push_back('\0');

        char *argv[] = {
            command_buffer.data(),
            subcommand_buffer.data(),
            api_flag_buffer.data(),
            api_buffer.data(),
            device_flag_buffer.data(),
            device_buffer.data(),
            arg1_kind_flag_buffer.data(),
            arg1_kind_buffer.data(),
            arg1_value_flag_buffer.data(),
            arg1_value_buffer.data(),
            arg2_kind_flag_buffer.data(),
            arg2_kind_buffer.data(),
            nullptr
        };
        char *envp[] = {nullptr};
        execve(executable_buffer.data(), argv, envp);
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
        } catch (std::exception const &exception) {
            root["child_parse_error"] = exception.what();
        }
    }

    return result;
}

auto run_experimental_abi_matrix(std::string const &device_name) -> JsonValue{
    JsonValue matrix = JsonValue::object();
    auto &root = matrix.as_object();
    root["status"] = "experimental";
    root["scope"] = "dual-axis";
    root["note"] =
        "Each matrix case runs in its own subprocess; observations may include CFGetTypeID and CFCopyDescription but do not traverse returned containers.";

    JsonValue first_argument_variants = make_first_argument_variants(device_name);
    root["first_argument_variants"] = first_argument_variants;

    std::vector<AbiArg2Kind> second_argument_kinds = {
        AbiArg2Kind::Null,
        AbiArg2Kind::MutableDictionary,
        AbiArg2Kind::MutableDictionaryOutSlot,
        AbiArg2Kind::RawOutPointerSlot,
        AbiArg2Kind::CfTypeOutSlot,
        AbiArg2Kind::CfDictionaryOutSlot,
        AbiArg2Kind::RawBuffer256,
        AbiArg2Kind::RawBuffer512,
        AbiArg2Kind::RawBuffer1024,
        AbiArg2Kind::RawBuffer256Slot,
        AbiArg2Kind::RawBuffer512Slot,
        AbiArg2Kind::RawBuffer1024Slot,
        AbiArg2Kind::RawBuffer256WithLengthSlot,
        AbiArg2Kind::RawBuffer512WithLengthSlot,
        AbiArg2Kind::RawBuffer1024WithLengthSlot,
    };

    std::vector<AbiApiKind> api_kinds = {
        AbiApiKind::ExtendedSpaceInfo,
        AbiApiKind::VolumeInfoForUnmountedDisk,
    };

    JsonValue apis = JsonValue::array();
    for (AbiApiKind api_kind : api_kinds) {
        JsonValue api_result = JsonValue::object();
        auto &api_object = api_result.as_object();
        api_object["api"] = kind_name(api_kind);
        api_object["cases"] = JsonValue::array();

        for (JsonValue const &variant : first_argument_variants.as_array()) {
            auto const &variant_object = variant.as_object();
            if (variant_object.find("unavailable") != variant_object.end() && variant_object.at("unavailable").bool_or(false)) {
                for (AbiArg2Kind arg2_kind : second_argument_kinds) {
                    JsonValue skipped = JsonValue::object();
                    skipped.as_object()["api"] = kind_name(api_kind);
                    skipped.as_object()["arg1_kind"] = variant_object.at("kind").string_or();
                    skipped.as_object()["arg2_kind"] = second_arg_kind_name(arg2_kind);
                    skipped.as_object()["status"] = "skipped";
                    skipped.as_object()["reason"] = variant_object.at("reason").string_or();
                    api_object["cases"].as_array().push_back(std::move(skipped));
                }
                continue;
            }

            for (AbiArg2Kind arg2_kind : second_argument_kinds) {
                AbiCaseSpec spec {
                    .device_name = device_name,
                    .api_kind = api_kind,
                    .api_name = kind_name(api_kind),
                    .first_argument_kind = variant_object.at("kind").string_or(),
                    .first_argument_value = variant_object.at("value").string_or(),
                    .second_argument_kind = arg2_kind,
                    .second_argument_name = second_arg_kind_name(arg2_kind),
                };
                api_object["cases"].as_array().push_back(run_experimental_subprocess(spec));
            }
        }

        apis.as_array().push_back(std::move(api_result));
    }

    root["apis"] = std::move(apis);
    return matrix;
}

auto readonly_api_probe_json(std::string const &device_name, bool permission_blocked) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["device"] = device_name;
    root["attempted"] = !permission_blocked;
    root["stability"] = "mixed";
    root["summary"] = "Stable results currently come from APFSGetVolumeGroupID; other probes remain experimental.";

    if (permission_blocked) {
        root["status"] = "blocked";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("Skipped private API calls because the device node is not readable");
        root["blocked_reasons"] = std::move(blocked);
        return result;
    }

    FrameworkSession session = open_framework_session();
    if (session.handle == nullptr) {
        root["status"] = "blocked";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("Failed to load APFS private framework for readonly API calls");
        blocked.as_array().emplace_back(session.error);
        root["blocked_reasons"] = std::move(blocked);
        return result;
    }

    root["status"] = "ok";
    root["blocked_reasons"] = JsonValue::array();

    auto [volume_role_fn, volume_role_error] = lookup_symbol<APFSVolumeRoleFn>(session, "APFSVolumeRole");
    JsonValue volume_role = JsonValue::object();
    auto &volume_role_object = volume_role.as_object();
    volume_role_object["symbol_found"] = (volume_role_fn != nullptr);
    if (volume_role_fn == nullptr) {
        volume_role_object["status"] = "blocked";
        volume_role_object["error"] = volume_role_error;
    } else {
        short role = 0;
        CFMutableArrayRef details = nullptr;
        int const return_code = volume_role_fn(device_name.c_str(), &role, &details);
        volume_role_object["status"] = (return_code == 0 ? "ok" : "error");
        volume_role_object["return_code"] = static_cast<long long>(return_code);
        volume_role_object["role_value"] = static_cast<long long>(role);
        volume_role_object["role_names"] = decode_apfs_role(role);
        if (details != nullptr) {
            volume_role_object["details"] = cf_type_to_json(details);
            CFRelease(details);
        } else {
            volume_role_object["details"] = JsonValue::array();
        }
    }
    root["volume_role"] = std::move(volume_role);

    auto [volume_group_id_fn, volume_group_id_error] =
        lookup_symbol<APFSGetVolumeGroupIDFn>(session, "APFSGetVolumeGroupID");
    JsonValue volume_group = JsonValue::object();
    auto &volume_group_object = volume_group.as_object();
    volume_group_object["symbol_found"] = (volume_group_id_fn != nullptr);
    if (volume_group_id_fn == nullptr) {
        volume_group_object["status"] = "blocked";
        volume_group_object["error"] = volume_group_id_error;
    } else {
        uuid_t volume_group_id {};
        int const return_code = volume_group_id_fn(device_name.c_str(), volume_group_id);
        volume_group_object["status"] = (return_code == 0 ? "ok" : "error");
        volume_group_object["return_code"] = static_cast<long long>(return_code);
        if (return_code == 0) {
            volume_group_object["uuid"] = uuid_to_string(volume_group_id);
        }
    }
    root["volume_group_id"] = std::move(volume_group);

    JsonValue experimental_abi_matrix = run_experimental_abi_matrix(device_name);
    auto const &matrix_apis = experimental_abi_matrix.as_object().at("apis").as_array();

    JsonValue extended_space_info_readonly = JsonValue::object();
    auto &extended_readonly_object = extended_space_info_readonly.as_object();
    extended_readonly_object["status"] = "blocked";
    extended_readonly_object["note"] =
        "Promotion path selects only known-success APFSExtendedSpaceInfo cases and extracts a typed readonly subset.";

    if (!matrix_apis.empty()) {
        auto const &extended_api_cases = matrix_apis.front().as_object().at("cases").as_array();
        for (JsonValue const &case_value : extended_api_cases) {
            auto const &case_object = case_value.as_object();
            if (case_object.at("status").string_or() != "ok") {
                continue;
            }
            if (case_object.at("arg1_kind").string_or() == "mounted_path") {
                continue;
            }
            if (case_object.at("arg2_kind").string_or() != "mutable_dictionary_out_slot" &&
                case_object.at("arg2_kind").string_or() != "raw_out_pointer_slot" &&
                case_object.at("arg2_kind").string_or() != "cf_type_out_slot" &&
                case_object.at("arg2_kind").string_or() != "cf_dictionary_out_slot") {
                continue;
            }
            auto const parsed_child_it = case_object.find("parsed_child_result");
            if (parsed_child_it == case_object.end()) {
                continue;
            }
            auto const &parsed_child = parsed_child_it->second.as_object();
            auto const arg2_storage_it = parsed_child.find("arg2_storage");
            if (arg2_storage_it == parsed_child.end()) {
                continue;
            }
            auto const &arg2_storage = arg2_storage_it->second.as_object();
            auto const observation_it = arg2_storage.find("slot_cf_observation");
            if (observation_it == arg2_storage.end()) {
                continue;
            }
            auto const typed_readonly_it = parsed_child.find("typed_readonly");
            if (typed_readonly_it == parsed_child.end()) {
                continue;
            }
            extended_space_info_readonly = typed_readonly_it->second;
            break;
        }
    }

    root["extended_space_info_readonly"] = std::move(extended_space_info_readonly);
    root["experimental_abi_matrix"] = std::move(experimental_abi_matrix);

    JsonValue reverse_abi_notes = JsonValue::object();
    auto &notes = reverse_abi_notes.as_object();
    notes["framework_analysis_mode"] = "dyld-shared-cache aware";
    notes["known_safe_api"] = "APFSGetVolumeGroupID";
    notes["known_partial_api"] = "APFSVolumeRole";
    notes["high_risk_experimental_apis"] = JsonValue::array();
    notes["high_risk_experimental_apis"].as_array().emplace_back("APFSExtendedSpaceInfo");
    notes["high_risk_experimental_apis"].as_array().emplace_back("APFSVolumeInfoForUnmountedDisk");
    notes["volume_role_inference"] =
        "role_value 64 maps to APFS_VOL_ROLE_DATA from APFSConstants.h";
    notes["current_abi_hypothesis"] =
        "First-argument and second-argument assumptions for APFSExtendedSpaceInfo and APFSVolumeInfoForUnmountedDisk remain under active recovery.";
    notes["next_research_focus"] =
        "Use the promoted APFSExtendedSpaceInfo readonly path while continuing isolated matrix work on APFSVolumeInfoForUnmountedDisk out-parameter recovery.";
    root["reverse_abi_notes"] = std::move(reverse_abi_notes);

    dlclose(session.handle);
    return result;
}

auto framework_probe_json() -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();

    object["requested_path"] = std::string(kFrameworkPath);
    object["compatibility_path"] = std::string(kFrameworkCompatPath);
    object["framework_dir"] = std::string(kFrameworkLinkPath);
    object["path_status"] = path_status_json(std::string(kFrameworkPath));
    object["compatibility_path_status"] = path_status_json(std::string(kFrameworkCompatPath));
    object["framework_dir_status"] = path_status_json(std::string(kFrameworkLinkPath));

    void *handle = dlopen(std::string(kFrameworkPath).c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        object["dlopen_succeeded"] = false;
        char const *error = dlerror();
        object["dlopen_error"] = error != nullptr ? std::string(error) : "unknown dlopen failure";
        JsonValue blocked = JsonValue::array();
        blocked.as_array().emplace_back("APFS private framework could not be loaded");
        if (error != nullptr) {
            blocked.as_array().emplace_back(std::string(error));
        }
        object["blocked_reasons"] = std::move(blocked);
        return json;
    }

    object["dlopen_succeeded"] = true;

    std::vector<std::string> candidate_symbols = {
        "APFSVolumeCreate",
        "APFSVolumeCreateForMSU",
        "APFSVolumeDelete",
        "APFSVolumeRole",
        "APFSVolumeRoleFind",
        "APFSVolumeInfoForUnmountedDisk",
        "APFSVolumeGetVEKState",
        "APFSVolumeLock",
        "APFSVolumeUnlockUnlockRecordWithOptions",
        "APFSVolumePayloadGet",
        "APFSExtendedSpaceInfo",
        "APFSGetVolumeGroupID",
        "APFSContainerGetMinimalSize",
        "APFSContainerGetSpaceInfo",
        "APFSContainerStitchVolumeGroup",
        "APFSContainerVolumeGroupGetFirmlinks",
        "APFSContainerVolumeGroupGetSystemAndDataVolumes",
        "APFSStatistics",
        "APFSStatisticsProcessContainer",
        "kAPFSVolumeFSIndexKey",
        "kAPFSVolumeGroupSiblingFSIndexKey",
        "kAPFSVolumeNameKey",
        "kAPFSVolumeRoleKey"
    };

    JsonValue symbols = JsonValue::array();
    JsonValue blocked = JsonValue::array();
    bool found_any_symbol = false;
    long long found_count = 0;
    std::string loaded_image_path;

    for (auto const &symbol_name : candidate_symbols) {
        dlerror();
        void *symbol = dlsym(handle, symbol_name.c_str());
        char const *error = dlerror();

        JsonValue symbol_json = JsonValue::object();
        auto &symbol_object = symbol_json.as_object();
        symbol_object["name"] = symbol_name;
        symbol_object["found"] = (symbol != nullptr && error == nullptr);
        if (symbol != nullptr && error == nullptr) {
            found_any_symbol = true;
            ++found_count;
            if (loaded_image_path.empty()) {
                Dl_info info {};
                if (dladdr(symbol, &info) != 0 && info.dli_fname != nullptr) {
                    loaded_image_path = info.dli_fname;
                }
            }
        } else if (error != nullptr) {
            symbol_object["error"] = std::string(error);
        }

        symbols.as_array().push_back(std::move(symbol_json));
    }

    if (!found_any_symbol) {
        blocked.as_array().emplace_back("No candidate private APFS symbols were resolved");
    }

    object["candidate_symbols"] = std::move(symbols);
    object["candidate_symbol_count"] = static_cast<long long>(candidate_symbols.size());
    object["found_symbol_count"] = found_count;
    if (!loaded_image_path.empty()) {
        object["loaded_image_path"] = loaded_image_path;
    }
    bool const binary_missing_on_disk = !std::filesystem::exists(std::string(kFrameworkPath));
    object["binary_may_come_from_dyld_cache"] = (binary_missing_on_disk && found_any_symbol);
    object["blocked_reasons"] = std::move(blocked);

    dlclose(handle);
    return json;
}

auto sandbox_probe_json() -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["uid"] = static_cast<long long>(getuid());
    object["euid"] = static_cast<long long>(geteuid());
    object["gid"] = static_cast<long long>(getgid());
    object["egid"] = static_cast<long long>(getegid());

    JsonValue blocked = JsonValue::array();

    struct stat disk_stat {};
    if (stat("/dev/disk0", &disk_stat) == 0) {
        object["device_probe_access"] = "ok";
    } else {
        object["device_probe_access"] = "failed";
        blocked.as_array().emplace_back(std::string("stat(/dev/disk0): ") + std::strerror(errno));
    }

    object["blocked_reasons"] = std::move(blocked);
    return json;
}

auto gather_mounts_for_device(std::string const &device_name) -> JsonValue{
    int count = getfsstat(nullptr, 0, MNT_NOWAIT);
    JsonValue array = JsonValue::array();
    if (count <= 0) {
        return array;
    }

    std::vector<struct statfs> entries(static_cast<std::size_t>(count));
    int actual = getfsstat(entries.data(), static_cast<int>(entries.size() * sizeof(struct statfs)), MNT_NOWAIT);
    if (actual < 0) {
        return array;
    }

    std::string const expected_suffix = "/" + device_name;

    for (int index = 0; index < actual; ++index) {
        struct statfs const &entry = entries[static_cast<std::size_t>(index)];
        std::string from_name = entry.f_mntfromname;
        bool matches = false;

        if (from_name == device_name || from_name == "/dev/" + device_name) {
            matches = true;
        } else if (from_name.size() >= expected_suffix.size() &&
                   from_name.compare(from_name.size() - expected_suffix.size(), expected_suffix.size(), expected_suffix) == 0) {
            matches = true;
        }

        if (!matches) {
            continue;
        }

        JsonValue mount = JsonValue::object();
        auto &object = mount.as_object();
        object["mount_from"] = from_name;
        object["mount_on"] = std::string(entry.f_mntonname);
        object["fs_type"] = std::string(entry.f_fstypename);
        object["flags"] = static_cast<long long>(entry.f_flags);
        object["iosize"] = static_cast<long long>(entry.f_iosize);
        object["blocks"] = static_cast<long long>(entry.f_blocks);
        array.as_array().push_back(std::move(mount));
    }

    return array;
}

auto inspect_device_node(std::string const &device_name) -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();

    std::filesystem::path raw_path = std::filesystem::path("/dev") / device_name;
    object["device_path"] = raw_path.string();
    object["exists"] = std::filesystem::exists(raw_path);
    object["readable"] = (access(raw_path.c_str(), R_OK) == 0);
    object["writable"] = (access(raw_path.c_str(), W_OK) == 0);

    struct stat device_stat {};
    if (stat(raw_path.c_str(), &device_stat) == 0) {
        object["stat_succeeded"] = true;
        object["mode"] = static_cast<long long>(device_stat.st_mode);
        object["inode"] = static_cast<long long>(device_stat.st_ino);
    } else {
        object["stat_succeeded"] = false;
        object["stat_error"] = std::string(std::strerror(errno));
    }

    return json;
}


}  // namespace apfs_poc::probe_internal
