#pragma once

#include "probe_core_types.h"

namespace apfs_poc::probe_internal {

auto raw_bytes_hex(std::uint8_t const *buffer, std::size_t length) -> std::string;
auto sha256_hex(std::uint8_t const *buffer, std::size_t length) -> std::string;
auto slurp_helper_artifact_filename(std::string const &device_name, ApfsApiScenario scenario) -> std::string;
auto parse_slurp_ascii_integer_after(std::string_view line, std::string_view key) -> std::optional<long long>;
auto probe_checksum_valid(JsonValue const &probe) -> bool;

struct SlurpStdoutReconTarget {
    bool enabled = false;
    std::uint64_t root_tree_oid = 0;
    std::uint64_t root_tree_paddr = 0;
    std::uint64_t block_size = 4096;
    std::uint64_t window_blocks = 256;
};

struct PendingSlurpWriteBand {
    std::optional<long long> band_num;
    std::optional<long long> offset;
    std::optional<long long> size;
    std::string line;
    std::uint64_t line_offset = 0;
};

class SlurpStdoutReconCollector {
public:
    explicit SlurpStdoutReconCollector(SlurpStdoutReconTarget target = {}) : target_(target) {}

    auto observe(char const *buffer, std::size_t length) -> void {
        if (buffer == nullptr || length == 0) {
            return;
        }
        reported_stdout_bytes_ += length;
        append_prefix(buffer, length);
        update_magic_flags(buffer, length);

        parse_buffer_.append(buffer, length);
        drain_parse_buffer();
    }

    [[nodiscard]] auto finish() const -> JsonValue {
        JsonValue signal = JsonValue::object();
        auto &root = signal.as_object();
        std::uint8_t const *prefix_bytes = reinterpret_cast<std::uint8_t const *>(prefix_capture_.data());
        root["capture_strategy"] = "targeted_stdout_frame_capture";
        root["captured_bytes"] = static_cast<long long>(prefix_capture_.size());
        root["reported_stdout_bytes"] = static_cast<long long>(reported_stdout_bytes_);
        root["preview_hex"] = raw_bytes_hex(prefix_bytes, std::min<std::size_t>(prefix_capture_.size(), 128));
        root["captured_sha256"] =
            prefix_capture_.empty() ? "" : sha256_hex(prefix_bytes, prefix_capture_.size());
        root["prefix_magic_ascii"] = prefix_capture_.substr(0, std::min<std::size_t>(prefix_capture_.size(), 16));
        root["contains_nxsb_magic"] = contains_nxsb_magic_;
        root["contains_apsb_magic"] = contains_apsb_magic_;
        root["checksum_valid_object_count"] = static_cast<long long>(checksum_valid_object_count_);
        root["first_checksum_valid_object"] = first_checksum_valid_object_;
        root["framing_detected"] = framing_detected_;
        root["write_band_count"] = static_cast<long long>(write_band_count_);
        root["data_frame_count"] = static_cast<long long>(data_frame_count_);
        root["complete_data_frame_count"] = static_cast<long long>(complete_data_frame_count_);
        root["truncated_data_frame_count"] =
            static_cast<long long>(truncated_data_frame_count_ + (expecting_payload_ ? 1 : 0));
        root["ended_inside_data_frame"] = expecting_payload_;
        root["pending_parse_buffer_bytes"] = static_cast<long long>(parse_buffer_.size());
        if (expecting_payload_) {
            root["partial_data_frame_captured_bytes"] = static_cast<long long>(parse_buffer_.size());
            root["partial_data_frame_expected_bytes"] = static_cast<long long>(expected_payload_bytes_);
        }
        root["framed_binary_bytes_captured"] = static_cast<long long>(framed_binary_bytes_captured_);
        root["framed_binary_bytes_reported"] = static_cast<long long>(framed_binary_bytes_reported_);
        root["aligned_4096_blocks_probed"] = static_cast<long long>(aligned_4096_blocks_probed_);
        root["first_data_frame"] = first_data_frame_;
        root["create_sparse_bundle"] = create_sparse_bundle_;
        root["target_window"] = target_window_json();
        root["target_window_frame_count"] = static_cast<long long>(target_window_frame_count_);
        root["target_window_payload_bytes"] = static_cast<long long>(target_window_payload_bytes_);
        root["target_window_checksum_valid_object_count"] =
            static_cast<long long>(target_window_checksum_valid_object_count_);
        root["first_target_window_frame"] = first_target_window_frame_;
        root["target_root_tree_frame_seen"] = target_root_tree_frame_seen_;
        root["target_root_tree_frame_captured"] = !direct_root_tree_frame_.is_null();
        root["direct_root_tree_frame"] = direct_root_tree_frame_;

        bool target_root_tree_match = false;
        if (!direct_root_tree_frame_.is_null()) {
            auto const &direct_object = direct_root_tree_frame_.as_object();
            auto verification_it = direct_object.find("root_tree_verification");
            if (verification_it != direct_object.end()) {
                target_root_tree_match =
                    verification_it->second.as_object().at("status").string_or() == "ok";
            }
        }
        root["target_root_tree_match"] = target_root_tree_match;
        root["has_apfs_object_signal"] = contains_nxsb_magic_ ||
                                         contains_apsb_magic_ ||
                                         checksum_valid_object_count_ > 0 ||
                                         target_root_tree_match;
        return signal;
    }

private:
    static constexpr std::size_t kReconBlockSize = 4096;
    static constexpr std::size_t kPrefixCaptureLimit = 1024 * 1024;

