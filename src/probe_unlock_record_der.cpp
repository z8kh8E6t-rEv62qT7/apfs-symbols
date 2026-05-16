#include "probe_internal.h"

namespace apfs_poc::probe_internal {

auto der_node_to_json(DerNode const &node,
                      std::uint8_t const *buffer,
                      std::optional<std::string> const &record_uuid_hint,
                      std::size_t depth) -> JsonValue{
    JsonValue json = JsonValue::object();
    auto &object = json.as_object();
    object["offset"] = static_cast<long long>(node.offset);
    object["header_length"] = static_cast<long long>(node.header_length);
    object["content_length"] = static_cast<long long>(node.content_length);
    object["tag"] = static_cast<long long>(node.tag);
    object["tag_class"] = der_tag_class_name(node.tag_class);
    object["tag_number"] = static_cast<long long>(node.tag_number);
    object["constructed"] = node.constructed;

    std::size_t const content_offset = node.offset + node.header_length;
    std::uint8_t const *content = buffer + content_offset;
    object["content_preview"] = raw_bytes_preview(content, node.content_length);

    JsonValue interpretations = JsonValue::array();
    if (!node.constructed) {
        if (std::optional<unsigned long long> maybe_integer = big_endian_u64(content, node.content_length);
            maybe_integer.has_value()) {
            JsonValue item = JsonValue::object();
            item.as_object()["kind"] = "big_endian_integer";
            item.as_object()["value"] = static_cast<long long>(*maybe_integer);
            interpretations.as_array().push_back(std::move(item));
        }
        if (std::optional<std::string> uuid = maybe_uuid_string(content, node.content_length); uuid.has_value()) {
            JsonValue item = JsonValue::object();
            item.as_object()["kind"] = "uuid";
            item.as_object()["value"] = *uuid;
            if (record_uuid_hint.has_value()) {
                item.as_object()["matches_requested_record_uuid"] = (*uuid == *record_uuid_hint);
            }
            interpretations.as_array().push_back(std::move(item));
        }
        bool printable = node.content_length > 0;
        for (std::size_t index = 0; index < node.content_length; ++index) {
            if (!is_printable_ascii(content[index])) {
                printable = false;
                break;
            }
        }
        if (printable) {
            JsonValue item = JsonValue::object();
            item.as_object()["kind"] = "ascii";
            item.as_object()["value"] =
                std::string(reinterpret_cast<char const *>(content), reinterpret_cast<char const *>(content) + node.content_length);
            interpretations.as_array().push_back(std::move(item));
        }
    }
    object["interpretations"] = std::move(interpretations);

    if (node.constructed) {
        JsonValue children = JsonValue::array();
        for (DerNode const &child : node.children) {
            children.as_array().push_back(der_node_to_json(child, buffer, record_uuid_hint, depth + 1));
        }
        object["children"] = std::move(children);
    }

    return json;
}

auto classify_unlock_record_blob(std::uint8_t const *buffer,
                                 std::size_t length,
                                 std::optional<std::string> const &record_uuid_hint) -> JsonValue{
    JsonValue classification = JsonValue::object();
    auto &root = classification.as_object();
    root["buffer_length"] = static_cast<long long>(length);
    root["full_hex"] = raw_bytes_hex(buffer, length);
    root["full_bytes"] = raw_bytes_full(buffer, length);

    if (buffer == nullptr || length == 0) {
        root["status"] = "blocked";
        root["error"] = "record blob is empty";
        return classification;
    }

    DerNode root_node;
    std::string parse_error;
    bool const parsed = parse_der_node(buffer, length, 0, root_node, parse_error);
    root["der_parse_succeeded"] = parsed;
    if (!parsed) {
        root["status"] = "error";
        root["error"] = parse_error;
        return classification;
    }

    root["status"] = "ok";
    root["container_guess"] = "DER/ASN.1 TLV";
    root["root_node"] = der_node_to_json(root_node, buffer, record_uuid_hint);

    JsonValue aggressive = JsonValue::object();
    auto &aggressive_object = aggressive.as_object();
    aggressive_object["confidence_model"] = "best_effort_inference";
    aggressive_object["warnings"] = JsonValue::array();
    aggressive_object["warnings"].as_array().push_back(
        "Field names below are inferred from tag positions, lengths, and value shapes; they are not confirmed by Apple documentation.");

    if (root_node.tag_class == 0 && root_node.tag_number == 16 && root_node.children.size() >= 4) {
        aggressive_object["record_version"] = JsonValue::object();
        auto &version = aggressive_object["record_version"].as_object();
        version["source_child_index"] = 0;
        version["guess"] = "small version/integer field";

        aggressive_object["wrapped_secret_or_key_material"] = JsonValue::object();
        auto &wrapped = aggressive_object["wrapped_secret_or_key_material"].as_object();
        wrapped["source_child_index"] = 1;
        wrapped["guess"] = "32-byte opaque secret or wrapped key material";
        wrapped["length"] = static_cast<long long>(root_node.children[1].content_length);
        wrapped["hex"] = raw_bytes_hex(
            buffer + root_node.children[1].offset + root_node.children[1].header_length,
            root_node.children[1].content_length);

        aggressive_object["record_nonce_or_policy_bytes"] = JsonValue::object();
        auto &nonce = aggressive_object["record_nonce_or_policy_bytes"].as_object();
        nonce["source_child_index"] = 2;
        nonce["guess"] = "8-byte nonce/policy/timestamp-like field";
        nonce["length"] = static_cast<long long>(root_node.children[2].content_length);
        if (std::optional<unsigned long long> numeric = big_endian_u64(
                buffer + root_node.children[2].offset + root_node.children[2].header_length,
                root_node.children[2].content_length);
            numeric.has_value()) {
            nonce["big_endian_integer"] = static_cast<long long>(*numeric);
        }

        DerNode const &subrecord = root_node.children[3];
        aggressive_object["subrecord_present"] = subrecord.constructed;
        aggressive_object["subrecord_child_count"] = static_cast<long long>(subrecord.children.size());
        if (subrecord.constructed && subrecord.children.size() >= 6) {
            std::uint8_t const *uuid_field =
                buffer + subrecord.children[1].offset + subrecord.children[1].header_length;
            if (std::optional<std::string> uuid = maybe_uuid_string(uuid_field, subrecord.children[1].content_length);
                uuid.has_value()) {
                aggressive_object["record_uuid"] = *uuid;
                if (record_uuid_hint.has_value()) {
                    aggressive_object["record_uuid_matches_requested"] = (*uuid == *record_uuid_hint);
                }
            }

            aggressive_object["embedded_identifier_or_policy_blob"] = JsonValue::object();
            auto &embedded = aggressive_object["embedded_identifier_or_policy_blob"].as_object();
            embedded["source_child_index"] = 2;
            embedded["length"] = static_cast<long long>(subrecord.children[2].content_length);
            embedded["guess"] = "opaque metadata blob containing record policy or provenance";
            embedded["hex"] = raw_bytes_hex(
                buffer + subrecord.children[2].offset + subrecord.children[2].header_length,
                subrecord.children[2].content_length);

            aggressive_object["authenticator_or_signature"] = JsonValue::object();
            auto &auth = aggressive_object["authenticator_or_signature"].as_object();
            auth["source_child_index"] = 3;
            auth["length"] = static_cast<long long>(subrecord.children[3].content_length);
            auth["guess"] = "MAC/signature-like opaque field";
            auth["hex"] = raw_bytes_hex(
                buffer + subrecord.children[3].offset + subrecord.children[3].header_length,
                subrecord.children[3].content_length);

            aggressive_object["small_flags_field"] = JsonValue::object();
            auto &flags = aggressive_object["small_flags_field"].as_object();
            flags["source_child_index"] = 4;
            flags["length"] = static_cast<long long>(subrecord.children[4].content_length);
            if (std::optional<unsigned long long> numeric = big_endian_u64(
                    buffer + subrecord.children[4].offset + subrecord.children[4].header_length,
                    subrecord.children[4].content_length);
                numeric.has_value()) {
                flags["big_endian_integer"] = static_cast<long long>(*numeric);
            }
            flags["guess"] = "small flags/version subfield";

            std::uint8_t const *tail_uuid_field =
                buffer + subrecord.children[5].offset + subrecord.children[5].header_length;
            if (std::optional<std::string> uuid = maybe_uuid_string(tail_uuid_field, subrecord.children[5].content_length);
                uuid.has_value()) {
                aggressive_object["volume_or_group_uuid"] = *uuid;
            }
        }
    }

    root["aggressive_interpretation"] = std::move(aggressive);
    return classification;
}


}  // namespace apfs_poc::probe_internal
