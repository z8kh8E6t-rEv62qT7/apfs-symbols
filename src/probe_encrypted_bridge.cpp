#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto run_unlock_record_readonly_subprocess(FrameworkSession const &session,
                                           std::string const &device_name,
                                           std::string const &first_kind,
                                           std::string const &first_value,
                                           UnlockRecordCandidate const &candidate,
                                           UnlockRecordArgKind record_arg_kind,
                                           UnlockRecordOutputKind output_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["target_api"] = "APFSVolumeGetUnlockRecord";
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;
    root["record_arg_kind"] = unlock_record_arg_kind_name(record_arg_kind);
    root["output_kind"] = unlock_record_output_kind_name(output_kind);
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
        JsonValue child_result = run_unlock_record_readonly_case(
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

auto retrieve_unlock_record_blob_for_candidate(FrameworkSession const &session,
                                               std::string const &device_name,
                                               std::string const &first_kind,
                                               std::string const &first_value,
                                               UnlockRecordCandidate const &candidate) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["target_api"] = "APFSVolumeGetUnlockRecord";
    root["candidate_description"] = candidate.description;
    root["first_arg_kind"] = first_kind;
    root["first_arg_value"] = first_value;

    std::vector<UnlockRecordOutputKind> preferred_kinds = {
        UnlockRecordOutputKind::CfDataOutSlot,
        UnlockRecordOutputKind::CfTypeOutSlot,
        UnlockRecordOutputKind::RawOutSlot,
        UnlockRecordOutputKind::MutableData,
        UnlockRecordOutputKind::MutableDataOutSlot,
    };

    JsonValue attempts = JsonValue::array();
    for (UnlockRecordOutputKind output_kind : preferred_kinds) {
        JsonValue attempt = run_unlock_record_readonly_subprocess(
            session,
            device_name,
            first_kind,
            first_value,
            candidate,
            UnlockRecordArgKind::ListedUuidBytes,
            output_kind);
        attempts.as_array().push_back(attempt);
        std::optional<RetrievedUnlockRecordBlob> blob =
            try_extract_unlock_record_blob_from_case(attempt, candidate.description);
        if (blob.has_value()) {
            root["status"] = "ok";
            root["attempts"] = std::move(attempts);
            root["selected_output_kind"] = unlock_record_output_kind_name(output_kind);
            root["blob_length"] = static_cast<long long>(blob->bytes.size());
            root["blob_hex"] = raw_bytes_hex(blob->bytes.data(), blob->bytes.size());
            root["blob_bytes"] = raw_bytes_full(blob->bytes.data(), blob->bytes.size());
            root["blob_classification"] = blob->classification;
            return result;
        }
    }

    root["status"] = "error";
    root["attempts"] = std::move(attempts);
    root["error"] = "no unlock-record blob could be extracted";
    return result;
}

auto selected_for_decryption(JsonValue const &vek_state) -> bool{
    auto const &object = vek_state.as_object();
    auto interpretation_it = object.find("interpretation");
    if (interpretation_it == object.end()) {
        return false;
    }
    auto const &interpretation = interpretation_it->second.as_object();
    auto selected_it = interpretation.find("slurpAPFSMeta_candidate_selected_for_decryption");
    return selected_it != interpretation.end() && selected_it->second.bool_or(false);
}

auto locate_first_listed_unlock_candidate(JsonValue const &discovery,
                                          std::vector<UnlockRecordCandidate> const &candidates) -> JsonValue{
    JsonValue summary = JsonValue::object();
    auto &object = summary.as_object();
    object["discovery_status"] = discovery.as_object().at("status").string_or();
    object["candidate_count"] = static_cast<long long>(candidates.size());
    if (!candidates.empty()) {
        object["selected_description"] = candidates.front().description;
        object["selected_source"] = candidates.front().source;
        object["selected_kind"] = unlock_record_kind_name(candidates.front().kind);
        object["selected_bytes_preview"] = raw_bytes_preview(candidates.front().bytes.data(), candidates.front().bytes.size());
    }
    return summary;
}

