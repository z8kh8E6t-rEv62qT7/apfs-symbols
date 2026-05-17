#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto ondisk_cf_number_to_long_long(CFTypeRef value) -> std::optional<long long> {
    if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID()) {
        return std::nullopt;
    }
    long long out = 0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &out)) {
        return std::nullopt;
    }
    return out;
}

auto find_sparsebundle_root_for_harvest(std::filesystem::path const &root_path) -> std::optional<std::filesystem::path> {
    if (root_path.extension() == ".sparsebundle" && std::filesystem::is_directory(root_path)) {
        return root_path;
    }
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec) && it->path().extension() == ".sparsebundle") {
            return it->path();
        }
    }
    return std::nullopt;
}

auto output_hint_allows_linear_block_image(std::string const &hint) -> bool {
    return hint == "linear_block_image" || hint == "sparse_dmg" || hint == "raw_output_recon";
}

auto find_linear_block_image_for_harvest(std::filesystem::path const &root_path,
                                         std::uint64_t block_size) -> std::optional<std::filesystem::path> {
    if (block_size == 0) {
        return std::nullopt;
    }

    std::error_code ec;
    if (std::filesystem::is_regular_file(root_path, ec)) {
        std::uintmax_t const size = std::filesystem::file_size(root_path, ec);
        if (!ec && size >= block_size) {
            return root_path;
        }
    }

    if (!std::filesystem::exists(root_path, ec) || !std::filesystem::is_directory(root_path, ec)) {
        return std::nullopt;
    }

    std::optional<std::filesystem::path> best_path;
    std::uintmax_t best_size = 0;
    for (std::filesystem::recursive_directory_iterator it(
             root_path,
             std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) {
            continue;
        }
        std::uintmax_t const size = it->file_size(ec);
        if (ec || size < block_size || size <= best_size) {
            continue;
        }
        best_path = it->path();
        best_size = size;
    }
    return best_path;
}

auto plist_integer_value_for_harvest(std::filesystem::path const &plist_path,
                                     char const *key,
                                     JsonValue &diagnostics) -> std::optional<long long> {
    auto &root = diagnostics.as_object();
    root["plist_path"] = plist_path.string();
    root["key"] = key;
    std::error_code ec;
    std::uintmax_t const file_size = std::filesystem::file_size(plist_path, ec);
    if (ec) {
        root["status"] = "error";
        root["error"] = ec.message();
        return std::nullopt;
    }
    if (file_size == 0 || file_size > static_cast<std::uintmax_t>(std::numeric_limits<CFIndex>::max())) {
        root["status"] = "blocked";
        root["error"] = "plist size is invalid for CFDataCreate";
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file_size));
    std::ifstream stream(plist_path, std::ios::binary);
    if (!stream) {
        root["status"] = "error";
        root["error"] = "failed to open plist";
        return std::nullopt;
    }
    stream.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
        root["status"] = "error";
        root["error"] = "failed to read complete plist";
        return std::nullopt;
    }

    CFDataRef data = CFDataCreate(kCFAllocatorDefault, bytes.data(), static_cast<CFIndex>(bytes.size()));
    if (data == nullptr) {
        root["status"] = "error";
        root["error"] = "CFDataCreate failed";
        return std::nullopt;
    }

    CFPropertyListFormat format = kCFPropertyListXMLFormat_v1_0;
    CFErrorRef error = nullptr;
    CFPropertyListRef plist =
        CFPropertyListCreateWithData(kCFAllocatorDefault, data, kCFPropertyListImmutable, &format, &error);
    CFRelease(data);
    if (plist == nullptr) {
        root["status"] = "error";
        root["error"] = ondisk_cf_error_description(error);
        if (error != nullptr) {
            CFRelease(error);
        }
        return std::nullopt;
    }
    if (error != nullptr) {
        CFRelease(error);
    }

    std::optional<long long> value;
    if (CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
        value = ondisk_cf_number_to_long_long(
            ondisk_dictionary_lookup(static_cast<CFDictionaryRef>(plist), key));
    }
    CFRelease(plist);
    if (!value.has_value()) {
        root["status"] = "blocked";
        root["error"] = "plist key is missing or is not an integer";
        return std::nullopt;
    }

    root["status"] = "ok";
    root["value"] = *value;
    return value;
}

