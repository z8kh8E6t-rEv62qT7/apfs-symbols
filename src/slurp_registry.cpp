#include "slurp_registry.h"

#include <array>

namespace apfs_poc {

namespace {

constexpr std::array kSlurpAcquireDescriptors {
    SlurpAcquireDescriptor {
        SlurpAcquireMode::V, "v", "slurp -v", "-v",
        ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe, true, false, SlurpAnalyzeSource::V},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::UpperT, "upper-t", "slurp -T", "-T",
        ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe, true, true, SlurpAnalyzeSource::UpperT},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::LowerT, "lower-t", "slurp -t", "-t",
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe, true, true, SlurpAnalyzeSource::LowerT},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::UpperTAllowUnknown, "upper-t-allow-unknown", "slurp -T + -U", "-T -U",
        ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown, true, true,
        SlurpAnalyzeSource::UpperTAllowUnknown},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::LowerTAllowUnknown, "lower-t-allow-unknown", "slurp -t + -U", "-t -U",
        ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown, true, true,
        SlurpAnalyzeSource::LowerTAllowUnknown},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::StdoutV, "stdout-v", "slurp -v -s", "-v -s",
        ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon, true, false, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::StdoutUpperT, "stdout-upper-t", "slurp -T -s", "-T -s",
        ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon, true, false, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::StdoutLowerT, "stdout-lower-t", "slurp -t -s", "-t -s",
        ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon, true, false, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::GUpperT, "g-upper-t", "slurp -T -g", "-T -g",
        ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe, true, true, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::GLowerT, "g-lower-t", "slurp -t -g", "-t -g",
        ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe, true, true, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::GUpperTAllowUnknown, "g-upper-t-allow-unknown", "slurp -T -U -g", "-T -U -g",
        ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown, true, true, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::GLowerTAllowUnknown, "g-lower-t-allow-unknown", "slurp -t -U -g", "-t -U -g",
        ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown, true, true, std::nullopt},
    SlurpAcquireDescriptor {
        SlurpAcquireMode::RawOutputRecon, "raw-output-recon", "slurp -t -r", "-t -r",
        ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon, true, false, std::nullopt},
};

constexpr std::array kSlurpAnalyzeSourceDescriptors {
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::V, "v", "slurp_v", "slurp -v", "-v",
        ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe, std::nullopt, std::nullopt, std::nullopt,
        false, false, false, true},
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::UpperT, "upper-t", "slurp_upper_t", "slurp -T", "-T",
        ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
        ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
        ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
        ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
        true, true, true, true},
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::LowerT, "lower-t", "slurp_lower_t", "slurp -t", "-t",
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
        ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
        true, true, true, true},
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::UpperTAllowUnknown, "upper-t-allow-unknown", "slurp_upper_t_unknown", "slurp -T + -U",
        "-T -U",
        ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
        ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
        ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
        ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
        false, false, false, true},
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::LowerTAllowUnknown, "lower-t-allow-unknown", "slurp_lower_t_unknown", "slurp -t + -U",
        "-t -U",
        ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
        ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
        ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
        ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
        false, false, false, true},
    SlurpAnalyzeSourceDescriptor {
        SlurpAnalyzeSource::Auto, "auto", "slurp_auto", "slurp auto", "auto",
        std::nullopt, std::nullopt, std::nullopt, std::nullopt,
        false, false, true, false},
};

constexpr std::array kSlurpAnalyzeTaskDescriptors {
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::AddressStudy, "address-study", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::IndexBuild, "index-build", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::LeafHarvest, "leaf-harvest", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::Provenance, "provenance", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::CurrentView, "current-view", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::PrivateNamespace, "private-namespace", SlurpAnalyzeSource::UpperT},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::CrossSource, "cross-source", std::nullopt},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::AcquisitionCrossSource, "acquisition-cross-source", std::nullopt},
    SlurpAnalyzeTaskDescriptor {SlurpAnalyzeTask::DirectoryStructure, "directory-structure", std::nullopt},
};

constexpr std::array kSlurpAnalysisRoutes {
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::AddressStudy,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::IndexBuild,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::LeafHarvest,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::Provenance,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::CurrentView,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::PrivateNamespace,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::IndexBuild,
                                  ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::LeafHarvest,
                                  ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::Provenance,
                                  ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::CurrentView,
                                  ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::PrivateNamespace,
                                  ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperTAllowUnknown, SlurpAnalyzeTask::IndexBuild,
                                  ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperTAllowUnknown, SlurpAnalyzeTask::CurrentView,
                                  ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperTAllowUnknown, SlurpAnalyzeTask::PrivateNamespace,
                                  ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerTAllowUnknown, SlurpAnalyzeTask::IndexBuild,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerTAllowUnknown, SlurpAnalyzeTask::CurrentView,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerTAllowUnknown, SlurpAnalyzeTask::PrivateNamespace,
                                  ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::Auto, SlurpAnalyzeTask::CrossSource,
                                  ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::Auto, SlurpAnalyzeTask::AcquisitionCrossSource,
                                  ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::Auto, SlurpAnalyzeTask::DirectoryStructure,
                                  ApfsApiScenario::EncryptedVolumeDirectoryStructure},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::UpperT, SlurpAnalyzeTask::DirectoryStructure,
                                  ApfsApiScenario::EncryptedVolumeDirectoryStructure},
    SlurpAnalysisRouteDescriptor {SlurpAnalyzeSource::LowerT, SlurpAnalyzeTask::DirectoryStructure,
                                  ApfsApiScenario::EncryptedVolumeDirectoryStructure},
};