    SlurpStdoutReconTarget target_;
    std::string prefix_capture_;
    std::string magic_tail_;
    std::string parse_buffer_;
    std::uint64_t consumed_stream_bytes_ = 0;
    std::size_t reported_stdout_bytes_ = 0;
    bool contains_nxsb_magic_ = false;
    bool contains_apsb_magic_ = false;
    bool framing_detected_ = false;
    std::uint64_t write_band_count_ = 0;
    std::uint64_t data_frame_count_ = 0;
    std::uint64_t complete_data_frame_count_ = 0;
    std::uint64_t truncated_data_frame_count_ = 0;
    std::uint64_t framed_binary_bytes_captured_ = 0;
    std::uint64_t framed_binary_bytes_reported_ = 0;
    std::uint64_t aligned_4096_blocks_probed_ = 0;
    std::uint64_t checksum_valid_object_count_ = 0;
    std::uint64_t target_window_frame_count_ = 0;
    std::uint64_t target_window_payload_bytes_ = 0;
    std::uint64_t target_window_checksum_valid_object_count_ = 0;
    std::optional<std::uint64_t> sparsebundle_band_size_;
    std::optional<std::uint64_t> target_band_;
    std::optional<std::uint64_t> target_band_offset_;
    std::optional<std::uint64_t> target_window_start_;
    std::optional<std::uint64_t> target_window_end_;
    PendingSlurpWriteBand pending_write_band_;
    JsonValue first_data_frame_ = JsonValue();
    JsonValue first_checksum_valid_object_ = JsonValue();
    JsonValue first_target_window_frame_ = JsonValue();
    JsonValue direct_root_tree_frame_ = JsonValue();
    JsonValue create_sparse_bundle_ = JsonValue();
    bool expecting_payload_ = false;
    std::size_t expected_payload_bytes_ = 0;
    std::uint64_t payload_text_line_offset_ = 0;
    std::uint64_t payload_binary_offset_ = 0;
    PendingSlurpWriteBand payload_write_band_;
    bool target_root_tree_frame_seen_ = false;

    auto append_prefix(char const *buffer, std::size_t length) -> void {
        if (prefix_capture_.size() >= kPrefixCaptureLimit) {
            return;
        }
        std::size_t const remaining = kPrefixCaptureLimit - prefix_capture_.size();
        prefix_capture_.append(buffer, std::min<std::size_t>(remaining, length));
    }

    auto update_magic_flags(char const *buffer, std::size_t length) -> void {
        std::string window = magic_tail_;
        window.append(buffer, length);
        contains_nxsb_magic_ = contains_nxsb_magic_ || window.find("NXSB") != std::string::npos;
        contains_apsb_magic_ = contains_apsb_magic_ || window.find("APSB") != std::string::npos;
        if (window.size() > 3) {
            magic_tail_ = window.substr(window.size() - 3);
        } else {
            magic_tail_ = std::move(window);
        }
    }

