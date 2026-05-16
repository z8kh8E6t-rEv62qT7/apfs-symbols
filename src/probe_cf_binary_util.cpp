#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto make_dictionary_key(char const *literal) -> CFStringRef{
    return CFStringCreateWithCString(kCFAllocatorDefault, literal, kCFStringEncodingUTF8);
}

auto dictionary_lookup(CFDictionaryRef dictionary, char const *key) -> CFTypeRef{
    if (dictionary == nullptr) {
        return nullptr;
    }
    CFStringRef cf_key = make_dictionary_key(key);
    if (cf_key == nullptr) {
        return nullptr;
    }
    CFTypeRef value = nullptr;
    if (!CFDictionaryGetValueIfPresent(dictionary, cf_key, reinterpret_cast<void const **>(&value))) {
        value = nullptr;
    }
    CFRelease(cf_key);
    return value;
}

auto cf_number_to_long_long(CFTypeRef value) -> std::optional<long long>{
    if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID()) {
        return std::nullopt;
    }
    long long out = 0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &out)) {
        return std::nullopt;
    }
    return out;
}

auto decode_known_role_names(long long role_value) -> JsonValue{
    return decode_apfs_role(static_cast<short>(role_value));
}

auto copy_dictionary_extra_fields(CFDictionaryRef dictionary,
                                  std::vector<std::string> const &known_keys) -> JsonValue{
    JsonValue extra = JsonValue::object();
    if (dictionary == nullptr) {
        return extra;
    }

    CFIndex const count = CFDictionaryGetCount(dictionary);
    if (count <= 0) {
        return extra;
    }

    std::vector<void const *> keys(static_cast<std::size_t>(count), nullptr);
    std::vector<void const *> values(static_cast<std::size_t>(count), nullptr);
    CFDictionaryGetKeysAndValues(dictionary, keys.data(), values.data());

    for (CFIndex index = 0; index < count; ++index) {
        CFTypeRef key = static_cast<CFTypeRef>(keys[static_cast<std::size_t>(index)]);
        CFTypeRef value = static_cast<CFTypeRef>(values[static_cast<std::size_t>(index)]);
        if (key == nullptr || CFGetTypeID(key) != CFStringGetTypeID()) {
            continue;
        }
        std::string const key_name = cf_string_to_std(static_cast<CFStringRef>(key));
        if (std::find(known_keys.begin(), known_keys.end(), key_name) != known_keys.end()) {
            continue;
        }
        extra.as_object()[key_name] = cf_type_to_json(value);
    }

    return extra;
}

auto extract_extended_space_info_fields(CFDictionaryRef dictionary,
                                        std::string const &arg1_kind,
                                        std::string const &arg1_value,
                                        std::string const &arg2_kind) -> JsonValue{
    JsonValue result = JsonValue::object();
    auto &root = result.as_object();
    root["source_arg1_kind"] = arg1_kind;
    root["source_arg1_value"] = arg1_value;
    root["source_arg2_kind"] = arg2_kind;

    JsonValue observation = observe_cf_pointer(dictionary);
    root["dictionary_observation"] = observation;
    if (dictionary == nullptr) {
        root["status"] = "blocked";
        root["error"] = "dictionary pointer was null";
        return result;
    }

    root["status"] = "ok";
    if (auto description = observation.as_object().find("description");
        description != observation.as_object().end()) {
        root["description"] = description->second;
    }

    std::vector<std::pair<char const *, char const *>> numeric_fields = {
        {"Role", "role_value"},
        {"fs_free", "fs_free"},
        {"fs_used", "fs_used"},
        {"fs_size", "fs_size"},
        {"fs_quota", "fs_quota"},
        {"fs_reserve", "fs_reserve"},
    };
    std::vector<std::string> known_keys;
    known_keys.reserve(numeric_fields.size());

    for (auto const &[dictionary_key, output_key] : numeric_fields) {
        known_keys.emplace_back(dictionary_key);
        CFTypeRef const value = dictionary_lookup(dictionary, dictionary_key);
        std::optional<long long> const numeric_value = cf_number_to_long_long(value);
        if (numeric_value.has_value()) {
            root[output_key] = *numeric_value;
        } else {
            root[std::string(output_key) + "_missing"] = true;
            if (value != nullptr) {
                root[std::string(output_key) + "_raw"] = cf_type_to_json(value);
            }
        }
    }

    if (auto const role_value = root.find("role_value"); role_value != root.end()) {
        root["role_names"] = decode_known_role_names(role_value->second.int_or());
    } else {
        root["role_names"] = JsonValue::array();
    }

    root["extra_fields"] = copy_dictionary_extra_fields(dictionary, known_keys);
    return result;
}

auto raw_bytes_preview(std::uint8_t const *buffer, std::size_t length) -> JsonValue{
    JsonValue preview = JsonValue::object();
    auto &object = preview.as_object();
    object["buffer_length"] = static_cast<long long>(length);
    JsonValue bytes = JsonValue::array();
    std::size_t const preview_length = std::min<std::size_t>(length, 32);
    for (std::size_t index = 0; index < preview_length; ++index) {
        bytes.as_array().push_back(static_cast<long long>(buffer[index]));
    }
    object["leading_bytes"] = std::move(bytes);
    return preview;
}

auto raw_bytes_full(std::uint8_t const *buffer, std::size_t length) -> JsonValue{
    JsonValue bytes = JsonValue::array();
    if (buffer == nullptr) {
        return bytes;
    }
    for (std::size_t index = 0; index < length; ++index) {
        bytes.as_array().push_back(static_cast<long long>(buffer[index]));
    }
    return bytes;
}