auto root_tree_location_to_json(ApfsRootTreeLocation const &location) -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["status"] = location.status;
    if (!location.error.empty()) {
        object["error"] = location.error;
    }
    if (!location.blocked_reason.empty()) {
        object["blocked_reason"] = location.blocked_reason;
    }
    object["input_device"] = location.input_device;
    object["mounted_device"] = location.mounted_device;
    object["mount_path"] = location.mount_path;
    object["volume_uuid"] = location.volume_uuid;
    object["volume_name"] = location.volume_name;
    object["container_uuid"] = location.container_uuid;
    object["container_path"] = location.container_path;
    object["container_device"] = location.container_device;
    object["selected_volume_oid"] = static_cast<long long>(location.selected_volume_oid);
    object["volume_xid"] = static_cast<long long>(location.volume_xid);
    object["block_size"] = static_cast<long long>(location.block_size);
    object["root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    object["root_tree_paddr"] = static_cast<long long>(location.root_tree_paddr);
    object["root_tree_matched_xid"] = static_cast<long long>(location.root_tree_matched_xid);
    object["root_tree_object_flags"] = static_cast<long long>(location.root_tree_object_flags);
    object["root_tree_object_size"] = static_cast<long long>(location.root_tree_object_size);
    object["root_tree_encrypted"] = location.root_tree_encrypted;
    object["diagnostics"] = location.diagnostics;
    return json;
}

auto slurp_crypto_io_callsite_recovery_json() -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["source"] = "/System/Library/Filesystems/apfs.fs/Contents/Resources/slurpAPFSMeta";
    root["status"] = "ok";
    root["method"] = "static evidence from imported symbols, strings, and arm64e callsites";
    root["confidence"] = "focused_root_block_read_path";

    JsonValue symbols = JsonValue::array();
    for (char const *symbol : {
             "APFSVolumeGetVEKState",
             "APFSVolumeUnlockUnlockRecordWithOptions",
             "IOConnectCallStructMethod",
             "fsctl",
         }) {
        symbols.as_array().emplace_back(symbol);
    }
    root["required_imports_observed"] = symbols;

    JsonValue io_connect_calls = JsonValue::array();
    auto append_call = [&](long long address,
                           long long selector,
                           long long input_size,
                           long long output_size,
                           char const *interpretation) {
        JsonValue call = JsonValue::object();
        call.as_object()["address"] = address;
        call.as_object()["selector"] = selector;
        call.as_object()["input_struct_size"] = input_size;
        call.as_object()["output_struct_size_or_slot_size"] = output_size;
        call.as_object()["interpretation"] = interpretation;
        io_connect_calls.as_array().push_back(std::move(call));
    };
    append_call(0x100000c24LL, 0x32, 0x28, 0, "crypto I/O enable/setup; input is 16-byte container UUID plus volume index and service handle");
    append_call(0x100000cc4LL, 0x33, 0, 0, "crypto I/O disable/teardown on the same connection");
    append_call(0x100000e28LL, 0x40, 0x38, 0, "crypto I/O read/write; root bridge uses opcode 1, byte offset, byte length, context salt byte, and destination pointer");
    root["io_connect_callsite_candidates"] = io_connect_calls;

    JsonValue fsctl_calls = JsonValue::array();
    JsonValue locked = JsonValue::object();
    locked.as_object()["address"] = 0x1000343b0LL;
    locked.as_object()["request_hex"] = "0xc1004a52";
    locked.as_object()["name_from_string"] = "APFSIOC_IS_VOL_LOCKED";
    fsctl_calls.as_array().push_back(std::move(locked));
    root["fsctl_callsite_candidates"] = fsctl_calls;
    root["request_layout"] = JsonValue::object();
    root["request_layout"].as_object()["enable_selector"] = 0x32LL;
    root["request_layout"].as_object()["disable_selector"] = 0x33LL;
    root["request_layout"].as_object()["read_selector"] = 0x40LL;
    root["request_layout"].as_object()["read_opcode"] = 1LL;
    root["request_layout"].as_object()["read_input_struct_size"] = 0x38LL;
    return result;
}