    auto drain_parse_buffer() -> void {
        while (true) {
            if (expecting_payload_) {
                if (parse_buffer_.size() < expected_payload_bytes_) {
                    return;
                }
                process_payload(reinterpret_cast<std::uint8_t const *>(parse_buffer_.data()),
                                expected_payload_bytes_);
                parse_buffer_.erase(0, expected_payload_bytes_);
                consumed_stream_bytes_ += expected_payload_bytes_;
                expecting_payload_ = false;
                expected_payload_bytes_ = 0;
                pending_write_band_ = PendingSlurpWriteBand {};
                continue;
            }

            std::size_t const line_end = parse_buffer_.find('\n');
            if (line_end == std::string::npos) {
                return;
            }
            std::string line = parse_buffer_.substr(0, line_end);
            std::uint64_t const line_offset = consumed_stream_bytes_;
            parse_buffer_.erase(0, line_end + 1);
            consumed_stream_bytes_ += static_cast<std::uint64_t>(line_end + 1);
            process_line(line, line_offset);
        }
    }

    auto process_line(std::string_view line, std::uint64_t line_offset) -> void {
        if (line.rfind("> create_sparse_bundle ", 0) == 0) {
            framing_detected_ = true;
            JsonValue create = JsonValue::object();
            auto &object = create.as_object();
            object["line_offset"] = static_cast<long long>(line_offset);
            object["line"] = std::string(line);
            if (auto band_size = parse_slurp_ascii_integer_after(line, "band-size=");
                band_size.has_value() && band_size.value() > 0) {
                sparsebundle_band_size_ = static_cast<std::uint64_t>(band_size.value());
                object["band_size"] = band_size.value();
                compute_target_window();
            }
            create_sparse_bundle_ = std::move(create);
            return;
        }

        if (line.rfind("> write_band ", 0) == 0) {
            pending_write_band_ = PendingSlurpWriteBand {
                .band_num = parse_slurp_ascii_integer_after(line, "band_num="),
                .offset = parse_slurp_ascii_integer_after(line, "offset="),
                .size = parse_slurp_ascii_integer_after(line, "size="),
                .line = std::string(line),
                .line_offset = line_offset,
            };
            framing_detected_ = true;
            ++write_band_count_;
            return;
        }

        if (line.rfind("> data binary ", 0) == 0) {
            framing_detected_ = true;
            ++data_frame_count_;
            std::optional<long long> const payload_size =
                parse_slurp_ascii_integer_after(line, "> data binary ");
            std::size_t const expected =
                payload_size.has_value() && payload_size.value() > 0
                    ? static_cast<std::size_t>(payload_size.value())
                    : 0;
            framed_binary_bytes_reported_ += expected;
            payload_text_line_offset_ = line_offset;
            payload_binary_offset_ = consumed_stream_bytes_;
            payload_write_band_ = pending_write_band_;
            if (expected == 0) {
                ++complete_data_frame_count_;
                pending_write_band_ = PendingSlurpWriteBand {};
                return;
            }
            expecting_payload_ = true;
            expected_payload_bytes_ = expected;
        }
    }