auto parse_hex_band_name(std::string const &name) -> std::optional<std::uint64_t> {
    if (name.empty()) {
        return std::nullopt;
    }
    try {
        std::size_t parsed = 0;
        std::uint64_t value = std::stoull(name, &parsed, 16);
        if (parsed != name.size()) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

auto populate_band_file_metadata(SparsebundleHarvestBand &band) -> bool {
    struct stat st {};
    if (stat(band.band_path.c_str(), &st) != 0) {
        return false;
    }
    band.file_size = static_cast<std::uintmax_t>(st.st_size);
#if defined(__APPLE__)
    band.mtime_sec = static_cast<std::int64_t>(st.st_mtimespec.tv_sec);
    band.mtime_nsec = static_cast<std::int64_t>(st.st_mtimespec.tv_nsec);
#else
    band.mtime_sec = static_cast<std::int64_t>(st.st_mtim.tv_sec);
    band.mtime_nsec = static_cast<std::int64_t>(st.st_mtim.tv_nsec);
#endif
    return true;
}

auto analyze_sparsebundle_for_leaf_harvest(std::string const &output_directory,
                                           std::uint64_t block_size,
                                           std::string const &output_format_hint) -> SparsebundleHarvestGeometry {
    SparsebundleHarvestGeometry geometry;
    geometry.output_root = output_directory;
    geometry.block_size = block_size;
    auto &root = geometry.analysis.as_object();
    root["status"] = "blocked";
    root["output_root"] = output_directory;
    root["output_format_hint"] = output_format_hint;
    root["block_size"] = static_cast<long long>(block_size);

    if (block_size == 0) {
        geometry.error = "invalid block size";
        root["error"] = geometry.error;
        return geometry;
    }

    std::optional<std::filesystem::path> sparsebundle_root = find_sparsebundle_root_for_harvest(output_directory);
    if (!sparsebundle_root.has_value()) {
        if (!output_hint_allows_linear_block_image(output_format_hint)) {
            geometry.error = "no sparsebundle directory found in slurp output";
            root["error"] = geometry.error;
            return geometry;
        }

        std::optional<std::filesystem::path> linear_image =
            find_linear_block_image_for_harvest(output_directory, block_size);
        if (!linear_image.has_value()) {
            geometry.error = "no sparsebundle directory or readable linear block image found in slurp output";
            root["blocked_reason"] = "unsupported_helper_output_format";
            root["error"] = geometry.error;
            return geometry;
        }

        std::error_code image_error;
        std::uintmax_t const image_size = std::filesystem::file_size(*linear_image, image_error);
        if (image_error || image_size < block_size) {
            geometry.error = image_error ? image_error.message() : "linear block image is smaller than one APFS block";
            root["blocked_reason"] = "unsupported_helper_output_format";
            root["image_path"] = linear_image->string();
            root["error"] = geometry.error;
            return geometry;
        }

        geometry.output_format = "linear_block_image";
        geometry.sparsebundle_path = *linear_image;
        geometry.bands_path = linear_image->parent_path();
        geometry.band_size = static_cast<std::uint64_t>(image_size);
        geometry.blocks_per_band = static_cast<std::uint64_t>(image_size / block_size);
        SparsebundleHarvestBand band;
        band.band_index = 0;
        band.band_name = linear_image->filename().string();
        band.band_path = *linear_image;
        band.file_size = image_size;
        (void)populate_band_file_metadata(band);
        band.block_count = geometry.blocks_per_band;
        geometry.bands.push_back(std::move(band));

        root["status"] = "ok";
        root["output_format"] = geometry.output_format;
        root["image_path"] = linear_image->string();
        root["image_size"] = static_cast<long long>(image_size);
        root["block_count"] = static_cast<long long>(geometry.blocks_per_band);
        root["band_file_count"] = 1LL;
        root["min_band_index"] = 0LL;
        root["max_band_index"] = 0LL;
        root["band_size"] = static_cast<long long>(geometry.band_size);
        root["blocks_per_band"] = static_cast<long long>(geometry.blocks_per_band);
        geometry.ok = true;
        return geometry;
    }

    geometry.output_format = "sparsebundle";
    root["output_format"] = geometry.output_format;
    geometry.sparsebundle_path = *sparsebundle_root;
    root["sparsebundle_path"] = geometry.sparsebundle_path.string();

    std::filesystem::path const info_plist_path = geometry.sparsebundle_path / "Info.plist";
    root["info_plist_path"] = info_plist_path.string();
    if (!std::filesystem::exists(info_plist_path)) {
        geometry.error = "sparsebundle Info.plist is missing";
        root["error"] = geometry.error;
        return geometry;
    }

    JsonValue plist_diagnostics = JsonValue::object();
    std::optional<long long> band_size_value =
        plist_integer_value_for_harvest(info_plist_path, "band-size", plist_diagnostics);
    root["info_plist_band_size"] = plist_diagnostics;
    if (!band_size_value.has_value() || *band_size_value <= 0) {
        geometry.error = "sparsebundle band-size is unavailable";
        root["error"] = geometry.error;
        return geometry;
    }
    geometry.band_size = static_cast<std::uint64_t>(*band_size_value);
    if (geometry.band_size % block_size != 0) {
        geometry.error = "sparsebundle band-size is not aligned to APFS block size";
        root["band_size"] = static_cast<long long>(geometry.band_size);
        root["error"] = geometry.error;
        return geometry;
    }
    geometry.blocks_per_band = geometry.band_size / block_size;
    geometry.bands_path = geometry.sparsebundle_path / "bands";
    root["band_size"] = static_cast<long long>(geometry.band_size);
    root["blocks_per_band"] = static_cast<long long>(geometry.blocks_per_band);
    root["bands_path"] = geometry.bands_path.string();

    if (!std::filesystem::exists(geometry.bands_path) || !std::filesystem::is_directory(geometry.bands_path)) {
        geometry.error = "sparsebundle bands directory is missing";
        root["error"] = geometry.error;
        return geometry;
    }

    std::error_code ec;
    for (std::filesystem::directory_iterator it(geometry.bands_path, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) {
            continue;
        }
        std::optional<std::uint64_t> band_index = parse_hex_band_name(it->path().filename().string());
        if (!band_index.has_value()) {
            continue;
        }
        std::uintmax_t const file_size = it->file_size(ec);
        if (ec || file_size < block_size) {
            continue;
        }
        SparsebundleHarvestBand band;
        band.band_index = *band_index;
        band.band_name = it->path().filename().string();
        band.band_path = it->path();
        band.file_size = file_size;
        (void)populate_band_file_metadata(band);
        band.block_count = static_cast<std::uint64_t>(file_size / block_size);
        geometry.bands.push_back(std::move(band));
    }
    if (ec) {
        geometry.error = ec.message();
        root["error"] = geometry.error;
        return geometry;
    }
    if (geometry.bands.empty()) {
        geometry.error = "no readable sparsebundle band files were found";
        root["error"] = geometry.error;
        return geometry;
    }

    std::sort(geometry.bands.begin(), geometry.bands.end(), [](SparsebundleHarvestBand const &left,
                                                               SparsebundleHarvestBand const &right) {
        return left.band_index < right.band_index;
    });
    root["band_file_count"] = static_cast<long long>(geometry.bands.size());
    root["min_band_index"] = static_cast<long long>(geometry.bands.front().band_index);
    root["max_band_index"] = static_cast<long long>(geometry.bands.back().band_index);
    root["status"] = "ok";
    geometry.ok = true;
    return geometry;
}

auto directory_record_dedupe_key(DecodedDirectoryRecord const &record) -> std::string {
    return std::to_string(record.parent_inode_id) + '\x1f' + record.name;
}

auto harvest_probe_checksum_valid(JsonValue const &probe) -> bool {
    auto verification_it = probe.as_object().find("verification");
    if (verification_it == probe.as_object().end()) {
        return false;
    }
    auto checksum_it = verification_it->second.as_object().find("checksum_valid");
    return checksum_it != verification_it->second.as_object().end() && checksum_it->second.bool_or(false);
}

auto harvest_probe_type_is_btree(JsonValue const &probe) -> bool {
    auto verification_it = probe.as_object().find("verification");
    if (verification_it == probe.as_object().end()) {
        return false;
    }
    auto btree_it = verification_it->second.as_object().find("type_is_btree");
    return btree_it != verification_it->second.as_object().end() && btree_it->second.bool_or(false);
}

auto harvest_probe_object_header_field(JsonValue const &probe,
                                       char const *field,
                                       std::string const &fallback) -> std::string {
    auto header_it = probe.as_object().find("object_header");
    if (header_it == probe.as_object().end()) {
        return fallback;
    }
    auto value_it = header_it->second.as_object().find(field);
    if (value_it == header_it->second.as_object().end()) {
        return fallback;
    }
    return value_it->second.string_or(fallback);
}

auto harvest_probe_object_header_int_field(JsonValue const &probe,
                                           char const *field,
                                           long long fallback) -> long long {
    auto header_it = probe.as_object().find("object_header");
    if (header_it == probe.as_object().end()) {
        return fallback;
    }
    auto value_it = header_it->second.as_object().find(field);
    if (value_it == header_it->second.as_object().end()) {
        return fallback;
    }
    return value_it->second.int_or(fallback);
}

auto fs_tree_node_summary_json(std::uint64_t paddr,
                               SparsebundleHarvestBand const &band,
                               std::uint64_t block_index_in_band,
                               std::uint64_t block_size,
                               JsonValue const &probe) -> JsonValue {
    JsonValue summary = JsonValue::object();
    auto &root = summary.as_object();
    root["paddr"] = static_cast<long long>(paddr);
    root["band_index"] = static_cast<long long>(band.band_index);
    root["band_name"] = band.band_name;
    root["offset"] = static_cast<long long>(block_index_in_band * block_size);
    root["object_header"] = probe.as_object().at("object_header");
    if (auto summary_it = probe.as_object().find("btree_node_summary"); summary_it != probe.as_object().end()) {
        root["btree_node_summary"] = summary_it->second;
    }
    return summary;
}

auto record_source_to_json(HarvestedRecordSource const &source) -> JsonValue {
    JsonValue object = JsonValue::object();
    auto &root = object.as_object();
    root["source_xid"] = static_cast<long long>(source.source_xid);
    root["source_oid"] = static_cast<long long>(source.source_oid);
    root["source_paddr"] = static_cast<long long>(source.source_paddr);
    root["band_name"] = source.band_name;
    root["offset"] = static_cast<long long>(source.offset);
    root["node_level"] = static_cast<long long>(source.node_level);
    root["node_is_root"] = source.node_is_root;
    root["node_is_leaf"] = source.node_is_leaf;
    root["sequence"] = static_cast<long long>(source.sequence);
    return object;
}

auto record_source_is_newer(HarvestedRecordSource const &candidate,
                            HarvestedRecordSource const &current) -> bool {
    if (candidate.source_xid != current.source_xid) {
        return candidate.source_xid > current.source_xid;
    }
    return std::tie(candidate.source_paddr,
                    candidate.offset,
                    candidate.source_oid,
                    candidate.sequence) >
           std::tie(current.source_paddr,
                    current.offset,
                    current.source_oid,
                    current.sequence);
}

auto make_record_source(std::uint64_t node_xid,
                        std::uint64_t node_oid,
                        std::uint64_t paddr,
                        SparsebundleHarvestBand const &band,
                        std::uint64_t offset,
                        BtreeNode const &node,
                        std::uint64_t sequence) -> HarvestedRecordSource {
    return HarvestedRecordSource {
        .source_xid = node_xid,
        .source_oid = node_oid,
        .source_paddr = paddr,
        .band_name = band.band_name,
        .offset = offset,
        .node_level = node.level,
        .node_is_root = (node.flags & kBtreeNodeRoot) != 0,
        .node_is_leaf = (node.flags & kBtreeNodeLeaf) != 0,
        .sequence = sequence,
    };
}

auto build_deduped_fsroot_versions(std::vector<HarvestedInodeVersion> const &inode_versions,
                                   std::vector<HarvestedDirectoryRecordVersion> const &directory_versions,
                                   std::uint64_t skipped_record_count,
                                   std::uint64_t malformed_record_count) -> DedupedFsrootVersions {
    DedupedFsrootVersions deduped;
    deduped.records.skipped_record_count = skipped_record_count;
    deduped.records.malformed_record_count = malformed_record_count;

    for (HarvestedInodeVersion const &version : inode_versions) {
        deduped.inode_version_counts[version.inode.inode_id]++;
        auto it = deduped.latest_inodes.find(version.inode.inode_id);
        if (it == deduped.latest_inodes.end() || record_source_is_newer(version.source, it->second.source)) {
            deduped.latest_inodes[version.inode.inode_id] = version;
        }
    }

    for (HarvestedDirectoryRecordVersion const &version : directory_versions) {
        std::string const key = directory_record_dedupe_key(version.record);
        deduped.directory_record_version_counts[key]++;
        auto it = deduped.latest_directory_records.find(key);
        if (it == deduped.latest_directory_records.end() || record_source_is_newer(version.source, it->second.source)) {
            deduped.latest_directory_records[key] = version;
        }
    }

    for (auto const &[inode_id, version] : deduped.latest_inodes) {
        deduped.records.inodes[inode_id] = version.inode;
    }
    for (auto const &[key, version] : deduped.latest_directory_records) {
        (void)key;
        deduped.records.directory_records.push_back(version.record);
    }
    return deduped;
}

auto build_deduped_fsroot_versions(SlurpFsrootLeafScanResult const &scan_result) -> DedupedFsrootVersions {
    return build_deduped_fsroot_versions(
        scan_result.inode_versions,
        scan_result.directory_versions,
        static_cast<std::uint64_t>(scan_result.scan_summary.as_object().at("skipped_record_count").int_or()),
        static_cast<std::uint64_t>(scan_result.scan_summary.as_object().at("malformed_record_count").int_or()));
}

auto harvested_node_version_to_json(ScannedFsTreeNodeVersion const &version) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &root = json.as_object();
    root["source"] = record_source_to_json(version.source);
    JsonValue child_oids = JsonValue::array();
    for (std::uint64_t child_oid : version.child_oids) {
        child_oids.as_array().emplace_back(static_cast<long long>(child_oid));
    }
    root["child_oids"] = std::move(child_oids);
    JsonValue branch_entries = JsonValue::array();
    for (FsTreeBranchEntry const &entry : version.branch_entries) {
        JsonValue item = JsonValue::object();
        item.as_object()["key_hex"] = entry.key_hex;
        item.as_object()["child_oid"] = static_cast<long long>(entry.child_oid);
        branch_entries.as_array().push_back(std::move(item));
    }
    root["branch_entries"] = std::move(branch_entries);
    return json;
}

auto harvested_inode_version_to_json(HarvestedInodeVersion const &version) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &root = json.as_object();
    root["source"] = record_source_to_json(version.source);
    root["inode"] = inode_to_json(version.inode);
    return json;
}

