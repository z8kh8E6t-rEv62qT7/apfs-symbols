#pragma once

#include "apfs_api_scenario.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace apfs_poc {

enum class SlurpAcquireMode {
    V,
    UpperT,
    LowerT,
    UpperTAllowUnknown,
    LowerTAllowUnknown,
    StdoutV,
    StdoutUpperT,
    StdoutLowerT,
    GUpperT,
    GLowerT,
    GUpperTAllowUnknown,
    GLowerTAllowUnknown,
    RawOutputRecon,
};

enum class SlurpAnalyzeSource {
    V,
    UpperT,
    LowerT,
    UpperTAllowUnknown,
    LowerTAllowUnknown,
    Auto,
};

enum class SlurpAnalyzeTask {
    AddressStudy,
    IndexBuild,
    LeafHarvest,
    Provenance,
    CurrentView,
    PrivateNamespace,
    CrossSource,
    AcquisitionCrossSource,
    DirectoryStructure,
};

enum class DirectoryStructureSourcePreference {
    Auto,
    UpperT,
    LowerT,
};

struct SlurpAcquireDescriptor {
    SlurpAcquireMode mode;
    std::string_view cli_name;
    std::string_view label;
    std::string_view mode_flag;
    ApfsApiScenario legacy_scenario;
    bool requires_password = true;
    bool supports_fsroot_analysis = false;
    std::optional<SlurpAnalyzeSource> related_source;
};

struct SlurpAnalyzeSourceDescriptor {
    SlurpAnalyzeSource source;
    std::string_view cli_name;
    std::string_view key;
    std::string_view label;
    std::string_view mode_flag;
    std::optional<ApfsApiScenario> helper_scenario;
    std::optional<ApfsApiScenario> index_scenario;
    std::optional<ApfsApiScenario> current_view_scenario;
    std::optional<ApfsApiScenario> private_namespace_scenario;
    bool supports_leaf_harvest = false;
    bool supports_provenance = false;
    bool supports_directory_structure = false;
    bool appears_in_cross_source = false;
};

struct SlurpAnalyzeTaskDescriptor {
    SlurpAnalyzeTask task;
    std::string_view cli_name;
    std::optional<SlurpAnalyzeSource> auto_default_source;
};

struct SlurpAnalysisRouteDescriptor {
    SlurpAnalyzeSource source;
    SlurpAnalyzeTask task;
    ApfsApiScenario legacy_scenario;
};

auto parse_slurp_acquire_mode(std::string const &name) -> std::optional<SlurpAcquireMode>;
auto slurp_acquire_mode_name(SlurpAcquireMode mode) -> char const *;
auto parse_slurp_analyze_source(std::string const &name) -> std::optional<SlurpAnalyzeSource>;
auto slurp_analyze_source_name(SlurpAnalyzeSource source) -> char const *;
auto parse_slurp_analyze_task(std::string const &name) -> std::optional<SlurpAnalyzeTask>;
auto slurp_analyze_task_name(SlurpAnalyzeTask task) -> char const *;

auto find_slurp_acquire_descriptor(SlurpAcquireMode mode) -> SlurpAcquireDescriptor const *;
auto find_slurp_analyze_source_descriptor(SlurpAnalyzeSource source) -> SlurpAnalyzeSourceDescriptor const *;
auto find_slurp_analyze_task_descriptor(SlurpAnalyzeTask task) -> SlurpAnalyzeTaskDescriptor const *;
auto find_slurp_analysis_route(SlurpAnalyzeSource source,
                               SlurpAnalyzeTask task) -> SlurpAnalysisRouteDescriptor const *;

auto slurp_acquire_descriptors() -> std::span<SlurpAcquireDescriptor const>;
auto slurp_analyze_source_descriptors() -> std::span<SlurpAnalyzeSourceDescriptor const>;
auto slurp_analyze_task_descriptors() -> std::span<SlurpAnalyzeTaskDescriptor const>;

auto slurp_analyze_effective_source(SlurpAnalyzeSource requested_source,
                                    SlurpAnalyzeTask task) -> std::optional<SlurpAnalyzeSource>;
auto slurp_source_supports_task(SlurpAnalyzeSource source, SlurpAnalyzeTask task) -> bool;
auto slurp_directory_structure_source_preference(SlurpAnalyzeSource source)
    -> std::optional<DirectoryStructureSourcePreference>;
auto slurp_public_replacement_command(std::string const &api_name,
                                      std::string const &device_name,
                                      ApfsApiScenario legacy_scenario) -> std::optional<std::string>;

}  // namespace apfs_poc
