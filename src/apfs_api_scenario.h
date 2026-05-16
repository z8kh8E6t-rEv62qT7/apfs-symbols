#pragma once

#include <optional>
#include <string>

namespace apfs_poc {

enum class ApfsApiScenario {
    StreamCreate,
    StreamRestore,
    VolumeCreateFsIndexDryRun,
    VolumeInfoCfStringReadonly,
    VolumePayloadGetCapture,
    VolumeVekStateReadonly,
    VolumeUnlockDryRun,
    VolumeUnlockRecordReadonly,
    VolumeUnlockRecordStateReadonly,
    VolumeUnlockLiveProbe,
    EncryptedRootTreeLiveBridge,
    EncryptedHelperPathSurvey,
    EncryptedRootTreeSlurpHelperProbe,
    EncryptedRootTreeSlurpVHelperProbe,
    EncryptedRootTreeSlurpTHelperProbe,
    EncryptedRootTreeSlurpTHelperProbeAllowUnknown,
    EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown,
    EncryptedRootTreeSlurpStdoutRecon,
    EncryptedRootTreeSlurpGHelperProbe,
    EncryptedRootTreeSlurpUpperGHelperProbe,
    EncryptedRootTreeSlurpGHelperProbeAllowUnknown,
    EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown,
    EncryptedRootTreeSlurpStdoutLowerTRecon,
    EncryptedRootTreeSlurpStdoutUpperTRecon,
    EncryptedRootTreeSlurpRawOutputRecon,
    EncryptedRootTreeSlurpTAddressStudy,
    EncryptedRootTreeSlurpTUnknownFsrootIndexBuild,
    EncryptedRootTreeSlurpTUnknownFsrootCurrentView,
    EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy,
    EncryptedRootTreeSlurpTFsrootIndexBuild,
    EncryptedRootTreeSlurpTFsrootLeafHarvest,
    EncryptedRootTreeSlurpTFsrootLeafProvenance,
    EncryptedRootTreeSlurpTFsrootCurrentView,
    EncryptedRootTreeSlurpLowerTHelperProbe,
    EncryptedRootTreeSlurpLowerTFsrootIndexBuild,
    EncryptedRootTreeSlurpLowerTFsrootLeafHarvest,
    EncryptedRootTreeSlurpLowerTFsrootLeafProvenance,
    EncryptedRootTreeSlurpLowerTFsrootCurrentView,
    EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy,
    EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild,
    EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView,
    EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy,
    EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy,
    EncryptedRootTreeSlurpSourcePathSurvey,
    EncryptedRootTreeSlurpFsrootCrossSourceStudy,
    EncryptedRootTreeSlurpAcquisitionCrossSourceStudy,
    EncryptedVolumeDirectoryStructure,
    EncryptedRootTreeFsckOracle,
    FirmlinkReadonlyDryRun,
};

auto apfs_api_scenario_name(ApfsApiScenario scenario) -> char const *;
auto parse_apfs_api_scenario(std::string const &name) -> std::optional<ApfsApiScenario>;
auto apfs_api_scenario_matches_unlock_with_options(ApfsApiScenario scenario) -> bool;
auto apfs_api_scenario_requires_password_literal(ApfsApiScenario scenario) -> bool;
auto apfs_api_scenario_uses_encrypted_helper_hypothesis(ApfsApiScenario scenario) -> bool;

}  // namespace apfs_poc