auto harvested_directory_record_version_to_json(HarvestedDirectoryRecordVersion const &version) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &root = json.as_object();
    root["source"] = record_source_to_json(version.source);
    root["directory_record"] = directory_record_to_json(version.record);
    return json;
}

auto fsroot_index_sidecar_path(std::string const &index_artifact_path,
                               char const *suffix) -> std::filesystem::path {
    std::filesystem::path base(index_artifact_path);
    if (base.extension() == ".json") {
        base.replace_extension("");
    }
    return std::filesystem::path(base.string() + suffix);
}

auto write_text_atomically(std::filesystem::path const &path,
                           std::string const &text) -> void {
    std::filesystem::create_directories(path.parent_path());
    std::filesystem::path temp_path = path;
    temp_path += ".tmp." + std::to_string(getpid());
    {
        std::ofstream stream(temp_path, std::ios::binary);
        stream << text;
        stream.close();
        if (!stream) {
            std::error_code remove_error;
            std::filesystem::remove(temp_path, remove_error);
            throw std::runtime_error("failed to write fsroot index sidecar: " + temp_path.string());
        }
    }
    std::error_code rename_error;
    std::filesystem::rename(temp_path, path, rename_error);
    if (rename_error) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        throw std::runtime_error("failed to publish fsroot index sidecar: " + path.string());
    }
}

