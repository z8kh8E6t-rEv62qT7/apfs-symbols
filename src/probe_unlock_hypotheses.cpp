#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto vek_state_hypothesis_json(VekStateApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeVekStateReadonly);
    root["api"] = vek_state_api_name(api_kind);
    root["support_level"] = "readonly-callsite-recovery-from-slurpAPFSMeta";
    root["arity"] = 3;
    root["side_effect_boundary"] = "read-only isolated subprocess probe; no unlock, lock, or mutation APIs are called";
    root["callsite_evidence"] =
        "slurpAPFSMeta passes a C string device path plus two byte-sized out slots, then checks bit0(state_a) and !bit0(state_b).";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "char const *", "scenario string variants",
                      "BSD name, /dev path, and mounted path are exercised as plain C strings.");
    append_arg_layout(layout, 1, "state_a_out", "uint8_t *", "scenario byte slot",
                      "First byte-sized out parameter observed at the APFSVolumeGetVEKState callsite.");
    append_arg_layout(layout, 2, "state_b_out", "uint8_t *", "scenario byte slot",
                      "Second byte-sized out parameter observed at the APFSVolumeGetVEKState callsite.");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto unlock_record_kind_name(UnlockRecordKind kind) -> char const *{
    switch (kind) {
        case UnlockRecordKind::Null:
            return "null";
        case UnlockRecordKind::EmptyCString:
            return "empty_cstring";
        case UnlockRecordKind::ZeroUuidBytes:
            return "zero_uuid_bytes";
        case UnlockRecordKind::MountedVolumeUuidBytes:
            return "mounted_volume_uuid_bytes";
        case UnlockRecordKind::ListedUnlockRecordUuidBytes:
            return "listed_unlock_record_uuid_bytes";
        case UnlockRecordKind::RetrievedUnlockRecordBlob:
            return "retrieved_unlock_record_blob";
    }
    return "unknown";
}

auto unlock_passphrase_kind_name(UnlockPassphraseKind kind) -> char const *{
    switch (kind) {
        case UnlockPassphraseKind::Null:
            return "null";
        case UnlockPassphraseKind::EmptyCfData:
            return "empty_cfdata";
        case UnlockPassphraseKind::PasswordLiteralCfData:
            return "password_literal_cfdata";
    }
    return "unknown";
}

auto unlock_options_kind_name(UnlockOptionsKind kind) -> char const *{
    switch (kind) {
        case UnlockOptionsKind::Null:
            return "null";
        case UnlockOptionsKind::EmptyDictionary:
            return "empty_dictionary";
    }
    return "unknown";
}

auto unlock_list_output_kind_name(UnlockListOutputKind kind) -> char const *{
    switch (kind) {
        case UnlockListOutputKind::MutableArray:
            return "mutable_array";
        case UnlockListOutputKind::MutableArrayOutSlot:
            return "mutable_array_out_slot";
        case UnlockListOutputKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case UnlockListOutputKind::CfArrayOutSlot:
            return "cf_array_out_slot";
        case UnlockListOutputKind::RawOutSlot:
            return "raw_out_slot";
    }
    return "unknown";
}

auto unlock_record_arg_kind_name(UnlockRecordArgKind kind) -> char const *{
    switch (kind) {
        case UnlockRecordArgKind::ListedUuidBytes:
            return "listed_uuid_bytes";
        case UnlockRecordArgKind::ListedUuidString:
            return "listed_uuid_string";
        case UnlockRecordArgKind::ListedCfUuid:
            return "listed_cfuuid";
        case UnlockRecordArgKind::ZeroUuidBytes:
            return "zero_uuid_bytes";
    }
    return "unknown";
}

auto unlock_state_output_kind_name(UnlockStateOutputKind kind) -> char const *{
    switch (kind) {
        case UnlockStateOutputKind::ByteSlot:
            return "byte_slot";
        case UnlockStateOutputKind::U32Slot:
            return "u32_slot";
        case UnlockStateOutputKind::U64Slot:
            return "u64_slot";
        case UnlockStateOutputKind::RawOutSlot:
            return "raw_out_slot";
        case UnlockStateOutputKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case UnlockStateOutputKind::CfDictionaryOutSlot:
            return "cf_dictionary_out_slot";
    }
    return "unknown";
}