auto raw_bytes_hex(std::uint8_t const *buffer, std::size_t length) -> std::string{
    if (buffer == nullptr) {
        return {};
    }
    std::ostringstream stream;
    for (std::size_t index = 0; index < length; ++index) {
        stream << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(buffer[index]);
    }
    return stream.str();
}

auto sha256_hex(std::uint8_t const *buffer, std::size_t length) -> std::string{
    if (buffer == nullptr || length > static_cast<std::size_t>(std::numeric_limits<CC_LONG>::max())) {
        return {};
    }
    std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> digest {};
    CC_SHA256(buffer, static_cast<CC_LONG>(length), digest.data());
    return raw_bytes_hex(digest.data(), digest.size());
}

auto lowercase_ascii(std::string value) -> std::string{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

auto text_contains_case_insensitive(std::string const &text, std::string const &needle) -> bool{
    return lowercase_ascii(text).find(lowercase_ascii(needle)) != std::string::npos;
}

auto matching_lines_json(std::string const &text,
                         std::vector<std::string> const &needles,
                         std::size_t max_lines) -> JsonValue{
    JsonValue lines = JsonValue::array();
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line) && lines.as_array().size() < max_lines) {
        for (std::string const &needle : needles) {
            if (text_contains_case_insensitive(line, needle)) {
                lines.as_array().push_back(line);
                break;
            }
        }
    }
    return lines;
}

auto helper_raw_device_path(std::string const &device_name) -> std::string{
    if (device_name.rfind("/dev/rdisk", 0) == 0) {
        return device_name;
    }
    if (device_name.rfind("/dev/disk", 0) == 0) {
        return "/dev/rdisk" + device_name.substr(9);
    }
    if (device_name.rfind("rdisk", 0) == 0) {
        return "/dev/" + device_name;
    }
    if (device_name.rfind("disk", 0) == 0) {
        return "/dev/rdisk" + device_name.substr(4);
    }
    return device_name;
}

auto write_u32_le(std::uint8_t *buffer, std::uint32_t value) -> void{
    buffer[0] = static_cast<std::uint8_t>(value & 0xffU);
    buffer[1] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
    buffer[2] = static_cast<std::uint8_t>((value >> 16U) & 0xffU);
    buffer[3] = static_cast<std::uint8_t>((value >> 24U) & 0xffU);
}

auto write_u64_le(std::uint8_t *buffer, std::uint64_t value) -> void{
    for (int index = 0; index < 8; ++index) {
        buffer[index] = static_cast<std::uint8_t>((value >> (index * 8)) & 0xffU);
    }
}

auto read_u64_le(std::uint8_t const *buffer) -> std::uint64_t{
    std::uint64_t value = 0;
    for (int index = 7; index >= 0; --index) {
        value = (value << 8U) | buffer[index];
    }
    return value;
}

auto is_printable_ascii(std::uint8_t byte) -> bool{
    return byte >= 0x20 && byte <= 0x7e;
}

auto maybe_uuid_string(std::uint8_t const *buffer, std::size_t length) -> std::optional<std::string>{
    if (buffer == nullptr || length != 16) {
        return std::nullopt;
    }
    uuid_t uuid_value {};
    std::copy(buffer, buffer + 16, uuid_value);
    return uuid_to_string(uuid_value);
}

auto big_endian_u64(std::uint8_t const *buffer, std::size_t length) -> std::optional<unsigned long long>{
    if (buffer == nullptr || length == 0 || length > 8) {
        return std::nullopt;
    }
    unsigned long long value = 0;
    for (std::size_t index = 0; index < length; ++index) {
        value = (value << 8) | static_cast<unsigned long long>(buffer[index]);
    }
    return value;
}

auto parse_der_node(std::uint8_t const *buffer,
                    std::size_t length,
                    std::size_t offset,
                    DerNode &node,
                    std::string &error) -> bool{
    if (buffer == nullptr || offset + 2 > length) {
        error = "truncated DER header";
        return false;
    }

    std::size_t cursor = offset;
    std::uint8_t const tag = buffer[cursor++];
    std::uint8_t const length_octet = buffer[cursor++];
    std::size_t content_length = 0;

    if ((length_octet & 0x80U) == 0) {
        content_length = static_cast<std::size_t>(length_octet);
    } else {
        std::size_t const length_bytes = static_cast<std::size_t>(length_octet & 0x7fU);
        if (length_bytes == 0 || length_bytes > sizeof(std::size_t) || cursor + length_bytes > length) {
            error = "unsupported or truncated DER long-form length";
            return false;
        }
        for (std::size_t index = 0; index < length_bytes; ++index) {
            content_length = (content_length << 8) | static_cast<std::size_t>(buffer[cursor++]);
        }
    }

    if (cursor + content_length > length) {
        error = "DER content length exceeds available buffer";
        return false;
    }

    node.offset = offset;
    node.header_length = cursor - offset;
    node.content_length = content_length;
    node.tag = tag;
    node.tag_class = static_cast<int>((tag & 0xc0U) >> 6U);
    node.constructed = (tag & 0x20U) != 0;
    node.tag_number = static_cast<int>(tag & 0x1fU);

    if (node.constructed) {
        std::size_t child_offset = cursor;
        std::size_t const end = cursor + content_length;
        while (child_offset < end) {
            DerNode child;
            if (!parse_der_node(buffer, length, child_offset, child, error)) {
                return false;
            }
            node.children.push_back(child);
            child_offset = child.offset + child.header_length + child.content_length;
        }
        if (child_offset != end) {
            error = "DER child boundary mismatch";
            return false;
        }
    }

    return true;
}

auto der_tag_class_name(int tag_class) -> char const *{
    switch (tag_class) {
        case 0:
            return "universal";
        case 1:
            return "application";
        case 2:
            return "context_specific";
        case 3:
            return "private";
    }
    return "unknown";
}


}  // namespace apfs_poc::probe_internal