template <typename VectorType, typename Convert>
auto write_ndjson_sidecar(std::filesystem::path const &path,
                          VectorType const &records,
                          Convert convert) -> void {
    std::ostringstream stream;
    for (auto const &record : records) {
        stream << convert(record).to_string() << '\n';
    }
    write_text_atomically(path, stream.str());
}

template <typename Callback>
auto read_ndjson_sidecar(std::filesystem::path const &path,
                         Callback callback,
                         std::string &error) -> bool {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "failed to open fsroot index sidecar: " + path.string();
        return false;
    }
    std::string line;
    std::uint64_t line_number = 0;
    while (std::getline(stream, line)) {
        line_number++;
        if (line.empty()) {
            continue;
        }
        try {
            callback(parse_json(line));
        } catch (std::exception const &exception) {
            error = "failed to parse fsroot index sidecar " + path.string() +
                    " line " + std::to_string(line_number) + ": " + exception.what();
            return false;
        }
    }
    if (!stream.eof()) {
        error = "failed while reading fsroot index sidecar: " + path.string();
        return false;
    }
    return true;
}

auto parse_record_source_json(JsonValue const &json) -> HarvestedRecordSource {
    auto const &root = json.as_object();
    HarvestedRecordSource source;
    source.source_xid = static_cast<std::uint64_t>(root.at("source_xid").int_or());
    source.source_oid = static_cast<std::uint64_t>(root.at("source_oid").int_or());
    source.source_paddr = static_cast<std::uint64_t>(root.at("source_paddr").int_or());
    source.band_name = root.at("band_name").string_or();
    source.offset = static_cast<std::uint64_t>(root.at("offset").int_or());
    source.node_level = static_cast<std::uint32_t>(root.at("node_level").int_or());
    source.node_is_root = root.at("node_is_root").bool_or(false);
    source.node_is_leaf = root.at("node_is_leaf").bool_or(false);
    source.sequence = static_cast<std::uint64_t>(root.at("sequence").int_or());
    return source;
}

