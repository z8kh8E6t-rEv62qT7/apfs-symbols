#include "json.h"

#include <cctype>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace apfs_poc {

namespace {

auto object_to_json(JsonValue::Object const &object) -> std::string {
    std::ostringstream stream;
    stream << "{";

    bool first = true;
    for (auto const &[key, child] : object) {
        if (!first) {
            stream << ",";
        }
        first = false;
        stream << "\"" << json_escape(key) << "\":" << child.to_string();
    }

    stream << "}";
    return stream.str();
}

auto array_to_json(JsonValue::Array const &array) -> std::string {
    std::ostringstream stream;
    stream << "[";

    bool first = true;
    for (auto const &value : array) {
        if (!first) {
            stream << ",";
        }
        first = false;
        stream << value.to_string();
    }

    stream << "]";
    return stream.str();
}

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    auto parse() -> JsonValue {
        skip_whitespace();
        JsonValue value = parse_value();
        skip_whitespace();
        if (!at_end()) {
            throw std::runtime_error("unexpected trailing characters");
        }
        return value;
    }

private:
    auto parse_value() -> JsonValue {
        if (at_end()) {
            throw std::runtime_error("unexpected end of input");
        }

        char const current = peek();
        if (current == '{') {
            return parse_object();
        }
        if (current == '[') {
            return parse_array();
        }
        if (current == '"') {
            return JsonValue(parse_string());
        }
        if (current == 't') {
            consume_literal("true");
            return JsonValue(true);
        }
        if (current == 'f') {
            consume_literal("false");
            return JsonValue(false);
        }
        if (current == 'n') {
            consume_literal("null");
            return JsonValue();
        }
        if (current == '-' || std::isdigit(static_cast<unsigned char>(current)) != 0) {
            return parse_number();
        }

        throw std::runtime_error("unexpected token");
    }

    auto parse_object() -> JsonValue {
        expect('{');
        JsonValue object = JsonValue::object();
        skip_whitespace();
        if (consume_if('}')) {
            return object;
        }

        while (true) {
            skip_whitespace();
            if (peek() != '"') {
                throw std::runtime_error("expected string key");
            }
            std::string key = parse_string();
            skip_whitespace();
            expect(':');
            skip_whitespace();
            object.as_object()[key] = parse_value();
            skip_whitespace();
            if (consume_if('}')) {
                return object;
            }
            expect(',');
        }
    }

    auto parse_array() -> JsonValue {
        expect('[');
        JsonValue array = JsonValue::array();
        skip_whitespace();
        if (consume_if(']')) {
            return array;
        }

        while (true) {
            skip_whitespace();
            array.as_array().push_back(parse_value());
            skip_whitespace();
            if (consume_if(']')) {
                return array;
            }
            expect(',');
        }
    }

    auto parse_string() -> std::string {
        expect('"');
        std::ostringstream stream;
        while (!at_end()) {
            char const current = get();
            if (current == '"') {
                return stream.str();
            }
            if (current == '\\') {
                if (at_end()) {
                    throw std::runtime_error("unterminated escape");
                }
                char const escaped = get();
                switch (escaped) {
                    case '"':
                    case '\\':
                    case '/':
                        stream << escaped;
                        break;
                    case 'b':
                        stream << '\b';
                        break;
                    case 'f':
                        stream << '\f';
                        break;
                    case 'n':
                        stream << '\n';
                        break;
                    case 'r':
                        stream << '\r';
                        break;
                    case 't':
                        stream << '\t';
                        break;
                    case 'u':
                        append_unicode_escape(stream);
                        break;
                    default:
                        throw std::runtime_error("invalid escape");
                }
                continue;
            }
            stream << current;
        }

        throw std::runtime_error("unterminated string");
    }

    auto parse_number() -> JsonValue {
        std::size_t const start = position_;
        consume_if('-');
        parse_digits();
        bool is_double = false;

        if (consume_if('.')) {
            is_double = true;
            parse_digits();
        }

        if (!at_end()) {
            char const current = peek();
            if (current == 'e' || current == 'E') {
                is_double = true;
                ++position_;
                if (!at_end() && (peek() == '+' || peek() == '-')) {
                    ++position_;
                }
                parse_digits();
            }
        }

        std::string const numeric_token(input_.substr(start, position_ - start));
        if (is_double) {
            return JsonValue(std::stod(numeric_token));
        }
        return JsonValue(std::stoll(numeric_token));
    }

    auto parse_digits() -> void {
        std::size_t const start = position_;
        while (!at_end() && std::isdigit(static_cast<unsigned char>(peek())) != 0) {
            ++position_;
        }
        if (start == position_) {
            throw std::runtime_error("expected digits");
        }
    }

