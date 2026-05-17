#pragma once

#include "json.h"
#include "slurp_registry.h"

#include <string>

namespace apfs_poc {

struct SlurpAcquireRequest {
    std::string device_name;
    std::string artifact_directory;
    std::string password_literal;
    bool password_literal_provided = false;
    SlurpAcquireMode mode = SlurpAcquireMode::UpperT;
};

struct SlurpAnalyzeRequest {
    std::string device_name;
    std::string artifact_directory;
    SlurpAnalyzeSource source = SlurpAnalyzeSource::Auto;
    SlurpAnalyzeTask task = SlurpAnalyzeTask::CrossSource;
};

auto run_helper_survey_command(std::string const &device_name, std::string const &artifact_directory) -> JsonValue;
auto run_helper_fsck_oracle_command(std::string const &device_name,
                                    std::string const &artifact_directory,
                                    std::string const &password_literal,
                                    bool password_literal_provided) -> JsonValue;
auto run_slurp_acquire_command(SlurpAcquireRequest const &request) -> JsonValue;
auto run_slurp_analyze_command(SlurpAnalyzeRequest const &request) -> JsonValue;

}  // namespace apfs_poc