auto parse_inode_json(JsonValue const &json) -> DecodedInode {
    auto const &root = json.as_object();
    DecodedInode inode;
    inode.inode_id = static_cast<std::uint64_t>(root.at("inode_id").int_or());
    inode.parent_inode_id = static_cast<std::uint64_t>(root.at("parent_inode_id").int_or());
    inode.private_id = static_cast<std::uint64_t>(root.at("private_id").int_or());
    inode.mode = static_cast<std::uint16_t>(root.at("mode").int_or());
    inode.uid = static_cast<std::uint32_t>(root.at("uid").int_or());
    inode.gid = static_cast<std::uint32_t>(root.at("gid").int_or());
    inode.nlink = static_cast<std::uint32_t>(root.at("nlink").int_or());
    inode.bsd_flags = static_cast<std::uint32_t>(root.at("bsd_flags").int_or());
    inode.logical_size = static_cast<std::uint64_t>(root.at("logical_size").int_or());
    inode.allocated_size_present = !root.at("allocated_size").is_null();
    if (inode.allocated_size_present) {
        inode.allocated_size = static_cast<std::uint64_t>(root.at("allocated_size").int_or());
    }
    inode.atime_ns = static_cast<std::uint64_t>(root.at("atime_ns").int_or());
    inode.mtime_ns = static_cast<std::uint64_t>(root.at("mtime_ns").int_or());
    inode.ctime_ns = static_cast<std::uint64_t>(root.at("ctime_ns").int_or());
    inode.birthtime_ns = static_cast<std::uint64_t>(root.at("birthtime_ns").int_or());
    inode.kind = root.at("kind").string_or("unknown");
    inode.raw_xfields_present = root.at("raw_xfields_present").bool_or(false);
    return inode;
}