    auto append_unicode_escape(std::ostringstream &stream) -> void {
        unsigned int code_point = 0;
        for (int index = 0; index < 4; ++index) {
            if (at_end()) {
                throw std::runtime_error("unterminated unicode escape");
            }
            char const current = get();
            code_point <<= 4U;
            if (current >= '0' && current <= '9') {
                code_point |= static_cast<unsigned int>(current - '0');
            } else if (current >= 'a' && current <= 'f') {
                code_point |= static_cast<unsigned int>(10 + current - 'a');
            } else if (current >= 'A' && current <= 'F') {
                code_point |= static_cast<unsigned int>(10 + current - 'A');
            } else {
                throw std::runtime_error("invalid unicode escape");
            }
        }

        if (code_point <= 0x7F) {
            stream << static_cast<char>(code_point);
            return;
        }
        if (code_point <= 0x7FF) {
            stream << static_cast<char>(0xC0 | ((code_point >> 6U) & 0x1F));
            stream << static_cast<char>(0x80 | (code_point & 0x3F));
            return;
        }

        stream << static_cast<char>(0xE0 | ((code_point >> 12U) & 0x0F));
        stream << static_cast<char>(0x80 | ((code_point >> 6U) & 0x3F));
        stream << static_cast<char>(0x80 | (code_point & 0x3F));
    }

    auto consume_literal(char const *literal) -> void {
        while (*literal != '\0') {
            expect(*literal);
            ++literal;
        }
    }

    auto expect(char expected) -> void {
        if (at_end() || input_[position_] != expected) {
            throw std::runtime_error("unexpected character");
        }
        ++position_;
    }

    auto consume_if(char expected) -> bool {
        if (!at_end() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    auto skip_whitespace() -> void {
        while (!at_end() && std::isspace(static_cast<unsigned char>(input_[position_])) != 0) {
            ++position_;
        }
    }

    [[nodiscard]] auto peek() const -> char {
        return input_[position_];
    }

    auto get() -> char {
        return input_[position_++];
    }

    [[nodiscard]] auto at_end() const -> bool {
        return position_ >= input_.size();
    }

    std::string_view input_;
    std::size_t position_ = 0;
};

}  // namespace

JsonValue::JsonValue() : storage_(nullptr) {}
JsonValue::JsonValue(std::nullptr_t) : storage_(nullptr) {}
JsonValue::JsonValue(bool value) : storage_(value) {}
JsonValue::JsonValue(int value) : storage_(static_cast<long long>(value)) {}
JsonValue::JsonValue(long long value) : storage_(value) {}
JsonValue::JsonValue(double value) : storage_(value) {}
JsonValue::JsonValue(std::string value) : storage_(std::move(value)) {}
JsonValue::JsonValue(const char *value) : storage_(std::string(value)) {}
JsonValue::JsonValue(Array value) : storage_(std::move(value)) {}
JsonValue::JsonValue(Object value) : storage_(std::move(value)) {}

auto JsonValue::object() -> JsonValue { return JsonValue(Object {}); }
auto JsonValue::array() -> JsonValue { return JsonValue(Array {}); }

auto JsonValue::as_object() -> Object & {
    return std::get<Object>(storage_);
}

auto JsonValue::as_array() -> Array & {
    return std::get<Array>(storage_);
}

auto JsonValue::as_object() const -> Object const & {
    return std::get<Object>(storage_);
}

auto JsonValue::as_array() const -> Array const & {
    return std::get<Array>(storage_);
}

auto JsonValue::to_string() const -> std::string {
    struct Visitor {
        auto operator()(std::nullptr_t) const -> std::string { return "null"; }
        auto operator()(bool value) const -> std::string { return value ? "true" : "false"; }
        auto operator()(long long value) const -> std::string { return std::to_string(value); }
        auto operator()(double value) const -> std::string {
            std::ostringstream stream;
            stream << std::setprecision(15) << value;
            return stream.str();
        }
        auto operator()(std::string const &value) const -> std::string {
            return "\"" + json_escape(value) + "\"";
        }
        auto operator()(Array const &value) const -> std::string { return array_to_json(value); }
        auto operator()(Object const &value) const -> std::string { return object_to_json(value); }
    };

    return std::visit(Visitor {}, storage_);
}

auto JsonValue::string_or(std::string fallback) const -> std::string {
    if (auto const *value = std::get_if<std::string>(&storage_)) {
        return *value;
    }
    return fallback;
}

auto JsonValue::is_null() const -> bool {
    return std::holds_alternative<std::nullptr_t>(storage_);
}

auto JsonValue::bool_or(bool fallback) const -> bool {
    if (auto const *value = std::get_if<bool>(&storage_)) {
        return *value;
    }
    return fallback;
}

auto JsonValue::int_or(long long fallback) const -> long long {
    if (auto const *value = std::get_if<long long>(&storage_)) {
        return *value;
    }
    return fallback;
}

auto json_escape(std::string const &input) -> std::string {
    std::ostringstream stream;

    for (unsigned char character : input) {
        switch (character) {
            case '\"':
                stream << "\\\"";
                break;
            case '\\':
                stream << "\\\\";
                break;
            case '\b':
                stream << "\\b";
                break;
            case '\f':
                stream << "\\f";
                break;
            case '\n':
                stream << "\\n";
                break;
            case '\r':
                stream << "\\r";
                break;
            case '\t':
                stream << "\\t";
                break;
            default:
                if (character < 0x20) {
                    stream << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                           << static_cast<int>(character) << std::dec << std::setfill(' ');
                } else {
                    stream << static_cast<char>(character);
                }
                break;
        }
    }

    return stream.str();
}

auto parse_json(std::string_view input) -> JsonValue {
    return JsonParser(input).parse();
}

}  // namespace apfs_poc
