#include "external_command.h"

#include <sys/select.h>
#include <sys/wait.h>

#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

namespace apfs_poc {

namespace {

auto append_capped(std::string &destination,
                   char const *buffer,
                   std::size_t length,
                   std::size_t capture_limit,
                   std::size_t &total_bytes,
                   bool &truncated) -> void {
    total_bytes += length;
    if (destination.size() >= capture_limit) {
        truncated = true;
        return;
    }
    std::size_t const remaining = capture_limit - destination.size();
    std::size_t const to_append = std::min<std::size_t>(remaining, length);
    destination.append(buffer, to_append);
    if (to_append < length) {
        truncated = true;
    }
}

}  // namespace

auto external_command_result_to_json(std::string const &executable,
                                     std::vector<std::string> const &arguments,
                                     ExternalCommandResult const &command) -> JsonValue {
    constexpr std::size_t kPreviewLimit = 8192;
    auto preview = [kPreviewLimit](std::string const &value) {
        return value.substr(0, std::min<std::size_t>(value.size(), kPreviewLimit));
    };

    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["executable"] = executable;
    JsonValue argv = JsonValue::array();
    argv.as_array().push_back(executable);
    for (std::string const &argument : arguments) {
        argv.as_array().push_back(argument);
    }
    object["argv"] = std::move(argv);
    object["status"] = command.error.empty() ? "ok" : "error";
    if (!command.error.empty()) {
        object["error"] = command.error;
    }
    object["exited"] = command.exited;
    if (command.exited) {
        object["exit_code"] = static_cast<long long>(command.exit_code);
    }
    object["signaled"] = command.signaled;
    if (command.signaled) {
        object["signal"] = static_cast<long long>(command.signal_number);
    }
    object["timed_out"] = command.timed_out;
    object["terminated"] = command.terminated;
    object["killed"] = command.killed;
    if (command.timeout_seconds > 0) {
        object["timeout_seconds"] = command.timeout_seconds;
    }
    object["stdout_bytes"] = static_cast<long long>(command.stdout_bytes);
    object["stderr_bytes"] = static_cast<long long>(command.stderr_bytes);
    object["stdout_truncated"] = command.stdout_truncated;
    object["stderr_truncated"] = command.stderr_truncated;
    object["stdout_preview"] = preview(command.stdout_text);
    object["stderr_preview"] = preview(command.stderr_text);
    object["stdout_preview_truncated"] = command.stdout_text.size() > kPreviewLimit || command.stdout_truncated;
    object["stderr_preview_truncated"] = command.stderr_text.size() > kPreviewLimit || command.stderr_truncated;
    return json;
}

auto run_external_command(std::string const &executable,
                          std::vector<std::string> arguments,
                          std::optional<std::string> const &stdin_data,
                          std::optional<std::string> const &preserved_fd_data,
                          std::string const &preserved_fd_placeholder,
                          std::size_t capture_limit,
                          std::optional<std::chrono::seconds> timeout,
                          std::function<void(char const *, std::size_t)> const *stdout_observer)
    -> ExternalCommandResult {
    ExternalCommandResult result;
    if (timeout.has_value()) {
        result.timeout_seconds = timeout->count();
    }

    int stdout_pipe[2] = {-1, -1};
    int stderr_pipe[2] = {-1, -1};
    int stdin_pipe[2] = {-1, -1};
    int preserved_pipe[2] = {-1, -1};
    auto close_pair = [](int (&pipe_fds)[2]) {
        if (pipe_fds[0] >= 0) {
            close(pipe_fds[0]);
            pipe_fds[0] = -1;
        }
        if (pipe_fds[1] >= 0) {
            close(pipe_fds[1]);
            pipe_fds[1] = -1;
        }
    };

    if (pipe(stdout_pipe) != 0 || pipe(stderr_pipe) != 0 ||
        (stdin_data.has_value() && pipe(stdin_pipe) != 0) ||
        (preserved_fd_data.has_value() && pipe(preserved_pipe) != 0)) {
        result.error = std::string("pipe failed: ") + std::strerror(errno);
        close_pair(stdout_pipe);
        close_pair(stderr_pipe);
        close_pair(stdin_pipe);
        close_pair(preserved_pipe);
        return result;
    }

    if (preserved_fd_data.has_value()) {
        std::string const fd_string = std::to_string(preserved_pipe[0]);
        for (std::string &argument : arguments) {
            if (argument == preserved_fd_placeholder) {
                argument = fd_string;
            }
        }
    }

    pid_t const child = fork();
    if (child < 0) {
        result.error = std::string("fork failed: ") + std::strerror(errno);
        close_pair(stdout_pipe);
        close_pair(stderr_pipe);
        close_pair(stdin_pipe);
        close_pair(preserved_pipe);
        return result;
    }

    if (child == 0) {
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[0]);
        close(stderr_pipe[1]);

        if (stdin_data.has_value()) {
            dup2(stdin_pipe[0], STDIN_FILENO);
            close(stdin_pipe[0]);
            close(stdin_pipe[1]);
        } else {
            int const dev_null = open("/dev/null", O_RDONLY);
            if (dev_null >= 0) {
                dup2(dev_null, STDIN_FILENO);
                close(dev_null);
            }
        }

        if (preserved_fd_data.has_value()) {
            close(preserved_pipe[1]);
        }

        std::vector<std::string> argv_strings;
        argv_strings.reserve(arguments.size() + 1);
        argv_strings.push_back(executable);
        for (std::string const &argument : arguments) {
            argv_strings.push_back(argument);
        }

        std::vector<char *> argv;
        argv.reserve(argv_strings.size() + 1);
        for (std::string &argument : argv_strings) {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        execv(executable.c_str(), argv.data());
        std::fprintf(stderr, "execv failed for %s: %s\n", executable.c_str(), std::strerror(errno));
        _exit(127);
    }

    close(stdout_pipe[1]);
    stdout_pipe[1] = -1;
    close(stderr_pipe[1]);
    stderr_pipe[1] = -1;
    if (stdin_data.has_value()) {
        close(stdin_pipe[0]);
        stdin_pipe[0] = -1;
        if (!stdin_data->empty()) {
            (void)write(stdin_pipe[1], stdin_data->data(), stdin_data->size());
        }
        close(stdin_pipe[1]);
        stdin_pipe[1] = -1;
    }
    if (preserved_fd_data.has_value()) {
        close(preserved_pipe[0]);
        preserved_pipe[0] = -1;
        if (!preserved_fd_data->empty()) {
            (void)write(preserved_pipe[1], preserved_fd_data->data(), preserved_fd_data->size());
        }
        close(preserved_pipe[1]);
        preserved_pipe[1] = -1;
    }

    auto record_wait_status = [&result](int wait_status) {
        if (WIFEXITED(wait_status)) {
            result.exited = true;
            result.exit_code = WEXITSTATUS(wait_status);
        } else if (WIFSIGNALED(wait_status)) {
            result.signaled = true;
            result.signal_number = WTERMSIG(wait_status);
        }
    };

    bool stdout_open = stdout_pipe[0] >= 0;
    bool stderr_open = stderr_pipe[0] >= 0;
    bool child_reaped = false;
    bool sigterm_sent = false;
    bool sigkill_sent = false;
    auto const start_time = std::chrono::steady_clock::now();
    auto const timeout_deadline = timeout.has_value()
        ? start_time + *timeout
        : std::chrono::steady_clock::time_point::max();
    auto sigterm_deadline = std::chrono::steady_clock::time_point::max();

    while (stdout_open || stderr_open || !child_reaped) {
        if (!child_reaped) {
            int wait_status = 0;
            pid_t const waited = waitpid(child, &wait_status, WNOHANG);
            if (waited == child) {
                record_wait_status(wait_status);
                child_reaped = true;
            } else if (waited < 0 && errno != EINTR) {
                result.error = std::string("waitpid failed: ") + std::strerror(errno);
                child_reaped = true;
            }
        }

        auto const now = std::chrono::steady_clock::now();
        if (!child_reaped && timeout.has_value() && now >= timeout_deadline && !sigterm_sent) {
            result.timed_out = true;
            result.terminated = true;
            kill(child, SIGTERM);
            sigterm_sent = true;
            sigterm_deadline = now + std::chrono::seconds(3);
        }
        if (!child_reaped && sigterm_sent && now >= sigterm_deadline && !sigkill_sent) {
            result.killed = true;
            kill(child, SIGKILL);
            sigkill_sent = true;
        }

        if (!stdout_open && !stderr_open) {
            if (child_reaped) {
                break;
            }
            usleep(50 * 1000);
            continue;
        }

        fd_set read_set;
        FD_ZERO(&read_set);
        int max_fd = -1;
        if (stdout_open) {
            FD_SET(stdout_pipe[0], &read_set);
            max_fd = std::max(max_fd, stdout_pipe[0]);
        }
        if (stderr_open) {
            FD_SET(stderr_pipe[0], &read_set);
            max_fd = std::max(max_fd, stderr_pipe[0]);
        }
        timeval select_timeout {};
        timeval *select_timeout_ptr = nullptr;
        if (timeout.has_value() || sigterm_sent) {
            select_timeout.tv_sec = 0;
            select_timeout.tv_usec = 250 * 1000;
            select_timeout_ptr = &select_timeout;
        }
        int const selected = select(max_fd + 1, &read_set, nullptr, nullptr, select_timeout_ptr);
        if (selected < 0) {
            if (errno == EINTR) {
                continue;
            }
            result.error = std::string("select failed: ") + std::strerror(errno);
            break;
        }
        if (selected == 0) {
            continue;
        }

        char buffer[8192] = {};
        if (stdout_open && FD_ISSET(stdout_pipe[0], &read_set)) {
            ssize_t const bytes_read = read(stdout_pipe[0], buffer, sizeof(buffer));
            if (bytes_read > 0) {
                if (stdout_observer != nullptr) {
                    (*stdout_observer)(buffer, static_cast<std::size_t>(bytes_read));
                }
                append_capped(result.stdout_text,
                              buffer,
                              static_cast<std::size_t>(bytes_read),
                              capture_limit,
                              result.stdout_bytes,
                              result.stdout_truncated);
            } else {
                close(stdout_pipe[0]);
                stdout_pipe[0] = -1;
                stdout_open = false;
            }
        }
        if (stderr_open && FD_ISSET(stderr_pipe[0], &read_set)) {
            ssize_t const bytes_read = read(stderr_pipe[0], buffer, sizeof(buffer));
            if (bytes_read > 0) {
                append_capped(result.stderr_text,
                              buffer,
                              static_cast<std::size_t>(bytes_read),
                              capture_limit,
                              result.stderr_bytes,
                              result.stderr_truncated);
            } else {
                close(stderr_pipe[0]);
                stderr_pipe[0] = -1;
                stderr_open = false;
            }
        }
    }

    close_pair(stdout_pipe);
    close_pair(stderr_pipe);
    close_pair(stdin_pipe);
    close_pair(preserved_pipe);

    if (!child_reaped) {
        int wait_status = 0;
        if (waitpid(child, &wait_status, 0) < 0) {
            result.error = std::string("waitpid failed: ") + std::strerror(errno);
            return result;
        }
        record_wait_status(wait_status);
    }
    return result;
}

}  // namespace apfs_poc