    auto process_payload(std::uint8_t const *payload, std::size_t size) -> void {
        ++complete_data_frame_count_;
        framed_binary_bytes_captured_ += size;

        if (first_data_frame_.is_null()) {
            first_data_frame_ = frame_summary(payload, size, 0);
        }

        if (!target_window_ready() || payload_write_band_.band_num.value_or(-1) !=
                                          static_cast<long long>(target_band_.value())) {
            return;
        }
        if (!payload_write_band_.offset.has_value()) {
            return;
        }

        std::uint64_t const frame_offset =
            static_cast<std::uint64_t>(payload_write_band_.offset.value());
        std::uint64_t const frame_end = frame_offset + static_cast<std::uint64_t>(size);
        bool const intersects_window = frame_offset < target_window_end_.value() &&
                                       frame_end > target_window_start_.value();
        if (!intersects_window) {
            return;
        }

        ++target_window_frame_count_;
        target_window_payload_bytes_ += size;
        if (first_target_window_frame_.is_null()) {
            first_target_window_frame_ = frame_summary(payload, size, 0);
        }

        if (size >= kReconBlockSize && size % kReconBlockSize == 0) {
            std::size_t const blocks_in_frame = size / kReconBlockSize;
            for (std::size_t block_index = 0; block_index < blocks_in_frame; ++block_index) {
                std::uint64_t const block_band_offset =
                    frame_offset + static_cast<std::uint64_t>(block_index * kReconBlockSize);
                if (block_band_offset < target_window_start_.value() ||
                    block_band_offset >= target_window_end_.value()) {
                    continue;
                }
                ++aligned_4096_blocks_probed_;
                std::uint8_t const *block_ptr = payload + block_index * kReconBlockSize;
                std::vector<std::uint8_t> block(block_ptr, block_ptr + kReconBlockSize);
                JsonValue probe = probe_apfs_object_block(block);
                if (probe_checksum_valid(probe)) {
                    ++checksum_valid_object_count_;
                    ++target_window_checksum_valid_object_count_;
                    if (first_checksum_valid_object_.is_null()) {
                        first_checksum_valid_object_ =
                            checksum_valid_hit_json(block_index, block_band_offset, std::move(probe));
                    }
                }

                if (target_band_offset_.has_value() && block_band_offset == target_band_offset_.value()) {
                    target_root_tree_frame_seen_ = true;
                    JsonValue verification =
                        verify_apfs_btree_root_block(block, target_.root_tree_oid, 0x0000000eU);
                    direct_root_tree_frame_ =
                        direct_root_tree_frame_json(block, block_index, block_band_offset, std::move(probe), std::move(verification));
                }
            }
        }
    }

    [[nodiscard]] auto frame_summary(std::uint8_t const *payload,
                                     std::size_t size,
                                     std::size_t block_index) const -> JsonValue {
        JsonValue frame = JsonValue::object();
        auto &object = frame.as_object();
        object["text_line_offset"] = static_cast<long long>(payload_text_line_offset_);
        object["binary_offset"] = static_cast<long long>(payload_binary_offset_);
        object["expected_bytes"] = static_cast<long long>(expected_payload_bytes_);
        object["captured_bytes"] = static_cast<long long>(size);
        object["complete"] = true;
        if (payload_write_band_.band_num.has_value()) {
            object["band_num"] = payload_write_band_.band_num.value();
        }
        if (payload_write_band_.offset.has_value()) {
            object["band_offset"] =
                payload_write_band_.offset.value() + static_cast<long long>(block_index * kReconBlockSize);
        }
        if (payload_write_band_.size.has_value()) {
            object["write_band_size"] = payload_write_band_.size.value();
        }
        if (!payload_write_band_.line.empty()) {
            object["write_band_line"] = payload_write_band_.line;
        }
        if (size > 0) {
            object["payload_preview_hex"] = raw_bytes_hex(payload, std::min<std::size_t>(size, 64));
            object["payload_sha256"] = sha256_hex(payload, size);
        }
        return frame;
    }

    [[nodiscard]] auto checksum_valid_hit_json(std::size_t block_index,
                                               std::uint64_t block_band_offset,
                                               JsonValue probe) const -> JsonValue {
        JsonValue hit = JsonValue::object();
        auto &object = hit.as_object();
        object["frame_index"] = static_cast<long long>(data_frame_count_ - 1);
        object["block_index_in_frame"] = static_cast<long long>(block_index);
        object["band_num"] = payload_write_band_.band_num.value_or(-1);
        object["band_offset"] = static_cast<long long>(block_band_offset);
        object["object_probe"] = std::move(probe);
        return hit;
    }

