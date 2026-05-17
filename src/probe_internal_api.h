#pragma once

#include "ondisk.h"
#include "probe_internal_types.h"
#include "slurp_registry.h"

#include <chrono>
#include <optional>
#include <string>

namespace apfs_poc::probe_internal {

template <typename FunctionType>
auto lookup_symbol(FrameworkSession const &session, char const *symbol_name) -> std::pair<FunctionType, std::string> {
    if (session.handle == nullptr) {
        return {nullptr, "framework not loaded"};
    }

    dlerror();
    void *symbol = dlsym(session.handle, symbol_name);
    char const *error = dlerror();
    if (symbol == nullptr || error != nullptr) {
        return {nullptr, error != nullptr ? std::string(error) : "symbol not found"};
    }

    return {reinterpret_cast<FunctionType>(symbol), {}};
}


auto cf_string_to_std(CFStringRef value) -> std::string;
auto cf_uuid_to_string(CFUUIDRef value) -> std::string;
auto cf_uuid_to_bytes(CFUUIDRef value) -> std::array<std::uint8_t, 16>;
auto cf_type_to_json(CFTypeRef value) -> JsonValue;
auto open_framework_session() -> FrameworkSession;
auto uuid_to_string(uuid_t value) -> std::string;
auto volume_uuid_bytes_for_mountpoint(std::string const &mount_path) -> std::optional<std::array<std::uint8_t, 16>>;
auto mounted_volume_uuid_bytes_for_device(std::string const &device_name) -> std::optional<std::array<std::uint8_t, 16>>;
auto decode_apfs_role(short role) -> JsonValue;
auto kind_name(AbiApiKind kind) -> char const *;
auto second_arg_kind_name(AbiArg2Kind kind) -> char const *;
auto parse_api_kind(std::string const &name) -> std::optional<AbiApiKind>;
auto parse_second_arg_kind(std::string const &name) -> std::optional<AbiArg2Kind>;
auto stream_api_name(StreamApiKind api_kind) -> char const *;
auto parse_stream_api_kind(std::string const &name) -> std::optional<StreamApiKind>;
auto volume_create_api_name(VolumeCreateApiKind api_kind) -> char const *;
auto parse_volume_create_api_kind(std::string const &name) -> std::optional<VolumeCreateApiKind>;
auto volume_info_api_name(VolumeInfoApiKind api_kind) -> char const *;
auto parse_volume_info_api_kind(std::string const &name) -> std::optional<VolumeInfoApiKind>;
auto payload_api_name(PayloadApiKind api_kind) -> char const *;
auto parse_payload_api_kind(std::string const &name) -> std::optional<PayloadApiKind>;
auto vek_state_api_name(VekStateApiKind api_kind) -> char const *;
auto parse_vek_state_api_kind(std::string const &name) -> std::optional<VekStateApiKind>;
auto unlock_api_name(UnlockApiKind api_kind) -> char const *;
auto parse_unlock_api_kind(std::string const &name) -> std::optional<UnlockApiKind>;
auto firmlink_api_name(FirmlinkApiKind api_kind) -> char const *;
auto parse_firmlink_api_kind(std::string const &name) -> std::optional<FirmlinkApiKind>;
auto scenario_matches_stream_api(ApfsApiScenario scenario, StreamApiKind api_kind) -> bool;
auto scenario_matches_volume_create_api(ApfsApiScenario scenario, VolumeCreateApiKind api_kind) -> bool;
auto scenario_matches_volume_info_api(ApfsApiScenario scenario, VolumeInfoApiKind api_kind) -> bool;
auto scenario_matches_payload_api(ApfsApiScenario scenario, PayloadApiKind api_kind) -> bool;
auto scenario_matches_vek_state_api(ApfsApiScenario scenario, VekStateApiKind api_kind) -> bool;
auto scenario_matches_unlock_api(ApfsApiScenario scenario, UnlockApiKind api_kind) -> bool;
auto scenario_matches_firmlink_api(ApfsApiScenario scenario, FirmlinkApiKind api_kind) -> bool;
auto append_arg_layout(JsonValue &layout,
                       long long index,
                       char const *name,
                       char const *kind,
                       char const *source,
                       char const *notes = nullptr) -> void;
auto stream_api_hypothesis_json(StreamApiKind api_kind, ApfsApiScenario scenario) -> JsonValue;
auto volume_create_fsindex_hypothesis_json(VolumeCreateApiKind api_kind) -> JsonValue;
auto volume_info_second_arg_kind_name(VolumeInfoSecondArgKind kind) -> char const *;
auto volume_info_cfstring_hypothesis_json(VolumeInfoApiKind api_kind) -> JsonValue;
auto payload_input_kind_name(PayloadInputKind kind) -> char const *;
auto payload_call_kind_name(PayloadCallKind kind) -> char const *;
auto payload_get_hypothesis_json(PayloadApiKind api_kind) -> JsonValue;
auto vek_state_hypothesis_json(VekStateApiKind api_kind) -> JsonValue;
auto unlock_record_kind_name(UnlockRecordKind kind) -> char const *;
auto unlock_passphrase_kind_name(UnlockPassphraseKind kind) -> char const *;
auto unlock_options_kind_name(UnlockOptionsKind kind) -> char const *;
auto unlock_list_output_kind_name(UnlockListOutputKind kind) -> char const *;
auto unlock_record_arg_kind_name(UnlockRecordArgKind kind) -> char const *;
auto unlock_state_output_kind_name(UnlockStateOutputKind kind) -> char const *;
auto unlock_record_output_kind_name(UnlockRecordOutputKind kind) -> char const *;
auto unlock_hypothesis_json(UnlockApiKind api_kind) -> JsonValue;
auto unlock_record_hypothesis_json(UnlockApiKind api_kind) -> JsonValue;
auto unlock_live_hypothesis_json(UnlockApiKind api_kind) -> JsonValue;
auto encrypted_root_tree_bridge_hypothesis_json(UnlockApiKind api_kind) -> JsonValue;
auto encrypted_helper_path_hypothesis_json(UnlockApiKind api_kind, ApfsApiScenario scenario) -> JsonValue;
auto unlock_record_state_hypothesis_json(UnlockApiKind api_kind) -> JsonValue;
auto firmlink_input_kind_name(FirmlinkInputKind kind) -> char const *;
auto firmlink_output_kind_name(FirmlinkOutputKind kind) -> char const *;
auto firmlink_hypothesis_json(FirmlinkApiKind api_kind) -> JsonValue;
auto make_dictionary_key(char const *literal) -> CFStringRef;
auto dictionary_lookup(CFDictionaryRef dictionary, char const *key) -> CFTypeRef;
auto cf_number_to_long_long(CFTypeRef value) -> std::optional<long long>;
auto decode_known_role_names(long long role_value) -> JsonValue;
auto copy_dictionary_extra_fields(CFDictionaryRef dictionary,
                                  std::vector<std::string> const &known_keys) -> JsonValue;
auto extract_extended_space_info_fields(CFDictionaryRef dictionary,
                                        std::string const &arg1_kind,
                                        std::string const &arg1_value,
                                        std::string const &arg2_kind) -> JsonValue;
auto raw_bytes_preview(std::uint8_t const *buffer, std::size_t length) -> JsonValue;
auto raw_bytes_full(std::uint8_t const *buffer, std::size_t length) -> JsonValue;
auto raw_bytes_hex(std::uint8_t const *buffer, std::size_t length) -> std::string;
auto sha256_hex(std::uint8_t const *buffer, std::size_t length) -> std::string;
auto lowercase_ascii(std::string value) -> std::string;
auto text_contains_case_insensitive(std::string const &text, std::string const &needle) -> bool;
auto matching_lines_json(std::string const &text,
                         std::vector<std::string> const &needles,
                         std::size_t max_lines = 80) -> JsonValue;
auto helper_raw_device_path(std::string const &device_name) -> std::string;
auto write_u32_le(std::uint8_t *buffer, std::uint32_t value) -> void;
auto write_u64_le(std::uint8_t *buffer, std::uint64_t value) -> void;
auto read_u64_le(std::uint8_t const *buffer) -> std::uint64_t;
auto is_printable_ascii(std::uint8_t byte) -> bool;
auto maybe_uuid_string(std::uint8_t const *buffer, std::size_t length) -> std::optional<std::string>;
auto big_endian_u64(std::uint8_t const *buffer, std::size_t length) -> std::optional<unsigned long long>;
auto parse_der_node(std::uint8_t const *buffer,
                    std::size_t length,
                    std::size_t offset,
                    DerNode &node,
                    std::string &error) -> bool;
auto der_tag_class_name(int tag_class) -> char const *;
auto der_node_to_json(DerNode const &node,
                      std::uint8_t const *buffer,
                      std::optional<std::string> const &record_uuid_hint,
                      std::size_t depth = 0) -> JsonValue;
auto classify_unlock_record_blob(std::uint8_t const *buffer,
                                 std::size_t length,
                                 std::optional<std::string> const &record_uuid_hint) -> JsonValue;
auto make_first_argument_variants(std::string const &device_name) -> JsonValue;
auto observe_cf_pointer(CFTypeRef value) -> JsonValue;
auto registry_property(io_registry_entry_t entry, char const *key) -> CFTypeRef;
auto registry_string_property(io_registry_entry_t entry, char const *key) -> std::string;
auto registry_entry_name(io_registry_entry_t entry) -> std::string;
auto is_ascii_digits(std::string const &value) -> bool;
auto container_device_candidates(std::string const &device_name) -> std::vector<std::string>;
auto match_container_service_by_bsd_name(std::string const &device_name) -> ContainerLookupResult;
auto walk_to_container_service(std::string const &device_name) -> ContainerLookupResult;
auto resolve_apfs_container_service(std::string const &device_name) -> ContainerLookupResult;
auto apfs_statistics_process_container_json(std::string const &device_name) -> JsonValue;
auto return_code_json(int return_code) -> JsonValue;
auto release_volume_create_keys(std::vector<VolumeCreateKeyResolution> &keys) -> void;
auto resolve_volume_create_key(FrameworkSession const &session,
                               char const *symbol_name,
                               char const *fallback_literal) -> VolumeCreateKeyResolution;
auto resolve_volume_create_keys(FrameworkSession const &session) -> std::vector<VolumeCreateKeyResolution>;
auto volume_create_key_observations(std::vector<VolumeCreateKeyResolution> const &keys) -> JsonValue;
auto find_volume_create_key(std::vector<VolumeCreateKeyResolution> const &keys,
                            char const *symbol_name) -> CFStringRef;
auto set_dictionary_string(CFMutableDictionaryRef dictionary, CFStringRef key, char const *value) -> bool;
auto set_dictionary_number(CFMutableDictionaryRef dictionary, CFStringRef key, long long value) -> bool;
auto set_dictionary_bool(CFMutableDictionaryRef dictionary, CFStringRef key, bool value) -> bool;
auto add_volume_create_candidate(std::vector<VolumeCreateKeyResolution> const &keys,
                                 char const *candidate_name,
                                 long long fsindex,
                                 std::optional<long long> sibling_fsindex) -> JsonValue;
auto run_volume_create_fsindex_dry_run_case(FrameworkSession const &session,
                                            VolumeCreateApiKind api_kind,
                                            std::string const &device_name) -> JsonValue;
auto volume_info_first_argument_variants(std::string const &device_name) -> JsonValue;
auto volume_info_second_argument_kinds() -> std::vector<VolumeInfoSecondArgKind>;
auto run_volume_info_cfstring_case(FrameworkSession const &session,
                                   VolumeInfoApiKind api_kind,
                                   std::string const &first_kind,
                                   std::string const &first_value,
                                   VolumeInfoSecondArgKind second_kind) -> JsonValue;
auto run_volume_info_cfstring_subprocess(FrameworkSession const &session,
                                         VolumeInfoApiKind api_kind,
                                         std::string const &first_kind,
                                         std::string const &first_value,
                                         VolumeInfoSecondArgKind second_kind) -> JsonValue;
auto run_volume_info_cfstring_readonly_case(FrameworkSession const &session,
                                            VolumeInfoApiKind api_kind,
                                            std::string const &device_name) -> JsonValue;
auto make_api_string_input(std::string const &value, bool as_cf_string, ApiStringInputStorage &storage) -> void *;
auto payload_input_value(PayloadInputKind kind, std::string const &device_name) -> std::string;
auto make_payload_input(PayloadInputKind kind, std::string const &device_name, ApiStringInputStorage &storage) -> void *;
auto run_vek_state_case(FrameworkSession const &session,
                        VekStateApiKind api_kind,
                        std::string const &first_kind,
                        std::string const &first_value) -> JsonValue;
auto run_vek_state_subprocess(FrameworkSession const &session,
                              VekStateApiKind api_kind,
                              std::string const &first_kind,
                              std::string const &first_value) -> JsonValue;
auto run_vek_state_readonly_case(FrameworkSession const &session,
                                 VekStateApiKind api_kind,
                                 std::string const &device_name) -> JsonValue;
auto unlock_record_kinds() -> std::vector<UnlockRecordKind>;
auto unlock_passphrase_kinds() -> std::vector<UnlockPassphraseKind>;
auto try_extract_unlock_record_blob_from_case(JsonValue const &case_result,
                                              std::string const &candidate_description) -> std::optional<RetrievedUnlockRecordBlob>;
auto make_passphrase_input(UnlockPassphraseKind kind,
                           std::string const &password_literal,
                           std::string &description) -> CFDataRef;
auto unlock_options_kinds() -> std::vector<UnlockOptionsKind>;
auto make_unlock_record_input(UnlockRecordKind kind,
                              std::string const &device_name,
                              std::optional<UnlockRecordCandidate> const &listed_candidate,
                              std::vector<std::uint8_t> &byte_storage,
                              std::string &description) -> void const *;
auto make_empty_cfdata() -> CFDataRef;
auto unlock_list_output_kinds() -> std::vector<UnlockListOutputKind>;
auto extract_uuid_candidates_from_cf_value(CFTypeRef value,
                                           std::string const &source,
                                           std::vector<UnlockRecordCandidate> &candidates,
                                           std::set<std::string> &seen_descriptions) -> JsonValue;
auto run_unlock_record_list_case(FrameworkSession const &session,
                                 std::string const &first_kind,
                                 std::string const &first_value,
                                 UnlockListOutputKind output_kind,
                                 std::vector<UnlockRecordCandidate> &candidates,
                                 std::set<std::string> &seen_descriptions) -> JsonValue;
auto run_unlock_record_list_subprocess(FrameworkSession const &session,
                                       std::string const &first_kind,
                                       std::string const &first_value,
                                       UnlockListOutputKind output_kind,
                                       std::vector<UnlockRecordCandidate> &candidates,
                                       std::set<std::string> &seen_descriptions) -> JsonValue;
auto discover_unlock_record_candidates(FrameworkSession const &session,
                                       std::string const &device_name,
                                       std::vector<UnlockRecordCandidate> &candidates) -> JsonValue;
auto unlock_state_output_kinds() -> std::vector<UnlockStateOutputKind>;
auto unlock_record_arg_kinds() -> std::vector<UnlockRecordArgKind>;
auto unlock_record_output_kinds() -> std::vector<UnlockRecordOutputKind>;
auto make_unlock_record_argument(UnlockRecordArgKind arg_kind,
                                 UnlockRecordCandidate const &candidate,
                                 UnlockRecordArgumentStorage &storage,
                                 std::string &description) -> void const *;
auto run_unlock_record_state_case(FrameworkSession const &session,
                                  std::string const &device_name,
                                  std::string const &first_kind,
                                  std::string const &first_value,
                                  UnlockRecordCandidate const &candidate,
                                  UnlockRecordArgKind record_arg_kind,
                                  UnlockStateOutputKind output_kind) -> JsonValue;
auto run_unlock_record_state_subprocess(FrameworkSession const &session,
                                        std::string const &device_name,
                                        std::string const &first_kind,
                                        std::string const &first_value,
                                        UnlockRecordCandidate const &candidate,
                                        UnlockRecordArgKind record_arg_kind,
                                        UnlockStateOutputKind output_kind) -> JsonValue;
auto run_unlock_record_state_readonly_case(FrameworkSession const &session,
                                           std::string const &device_name) -> JsonValue;
auto serialize_unlock_record_output(JsonValue::Object &storage,
                                    CFTypeRef observed,
                                    std::uint8_t const *raw_bytes,
                                    std::size_t raw_length,
                                    std::optional<std::string> const &record_uuid_hint) -> void;
auto run_unlock_record_readonly_case(FrameworkSession const &session,
                                     std::string const &device_name,
                                     std::string const &first_kind,
                                     std::string const &first_value,
                                     UnlockRecordCandidate const &candidate,
                                     UnlockRecordArgKind record_arg_kind,
                                     UnlockRecordOutputKind output_kind) -> JsonValue;
auto run_unlock_record_readonly_subprocess(FrameworkSession const &session,
                                           std::string const &device_name,
                                           std::string const &first_kind,
                                           std::string const &first_value,
                                           UnlockRecordCandidate const &candidate,
                                           UnlockRecordArgKind record_arg_kind,
                                           UnlockRecordOutputKind output_kind) -> JsonValue;
auto retrieve_unlock_record_blob_for_candidate(FrameworkSession const &session,
                                               std::string const &device_name,
                                               std::string const &first_kind,
                                               std::string const &first_value,
                                               UnlockRecordCandidate const &candidate) -> JsonValue;
auto selected_for_decryption(JsonValue const &vek_state) -> bool;
auto locate_first_listed_unlock_candidate(JsonValue const &discovery,
                                          std::vector<UnlockRecordCandidate> const &candidates) -> JsonValue;
auto root_tree_location_to_json(ApfsRootTreeLocation const &location) -> JsonValue;
auto slurp_crypto_io_callsite_recovery_json() -> JsonValue;
auto parse_uuid_string_bytes(std::string const &uuid) -> std::optional<std::array<std::uint8_t, 16>>;
auto slurp_volume_index(ApfsRootTreeLocation const &location) -> std::uint32_t;
auto normalize_bsd_device_name(std::string const &value) -> std::string;
auto crypto_connection_device_candidates(ApfsRootTreeLocation const &location)
    -> std::vector<CryptoConnectionDeviceCandidate>;
auto kernel_return_json(kern_return_t code) -> JsonValue;
auto open_container_crypto_connection(ApfsRootTreeLocation const &location, JsonValue &detail) -> ScopedIoConnect;
auto run_slurp_like_crypto_root_read(ApfsRootTreeLocation const &location) -> JsonValue;
auto make_root_tree_bridge_result(ApfsRootTreeLocation const &location,
                                  JsonValue const &crypto_io,
                                  std::vector<std::uint8_t> const &candidate) -> JsonValue;
auto make_root_tree_bridge_result_from_crypto_read(ApfsRootTreeLocation const &location,
                                                   JsonValue const &crypto_io,
                                                   JsonValue const &crypto_read) -> JsonValue;
auto combined_command_output(ExternalCommandResult const &command) -> std::string;
auto helper_command_json(std::string const &executable,
                         std::vector<std::string> const &arguments,
                         ExternalCommandResult const &command) -> JsonValue;
auto helper_survey_entry(std::string const &name,
                         std::string const &path,
                         std::vector<std::string> usage_arguments,
                         char const *classification_when_crypto,
                         char const *classification_without_crypto,
                         bool run_usage_probe = true) -> JsonValue;
auto run_encrypted_helper_path_survey(std::string const &device_name,
                                      std::string const &password_literal,
                                      bool password_literal_provided) -> JsonValue;
auto source_artifact_mode_summary(std::string const &label,
                                  char const *mode_flag,
                                  SlurpTSourceArtifact const &source) -> JsonValue;
auto source_artifact_mode_summary(SlurpAnalyzeSourceDescriptor const &descriptor,
                                  SlurpTSourceArtifact const &source) -> JsonValue;
auto run_encrypted_root_tree_slurp_source_path_survey(std::string const &device_name,
                                                      std::string const &artifact_directory) -> JsonValue;
auto safe_filename_component(std::string value) -> std::string;
auto generated_file_probe(std::filesystem::path const &path,
                          std::size_t max_bytes = 4096) -> JsonValue;
auto generated_file_listing(std::filesystem::path const &root_path, std::size_t max_entries = 512) -> JsonValue;
auto cf_error_description(CFErrorRef error) -> std::string;
auto find_sparsebundle_root(std::filesystem::path const &root_path) -> std::optional<std::filesystem::path>;
auto plist_integer_value(std::filesystem::path const &plist_path,
                         char const *key,
                         JsonValue &diagnostics) -> std::optional<long long>;
auto slurp_helper_output_mode_name(SlurpHelperOutputMode mode) -> char const *;
auto slurp_output_uses_directory(SlurpHelperOutputMode mode) -> bool;
auto sparsebundle_analysis_json(std::filesystem::path const &root_path,
                                std::uint64_t block_size) -> JsonValue;
auto read_sparsebundle_block(JsonValue const &sparsebundle_analysis,
                             std::uint64_t paddr,
                             std::uint64_t block_size) -> SparsebundleBlockRead;
auto sparsebundle_block_mapping_json(SparsebundleBlockRead const &read) -> JsonValue;
auto find_largest_regular_file(std::filesystem::path const &root_path,
                               std::uint64_t block_size) -> std::optional<std::filesystem::path>;
auto linear_image_analysis_json(std::filesystem::path const &root_path,
                                std::uint64_t block_size) -> JsonValue;
auto read_linear_image_block(JsonValue const &linear_image_analysis,
                             std::uint64_t paddr,
                             std::uint64_t block_size) -> LinearImageBlockRead;
auto direct_linear_root_tree_lookup(JsonValue const &linear_image_analysis,
                                    ApfsRootTreeLocation const &location) -> JsonValue;
auto direct_sparsebundle_root_tree_lookup(JsonValue const &sparsebundle_analysis,
                                          ApfsRootTreeLocation const &location) -> JsonValue;
auto scan_slurp_output_for_metadata_block(std::filesystem::path const &root_path,
                                          ApfsRootTreeLocation const &location,
                                          SlurpHelperOutputMode output_mode = SlurpHelperOutputMode::Sparsebundle) -> JsonValue;
auto scan_output_for_apfs_signal_sample(std::filesystem::path const &root_path,
                                        std::uint64_t block_size,
                                        std::uint64_t max_blocks = 4096) -> JsonValue;
auto slurp_helper_artifact_filename(std::string const &device_name, ApfsApiScenario scenario) -> std::string;
auto regular_file_count_under(std::filesystem::path const &root_path) -> std::size_t;
auto parse_slurp_ascii_integer_after(std::string_view line, std::string_view key) -> std::optional<long long>;
auto stdout_recon_apfs_signal(std::string const &stdout_text,
                              std::size_t stdout_bytes,
                              SlurpStdoutReconTarget target = {}) -> JsonValue;
auto run_slurp_helper_probe(std::string const &device_name,
                            std::string const &password_literal,
                            std::string const &artifact_directory,
                            SlurpHelperProbeConfig const &config) -> JsonValue;
auto run_configured_slurp_helper_probe(std::string const &device_name,
                                       std::string const &password_literal,
                                       std::string const &artifact_directory,
                                       ApfsApiScenario scenario,
                                       char const *primary_mode_flag,
                                       bool allow_container_fallback = false,
                                       bool append_unknown_password_flag = false,
                                       SlurpHelperOutputMode output_mode = SlurpHelperOutputMode::Sparsebundle,
                                       std::size_t capture_limit = kExternalCaptureLimit,
                                       std::optional<std::chrono::seconds> timeout = std::nullopt,
                                       std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                       bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_helper_probe(std::string const &device_name,
                                                std::string const &password_literal,
                                                std::string const &artifact_directory,
                                                std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_v_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                  std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                  bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                  std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                  bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_t_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    std::optional<std::string> slurp_output_parent_directory = std::nullopt,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_helper_probe(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                        std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                        bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    std::optional<std::string> slurp_output_parent_directory = std::nullopt,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_stdout_recon(std::string const &device_name,
                                                std::string const &password_literal,
                                                std::string const &artifact_directory,
                                                std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_g_helper_probe(std::string const &device_name,
                                                  std::string const &password_literal,
                                                  std::string const &artifact_directory,
                                                  std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                  std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                  bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_g_helper_probe(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                        std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                        bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_g_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    std::optional<std::string> slurp_output_parent_directory = std::nullopt,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_g_helper_probe_allow_unknown(
    std::string const &device_name,
    std::string const &password_literal,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    std::optional<std::string> slurp_output_parent_directory = std::nullopt,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_stdout_lower_t_recon(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                        std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                        bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_stdout_upper_t_recon(std::string const &device_name,
                                                        std::string const &password_literal,
                                                        std::string const &artifact_directory,
                                                        std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                        std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                        bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_raw_output_recon(std::string const &device_name,
                                                    std::string const &password_literal,
                                                    std::string const &artifact_directory,
                                                    std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                    std::optional<std::string> slurp_output_parent_directory = std::nullopt,
                                                    bool checkpoint_enabled = false) -> JsonValue;
auto slurp_helper_artifact_path(std::string const &device_name,
                                std::string const &artifact_directory,
                                ApfsApiScenario helper_scenario) -> std::filesystem::path;
auto slurp_fsroot_index_artifact_path(std::string const &device_name,
                                      std::string const &artifact_directory,
                                      ApfsApiScenario index_scenario) -> std::filesystem::path;
auto load_slurp_source_artifact(std::string const &device_name,
                                std::string const &artifact_directory,
                                ApfsApiScenario helper_scenario,
                                char const *label) -> SlurpTSourceArtifact;
auto load_slurp_t_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_v_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_lower_t_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_upper_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_lower_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_g_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_upper_g_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_g_unknown_source_artifact(std::string const &device_name,
                                          std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_upper_g_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;
auto load_slurp_source_for_public_source(std::string const &device_name,
                                         std::string const &artifact_directory,
                                         SlurpAnalyzeSource source) -> SlurpTSourceArtifact;
auto load_slurp_fsroot_index_for_public_source(std::string const &device_name,
                                               std::string const &artifact_directory,
                                               SlurpTSourceArtifact const &source,
                                               SlurpAnalyzeSource public_source) -> SlurpFsrootIndexArtifact;
auto load_slurp_fsroot_index_artifact(std::string const &device_name,
                                      std::string const &artifact_directory,
                                      SlurpTSourceArtifact const &source,
                                      ApfsApiScenario index_scenario,
                                      char const *label) -> SlurpFsrootIndexArtifact;
auto load_slurp_t_fsroot_index_artifact(std::string const &device_name,
                                        std::string const &artifact_directory,
                                        SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact;
auto load_slurp_lower_t_fsroot_index_artifact(std::string const &device_name,
                                              std::string const &artifact_directory,
                                              SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact;
auto load_slurp_fsroot_index_artifact_without_source(std::string const &device_name,
                                                     std::string const &artifact_directory,
                                                     ApfsApiScenario index_scenario,
                                                     char const *label) -> SlurpFsrootIndexArtifact;
auto load_slurp_upper_t_unknown_fsroot_index_artifact(std::string const &device_name,
                                                      std::string const &artifact_directory,
                                                      SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact;
auto load_slurp_t_unknown_fsroot_index_artifact(std::string const &device_name,
                                                std::string const &artifact_directory,
                                                SlurpTSourceArtifact const &source) -> SlurpFsrootIndexArtifact;
auto load_json_child_result(std::filesystem::path const &path,
                            JsonValue &child,
                            std::string &error) -> bool;
auto compact_selected_root_summary(JsonValue const &selected_root) -> JsonValue;
auto current_view_summary_from_child(JsonValue const &child) -> JsonValue;
auto private_namespace_summary_from_child(JsonValue const &child) -> JsonValue;
auto read_analysis_artifact_summary(std::string const &device_name,
                                    std::string const &artifact_directory,
                                    std::optional<ApfsApiScenario> scenario,
                                    char const *kind) -> JsonValue;
auto selected_root_field(JsonValue const &summary, char const *field, long long fallback = 0) -> long long;
auto make_delta_json(std::string const &left_label,
                     std::string const &right_label,
                     long long left,
                     long long right) -> JsonValue;
auto source_index_metrics(JsonValue const &index_json) -> JsonValue;
auto run_encrypted_root_tree_slurp_fsroot_cross_source_study(std::string const &device_name,
                                                             std::string const &artifact_directory,
                                                             std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                             ::apfs_poc::SlurpCurrentViewLimits limits = {}) -> JsonValue;
auto helper_artifact_basic_summary(std::string const &device_name,
                                   std::string const &artifact_directory,
                                   SlurpAcquireDescriptor const &descriptor) -> JsonValue;
auto provenance_summary_from_result(JsonValue const &provenance) -> JsonValue;
auto current_view_summary_from_result(JsonValue const &current_view) -> JsonValue;
auto private_namespace_summary_from_result(JsonValue const &study) -> JsonValue;
auto run_encrypted_root_tree_slurp_acquisition_cross_source_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    ::apfs_poc::SlurpCurrentViewLimits limits = {}) -> JsonValue;
auto probe_checksum_valid(JsonValue const &probe) -> bool;
auto probe_type_is_btree(JsonValue const &probe) -> bool;
auto probe_object_header_field(JsonValue const &probe,
                               char const *field,
                               std::string const &fallback) -> std::string;
auto probe_object_header_int_field(JsonValue const &probe,
                                   char const *field,
                                   long long fallback = 0) -> long long;
auto probe_matches_expected_identity(JsonValue const &probe,
                                     std::uint64_t expected_oid,
                                     std::optional<std::string> const &expected_type_name,
                                     std::optional<std::string> const &expected_subtype_name,
                                     bool require_btree) -> JsonValue;
auto summarize_checksum_valid_hit(SparsebundleBlockRead const &read,
                                  JsonValue const &probe,
                                  std::uint64_t target_paddr,
                                  std::uint64_t target_root_tree_oid) -> JsonValue;
auto make_address_anchor(std::string const &anchor_name,
                         JsonValue const &sparsebundle_analysis,
                         std::uint64_t paddr,
                         std::uint64_t expected_oid,
                         std::optional<std::string> const &expected_type_name,
                         std::optional<std::string> const &expected_subtype_name,
                         bool require_btree) -> JsonValue;
auto run_root_tree_neighborhood_scan(JsonValue const &sparsebundle_analysis,
                                     std::uint64_t root_tree_paddr,
                                     std::uint64_t root_tree_oid) -> JsonValue;
auto classify_address_semantics_study(JsonValue const &volume_superblock_anchor,
                                      JsonValue const &volume_omap_anchor,
                                      JsonValue const &root_tree_anchor,
                                      JsonValue const &root_tree_neighborhood_scan) -> JsonValue;
auto run_address_semantics_study(SlurpTSourceArtifact const &source) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_address_study(std::string const &device_name,
                                                   std::string const &artifact_directory) -> JsonValue;
auto slurp_fsroot_input_from_source(std::string const &device_name,
                                    SlurpTSourceArtifact const &source) -> SlurpFsrootLeafHarvestInput;
auto append_matching_fsroot_index_phase(JsonValue &result,
                                        SlurpProbeCheckpointWriter const &checkpoint,
                                        SlurpFsrootIndexArtifact const &index,
                                        std::string const &used_message,
                                        std::string const &fallback_message) -> void;
auto attach_fsroot_index_reuse_summary(JsonValue::Object &root,
                                       SlurpFsrootIndexArtifact const &index) -> void;
auto run_encrypted_root_tree_slurp_t_fsroot_index_build(std::string const &device_name,
                                                        std::string const &artifact_directory,
                                                        bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_fsroot_leaf_harvest(std::string const &device_name,
                                                         std::string const &artifact_directory,
                                                         bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_fsroot_leaf_provenance(std::string const &device_name,
                                                            std::string const &artifact_directory,
                                                            bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_fsroot_current_view(std::string const &device_name,
                                                         std::string const &artifact_directory,
                                                         std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                         ::apfs_poc::SlurpCurrentViewLimits limits = {},
                                                         bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_fsroot_private_namespace_study(std::string const &device_name,
                                                                    std::string const &artifact_directory,
                                                                    ::apfs_poc::SlurpCurrentViewLimits limits = {},
                                                                    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits = {},
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_index_build(std::string const &device_name,
                                                              std::string const &artifact_directory,
                                                              bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_analysis(
    std::string const &device_name,
    std::string const &artifact_directory,
    ApfsApiScenario scenario,
    LowerTFsrootLeafAnalysisKind kind,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_harvest(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_leaf_provenance(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_lower_t_fsroot_current_view(std::string const &device_name,
                                                               std::string const &artifact_directory,
                                                               std::optional<std::chrono::seconds> timeout = std::nullopt,
                                                               ::apfs_poc::SlurpCurrentViewLimits limits = {},
                                                               bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_index_build(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_current_view(
    std::string const &device_name,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    ::apfs_poc::SlurpCurrentViewLimits limits = {},
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_upper_t_unknown_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits = {},
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_unknown_fsroot_index_build(
    std::string const &device_name,
    std::string const &artifact_directory,
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_unknown_fsroot_current_view(
    std::string const &device_name,
    std::string const &artifact_directory,
    std::optional<std::chrono::seconds> timeout = std::nullopt,
    ::apfs_poc::SlurpCurrentViewLimits limits = {},
    bool checkpoint_enabled = false) -> JsonValue;
auto run_encrypted_root_tree_slurp_t_unknown_fsroot_private_namespace_study(
    std::string const &device_name,
    std::string const &artifact_directory,
    ::apfs_poc::SlurpCurrentViewLimits limits = {},
    bool checkpoint_enabled = false) -> JsonValue;
auto helper_container_raw_device_path(std::string const &device_name) -> std::string;
auto interpret_fsck_oracle_output(std::string const &output,
                                  bool primary_requested_live_mode,
                                  ExternalCommandResult const &selected_helper) -> JsonValue;
auto run_fsck_oracle_target(std::string const &target_kind,
                            std::string const &raw_device,
                            std::string const &password_literal) -> JsonValue;
auto run_encrypted_root_tree_fsck_oracle(std::string const &device_name,
                                         std::string const &password_literal) -> JsonValue;
auto run_encrypted_root_tree_live_bridge(FrameworkSession const &session,
                                         UnlockApiKind api_kind,
                                         std::string const &device_name,
                                         std::string const &password_literal) -> JsonValue;
auto run_unlock_record_readonly_matrix(FrameworkSession const &session,
                                       std::string const &device_name) -> JsonValue;
auto run_unlock_probe_case(FrameworkSession const &session,
                           ApfsApiScenario scenario,
                           UnlockApiKind api_kind,
                           std::string const &device_name,
                           std::string const &first_kind,
                           std::string const &first_value,
                           UnlockRecordKind unlock_record_kind,
                           std::optional<UnlockRecordCandidate> const &listed_candidate,
                           std::optional<RetrievedUnlockRecordBlob> const &retrieved_blob,
                           std::string const &password_literal,
                           UnlockPassphraseKind passphrase_kind,
                           UnlockOptionsKind options_kind) -> JsonValue;
auto run_unlock_probe_subprocess(FrameworkSession const &session,
                                 ApfsApiScenario scenario,
                                 UnlockApiKind api_kind,
                                 std::string const &device_name,
                                 std::string const &first_kind,
                                 std::string const &first_value,
                                 UnlockRecordKind unlock_record_kind,
                                 std::optional<UnlockRecordCandidate> const &listed_candidate,
                                 std::optional<RetrievedUnlockRecordBlob> const &retrieved_blob,
                                 std::string const &password_literal,
                                 UnlockPassphraseKind passphrase_kind,
                                 UnlockOptionsKind options_kind) -> JsonValue;
auto run_unlock_dry_run_case(FrameworkSession const &session,
                             UnlockApiKind api_kind,
                             std::string const &device_name) -> JsonValue;
auto run_unlock_live_probe(FrameworkSession const &session,
                           UnlockApiKind api_kind,
                           std::string const &device_name,
                           std::string const &password_literal) -> JsonValue;
auto firmlink_input_value(FirmlinkInputKind kind, std::string const &device_name) -> std::string;
auto make_firmlink_input(FirmlinkInputKind kind, std::string const &device_name, ApiStringInputStorage &storage)
    -> void *;
auto serialize_payload_bytes(JsonValue::Object &root, std::uint8_t const *payload, std::size_t length) -> void;
auto run_payload_get_capture_case(FrameworkSession const &session,
                                  PayloadApiKind api_kind,
                                  std::string const &device_name,
                                  PayloadInputKind input_kind,
                                  PayloadCallKind call_kind) -> JsonValue;
auto run_payload_get_capture_subprocess(FrameworkSession const &session,
                                        PayloadApiKind api_kind,
                                        std::string const &device_name,
                                        PayloadInputKind input_kind,
                                        PayloadCallKind call_kind) -> JsonValue;
auto run_payload_get_capture(FrameworkSession const &session,
                             PayloadApiKind api_kind,
                             std::string const &device_name) -> JsonValue;
auto firmlink_output_kinds() -> std::vector<FirmlinkOutputKind>;
auto firmlink_input_kinds() -> std::vector<FirmlinkInputKind>;
auto observe_firmlink_output(JsonValue::Object &storage,
                             FirmlinkOutputKind output_kind,
                             void *argument,
                             CFMutableDictionaryRef mutable_dictionary,
                             CFMutableDictionaryRef mutable_dictionary_slot,
                             CFTypeRef cf_type_slot,
                             CFArrayRef cf_array_slot,
                             void *raw_slot) -> void;
auto run_firmlink_get_case(FrameworkSession const &session,
                           FirmlinkApiKind api_kind,
                           std::string const &device_name,
                           FirmlinkInputKind input_kind,
                           FirmlinkOutputKind output_kind) -> JsonValue;
auto run_firmlink_get_subprocess(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name,
                                 FirmlinkInputKind input_kind,
                                 FirmlinkOutputKind output_kind) -> JsonValue;
auto run_firmlink_stitch_dry_run(FrameworkSession const &session,
                                 FirmlinkApiKind api_kind,
                                 std::string const &device_name) -> JsonValue;
auto run_firmlink_readonly_dry_run(FrameworkSession const &session,
                                   FirmlinkApiKind api_kind,
                                   std::string const &device_name) -> JsonValue;
auto record_stream_prepare_step(JsonValue &step,
                                void *stream_handle,
                                std::vector<std::uint8_t> const &slot_a,
                                std::vector<std::uint8_t> const &slot_b,
                                int return_code) -> void;
auto run_stream_create_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue;
auto run_stream_restore_scenario_case(FrameworkSession const &session, StreamApiKind api_kind) -> JsonValue;
auto run_apfs_api_case_inner(ProbeContext const &context) -> JsonValue;
auto run_apfs_api_subprocess(ProbeContext const &context) -> JsonValue;
auto call_apfs_two_arg_function(AbiApiKind api_kind, char const *first_argument, void *second_argument) -> int;
auto run_abi_matrix_case_inner(ProbeContext const &context) -> JsonValue;
auto run_experimental_subprocess(AbiCaseSpec const &spec) -> JsonValue;
auto run_experimental_abi_matrix(std::string const &device_name) -> JsonValue;
auto readonly_api_probe_json(std::string const &device_name, bool permission_blocked) -> JsonValue;
auto framework_probe_json() -> JsonValue;
auto sandbox_probe_json() -> JsonValue;
auto gather_mounts_for_device(std::string const &device_name) -> JsonValue;
auto inspect_device_node(std::string const &device_name) -> JsonValue;

auto gather_mounts_for_device(std::string const &device_name) -> JsonValue;

auto observe_cf_pointer(CFTypeRef value) -> JsonValue;

auto make_empty_cfdata() -> CFDataRef;

auto load_slurp_source_artifact(std::string const &device_name,
                                std::string const &artifact_directory,
                                ApfsApiScenario helper_scenario,
                                char const *label) -> SlurpTSourceArtifact;

auto load_slurp_t_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_v_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_lower_t_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_upper_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_lower_t_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_g_source_artifact(std::string const &device_name,
                                  std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_upper_g_source_artifact(std::string const &device_name,
                                        std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_g_unknown_source_artifact(std::string const &device_name,
                                          std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto load_slurp_upper_g_unknown_source_artifact(std::string const &device_name,
                                                std::string const &artifact_directory) -> SlurpTSourceArtifact;

auto probe_checksum_valid(JsonValue const &probe) -> bool;

auto probe_type_is_btree(JsonValue const &probe) -> bool;

auto probe_object_header_field(JsonValue const &probe,
                               char const *field,
                               std::string const &fallback = {}) -> std::string;

auto probe_checksum_valid(JsonValue const &probe) -> bool;

auto load_slurp_fsroot_index_artifact(std::string const &device_name,
                                      std::string const &artifact_directory,
                                      SlurpTSourceArtifact const &source,
                                      ApfsApiScenario index_scenario,
                                      char const *label) -> SlurpFsrootIndexArtifact;

auto slurp_fsroot_input_from_source(std::string const &device_name,
                                    SlurpTSourceArtifact const &source) -> SlurpFsrootLeafHarvestInput;

auto run_unlock_probe_subprocess(FrameworkSession const &session,
                                 ApfsApiScenario scenario,
                                 UnlockApiKind api_kind,
                                 std::string const &device_name,
                                 std::string const &first_kind,
                                 std::string const &first_value,
                                 UnlockRecordKind unlock_record_kind,
                                 std::optional<UnlockRecordCandidate> const &listed_candidate,
                                 std::optional<RetrievedUnlockRecordBlob> const &retrieved_blob,
                                 std::string const &password_literal,
                                 UnlockPassphraseKind passphrase_kind,
                                 UnlockOptionsKind options_kind) -> JsonValue;

auto directory_structure_target_volume_json(std::string const &device_name,
                                            SlurpTSourceArtifact const &source) -> JsonValue;
auto current_view_metric(JsonValue const &current_view,
                         char const *field,
                         long long fallback = 0) -> long long;
auto current_view_bool_metric(JsonValue const &current_view,
                              char const *field,
                              bool fallback = false) -> bool;
auto directory_structure_current_view_diagnostics(std::string const &device_name,
                                                  SlurpTSourceArtifact const &source,
                                                  DirectoryStructureIndexState const &index_state,
                                                  JsonValue const &current_view,
                                                  std::string const &source_mode) -> JsonValue;
auto normalized_directory_structure_from_current_view(JsonValue const &current_view,
                                                      std::string const &source_mode,
                                                      bool used_lower_t_fallback) -> JsonValue;
auto ensure_directory_structure_source(std::string const &device_name,
                                       std::string const &password_literal,
                                       bool password_literal_provided,
                                       std::string const &artifact_directory,
                                       bool upper_t,
                                       bool allow_live_generation,
                                       SlurpProbeCheckpointWriter &checkpoint,
                                       JsonValue &result,
                                       std::optional<std::chrono::seconds> timeout = std::nullopt) -> DirectoryStructureSourceState;
auto load_directory_structure_fsroot_index(std::string const &device_name,
                                           std::string const &artifact_directory,
                                           SlurpTSourceArtifact const &source,
                                           bool upper_t) -> SlurpFsrootIndexArtifact;
auto build_directory_structure_fsroot_index(std::string const &device_name,
                                            std::string const &artifact_directory,
                                            bool upper_t,
                                            bool checkpoint_enabled = false) -> JsonValue;
auto index_reuse_details(DirectoryStructureIndexState const &state,
                         SlurpTSourceArtifact const &source,
                         std::string const &label) -> JsonValue;
auto ensure_matching_directory_structure_fsroot_index(std::string const &device_name,
                                                      std::string const &artifact_directory,
                                                      SlurpTSourceArtifact const &source,
                                                      bool upper_t,
                                                      SlurpProbeCheckpointWriter &checkpoint,
                                                      JsonValue &result) -> DirectoryStructureIndexState;
auto run_encrypted_volume_directory_structure(std::string const &device_name,
                                              std::string const &password_literal,
                                              bool password_literal_provided,
                                              std::string const &artifact_directory,
                                              DirectoryStructureSourcePreference source_preference =
                                                  DirectoryStructureSourcePreference::Auto,
                                              bool allow_live_generation = true,
                                              std::optional<std::chrono::seconds> timeout = std::nullopt,
                                              ::apfs_poc::SlurpCurrentViewLimits limits = {},
                                              bool checkpoint_enabled = false) -> JsonValue;

}  // namespace apfs_poc::probe_internal
