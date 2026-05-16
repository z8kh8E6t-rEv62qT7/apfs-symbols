#include "apfs_api_scenario.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace apfs_poc {

namespace {

struct ScenarioName {
    ApfsApiScenario scenario;
    std::string_view name;
};

template <std::size_t Size>
auto scenario_in(ApfsApiScenario scenario, std::array<ApfsApiScenario, Size> const &scenarios) -> bool {
    for (ApfsApiScenario candidate : scenarios) {
        if (candidate == scenario) {
            return true;
        }
    }
    return false;
}

constexpr std::array kScenarioNames {
    ScenarioName {ApfsApiScenario::StreamCreate, "stream-create"},
    ScenarioName {ApfsApiScenario::StreamRestore, "stream-restore"},
    ScenarioName {ApfsApiScenario::VolumeCreateFsIndexDryRun, "volume-create-fsindex-dry-run"},
    ScenarioName {ApfsApiScenario::VolumeInfoCfStringReadonly, "volume-info-cfstring-readonly"},
    ScenarioName {ApfsApiScenario::VolumePayloadGetCapture, "volume-payload-get-capture"},
    ScenarioName {ApfsApiScenario::VolumeVekStateReadonly, "volume-vek-state-readonly"},
    ScenarioName {ApfsApiScenario::VolumeUnlockDryRun, "volume-unlock-dry-run"},
    ScenarioName {ApfsApiScenario::VolumeUnlockRecordReadonly, "volume-unlock-record-readonly"},
    ScenarioName {ApfsApiScenario::VolumeUnlockRecordStateReadonly, "volume-unlock-record-state-readonly"},
    ScenarioName {ApfsApiScenario::VolumeUnlockLiveProbe, "volume-unlock-live-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeLiveBridge, "encrypted-root-tree-live-bridge"},
    ScenarioName {ApfsApiScenario::EncryptedHelperPathSurvey, "encrypted-helper-path-survey"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe, "encrypted-root-tree-slurp-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe, "encrypted-root-tree-slurp-v-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe, "encrypted-root-tree-slurp-t-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
                  "encrypted-root-tree-slurp-t-helper-probe-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
                  "encrypted-root-tree-slurp-upper-t-helper-probe-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon, "encrypted-root-tree-slurp-stdout-recon"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe, "encrypted-root-tree-slurp-g-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
                  "encrypted-root-tree-slurp-upper-g-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
                  "encrypted-root-tree-slurp-g-helper-probe-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
                  "encrypted-root-tree-slurp-upper-g-helper-probe-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
                  "encrypted-root-tree-slurp-stdout-lower-t-recon"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
                  "encrypted-root-tree-slurp-stdout-upper-t-recon"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
                  "encrypted-root-tree-slurp-raw-output-recon"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy,
                  "encrypted-root-tree-slurp-t-address-study"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
                  "encrypted-root-tree-slurp-t-fsroot-index-build-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
                  "encrypted-root-tree-slurp-t-fsroot-current-view-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
                  "encrypted-root-tree-slurp-t-fsroot-private-namespace-study-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
                  "encrypted-root-tree-slurp-t-fsroot-index-build"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest,
                  "encrypted-root-tree-slurp-t-fsroot-leaf-harvest"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance,
                  "encrypted-root-tree-slurp-t-fsroot-leaf-provenance"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
                  "encrypted-root-tree-slurp-t-fsroot-current-view"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
                  "encrypted-root-tree-slurp-lower-t-helper-probe"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
                  "encrypted-root-tree-slurp-lower-t-fsroot-index-build"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest,
                  "encrypted-root-tree-slurp-lower-t-fsroot-leaf-harvest"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance,
                  "encrypted-root-tree-slurp-lower-t-fsroot-leaf-provenance"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
                  "encrypted-root-tree-slurp-lower-t-fsroot-current-view"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
                  "encrypted-root-tree-slurp-lower-t-fsroot-private-namespace-study"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
                  "encrypted-root-tree-slurp-upper-t-fsroot-index-build-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
                  "encrypted-root-tree-slurp-upper-t-fsroot-current-view-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
                  "encrypted-root-tree-slurp-upper-t-fsroot-private-namespace-study-allow-unknown"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
                  "encrypted-root-tree-slurp-t-fsroot-private-namespace-study"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey,
                  "encrypted-root-tree-slurp-source-path-survey"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy,
                  "encrypted-root-tree-slurp-fsroot-cross-source-study"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy,
                  "encrypted-root-tree-slurp-acquisition-cross-source-study"},
    ScenarioName {ApfsApiScenario::EncryptedVolumeDirectoryStructure, "encrypted-volume-directory-structure"},
    ScenarioName {ApfsApiScenario::EncryptedRootTreeFsckOracle, "encrypted-root-tree-fsck-oracle"},
    ScenarioName {ApfsApiScenario::FirmlinkReadonlyDryRun, "firmlink-readonly-dry-run"},
};

constexpr std::array kUnlockWithOptionsScenarios {
    ApfsApiScenario::VolumeUnlockDryRun,
    ApfsApiScenario::VolumeUnlockLiveProbe,
    ApfsApiScenario::EncryptedRootTreeLiveBridge,
    ApfsApiScenario::EncryptedHelperPathSurvey,
    ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey,
    ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy,
    ApfsApiScenario::EncryptedVolumeDirectoryStructure,
    ApfsApiScenario::EncryptedRootTreeFsckOracle,
};

constexpr std::array kPasswordRequiredScenarios {
    ApfsApiScenario::VolumeUnlockLiveProbe,
    ApfsApiScenario::EncryptedRootTreeLiveBridge,
    ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeFsckOracle,
};

constexpr std::array kEncryptedHelperHypothesisScenarios {
    ApfsApiScenario::EncryptedHelperPathSurvey,
    ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon,
    ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
    ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey,
    ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy,
    ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy,
    ApfsApiScenario::EncryptedVolumeDirectoryStructure,
    ApfsApiScenario::EncryptedRootTreeFsckOracle,
};

}  // namespace

auto apfs_api_scenario_name(ApfsApiScenario scenario) -> char const * {
    for (ScenarioName const &entry : kScenarioNames) {
        if (entry.scenario == scenario) {
            return entry.name.data();
        }
    }
    return "unknown";
}

auto parse_apfs_api_scenario(std::string const &name) -> std::optional<ApfsApiScenario> {
    for (ScenarioName const &entry : kScenarioNames) {
        if (entry.name == name) {
            return entry.scenario;
        }
    }
    return std::nullopt;
}

auto apfs_api_scenario_matches_unlock_with_options(ApfsApiScenario scenario) -> bool {
    return scenario_in(scenario, kUnlockWithOptionsScenarios);
}

auto apfs_api_scenario_requires_password_literal(ApfsApiScenario scenario) -> bool {
    return scenario_in(scenario, kPasswordRequiredScenarios);
}

auto apfs_api_scenario_uses_encrypted_helper_hypothesis(ApfsApiScenario scenario) -> bool {
    return scenario_in(scenario, kEncryptedHelperHypothesisScenarios);
}

}  // namespace apfs_poc