    [[nodiscard]] auto direct_root_tree_frame_json(std::vector<std::uint8_t> const &block,
                                                   std::size_t block_index,
                                                   std::uint64_t block_band_offset,
                                                   JsonValue object_probe,
                                                   JsonValue verification) const -> JsonValue {
        JsonValue direct = frame_summary(block.data(), block.size(), block_index);
        auto &object = direct.as_object();
        object["frame_index"] = static_cast<long long>(data_frame_count_ - 1);
        object["block_index_in_frame"] = static_cast<long long>(block_index);
        object["band_offset"] = static_cast<long long>(block_band_offset);
        object["root_tree_oid"] = static_cast<long long>(target_.root_tree_oid);
        object["root_tree_paddr"] = static_cast<long long>(target_.root_tree_paddr);
        object["object_probe"] = std::move(object_probe);
        object["root_tree_verification"] = std::move(verification);
        return direct;
    }

    auto compute_target_window() -> void {
        if (!target_.enabled || !sparsebundle_band_size_.has_value() || target_.block_size == 0) {
            return;
        }
        if (sparsebundle_band_size_.value() % target_.block_size != 0) {
            return;
        }
        std::uint64_t const blocks_per_band = sparsebundle_band_size_.value() / target_.block_size;
        if (blocks_per_band == 0) {
            return;
        }
        target_band_ = target_.root_tree_paddr / blocks_per_band;
        target_band_offset_ = (target_.root_tree_paddr % blocks_per_band) * target_.block_size;
        std::uint64_t const window_bytes = target_.window_blocks * target_.block_size;
        target_window_start_ = target_band_offset_.value() > window_bytes
            ? target_band_offset_.value() - window_bytes
            : 0;
        target_window_end_ = target_band_offset_.value() + target_.block_size + window_bytes;
    }

    [[nodiscard]] auto target_window_ready() const -> bool {
        return target_.enabled &&
               target_band_.has_value() &&
               target_band_offset_.has_value() &&
               target_window_start_.has_value() &&
               target_window_end_.has_value();
    }

    [[nodiscard]] auto target_window_json() const -> JsonValue {
        JsonValue window = JsonValue::object();
        auto &object = window.as_object();
        object["enabled"] = target_.enabled;
        object["root_tree_oid"] = static_cast<long long>(target_.root_tree_oid);
        object["root_tree_paddr"] = static_cast<long long>(target_.root_tree_paddr);
        object["block_size"] = static_cast<long long>(target_.block_size);
        object["window_blocks_each_side"] = static_cast<long long>(target_.window_blocks);
        if (sparsebundle_band_size_.has_value()) {
            object["band_size"] = static_cast<long long>(sparsebundle_band_size_.value());
        }
        object["resolved"] = target_window_ready();
        if (target_window_ready()) {
            object["target_band_num"] = static_cast<long long>(target_band_.value());
            object["target_band_offset"] = static_cast<long long>(target_band_offset_.value());
            object["window_start_offset"] = static_cast<long long>(target_window_start_.value());
            object["window_end_offset_exclusive"] = static_cast<long long>(target_window_end_.value());
        }
        return window;
    }
};

struct SlurpFsrootIndexArtifact {
    bool available = false;
    bool matches_source = false;
    std::string error;
    std::string artifact_path;
    JsonValue summary = JsonValue::object();
    JsonValue index = JsonValue::object();
};

struct SlurpSourceMode {
    std::string key;
    std::string label;
    std::string mode_flag;
    ApfsApiScenario helper_scenario;
    std::optional<ApfsApiScenario> index_scenario;
    std::optional<ApfsApiScenario> current_view_scenario;
    std::optional<ApfsApiScenario> private_namespace_scenario;
};

struct SlurpAcquisitionSourceMode {
    std::string key;
    std::string label;
    std::string mode_flag;
    ApfsApiScenario helper_scenario;
    std::optional<ApfsApiScenario> index_scenario;
    std::optional<ApfsApiScenario> current_view_scenario;
    std::optional<ApfsApiScenario> private_namespace_scenario;
    bool supports_fsroot_analysis = false;
};

enum class LowerTFsrootLeafAnalysisKind {
    Harvest,
    Provenance,
};

struct DirectoryStructureSourceState {
    SlurpTSourceArtifact source;
    bool live_generated = false;
    std::string label;
};

struct DirectoryStructureIndexState {
    SlurpFsrootIndexArtifact index;
    std::string reuse_mode = "unavailable";
    JsonValue build_result = JsonValue::object();
};




}  // namespace apfs_poc::probe_internal
