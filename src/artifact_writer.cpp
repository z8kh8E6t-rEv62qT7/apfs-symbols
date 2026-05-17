#include "artifact_writer.h"

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace apfs_poc {

auto ensure_artifact_directory(std::string const &directory) -> void {
    std::filesystem::create_directories(directory);
}

auto artifact_path_for(std::string const &directory, std::string const &file_name) -> std::string {
    return (std::filesystem::path(directory) / file_name).string();
}

auto write_json_artifact(std::string const &directory,
                         std::string const &file_name,
                         JsonValue const &payload) -> std::string {
    ensure_artifact_directory(directory);
    std::filesystem::path const output_path = std::filesystem::path(directory) / file_name;
    std::filesystem::path temp_path = output_path;
    temp_path += ".tmp." + std::to_string(getpid());

    {
        std::ofstream stream(temp_path, std::ios::binary);
        stream << payload.to_string() << '\n';
        stream.close();
        if (!stream) {
            std::error_code remove_error;
            std::filesystem::remove(temp_path, remove_error);
            throw std::runtime_error("failed to write artifact: " + temp_path.string());
        }
    }

    std::error_code rename_error;
    std::filesystem::rename(temp_path, output_path, rename_error);
    if (rename_error) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        throw std::runtime_error("failed to publish artifact: " + output_path.string());
    }
    return output_path.string();
}

auto stamp_and_write_json_artifact(JsonValue &payload,
                                   std::string const &directory,
                                   std::string const &file_name) -> std::string {
    std::string const artifact_path = artifact_path_for(directory, file_name);
    payload.as_object()["artifact_path"] = artifact_path;
    return write_json_artifact(directory, file_name, payload);
}

}  // namespace apfs_poc