auto slurp_source_descriptor_matches_cli_name(SlurpAnalyzeSourceDescriptor const &descriptor,
                                              std::string_view cli_name) -> bool {
    return descriptor.cli_name == cli_name;
}

auto slurp_acquire_descriptor_matches_cli_name(SlurpAcquireDescriptor const &descriptor,
                                               std::string_view cli_name) -> bool {
    return descriptor.cli_name == cli_name;
}

auto slurp_task_descriptor_matches_cli_name(SlurpAnalyzeTaskDescriptor const &descriptor,
                                            std::string_view cli_name) -> bool {
    return descriptor.cli_name == cli_name;
}

auto append_password_if_needed(std::string &command, bool requires_password) -> void {
    if (requires_password) {
        command += " --password-literal <password>";
    }
}

}  // namespace

auto parse_slurp_acquire_mode(std::string const &name) -> std::optional<SlurpAcquireMode> {
    for (auto const &descriptor : kSlurpAcquireDescriptors) {
        if (slurp_acquire_descriptor_matches_cli_name(descriptor, name)) {
            return descriptor.mode;
        }
    }
    return std::nullopt;
}

auto slurp_acquire_mode_name(SlurpAcquireMode mode) -> char const * {
    if (auto const *descriptor = find_slurp_acquire_descriptor(mode); descriptor != nullptr) {
        return descriptor->cli_name.data();
    }
    return "upper-t";
}

auto parse_slurp_analyze_source(std::string const &name) -> std::optional<SlurpAnalyzeSource> {
    for (auto const &descriptor : kSlurpAnalyzeSourceDescriptors) {
        if (slurp_source_descriptor_matches_cli_name(descriptor, name)) {
            return descriptor.source;
        }
    }
    return std::nullopt;
}

auto slurp_analyze_source_name(SlurpAnalyzeSource source) -> char const * {
    if (auto const *descriptor = find_slurp_analyze_source_descriptor(source); descriptor != nullptr) {
        return descriptor->cli_name.data();
    }
    return "auto";
}

auto parse_slurp_analyze_task(std::string const &name) -> std::optional<SlurpAnalyzeTask> {
    for (auto const &descriptor : kSlurpAnalyzeTaskDescriptors) {
        if (slurp_task_descriptor_matches_cli_name(descriptor, name)) {
            return descriptor.task;
        }
    }
    return std::nullopt;
}

auto slurp_analyze_task_name(SlurpAnalyzeTask task) -> char const * {
    if (auto const *descriptor = find_slurp_analyze_task_descriptor(task); descriptor != nullptr) {
        return descriptor->cli_name.data();
    }
    return "cross-source";
}

auto find_slurp_acquire_descriptor(SlurpAcquireMode mode) -> SlurpAcquireDescriptor const * {
    for (auto const &descriptor : kSlurpAcquireDescriptors) {
        if (descriptor.mode == mode) {
            return &descriptor;
        }
    }
    return nullptr;
}

auto find_slurp_analyze_source_descriptor(SlurpAnalyzeSource source) -> SlurpAnalyzeSourceDescriptor const * {
    for (auto const &descriptor : kSlurpAnalyzeSourceDescriptors) {
        if (descriptor.source == source) {
            return &descriptor;
        }
    }
    return nullptr;
}

auto find_slurp_analyze_task_descriptor(SlurpAnalyzeTask task) -> SlurpAnalyzeTaskDescriptor const * {
    for (auto const &descriptor : kSlurpAnalyzeTaskDescriptors) {
        if (descriptor.task == task) {
            return &descriptor;
        }
    }
    return nullptr;
}

auto find_slurp_analysis_route(SlurpAnalyzeSource source,
                               SlurpAnalyzeTask task) -> SlurpAnalysisRouteDescriptor const * {
    for (auto const &route : kSlurpAnalysisRoutes) {
        if (route.source == source && route.task == task) {
            return &route;
        }
    }
    return nullptr;
}

auto slurp_acquire_descriptors() -> std::span<SlurpAcquireDescriptor const> {
    return kSlurpAcquireDescriptors;
}

auto slurp_analyze_source_descriptors() -> std::span<SlurpAnalyzeSourceDescriptor const> {
    return kSlurpAnalyzeSourceDescriptors;
}

auto slurp_analyze_task_descriptors() -> std::span<SlurpAnalyzeTaskDescriptor const> {
    return kSlurpAnalyzeTaskDescriptors;
}

