#pragma once

#include "json.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace apfs_poc {

inline constexpr std::size_t kExternalCaptureLimit = 256 * 1024;

struct ExternalCommandResult {
    int exit_code = -1;
    int signal_number = 0;
    bool exited = false;
    bool signaled = false;
    bool timed_out = false;
    bool terminated = false;
    bool killed = false;
    long long timeout_seconds = 0;
    std::string stdout_text;
    std::string stderr_text;
    std::size_t stdout_bytes = 0;
    std::size_t stderr_bytes = 0;
    bool stdout_truncated = false;
    bool stderr_truncated = false;
    std::string error;
};

auto external_command_result_to_json(std::string const &executable,
                                     std::vector<std::string> const &arguments,
                                     ExternalCommandResult const &command) -> JsonValue;

auto run_external_command(std::string const &executable,
                          std::vector<std::string> arguments,
                          std::optional<std::string> const &stdin_data = std::nullopt,
                          std::optional<std::string> const &preserved_fd_data = std::nullopt,
                          std::string const &preserved_fd_placeholder = "{password_fd}",
                          std::size_t capture_limit = kExternalCaptureLimit,
                          std::optional<std::chrono::seconds> timeout = std::nullopt,
                          std::function<void(char const *, std::size_t)> const *stdout_observer = nullptr)
    -> ExternalCommandResult;

}  // namespace apfs_poc