auto parse_directory_record_json(JsonValue const &json) -> DecodedDirectoryRecord {
    auto const &root = json.as_object();
    DecodedDirectoryRecord record;
    record.parent_inode_id = static_cast<std::uint64_t>(root.at("parent_inode_id").int_or());
    record.target_inode_id = static_cast<std::uint64_t>(root.at("target_inode_id").int_or());
    record.name = root.at("name").string_or();
    record.name_hex = root.at("name_hex").string_or();
    record.name_hash_present = !root.at("name_hash").is_null();
    if (record.name_hash_present) {
        record.name_hash = static_cast<std::uint32_t>(root.at("name_hash").int_or());
    }
    record.kind_hint = root.at("kind_hint").string_or("unknown");
    record.file_type_raw = static_cast<std::uint16_t>(root.at("file_type_raw").int_or());
    record.date_added_ns = static_cast<std::uint64_t>(root.at("date_added_ns").int_or());
    return record;
}

auto scan_result_to_index_json(SlurpFsrootLeafHarvestInput const &input,
                               SlurpFsrootLeafScanResult const &scan_result,
                               std::string const &index_artifact_path) -> JsonValue {
    JsonValue index = JsonValue::object();
    auto &root = index.as_object();
    if (index_artifact_path.empty()) {
        root["status"] = "blocked";
        root["error"] = "fsroot index artifact path is required for v4 sidecar storage";
        return index;
    }

    std::filesystem::path const nodes_path = fsroot_index_sidecar_path(index_artifact_path, ".nodes.ndjson");
    std::filesystem::path const inodes_path = fsroot_index_sidecar_path(index_artifact_path, ".inodes.ndjson");
    std::filesystem::path const drecs_path = fsroot_index_sidecar_path(index_artifact_path, ".drecs.ndjson");

    write_ndjson_sidecar(nodes_path, scan_result.node_versions, harvested_node_version_to_json);
    write_ndjson_sidecar(inodes_path, scan_result.inode_versions, harvested_inode_version_to_json);
    write_ndjson_sidecar(drecs_path, scan_result.directory_versions, harvested_directory_record_version_to_json);

    root["status"] = "ok";
    root["format_version"] = 4LL;
    root["storage_mode"] = "sidecar_ndjson";
    root["source_device_name"] = input.device_name;
    root["source_mounted_device"] = input.mounted_device;
    root["source_mount_path"] = input.mount_path;
    root["source_container_device"] = input.container_device;
    root["source_container_path"] = input.container_path;
    root["source_output_directory"] = input.output_directory;
    root["source_volume_uuid"] = input.volume_uuid;
    root["source_volume_name"] = input.volume_name;
    root["source_selected_volume_oid"] = static_cast<long long>(input.selected_volume_oid);
    root["source_block_size"] = static_cast<long long>(input.block_size);
    root["source_volume_xid"] = static_cast<long long>(input.volume_xid);
    root["source_root_tree_oid"] = static_cast<long long>(input.root_tree_oid);
    root["source_incompatible_features"] = static_cast<long long>(input.incompatible_features);
    root["sparsebundle_analysis"] = scan_result.sparsebundle_analysis;
    root["scan_summary"] = scan_result.scan_summary;
    root["band_manifest"] = scan_result.band_manifest;
    root["band_reuse"] = scan_result.band_reuse;
    root["candidate_root_nodes"] = scan_result.candidate_root_nodes;
    root["target_root_tree_oid_hits"] = scan_result.target_root_tree_oid_hits;

    DedupedFsrootVersions deduped = build_deduped_fsroot_versions(scan_result);
    root["version_index_summary"] = version_index_summary_json(scan_result, deduped);
    root["record_counts"] = make_diagnostic_details({
        {"node_versions", static_cast<long long>(scan_result.node_versions.size())},
        {"inode_versions", static_cast<long long>(scan_result.inode_versions.size())},
        {"directory_versions", static_cast<long long>(scan_result.directory_versions.size())},
    });
    JsonValue sidecars = JsonValue::object();
    sidecars.as_object()["node_versions"] = nodes_path.string();
    sidecars.as_object()["inode_versions"] = inodes_path.string();
    sidecars.as_object()["directory_versions"] = drecs_path.string();
    root["sidecars"] = std::move(sidecars);
    return index;
}