auto slurp_analyze_effective_source(SlurpAnalyzeSource requested_source,
                                    SlurpAnalyzeTask task) -> std::optional<SlurpAnalyzeSource> {
    if (requested_source != SlurpAnalyzeSource::Auto) {
        return slurp_source_supports_task(requested_source, task)
            ? std::optional<SlurpAnalyzeSource>(requested_source)
            : std::nullopt;
    }
    if (find_slurp_analysis_route(SlurpAnalyzeSource::Auto, task) != nullptr) {
        return SlurpAnalyzeSource::Auto;
    }
    auto const *descriptor = find_slurp_analyze_task_descriptor(task);
    if (descriptor == nullptr || !descriptor->auto_default_source.has_value()) {
        return std::nullopt;
    }
    return descriptor->auto_default_source;
}

auto slurp_source_supports_task(SlurpAnalyzeSource source, SlurpAnalyzeTask task) -> bool {
    return find_slurp_analysis_route(source, task) != nullptr;
}

auto slurp_directory_structure_source_preference(SlurpAnalyzeSource source)
    -> std::optional<DirectoryStructureSourcePreference> {
    if (!slurp_source_supports_task(source, SlurpAnalyzeTask::DirectoryStructure)) {
        return std::nullopt;
    }
    switch (source) {
        case SlurpAnalyzeSource::Auto:
            return DirectoryStructureSourcePreference::Auto;
        case SlurpAnalyzeSource::UpperT:
            return DirectoryStructureSourcePreference::UpperT;
        case SlurpAnalyzeSource::LowerT:
            return DirectoryStructureSourcePreference::LowerT;
        case SlurpAnalyzeSource::V:
        case SlurpAnalyzeSource::UpperTAllowUnknown:
        case SlurpAnalyzeSource::LowerTAllowUnknown:
            return std::nullopt;
    }
    return std::nullopt;
}

auto slurp_public_replacement_command(std::string const &api_name,
                                      std::string const &device_name,
                                      ApfsApiScenario legacy_scenario) -> std::optional<std::string> {
    std::string const symbol = api_name.empty() ? "<symbol>" : api_name;
    std::string const device = device_name.empty() ? "<disk>" : device_name;

    if (legacy_scenario == ApfsApiScenario::EncryptedHelperPathSurvey) {
        return std::string("apfs-poc helper survey --device ") + device;
    }
    if (legacy_scenario == ApfsApiScenario::EncryptedRootTreeFsckOracle) {
        return std::string("apfs-poc helper fsck-oracle --device ") + device + " --password-literal <password>";
    }
    if (legacy_scenario == ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe) {
        return std::string("apfs-poc slurp acquire --device ") + device + " --mode v --password-literal <password>";
    }
    if (legacy_scenario == ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey) {
        return std::string("apfs-poc slurp analyze --device ") + device + " --source auto --task cross-source";
    }

    for (auto const &descriptor : kSlurpAcquireDescriptors) {
        if (descriptor.legacy_scenario == legacy_scenario) {
            std::string replacement = "apfs-poc slurp acquire --device " + device +
                                      " --mode " + std::string(descriptor.cli_name);
            append_password_if_needed(replacement, descriptor.requires_password);
            return replacement;
        }
    }

    for (auto const &route : kSlurpAnalysisRoutes) {
        if (route.legacy_scenario != legacy_scenario) {
            continue;
        }
        std::string replacement = "apfs-poc slurp analyze --device " + device +
                                  " --source " + std::string(slurp_analyze_source_name(route.source)) +
                                  " --task " + std::string(slurp_analyze_task_name(route.task));
        return replacement;
    }

    if (legacy_scenario == ApfsApiScenario::StreamCreate ||
        legacy_scenario == ApfsApiScenario::StreamRestore ||
        legacy_scenario == ApfsApiScenario::VolumeCreateFsIndexDryRun ||
        legacy_scenario == ApfsApiScenario::VolumeInfoCfStringReadonly ||
        legacy_scenario == ApfsApiScenario::VolumePayloadGetCapture ||
        legacy_scenario == ApfsApiScenario::VolumeVekStateReadonly ||
        legacy_scenario == ApfsApiScenario::VolumeUnlockDryRun ||
        legacy_scenario == ApfsApiScenario::VolumeUnlockRecordReadonly ||
        legacy_scenario == ApfsApiScenario::VolumeUnlockRecordStateReadonly ||
        legacy_scenario == ApfsApiScenario::VolumeUnlockLiveProbe ||
        legacy_scenario == ApfsApiScenario::EncryptedRootTreeLiveBridge ||
        legacy_scenario == ApfsApiScenario::FirmlinkReadonlyDryRun) {
        return std::string("apfs-poc api run --symbol ") + symbol +
               " --device " + device +
               " --scenario " + apfs_api_scenario_name(legacy_scenario);
    }

    return std::nullopt;
}

}  // namespace apfs_poc