auto unlock_record_output_kind_name(UnlockRecordOutputKind kind) -> char const *{
    switch (kind) {
        case UnlockRecordOutputKind::ByteSlot:
            return "byte_slot";
        case UnlockRecordOutputKind::U32Slot:
            return "u32_slot";
        case UnlockRecordOutputKind::U64Slot:
            return "u64_slot";
        case UnlockRecordOutputKind::RawOutSlot:
            return "raw_out_slot";
        case UnlockRecordOutputKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case UnlockRecordOutputKind::CfDataOutSlot:
            return "cf_data_out_slot";
        case UnlockRecordOutputKind::CfDictionaryOutSlot:
            return "cf_dictionary_out_slot";
        case UnlockRecordOutputKind::MutableData:
            return "mutable_data";
        case UnlockRecordOutputKind::MutableDataOutSlot:
            return "mutable_data_out_slot";
    }
    return "unknown";
}

auto unlock_hypothesis_json(UnlockApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockDryRun);
    root["api"] = unlock_api_name(api_kind);
    root["support_level"] = "isolated-invalid-input-probe-from-slurpAPFSMeta-callsite";
    root["arity"] = 4;
    root["side_effect_boundary"] =
        "isolated subprocess probe that invokes the unlock API only with null, empty, or synthetic UUID-shaped placeholders; no real passphrase or unlock record is supplied";
    root["callsite_evidence"] =
        "slurpAPFSMeta appears to pass device string, a 16-byte buffer populated by uuid_copy immediately before the call, CFData(passphrase), and null options.";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "char const *", "scenario string variants",
                      "BSD name, /dev path, and mounted path are exercised as plain C strings.");
    append_arg_layout(layout, 1, "unlock_record", "16-byte UUID-like buffer, empty string, or null", "placeholder variants",
                      "Recovered from the callsite as a pointer into a 16-byte-stride buffer filled by uuid_copy.");
    append_arg_layout(layout, 2, "passphrase", "CFDataRef or null", "placeholder variants",
                      "Only null and zero-length CFData are used in this scenario.");
    append_arg_layout(layout, 3, "options", "CFDictionaryRef or null", "placeholder variants",
                      "Only null and empty dictionaries are used in this scenario.");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto unlock_record_hypothesis_json(UnlockApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordReadonly);
    root["api"] = unlock_api_name(api_kind);
    root["support_level"] = "readonly-wide-matrix";
    root["arity"] = 3;
    root["side_effect_boundary"] =
        "isolated subprocess probe that attempts to retrieve unlock-record content using discovered UUID candidates only";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "char const *", "scenario string variants",
                      "BSD name, /dev path, and mounted path are exercised as plain C strings.");
    append_arg_layout(layout, 1, "unlock_record", "UUID candidate as bytes/string/CFUUID", "discovered unlock-record UUIDs",
                      "Wide matrix includes listed UUID bytes, listed UUID strings, listed CFUUID values, and zero UUID bytes.");
    append_arg_layout(layout, 2, "output", "scalar slot, raw slot, CF out-slot, or mutable data object", "wide readonly matrix",
                      "Successful cases are serialized in full, including raw bytes when available.");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto unlock_live_hypothesis_json(UnlockApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = unlock_hypothesis_json(api_kind);
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockLiveProbe);
    root["side_effect_boundary"] =
        "isolated subprocess probe that invokes the live unlock API with a user-supplied password literal using both UUID identifiers and retrieved record blobs";
    root["password_handling"] =
        "password literal is passed into CFData and intentionally serialized into the artifact because the user explicitly requested plaintext artifact capture";
    root["matrix_shape"] = "focused dual-path: (bsd_name | device_path) x listed_uuid_bytes x (uuid_identifier | record_blob)";
    return hypothesis;
}

auto encrypted_root_tree_bridge_hypothesis_json(UnlockApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = unlock_hypothesis_json(api_kind);
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::EncryptedRootTreeLiveBridge);
    root["support_level"] = "focused-private-api-bridge-from-slurpAPFSMeta-callsite";
    root["side_effect_boundary"] =
        "isolated subprocess may invoke live unlock and crypto I/O setup only for the requested test volume";
    root["password_handling"] =
        "password literal is passed into CFData and serialized into the artifact because the user explicitly requested plaintext capture";
    root["matrix_shape"] = "focused bridge: bsd_name + listed_uuid_bytes primary, record_blob fallback only if VEK state is not usable";
    root["success_target"] = "decrypt or otherwise obtain a candidate root fsroot metadata block and validate its APFS object/B-tree header";
    return hypothesis;
}