auto index_json_to_scan_result(JsonValue const &index_json,
                               SlurpFsrootLeafHarvestInput &input,
                               SlurpFsrootLeafScanResult &scan_result,
                               std::string &error) -> bool {
    try {
        auto const &root = index_json.as_object();
        if (root.at("status").string_or() != "ok") {
            error = "fsroot index status is not ok";
            return false;
        }
        long long const format_version = root.at("format_version").int_or();
        if (format_version != 4) {
            error = "fsroot index artifact is not usable; rebuild the fsroot index";
            return false;
        }
        if (root.at("storage_mode").string_or() != "sidecar_ndjson") {
            error = "fsroot index artifact is not usable; rebuild the fsroot index";
            return false;
        }

        if (auto device_it = root.find("source_device_name"); device_it != root.end()) {
            input.device_name = device_it->second.string_or();
        }
        if (auto mounted_device_it = root.find("source_mounted_device"); mounted_device_it != root.end()) {
            input.mounted_device = mounted_device_it->second.string_or();
        }
        if (auto mount_path_it = root.find("source_mount_path"); mount_path_it != root.end()) {
            input.mount_path = mount_path_it->second.string_or();
        }
        if (auto container_device_it = root.find("source_container_device"); container_device_it != root.end()) {
            input.container_device = container_device_it->second.string_or();
        }
        if (auto container_path_it = root.find("source_container_path"); container_path_it != root.end()) {
            input.container_path = container_path_it->second.string_or();
        }
        input.output_directory = root.at("source_output_directory").string_or();
        input.volume_uuid = root.at("source_volume_uuid").string_or();
        input.volume_name = root.at("source_volume_name").string_or();
        if (auto selected_volume_oid_it = root.find("source_selected_volume_oid"); selected_volume_oid_it != root.end()) {
            input.selected_volume_oid = static_cast<std::uint64_t>(selected_volume_oid_it->second.int_or());
        }
        input.block_size = static_cast<std::uint64_t>(root.at("source_block_size").int_or());
        input.volume_xid = static_cast<std::uint64_t>(root.at("source_volume_xid").int_or());
        input.root_tree_oid = static_cast<std::uint64_t>(root.at("source_root_tree_oid").int_or());
        input.incompatible_features = static_cast<std::uint64_t>(root.at("source_incompatible_features").int_or());

        scan_result.ok = true;
        scan_result.hashed_names =
            (input.incompatible_features &
             (kApfsIncompatCaseInsensitive | kApfsIncompatNormalizationInsensitive)) != 0;
        scan_result.sparsebundle_analysis = root.at("sparsebundle_analysis");
        scan_result.scan_summary = root.at("scan_summary");
        if (auto manifest_it = root.find("band_manifest"); manifest_it != root.end()) {
            scan_result.band_manifest = manifest_it->second;
        }
        if (auto reuse_it = root.find("band_reuse"); reuse_it != root.end()) {
            scan_result.band_reuse = reuse_it->second;
        }
        scan_result.candidate_root_nodes = root.at("candidate_root_nodes");
        scan_result.target_root_tree_oid_hits = root.at("target_root_tree_oid_hits");

        auto const &sidecars = root.at("sidecars").as_object();
        std::filesystem::path const nodes_path = sidecars.at("node_versions").string_or();
        std::filesystem::path const inodes_path = sidecars.at("inode_versions").string_or();
        std::filesystem::path const drecs_path = sidecars.at("directory_versions").string_or();

        if (!std::filesystem::exists(nodes_path) ||
            !std::filesystem::exists(inodes_path) ||
            !std::filesystem::exists(drecs_path)) {
            error = "fsroot index sidecar file is missing";
            return false;
        }

        if (!read_ndjson_sidecar(nodes_path, [&](JsonValue const &item) {
            ScannedFsTreeNodeVersion version;
            version.source = parse_record_source_json(item.as_object().at("source"));
            for (JsonValue const &child_oid : item.as_object().at("child_oids").as_array()) {
                version.child_oids.push_back(static_cast<std::uint64_t>(child_oid.int_or()));
            }
            if (auto branch_entries_it = item.as_object().find("branch_entries"); branch_entries_it != item.as_object().end()) {
                for (JsonValue const &branch_entry : branch_entries_it->second.as_array()) {
                    version.branch_entries.push_back(FsTreeBranchEntry {
                        .key_hex = branch_entry.as_object().at("key_hex").string_or(),
                        .child_oid = static_cast<std::uint64_t>(branch_entry.as_object().at("child_oid").int_or()),
                    });
                }
            }
            scan_result.node_versions.push_back(std::move(version));
        }, error)) {
            return false;
        }

        if (!read_ndjson_sidecar(inodes_path, [&](JsonValue const &item) {
            HarvestedInodeVersion version;
            version.source = parse_record_source_json(item.as_object().at("source"));
            version.inode = parse_inode_json(item.as_object().at("inode"));
            scan_result.inode_versions.push_back(std::move(version));
        }, error)) {
            return false;
        }

        if (!read_ndjson_sidecar(drecs_path, [&](JsonValue const &item) {
            HarvestedDirectoryRecordVersion version;
            version.source = parse_record_source_json(item.as_object().at("source"));
            version.record = parse_directory_record_json(item.as_object().at("directory_record"));
            scan_result.directory_versions.push_back(std::move(version));
        }, error)) {
            return false;
        }
        return true;
    } catch (std::exception const &exception) {
        error = std::string("fsroot index shape is incomplete: ") + exception.what();
        return false;
    }
}


}  // namespace apfs_poc::ondisk_internal
