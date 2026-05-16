#include "ondisk_internal.h"

namespace apfs_poc::ondisk_internal {

auto object_type_name(std::uint32_t type) -> std::string {
    switch (type & kApfsObjectTypeMask) {
        case kObjectTypeNxSuperblock:
            return "nx_superblock";
        case kObjectTypeBtree:
            return "btree_root";
        case kObjectTypeBtreeNode:
            return "btree_node";
        case kObjectTypeOmap:
            return "omap";
        case kObjectTypeCheckpointMap:
            return "checkpoint_map";
        case kObjectTypeVolumeSuperblock:
            return "volume_superblock";
        case kObjectTypeFsTree:
            return "fs_tree";
        case kObjectTypeExtentRefTree:
            return "extentref_tree";
        case kObjectTypeSnapMetaTree:
            return "snapmeta_tree";
        default: {
            std::ostringstream stream;
            stream << "type_0x" << std::hex << (type & kApfsObjectTypeMask);
            return stream.str();
        }
    }
}

auto omap_value_flags_to_json(std::uint32_t flags) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["raw"] = static_cast<long long>(flags);
    object["deleted"] = (flags & 0x00000001U) != 0;
    object["saved"] = (flags & 0x00000002U) != 0;
    object["encrypted"] = (flags & 0x00000004U) != 0;
    object["noheader"] = (flags & 0x00000008U) != 0;
    object["crypto_generation"] = (flags & 0x00000010U) != 0;
    return json;
}

auto bytes_to_hex(std::uint8_t const *data, std::size_t size) -> std::string {
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < size; ++index) {
        stream << std::setw(2) << static_cast<unsigned int>(data[index]);
    }
    return stream.str();
}

auto storage_type_name(std::uint32_t type) -> std::string {
    std::uint32_t const storage = type & 0xc0000000U;
    if (storage == 0) {
        return "virtual";
    }
    if (storage == kApfsObjectFlagPhysical) {
        return "physical";
    }
    if (storage == kApfsObjectFlagEphemeral) {
        return "ephemeral";
    }
    return "unknown";
}

auto object_header_to_json(ObjectHeader const &header) -> JsonValue {
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["checksum"] = static_cast<long long>(header.checksum);
    object["oid"] = static_cast<long long>(header.oid);
    object["xid"] = static_cast<long long>(header.xid);
    object["type_raw"] = static_cast<long long>(header.type);
    object["type_base"] = static_cast<long long>(header.type & kApfsObjectTypeMask);
    object["type_name"] = object_type_name(header.type);
    object["storage"] = storage_type_name(header.type);
    object["is_encrypted"] = (header.type & kApfsObjectFlagEncrypted) != 0;
    object["is_noheader"] = (header.type & kApfsObjectFlagNoHeader) != 0;
    object["subtype_raw"] = static_cast<long long>(header.subtype);
    object["subtype_base"] = static_cast<long long>(header.subtype & kApfsObjectTypeMask);
    object["subtype_name"] = object_type_name(header.subtype);
    return json;
}

auto fletcher64(std::uint8_t const *buffer, std::size_t size) -> std::optional<std::uint64_t> {
    if (buffer == nullptr || size == 0 || (size % 4) != 0) {
        return std::nullopt;
    }

    std::uint64_t lower = 0;
    std::uint64_t upper = 0;
    for (std::size_t offset = 0; offset < size; offset += 4) {
        std::uint32_t const value = read_u32(buffer + offset);
        lower += value;
        upper += lower;
    }
    lower %= 0xffffffffULL;
    upper %= 0xffffffffULL;

    std::uint64_t const checksum_lower = 0xffffffffULL - ((lower + upper) % 0xffffffffULL);
    std::uint64_t const checksum_upper = 0xffffffffULL - ((lower + checksum_lower) % 0xffffffffULL);
    return (checksum_upper << 32) | checksum_lower;
}

auto parse_object_header(std::vector<std::uint8_t> const &bytes) -> std::optional<ObjectHeader> {
    if (bytes.size() < kObjectHeaderSize) {
        return std::nullopt;
    }
    ObjectHeader header;
    header.checksum = read_u64(bytes.data() + 0);
    header.oid = read_u64(bytes.data() + 8);
    header.xid = read_u64(bytes.data() + 16);
    header.type = read_u32(bytes.data() + 24);
    header.subtype = read_u32(bytes.data() + 28);
    return header;
}