auto encrypted_helper_path_hypothesis_json(UnlockApiKind api_kind, ApfsApiScenario scenario) -> JsonValue{
    JsonValue hypothesis = unlock_hypothesis_json(api_kind);
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(scenario);
    root["support_level"] = "apple-signed-helper-reconnaissance";
    root["side_effect_boundary"] =
        "scenario invokes only Apple-signed helper binaries or read-only metadata probes; no parse-ondisk behavior is changed";
    if (scenario == ApfsApiScenario::EncryptedHelperPathSurvey) {
        root["password_handling"] =
            "password is optional and only serialized when the user explicitly provides it for helper reconnaissance";
        root["matrix_shape"] = "readonly helper survey: entitlements, imports, usage, and capability classification";
        root["success_target"] = "classify Apple-signed APFS helper paths that can unlock or read encrypted metadata";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "focused helper probe: slurpAPFSMeta -v -p into temporary metadata output";
        root["success_target"] = "generate helper output and locate a decrypted APFS metadata block";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpVHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "matrix helper probe: slurpAPFSMeta -v -p into a dedicated temporary output directory";
        root["success_target"] = "generate a comparable -v baseline artifact for cross-source analysis";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "focused helper probe: slurpAPFSMeta -T -p into temporary metadata output";
        root["success_target"] = "generate helper output and verify whether the target encrypted fsroot root block is directly recoverable";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTHelperProbeAllowUnknown) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "matrix helper probe: slurpAPFSMeta -t -U -p into a dedicated temporary output directory";
        root["success_target"] = "test whether -U changes whole-volume helper output and downstream fsroot diagnostics";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTHelperProbeAllowUnknown) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "matrix helper probe: slurpAPFSMeta -T -U -p into a dedicated temporary output directory";
        root["success_target"] = "test whether -U changes main-fs helper output and downstream fsroot diagnostics";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutRecon) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "targeted stdout reconnaissance: slurpAPFSMeta -v -s -p with streaming frame parsing and no sparsebundle scan";
        root["success_target"] = "capture the target encrypted fsroot root-tree frame from stdout and verify its APFS object/B-tree header";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "acquisition helper probe: slurpAPFSMeta -t -g <temporary sparse image> -p";
        root["success_target"] = "test whether sparse-dmg output exposes more checksum-valid fs_tree blocks than the sparsebundle baseline";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "acquisition helper probe: slurpAPFSMeta -T -g <temporary sparse image> -p";
        root["success_target"] = "test whether main-fs sparse-dmg output changes fs_tree coverage relative to -T sparsebundle output";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpGHelperProbeAllowUnknown) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "acquisition helper probe: slurpAPFSMeta -t -U -g <temporary sparse image> -p";
        root["success_target"] = "test whether -U plus sparse-dmg output improves whole-volume fs_tree coverage";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperGHelperProbeAllowUnknown) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "acquisition helper probe: slurpAPFSMeta -T -U -g <temporary sparse image> -p";
        root["success_target"] = "test whether -U plus main-fs sparse-dmg output improves fs_tree coverage";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutLowerTRecon) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "targeted stdout reconnaissance: slurpAPFSMeta -t -s -p with streaming frame parsing and no sparsebundle scan";
        root["success_target"] = "sample whole-volume stdout frames and verify whether the target fsroot root-tree frame or fs_tree object signals appear";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpStdoutUpperTRecon) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "targeted stdout reconnaissance: slurpAPFSMeta -T -s -p with streaming frame parsing and no sparsebundle scan";
        root["success_target"] = "sample main-fs stdout frames and verify whether the target fsroot root-tree frame or fs_tree object signals appear";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpRawOutputRecon) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "safe raw-output reconnaissance: slurpAPFSMeta -t -r <private temporary file> -p; no /dev target is ever used as output";
        root["success_target"] = "test whether raw-output mode accepts a private temporary file and emits any APFS object signal";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTAddressStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T artifact and sparsebundle";
        root["matrix_shape"] = "readonly address study: reuse latest slurpAPFSMeta -T output and compare sparsebundle offsets against live APFS paddrs";
        root["success_target"] = "decide whether the sparsebundle address space still matches live container physical paddr semantics";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootIndexBuild) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t -U artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree index build: scan slurpAPFSMeta -t -U sparsebundle once and serialize reusable node/inode/drec versions";
        root["success_target"] = "persist a reusable encrypted APFS fsroot index derived from the whole-volume -t + -U helper output";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootCurrentView) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t -U artifact and sparsebundle";
        root["matrix_shape"] = "readonly current-view filter: evaluate reachable fs_tree roots from the -t + -U sparsebundle and rebuild flat paths only from leaf nodes reachable from the selected root";
        root["success_target"] = "compare whether whole-volume -t + -U helper output changes unresolved current-view child references relative to the plain -t source";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTUnknownFsrootPrivateNamespaceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the matching slurpAPFSMeta -t -U fsroot index";
        root["matrix_shape"] = "readonly namespace study: analyze unresolved current-view child references against the reusable -t + -U fsroot index";
        root["success_target"] = "classify whether -t + -U unresolved child references look like live OIDs, sparsebundle paddrs, branch keys, or a helper-private namespace";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootIndexBuild) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree index build: scan sparsebundle once and serialize reusable node/inode/drec versions";
        root["success_target"] = "persist a reusable encrypted APFS fsroot index for later harvest, provenance, and current-view analysis";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafHarvest) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree leaf harvest: reuse latest slurpAPFSMeta -T output and rebuild best-effort flat paths from checksum-valid fs_tree leaves";
        root["success_target"] = "recover as much current directory state as possible from harvested fs_tree inode and directory-record leaves";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootLeafProvenance) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree leaf provenance: reuse latest slurpAPFSMeta -T output and explain selected inode/drec/path sources";
        root["success_target"] = "diagnose stale or mixed fs_tree leaf records without changing the best-effort harvest result";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootCurrentView) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T artifact and sparsebundle";
        root["matrix_shape"] = "readonly current-view filter: evaluate reachable fs_tree roots and rebuild flat paths only from leaf nodes reachable from the selected root";
        root["success_target"] = "recover a more current directory view by selecting a rebuildable fs_tree root and excluding mixed historical leaves";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTHelperProbe) {
        root["password_handling"] =
            "password literal may be passed to Apple-signed helpers and serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "focused helper probe: slurpAPFSMeta -t -p into temporary metadata output";
        root["success_target"] = "generate whole-volume helper output and verify whether its fs_tree references differ from the -T source";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootIndexBuild) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree index build: scan slurpAPFSMeta -t sparsebundle once and serialize reusable node/inode/drec versions";
        root["success_target"] = "persist a reusable encrypted APFS fsroot index derived from the whole-volume -t helper output";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafHarvest) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree leaf harvest: reuse latest slurpAPFSMeta -t output and rebuild best-effort flat paths from checksum-valid fs_tree leaves";
        root["success_target"] = "recover as much directory state as possible from all decoded -t fs_tree inode and directory-record leaves";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootLeafProvenance) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree leaf provenance: reuse latest slurpAPFSMeta -t output and explain best-effort selected inode/drec/path sources";
        root["success_target"] = "diagnose stale or mixed -t fs_tree leaf records without changing strict current-view selection";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootCurrentView) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -t artifact and sparsebundle";
        root["matrix_shape"] = "readonly current-view filter: evaluate reachable fs_tree roots from the -t sparsebundle and rebuild flat paths only from leaf nodes reachable from the selected root";
        root["success_target"] = "compare whether whole-volume -t helper output reduces unresolved current-view child references relative to the -T source";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpLowerTFsrootPrivateNamespaceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the matching slurpAPFSMeta -t fsroot index";
        root["matrix_shape"] = "readonly namespace study: analyze unresolved current-view child references against the reusable -t fsroot index";
        root["success_target"] = "classify whether -t unresolved child references look like live OIDs, sparsebundle paddrs, branch keys, or a helper-private namespace";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootIndexBuild) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T -U artifact and sparsebundle";
        root["matrix_shape"] = "readonly fs_tree index build: scan slurpAPFSMeta -T -U sparsebundle once and serialize reusable node/inode/drec versions";
        root["success_target"] = "persist a reusable encrypted APFS fsroot index derived from the main-fs -T + -U helper output";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootCurrentView) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the latest slurpAPFSMeta -T -U artifact and sparsebundle";
        root["matrix_shape"] = "readonly current-view filter: evaluate reachable fs_tree roots from the -T + -U sparsebundle and rebuild flat paths only from leaf nodes reachable from the selected root";
        root["success_target"] = "compare whether main-fs -T + -U helper output changes unresolved current-view child references relative to the plain -T source";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpUpperTUnknownFsrootPrivateNamespaceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the matching slurpAPFSMeta -T + -U fsroot index";
        root["matrix_shape"] = "readonly namespace study: analyze unresolved current-view child references against the reusable -T + -U fsroot index";
        root["success_target"] = "classify whether -T + -U unresolved child references look like live OIDs, sparsebundle paddrs, branch keys, or a helper-private namespace";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpTFsrootPrivateNamespaceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only reuses the matching slurpAPFSMeta -T fsroot index";
        root["matrix_shape"] = "readonly namespace study: analyze unresolved current-view child references against the reusable -T fsroot index";
        root["success_target"] = "classify whether unresolved child references look like live OIDs, sparsebundle paddrs, branch keys, or a helper-private namespace";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpSourcePathSurvey) {
        root["password_handling"] =
            "no password is accepted; the scenario only inspects slurpAPFSMeta static usage and existing source artifacts";
        root["matrix_shape"] = "readonly source-path survey: compare slurpAPFSMeta usage hints and the existing -v, -T, and -t artifacts without executing a helper";
        root["success_target"] = "identify promising additional slurpAPFSMeta output modes or confirm that existing modes already cover the observed artifact space";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpFsrootCrossSourceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only summarizes existing slurpAPFSMeta source and fsroot analysis artifacts";
        root["matrix_shape"] = "readonly cross-source study: compare -v, -T, -t, -T + -U, and -t + -U artifacts when present";
        root["success_target"] = "show readiness, generated output, fsroot current-view/private-namespace summaries, and deltas across helper sources";
    } else if (scenario == ApfsApiScenario::EncryptedRootTreeSlurpAcquisitionCrossSourceStudy) {
        root["password_handling"] =
            "no password is accepted; the scenario only summarizes existing slurpAPFSMeta acquisition artifacts and performs read-only analysis of supported helper outputs";
        root["matrix_shape"] = "readonly acquisition study: compare sparsebundle, sparse-dmg, stdout, and safe raw-output recon artifacts against the lower-t baseline";
        root["success_target"] = "identify whether any acquisition mode increases fs_tree node coverage, reduces unresolved current-view children, or increases flat path coverage";
    } else {
        root["password_handling"] =
            "password literal is written to a dedicated fd for fsck_apfs and may be serialized into the artifact because the user explicitly requested plaintext capture";
        root["matrix_shape"] = "focused oracle probe: fsck_apfs -n -F -r <fd>";
        root["success_target"] = "confirm Apple-signed encrypted-volume verification path without treating fsck as a data source";
    }
    return hypothesis;
}

