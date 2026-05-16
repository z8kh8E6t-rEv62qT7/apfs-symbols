#include "probe_util.h"

#include <mach-o/dyld.h>
#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits.h>
#include <sstream>
#include <vector>

namespace apfs_poc {

auto now_epoch_seconds() -> long long {
    auto const now = std::chrono::system_clock::now();
    auto const seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    return seconds.time_since_epoch().count();
}

auto ensure_artifact_directory(std::string const &path) -> void {
    std::filesystem::create_directories(path);
}

auto write_artifact(std::string const &directory,
                    std::string const &file_name,
                    JsonValue const &payload) -> std::string {
    ensure_artifact_directory(directory);
    std::filesystem::path output_path = std::filesystem::path(directory) / file_name;
    std::ofstream stream(output_path);
    stream << payload.to_string() << '\n';
    return output_path.string();
}

auto path_status_json(std::string const &path) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = path;
    object["exists"] = std::filesystem::exists(path);
    object["is_symlink"] = std::filesystem::is_symlink(path);
    std::error_code ec;
    std::filesystem::path symlink_target = std::filesystem::read_symlink(path, ec);
    if (!ec) {
        object["symlink_target"] = symlink_target.string();
    }

    char resolved[PATH_MAX] = {};
    if (realpath(path.c_str(), resolved) != nullptr) {
        object["realpath_succeeded"] = true;
        object["resolved_path"] = std::string(resolved);
        object["resolved_exists"] = std::filesystem::exists(resolved);
    } else {
        object["realpath_succeeded"] = false;
        object["realpath_error"] = std::string(std::strerror(errno));
    }

    return json;
}

auto tool_status_json(std::string const &path) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["path"] = path;
    object["exists"] = std::filesystem::exists(path);
    bool const executable = (access(path.c_str(), X_OK) == 0);
    object["executable"] = executable;
    if (!std::filesystem::exists(path)) {
        object["blocked_reason"] = "tool missing";
    } else if (!executable) {
        object["blocked_reason"] = std::string(std::strerror(errno));
    }
    return json;
}

auto current_executable_path() -> std::string {
    uint32_t buffer_size = 0;
    _NSGetExecutablePath(nullptr, &buffer_size);
    std::vector<char> buffer(buffer_size + 1, '\0');
    if (_NSGetExecutablePath(buffer.data(), &buffer_size) != 0) {
        return {};
    }
    return std::filesystem::weakly_canonical(buffer.data()).string();
}

auto hex_address(std::uintptr_t value) -> std::string {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::setw(sizeof(std::uintptr_t) * 2) << std::setfill('0') << value;
    return stream.str();
}

auto pointer_json(void const *pointer) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    std::uintptr_t const raw = reinterpret_cast<std::uintptr_t>(pointer);
    object["is_null"] = (pointer == nullptr);
    object["address_hex"] = hex_address(raw);
    object["address_value"] = static_cast<long long>(raw);
    return json;
}

auto signal_name(int signal_number) -> std::string {
    switch (signal_number) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGTRAP:
            return "SIGTRAP";
        case SIGABRT:
            return "SIGABRT";
        case SIGBUS:
            return "SIGBUS";
        case SIGILL:
            return "SIGILL";
        default:
            return {};
    }
}

auto read_text_file(std::filesystem::path const &path,
                    std::string &error) -> std::optional<std::string> {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "failed to open file";
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!stream.good() && !stream.eof()) {
        error = "failed to read file";
        return std::nullopt;
    }
    return buffer.str();
}

auto json_string_field(JsonValue const &value,
                       char const *field,
                       std::string fallback) -> std::string {
    auto const &object = value.as_object();
    auto it = object.find(field);
    return it == object.end() ? fallback : it->second.string_or(fallback);
}

auto json_int_field(JsonValue const &value, char const *field, long long fallback) -> long long {
    auto const &object = value.as_object();
    auto it = object.find(field);
    return it == object.end() ? fallback : it->second.int_or(fallback);
}

}  // namespace apfs_poc
