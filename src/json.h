#pragma once

#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace apfs_poc {

class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue>;

    JsonValue();
    JsonValue(std::nullptr_t);
    JsonValue(bool value);
    JsonValue(int value);
    JsonValue(long long value);
    JsonValue(double value);
    JsonValue(std::string value);
    JsonValue(const char *value);
    JsonValue(Array value);
    JsonValue(Object value);

    static JsonValue object();
    static JsonValue array();

    auto as_object() -> Object &;
    auto as_array() -> Array &;

    auto as_object() const -> Object const &;
    auto as_array() const -> Array const &;

    [[nodiscard]] auto to_string() const -> std::string;
    [[nodiscard]] auto string_or(std::string fallback = {}) const -> std::string;
    [[nodiscard]] auto is_null() const -> bool;
    [[nodiscard]] auto bool_or(bool fallback = false) const -> bool;
    [[nodiscard]] auto int_or(long long fallback = 0) const -> long long;

private:
    using Storage = std::variant<std::nullptr_t, bool, long long, double, std::string, Array, Object>;

    Storage storage_;
};

auto json_escape(std::string const &input) -> std::string;
auto parse_json(std::string_view input) -> JsonValue;

}  // namespace apfs_poc