auto unlock_record_state_hypothesis_json(UnlockApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::VolumeUnlockRecordStateReadonly);
    root["api"] = unlock_api_name(api_kind);
    root["support_level"] = "readonly-targeted-matrix";
    root["arity"] = 3;
    root["side_effect_boundary"] =
        "isolated subprocess probe that queries unlock-record state using discovered UUID candidates only";

    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "char const *", "scenario string variants");
    append_arg_layout(layout, 1, "unlock_record", "UUID candidate as bytes/string/CFUUID", "discovered unlock-record UUIDs");
    append_arg_layout(layout, 2, "output", "small scalar slot or CF out-slot", "targeted readonly matrix");
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}

auto firmlink_input_kind_name(FirmlinkInputKind kind) -> char const *{
    switch (kind) {
        case FirmlinkInputKind::CStringBsdName:
            return "cstring_bsd_name";
        case FirmlinkInputKind::CStringDevicePath:
            return "cstring_device_path";
        case FirmlinkInputKind::CFStringBsdName:
            return "cfstring_bsd_name";
        case FirmlinkInputKind::CFStringDevicePath:
            return "cfstring_device_path";
    }
    return "unknown";
}

auto firmlink_output_kind_name(FirmlinkOutputKind kind) -> char const *{
    switch (kind) {
        case FirmlinkOutputKind::Null:
            return "null";
        case FirmlinkOutputKind::MutableDictionary:
            return "mutable_dictionary";
        case FirmlinkOutputKind::MutableDictionaryOutSlot:
            return "mutable_dictionary_out_slot";
        case FirmlinkOutputKind::CfTypeOutSlot:
            return "cf_type_out_slot";
        case FirmlinkOutputKind::CfArrayOutSlot:
            return "cf_array_out_slot";
        case FirmlinkOutputKind::RawOutSlot:
            return "raw_out_slot";
    }
    return "unknown";
}

auto firmlink_hypothesis_json(FirmlinkApiKind api_kind) -> JsonValue{
    JsonValue hypothesis = JsonValue::object();
    auto &root = hypothesis.as_object();
    root["scenario"] = apfs_api_scenario_name(ApfsApiScenario::FirmlinkReadonlyDryRun);
    root["api"] = firmlink_api_name(api_kind);
    root["support_level"] = "readonly-dry-run";
    root["safety_boundary"] = api_kind == FirmlinkApiKind::StitchVolumeGroup
        ? "symbol resolution only; APFSContainerStitchVolumeGroup is not invoked"
        : "isolated read-only ABI probes";
    JsonValue layout = JsonValue::array();
    append_arg_layout(layout, 0, "device", "candidate string object", "scenario variants");
    if (api_kind == FirmlinkApiKind::GetFirmlinks) {
        append_arg_layout(layout, 1, "output", "candidate dictionary/array out slot", "scenario variants");
    }
    root["arg_layout"] = std::move(layout);
    return hypothesis;
}


}  // namespace apfs_poc::probe_internal
