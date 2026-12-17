/**
 * @file JsonValue.h
 * @ingroup embr_boot_update
 * @brief Private iterative RFC 8259 JSON value tree and parser for
 *        `ReleaseCatalog`.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace embr::boot::detail
{

struct JsonMember;

/** @brief Thrown when JSON input is malformed or exceeds nesting limits. */
class JsonParseError : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

/** @brief A parsed JSON value (null, bool, number, string, array, object). */
class JsonValue
{
  public:
    using Array  = std::vector<JsonValue>;
    using Object = std::vector<JsonMember>;

    /** @brief Marker for JSON numbers (kept opaque; catalog only skips them). */
    struct Number
    {
        std::string raw;
    };

    JsonValue();
    ~JsonValue();
    JsonValue(const JsonValue &)            = delete;
    JsonValue &operator=(const JsonValue &) = delete;
    JsonValue(JsonValue &&other) noexcept;
    JsonValue &operator=(JsonValue &&other) noexcept;

    explicit JsonValue(bool bValue);
    explicit JsonValue(Number number);
    explicit JsonValue(std::string text);
    explicit JsonValue(Array items);
    explicit JsonValue(Object members);

    [[nodiscard]] bool isNull() const
    {
        return std::holds_alternative<std::monostate>(m_data);
    }

    [[nodiscard]] bool isBool() const
    {
        return std::holds_alternative<bool>(m_data);
    }

    [[nodiscard]] bool isString() const
    {
        return std::holds_alternative<std::string>(m_data);
    }

    [[nodiscard]] bool isArray() const
    {
        return std::holds_alternative<Array>(m_data);
    }

    [[nodiscard]] bool isObject() const
    {
        return std::holds_alternative<Object>(m_data);
    }

    [[nodiscard]] bool asBool() const
    {
        return std::get<bool>(m_data);
    }

    [[nodiscard]] const std::string &asString() const
    {
        return std::get<std::string>(m_data);
    }

    [[nodiscard]] const Array &asArray() const
    {
        return std::get<Array>(m_data);
    }

    [[nodiscard]] Array &asArray()
    {
        return std::get<Array>(m_data);
    }

    [[nodiscard]] const Object &asObject() const
    {
        return std::get<Object>(m_data);
    }

    [[nodiscard]] Object &asObject()
    {
        return std::get<Object>(m_data);
    }

    /**
     * @brief Returns the last member with key @p key in an object, or nullptr.
     */
    [[nodiscard]] const JsonValue *find(std::string_view key) const;

    /**
     * @brief Parses a complete RFC 8259 JSON document iteratively.
     * @throws JsonParseError on syntax errors or excessive nesting.
     */
    [[nodiscard]] static JsonValue parse(std::string_view input);

  private:
    std::variant<std::monostate, bool, Number, std::string, Array, Object>
        m_data;
};

/** @brief Key/value pair in a JSON object (preserves parse order). */
struct JsonMember
{
    std::string key;
    JsonValue   value;
};

} // namespace embr::boot::detail