auto validate_object_checksum(std::vector<std::uint8_t> const &bytes, ObjectHeader const &header) -> bool {
    if (bytes.size() < 8) {
        return false;
    }
    std::optional<std::uint64_t> const calculated = fletcher64(bytes.data() + 8, bytes.size() - 8);
    return calculated.has_value() && *calculated == header.checksum;
}

auto trim_utf8_name(std::uint8_t const *data, std::size_t size) -> std::string {
    std::size_t length = 0;
    while (length < size && data[length] != 0) {
        ++length;
    }
    return std::string(reinterpret_cast<char const *>(data), length);
}

auto is_valid_utf8(std::uint8_t const *data, std::size_t size) -> bool {
    std::size_t index = 0;
    while (index < size) {
        std::uint8_t const ch = data[index];
        if (ch <= 0x7f) {
            ++index;
            continue;
        }

        std::size_t continuation_count = 0;
        std::uint32_t codepoint = 0;
        if ((ch & 0xe0U) == 0xc0U) {
            continuation_count = 1;
            codepoint = ch & 0x1fU;
            if (codepoint == 0) {
                return false;
            }
        } else if ((ch & 0xf0U) == 0xe0U) {
            continuation_count = 2;
            codepoint = ch & 0x0fU;
        } else if ((ch & 0xf8U) == 0xf0U) {
            continuation_count = 3;
            codepoint = ch & 0x07U;
        } else {
            return false;
        }

        if (index + continuation_count >= size) {
            return false;
        }
        for (std::size_t offset = 1; offset <= continuation_count; ++offset) {
            std::uint8_t const continuation = data[index + offset];
            if ((continuation & 0xc0U) != 0x80U) {
                return false;
            }
            codepoint = (codepoint << 6U) | (continuation & 0x3fU);
        }

        if ((continuation_count == 2 && codepoint < 0x800U) ||
            (continuation_count == 3 && codepoint < 0x10000U) ||
            (codepoint >= 0xd800U && codepoint <= 0xdfffU) ||
            codepoint > 0x10ffffU) {
            return false;
        }
        index += continuation_count + 1;
    }
    return true;
}

auto escaped_bytes(std::uint8_t const *data, std::size_t size) -> std::string {
    std::ostringstream stream;
    for (std::size_t index = 0; index < size; ++index) {
        unsigned char const ch = data[index];
        if (ch >= 0x20 && ch < 0x7f) {
            stream << static_cast<char>(ch);
            continue;
        }
        stream << "\\x" << std::hex << std::setfill('0') << std::setw(2) << static_cast<unsigned int>(ch) << std::dec;
    }
    return stream.str();
}

auto display_bytes_as_utf8_or_escaped(std::uint8_t const *data, std::size_t size) -> std::string {
    if (is_valid_utf8(data, size)) {
        return std::string(reinterpret_cast<char const *>(data), size);
    }
    return escaped_bytes(data, size);
}

auto file_kind_from_mode(std::uint16_t mode) -> std::string {
    switch (mode & kModeTypeMask) {
        case kModeDirectory:
            return "directory";
        case kModeRegular:
            return "file";
        case kModeSymlink:
            return "symlink";
        case kModeCharacter:
            return "character_device";
        case kModeBlock:
            return "block_device";
        case kModeFifo:
            return "fifo";
        case kModeSocket:
            return "socket";
        default:
            return "unknown";
    }
}

auto file_kind_from_drec_type(std::uint16_t file_type) -> std::string {
    switch (file_type) {
        case 1:
            return "fifo";
        case 2:
            return "character_device";
        case 4:
            return "directory";
        case 6:
            return "block_device";
        case 8:
            return "file";
        case 10:
            return "symlink";
        case 12:
            return "socket";
        default:
            return "unknown";
    }
}

auto join_path(std::string const &parent, std::string const &name) -> std::string {
    if (parent == "/") {
        return "/" + name;
    }
    return parent + "/" + name;
}


}  // namespace apfs_poc::ondisk_internal