auto parse_uuid_string_bytes(std::string const &uuid) -> std::optional<std::array<std::uint8_t, 16>>{
    std::string hex;
    hex.reserve(32);
    for (char character : uuid) {
        if (character == '-') {
            continue;
        }
        if (!std::isxdigit(static_cast<unsigned char>(character))) {
            return std::nullopt;
        }
        hex.push_back(character);
    }
    if (hex.size() != 32) {
        return std::nullopt;
    }

    auto digit = [](char character) -> int {
        if (character >= '0' && character <= '9') {
            return character - '0';
        }
        if (character >= 'a' && character <= 'f') {
            return character - 'a' + 10;
        }
        if (character >= 'A' && character <= 'F') {
            return character - 'A' + 10;
        }
        return -1;
    };

    std::array<std::uint8_t, 16> bytes {};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        int const high = digit(hex[index * 2]);
        int const low = digit(hex[index * 2 + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return bytes;
}

auto slurp_volume_index(ApfsRootTreeLocation const &location) -> std::uint32_t{
    std::string const device = location.mounted_device.empty() ? location.input_device : location.mounted_device;
    std::size_t const separator = device.rfind('s');
    if (separator == std::string::npos || separator + 1 >= device.size()) {
        return 0;
    }
    std::string const suffix = device.substr(separator + 1);
    if (!is_ascii_digits(suffix)) {
        return 0;
    }
    unsigned long const parsed = std::strtoul(suffix.c_str(), nullptr, 10);
    return parsed == 0 ? 0U : static_cast<std::uint32_t>(parsed - 1);
}

auto normalize_bsd_device_name(std::string const &value) -> std::string{
    std::string base = value;
    if (base.rfind("/dev/", 0) == 0) {
        base = base.substr(5);
    } else if (base.find('/') != std::string::npos) {
        base = std::filesystem::path(base).filename().string();
    }
    if (base.rfind("rdisk", 0) == 0) {
        base = "disk" + base.substr(5);
    }
    return base;
}

auto crypto_connection_device_candidates(ApfsRootTreeLocation const &location)
    -> std::vector<CryptoConnectionDeviceCandidate>{
    std::vector<CryptoConnectionDeviceCandidate> candidates;
    std::set<std::string> seen;
    auto append = [&](char const *source, std::string const &raw) {
        std::string const bsd_name = normalize_bsd_device_name(raw);
        if (bsd_name.empty() || !seen.insert(bsd_name).second) {
            return;
        }
        candidates.push_back(CryptoConnectionDeviceCandidate{source, raw, bsd_name});
    };

    append("mounted_device", location.mounted_device);
    append("input_device", location.input_device);
    append("container_device", location.container_device);
    append("container_path", location.container_path);
    return candidates;
}

auto kernel_return_json(kern_return_t code) -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["return_code"] = static_cast<long long>(code);
    object["return_code_hex"] = "0x" + [&] {
        std::ostringstream stream;
        stream << std::hex << static_cast<std::uint32_t>(code);
        return stream.str();
    }();
    if (char const *message = mach_error_string(code); message != nullptr) {
        object["error_string"] = message;
    }
    object["success"] = (code == KERN_SUCCESS);
    return json;
}

auto open_container_crypto_connection(ApfsRootTreeLocation const &location, JsonValue &detail) -> ScopedIoConnect{
    auto &root = detail.as_object();
    root["status"] = "blocked";
    root["strategy"] = "resolve_apfs_container_service(candidate) -> AppleAPFSContainer -> IOServiceOpen(type=0)";

    JsonValue attempts = JsonValue::array();
    ContainerLookupResult selected;
    std::string selected_source;
    std::string selected_raw;
    std::string selected_bsd_name;
    std::vector<CryptoConnectionDeviceCandidate> const candidates = crypto_connection_device_candidates(location);
    for (CryptoConnectionDeviceCandidate const &candidate : candidates) {
        JsonValue attempt = JsonValue::object();
        auto &attempt_object = attempt.as_object();
        attempt_object["source"] = candidate.source;
        attempt_object["raw"] = candidate.raw;
        attempt_object["bsd_name"] = candidate.bsd_name;

        ContainerLookupResult lookup = resolve_apfs_container_service(candidate.bsd_name);
        bool const resolved = lookup.service.valid();
        attempt_object["resolved"] = resolved;
        attempt_object["resolution"] = lookup.detail;
        if (resolved) {
            bool const conforms = IOObjectConformsTo(lookup.service.get(), "AppleAPFSContainer") != 0;
            attempt_object["service_name"] = registry_entry_name(lookup.service.get());
            attempt_object["service_bsd_name"] = registry_string_property(lookup.service.get(), "BSD Name");
            attempt_object["conforms_to_apple_apfs_container"] = conforms;
            attempts.as_array().push_back(std::move(attempt));
            if (conforms) {
                selected = std::move(lookup);
                selected_source = candidate.source;
                selected_raw = candidate.raw;
                selected_bsd_name = candidate.bsd_name;
                break;
            }
            continue;
        }

        attempts.as_array().push_back(std::move(attempt));
    }
    root["container_resolution_attempts"] = std::move(attempts);

    if (!selected.service.valid()) {
        root["blocked_reason"] = "container_io_service_resolution_failed";
        root["error"] = "unable to resolve AppleAPFSContainer service for APFS crypto I/O";
        return {};
    }

    root["selected_candidate"] = selected_bsd_name;
    root["selected_candidate_source"] = selected_source;
    root["selected_candidate_raw"] = selected_raw;
    root["service_name"] = registry_entry_name(selected.service.get());
    root["service_bsd_name"] = registry_string_property(selected.service.get(), "BSD Name");
    root["service_conforms_to_apple_apfs_container"] =
        (IOObjectConformsTo(selected.service.get(), "AppleAPFSContainer") != 0);

    io_connect_t raw_connect = IO_OBJECT_NULL;
    kern_return_t const status = IOServiceOpen(selected.service.get(), mach_task_self(), 0, &raw_connect);
    root["io_service_open"] = kernel_return_json(status);
    if (status != KERN_SUCCESS || raw_connect == IO_OBJECT_NULL) {
        root["blocked_reason"] = "container_io_service_open_failed";
        root["error"] = "IOServiceOpen failed for APFS container service";
        return {};
    }

    root["status"] = "ok";
    root["connection_nonzero"] = true;
    return ScopedIoConnect(raw_connect);
}

auto run_slurp_like_crypto_root_read(ApfsRootTreeLocation const &location) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["status"] = "blocked";
    root["method"] = "slurpAPFSMeta-like IOConnectCallStructMethod root block read";
    root["selectors"] = JsonValue::object();
    root["selectors"].as_object()["enable"] = 0x32LL;
    root["selectors"].as_object()["read"] = 0x40LL;
    root["selectors"].as_object()["disable"] = 0x33LL;
    root["container_uuid"] = location.container_uuid;
    root["container_device"] = location.container_device;
    root["volume_index_zero_based"] = static_cast<long long>(slurp_volume_index(location));
    root["root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    root["root_tree_paddr"] = static_cast<long long>(location.root_tree_paddr);
    root["block_size"] = static_cast<long long>(location.block_size);

    if (location.container_uuid.empty()) {
        root["blocked_reason"] = "container_uuid_unavailable";
        root["error"] = "container UUID is required for selector 0x32 input";
        return result;
    }
    std::optional<std::array<std::uint8_t, 16>> container_uuid_bytes =
        parse_uuid_string_bytes(location.container_uuid);
    if (!container_uuid_bytes.has_value()) {
        root["blocked_reason"] = "container_uuid_parse_failed";
        root["error"] = "container UUID could not be parsed into 16 bytes";
        return result;
    }
    if (location.block_size == 0 || location.root_tree_paddr == 0) {
        root["blocked_reason"] = "root_tree_location_incomplete";
        root["error"] = "root tree paddr and block size are required";
        return result;
    }
    if (location.root_tree_paddr > std::numeric_limits<std::uint64_t>::max() / location.block_size) {
        root["blocked_reason"] = "root_tree_offset_overflow";
        root["error"] = "root tree byte offset overflow";
        return result;
    }

    JsonValue open_detail = JsonValue::object();
    ScopedIoConnect connection = open_container_crypto_connection(location, open_detail);
    root["connection_open"] = open_detail;
    if (!connection.valid()) {
        auto const &open_object = open_detail.as_object();
        root["blocked_reason"] = open_object.find("blocked_reason") == open_object.end()
            ? JsonValue("container_io_service_open_failed")
            : open_object.at("blocked_reason");
        root["error"] = open_object.find("error") == open_object.end()
            ? JsonValue("failed to open APFS container IOService connection")
            : open_object.at("error");
        return result;
    }

    std::array<std::uint8_t, 0x70> context {};
    std::memcpy(context.data(), container_uuid_bytes->data(), container_uuid_bytes->size());
    write_u64_le(context.data() + 0x20, slurp_volume_index(location));

    std::array<std::uint8_t, 0x28> enable_input {};
    std::memcpy(enable_input.data(), container_uuid_bytes->data(), container_uuid_bytes->size());
    write_u64_le(enable_input.data() + 0x20, slurp_volume_index(location));

    std::array<std::uint8_t, 0x950> enable_output {};
    std::memset(enable_output.data(), 0xaa, enable_output.size());
    std::memcpy(enable_output.data(), enable_input.data(), enable_input.size());
    std::size_t enable_output_size = 0x64;
    kern_return_t const enable_status =
        IOConnectCallStructMethod(connection.get(),
                                  0x32,
                                  enable_output.data(),
                                  0x28,
                                  enable_output.data(),
                                  &enable_output_size);
    root["enable"] = kernel_return_json(enable_status);
    root["enable"].as_object()["input_struct_size"] = 0x28LL;
    root["enable"].as_object()["output_struct_size_before"] = 0x64LL;
    root["enable"].as_object()["output_struct_size_after"] = static_cast<long long>(enable_output_size);
    root["enable"].as_object()["output_preview_hex"] =
        raw_bytes_hex(enable_output.data(), std::min<std::size_t>(enable_output.size(), 0x70));
    if (enable_status != KERN_SUCCESS) {
        root["status"] = "blocked";
        root["blocked_reason"] = "crypto_io_enable_failed";
        root["error"] = "selector 0x32 failed";
        return result;
    }

    std::memcpy(context.data(), enable_output.data(), std::min<std::size_t>(context.size(), enable_output.size()));
    std::uint8_t const context_salt = context[0x40];
    root["context"] = JsonValue::object();
    root["context"].as_object()["preview_hex"] = raw_bytes_hex(context.data(), context.size());
    root["context"].as_object()["salt_byte_offset_0x40"] = static_cast<long long>(context_salt);

    std::vector<std::uint8_t> candidate(static_cast<std::size_t>(location.block_size));
    std::uint64_t remaining_length = location.block_size;
    std::uint64_t const byte_offset = location.root_tree_paddr * location.block_size;

    std::array<std::uint8_t, 0x38> read_input {};
    write_u32_le(read_input.data() + 0x00, 1);
    write_u32_le(read_input.data() + 0x04, 0);
    write_u64_le(read_input.data() + 0x08, byte_offset);
    write_u64_le(read_input.data() + 0x10, reinterpret_cast<std::uint64_t>(candidate.data()));
    write_u64_le(read_input.data() + 0x18, remaining_length);
    write_u64_le(read_input.data() + 0x20, location.block_size);
    read_input[0x28] = context_salt;
    write_u64_le(read_input.data() + 0x30, 0);

    std::array<std::uint8_t, 0x958> read_output {};
    std::memset(read_output.data(), 0xaa, read_output.size());
    std::memcpy(read_output.data(), read_input.data(), read_input.size());
    std::size_t read_output_size = 8;
    kern_return_t const read_status =
        IOConnectCallStructMethod(connection.get(),
                                  0x40,
                                  read_output.data(),
                                  0x38,
                                  read_output.data(),
                                  &read_output_size);
    std::uint64_t const remaining_after = read_u64_le(read_output.data());
    root["read"] = kernel_return_json(read_status);
    root["read"].as_object()["input_struct_size"] = 0x38LL;
    root["read"].as_object()["output_struct_size_before"] = 8LL;
    root["read"].as_object()["output_struct_size_after"] = static_cast<long long>(read_output_size);
    root["read"].as_object()["byte_offset"] = static_cast<long long>(byte_offset);
    root["read"].as_object()["requested_length"] = static_cast<long long>(location.block_size);
    root["read"].as_object()["remaining_length_after"] = static_cast<long long>(remaining_after);
    root["read"].as_object()["output_preview_hex"] =
        raw_bytes_hex(read_output.data(), std::min<std::size_t>(read_output.size(), 0x40));
    root["candidate_sha256"] = sha256_hex(candidate.data(), candidate.size());
    root["candidate_preview_hex"] =
        raw_bytes_hex(candidate.data(), std::min<std::size_t>(candidate.size(), 64));
    JsonValue verification = verify_apfs_btree_root_block(candidate, location.root_tree_oid, 0x0000000eU);
    root["candidate_verification"] = verification;

    std::size_t disable_output_size = 0;
    kern_return_t const disable_status =
        IOConnectCallStructMethod(connection.get(), 0x33, nullptr, 0, nullptr, &disable_output_size);
    root["disable"] = kernel_return_json(disable_status);
    root["disable"].as_object()["output_struct_size_after"] = static_cast<long long>(disable_output_size);

    if (read_status != KERN_SUCCESS) {
        root["status"] = "blocked";
        root["blocked_reason"] = "crypto_io_read_failed";
        root["error"] = "selector 0x40 failed";
        return result;
    }
    if (remaining_after != location.block_size) {
        root["bytes_transferred_inferred"] = static_cast<long long>(location.block_size - remaining_after);
    } else {
        root["bytes_transferred_inferred"] = 0LL;
    }
    if (verification.as_object().at("status").string_or() != "ok") {
        root["status"] = "blocked";
        root["blocked_reason"] = "decrypted_candidate_verification_failed";
        if (auto error_it = verification.as_object().find("error"); error_it != verification.as_object().end()) {
            root["error"] = error_it->second;
        } else {
            root["error"] = "crypto I/O returned a block that did not verify as the fsroot tree root";
        }
        return result;
    }

    root["status"] = "ok";
    return result;
}

auto make_root_tree_bridge_result(ApfsRootTreeLocation const &location,
                                  JsonValue const &crypto_io,
                                  std::vector<std::uint8_t> const &candidate) -> JsonValue{
    JsonValue bridge = JsonValue::object();
    auto &object = bridge.as_object();
    object["raw_read_status"] = location.raw_root_block.empty() ? "error" : "ok";
    object["crypto_io_status"] = crypto_io.as_object().at("status").string_or("blocked");
    object["root_tree_oid"] = static_cast<long long>(location.root_tree_oid);
    object["encrypted_paddr"] = static_cast<long long>(location.root_tree_paddr);
    object["block_size"] = static_cast<long long>(location.block_size);
    object["crypto_io"] = crypto_io;
    object["decrypted_candidate_sha256"] = JsonValue();
    object["decrypted_candidate_preview_hex"] = JsonValue();
    object["object_header"] = JsonValue();
    object["btree_node_summary"] = JsonValue();

    if (!location.raw_root_block.empty()) {
        object["raw_candidate_sha256"] =
            sha256_hex(location.raw_root_block.data(), location.raw_root_block.size());
        object["raw_candidate_preview_hex"] =
            raw_bytes_hex(location.raw_root_block.data(), std::min<std::size_t>(location.raw_root_block.size(), 64));
        object["raw_candidate_verification"] =
            verify_apfs_btree_root_block(location.raw_root_block, location.root_tree_oid, 0x0000000eU);
    }

    if (!candidate.empty()) {
        object["decrypted_candidate_sha256"] = sha256_hex(candidate.data(), candidate.size());
        object["decrypted_candidate_preview_hex"] =
            raw_bytes_hex(candidate.data(), std::min<std::size_t>(candidate.size(), 64));
        JsonValue verification = verify_apfs_btree_root_block(candidate, location.root_tree_oid, 0x0000000eU);
        object["verification"] = verification.as_object().find("verification") == verification.as_object().end()
            ? JsonValue::object()
            : verification.as_object().at("verification");
        if (auto it = verification.as_object().find("object_header"); it != verification.as_object().end()) {
            object["object_header"] = it->second;
        }
        if (auto it = verification.as_object().find("btree_node_summary"); it != verification.as_object().end()) {
            object["btree_node_summary"] = it->second;
        }
        object["status"] = verification.as_object().at("status").string_or("error");
        if (auto error_it = verification.as_object().find("error"); error_it != verification.as_object().end()) {
            object["error"] = error_it->second;
        }
        return bridge;
    }

    object["verification"] = JsonValue::object();
    object["verification"].as_object()["checksum_valid"] = false;
    object["status"] = "blocked";
    if (auto reason_it = crypto_io.as_object().find("blocked_reason"); reason_it != crypto_io.as_object().end()) {
        object["blocked_reason"] = reason_it->second;
    }
    object["error"] = crypto_io.as_object().find("reason") != crypto_io.as_object().end()
        ? crypto_io.as_object().at("reason")
        : JsonValue("crypto I/O did not produce a decrypted root tree candidate");
    return bridge;
}

auto make_root_tree_bridge_result_from_crypto_read(ApfsRootTreeLocation const &location,
                                                   JsonValue const &crypto_io,
                                                   JsonValue const &crypto_read) -> JsonValue{
    JsonValue bridge = make_root_tree_bridge_result(location, crypto_io, {});
    auto &object = bridge.as_object();
    object["crypto_io"] = crypto_io;
    object["crypto_read"] = crypto_read;
    object["crypto_io_status"] = crypto_read.as_object().at("status").string_or("blocked");
    if (auto sha_it = crypto_read.as_object().find("candidate_sha256"); sha_it != crypto_read.as_object().end()) {
        object["decrypted_candidate_sha256"] = sha_it->second;
    }
    if (auto preview_it = crypto_read.as_object().find("candidate_preview_hex"); preview_it != crypto_read.as_object().end()) {
        object["decrypted_candidate_preview_hex"] = preview_it->second;
    }

    auto verification_it = crypto_read.as_object().find("candidate_verification");
    if (verification_it != crypto_read.as_object().end()) {
        JsonValue const &verification = verification_it->second;
        if (auto nested = verification.as_object().find("verification"); nested != verification.as_object().end()) {
            object["verification"] = nested->second;
        }
        if (auto header = verification.as_object().find("object_header"); header != verification.as_object().end()) {
            object["object_header"] = header->second;
        }
        if (auto summary = verification.as_object().find("btree_node_summary"); summary != verification.as_object().end()) {
            object["btree_node_summary"] = summary->second;
        }
        object["status"] = verification.as_object().at("status").string_or("error");
        if (auto error_it = verification.as_object().find("error"); error_it != verification.as_object().end()) {
            object["error"] = error_it->second;
        } else {
            object.erase("error");
        }
    } else {
        object["status"] = crypto_read.as_object().at("status").string_or("blocked");
        if (auto reason_it = crypto_read.as_object().find("blocked_reason"); reason_it != crypto_read.as_object().end()) {
            object["blocked_reason"] = reason_it->second;
        }
        if (auto error_it = crypto_read.as_object().find("error"); error_it != crypto_read.as_object().end()) {
            object["error"] = error_it->second;
        }
    }
    return bridge;
}

auto combined_command_output(ExternalCommandResult const &command) -> std::string{
    std::string combined = command.stdout_text;
    combined.push_back('\n');
    combined += command.stderr_text;
    return combined;
}

auto helper_command_json(std::string const &executable,
                         std::vector<std::string> const &arguments,
                         ExternalCommandResult const &command) -> JsonValue{
    return external_command_result_to_json(executable, arguments, command);
}

auto helper_survey_entry(std::string const &name,
                         std::string const &path,
                         std::vector<std::string> usage_arguments,
                         char const *classification_when_crypto,
                         char const *classification_without_crypto,
                         bool run_usage_probe) -> JsonValue{
    JsonValue entry = JsonValue::object();
    auto &root = entry.as_object();
    root["name"] = name;
    root["path"] = path;
    root["path_status"] = tool_status_json(path);
    if (!std::filesystem::exists(path)) {
        root["status"] = "blocked";
        root["capability_classification"] = "helper_missing";
        return entry;
    }

    ExternalCommandResult entitlements =
        run_external_command("/usr/bin/codesign", {"--display", "--entitlements", "-", path}, std::nullopt);
    root["entitlements_probe"] =
        helper_command_json("/usr/bin/codesign", {"--display", "--entitlements", "-", path}, entitlements);
    std::string const entitlement_text = combined_command_output(entitlements);
    bool const has_crypto_io = text_contains_case_insensitive(entitlement_text, "com.apple.container.crypto.io");
    bool const has_apfs_unlock = text_contains_case_insensitive(entitlement_text, "com.apple.apfs.unlock");
    bool const has_apfs_user_client =
        text_contains_case_insensitive(entitlement_text, "AppleAPFSUserClient") ||
        text_contains_case_insensitive(entitlement_text, "com.apple.security.iokit-user-client-class");
    root["entitlement_flags"] = JsonValue::object();
    root["entitlement_flags"].as_object()["container_crypto_io"] = has_crypto_io;
    root["entitlement_flags"].as_object()["apfs_unlock"] = has_apfs_unlock;
    root["entitlement_flags"].as_object()["apple_apfs_user_client"] = has_apfs_user_client;

    ExternalCommandResult imports = run_external_command("/usr/bin/nm", {"-m", path}, std::nullopt);
    root["imports_probe"] = helper_command_json("/usr/bin/nm", {"-m", path}, imports);
    std::string const import_text = combined_command_output(imports);
    root["interesting_imports"] = matching_lines_json(
        import_text,
        {"APFSVolume", "Unlock", "VEK", "Crypto", "IOConnectCallStructMethod", "fsctl", "pread"});

    ExternalCommandResult strings = run_external_command("/usr/bin/strings", {"-a", path}, std::nullopt);
    root["strings_probe"] = helper_command_json("/usr/bin/strings", {"-a", path}, strings);
    std::string const strings_text = combined_command_output(strings);
    root["interesting_strings"] = matching_lines_json(
        strings_text,
        {"usage", "slurp", "fsroot", "metadata", "encrypted", "crypto", "unlock", "APFSVolume", "storagekitd.dm"});
    root["static_usage_hint_lines"] = matching_lines_json(
        strings_text,
        {"Usage:", "  -d :", "  -o :", "  -g :", "  -G :", "  -r :", "  -s :", "  -v :", "  -t :", "  -T :", "  -p :", "  -U :"});
    root["mode_hint_flags"] = JsonValue::object();
    auto &mode_flags = root["mode_hint_flags"].as_object();
    mode_flags["has_volume_metadata_flag_v"] = text_contains_case_insensitive(strings_text, "  -v :");
    mode_flags["has_volume_entire_flag_t"] = text_contains_case_insensitive(strings_text, "  -t :");
    mode_flags["has_main_fs_container_flag_upper_t"] = text_contains_case_insensitive(strings_text, "  -T :");
    mode_flags["has_sparse_dmg_flag_g"] = text_contains_case_insensitive(strings_text, "  -g :");
    mode_flags["has_existing_sparse_dmg_flag_upper_g"] = text_contains_case_insensitive(strings_text, "  -G :");
    mode_flags["has_raw_output_flag_r"] = text_contains_case_insensitive(strings_text, "  -r :");
    mode_flags["has_stdout_flag_s"] = text_contains_case_insensitive(strings_text, "  -s :");
    mode_flags["has_unknown_password_passthrough_flag_upper_u"] = text_contains_case_insensitive(strings_text, "  -U :");

    if (run_usage_probe && (!usage_arguments.empty() || name == "slurpAPFSMeta" || name == "fsck_apfs")) {
        ExternalCommandResult usage = run_external_command(path, usage_arguments, std::nullopt);
        root["usage_probe"] = helper_command_json(path, usage_arguments, usage);
        root["usage_summary"] = matching_lines_json(
            combined_command_output(usage),
            {"usage", "-v", "-t", "-T", "-p", "-r", "-F", "encrypted", "metadata", "slurp"});
    }

    root["status"] = "ok";
    if (has_crypto_io) {
        root["capability_classification"] = classification_when_crypto;
    } else {
        root["capability_classification"] = classification_without_crypto;
    }
    return entry;
}

auto run_encrypted_helper_path_survey(std::string const &device_name,
                                      std::string const &password_literal,
                                      bool password_literal_provided) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedHelperPathSurvey);
    root["target_api"] = "APFSVolumeUnlockUnlockRecordWithOptions";
    root["device"] = device_name;
    if (password_literal_provided) {
        root["password_literal"] = password_literal;
        root["password_length"] = static_cast<long long>(password_literal.size());
    }
    root["safety_boundary"] =
        "read-only helper reconnaissance; helper binaries are queried for signatures, imports, strings, and usage only";

    JsonValue helpers = JsonValue::array();
    helpers.as_array().push_back(helper_survey_entry(
        "slurpAPFSMeta",
        std::string(kSlurpApfsMetaPath),
        {},
        "decrypted_metadata_output_candidate",
        "metadata_helper_without_crypto_io_entitlement"));
    helpers.as_array().push_back(helper_survey_entry(
        "fsck_apfs",
        std::string(kFsckApfsPath),
        {},
        "encrypted_volume_crypto_oracle",
        "fsck_without_crypto_io_entitlement"));
    helpers.as_array().push_back(helper_survey_entry(
        "storagekitd",
        std::string(kStorageKitdPath),
        {},
        "unexpected_storagekitd_crypto_io_candidate",
        "unlock_state_xpc_candidate_no_metadata_crypto_io"));
    helpers.as_array().push_back(helper_survey_entry(
        "apfsd",
        std::string(kApfsdPath),
        {},
        "unexpected_apfsd_crypto_io_candidate",
        "crypto_state_stats_candidate_no_metadata_output"));
    root["helpers"] = std::move(helpers);

    root["status"] = "ok";
    root["summary"] = JsonValue::object();
    root["summary"].as_object()["preferred_metadata_path"] = "slurpAPFSMeta";
    root["summary"].as_object()["fsck_role"] = "verification_oracle_only";
    root["summary"].as_object()["storagekitd_role"] = "unlock_and_crypto_user_management_only";
    root["summary"].as_object()["apfsd_role"] = "stats_and_crypto_state_observation_only";
    return result;
}


}  // namespace apfs_poc::probe_internal
