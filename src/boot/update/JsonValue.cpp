/**
 * @file JsonValue.cpp
 * @ingroup embr_boot_update
 * @brief Iterative RFC 8259 JSON parser for `ReleaseCatalog`.
 */

/* ==== Application Includes ================================================ */
#include "JsonValue.h"

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <utility>

namespace embr::boot::detail
{

namespace
{

constexpr size_t kMaxNestingDepth = 64U;

bool
isWhitespace
(
    char ch
)
{
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r';
}

bool
isAsciiDigit
(
    char ch
)
{
    return ch >= '0' && ch <= '9';
}

int
hexDigitValue
(
    char ch
)
{
    if (ch >= '0' && ch <= '9')
    {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f')
    {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F')
    {
        return 10 + (ch - 'A');
    }
    return -1;
}

void
appendUtf8
(
    std::string &out,
    uint32_t     codePoint
)
{
    if (codePoint <= 0x7FU)
    {
        out.push_back(static_cast<char>(codePoint));
    }
    else if (codePoint <= 0x7FFU)
    {
        out.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
    else if (codePoint <= 0xFFFFU)
    {
        out.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
}

class Parser
{
  public:
    explicit Parser(
        std::string_view input
    )
    : m_input(input)
    {
    }

    JsonValue parseDocument()
    {
        std::vector<Frame> stack;
        JsonValue          root;
        bool               bHasRoot = false;

        while (!bHasRoot)
        {
            skipWhitespace();
            if (eof())
            {
                throw JsonParseError("unexpected end of JSON input");
            }

            const char ch = peek();
            if (ch == '[')
            {
                enterArray(stack, root, bHasRoot);
            }
            else if (ch == '{')
            {
                enterObject(stack, root, bHasRoot);
            }
            else
            {
                JsonValue value = parsePrimitive();
                completeValue(std::move(value), stack, root, bHasRoot);
            }
        }

        skipWhitespace();
        if (!eof())
        {
            throw JsonParseError("trailing characters after JSON value");
        }
        return root;
    }

  private:
    struct Frame
    {
        bool        bObject = false;
        std::string pendingKey;
        JsonValue   container;
    };

    [[nodiscard]] bool eof() const
    {
        return m_pos >= m_input.size();
    }

    [[nodiscard]] char peek() const
    {
        return m_input[m_pos];
    }

    char get()
    {
        return m_input[m_pos++];
    }

    void skipWhitespace()
    {
        while (!eof() && isWhitespace(peek()))
        {
            ++m_pos;
        }
    }

    void expectChar(
        char        expected,
        const char *pMessage
    )
    {
        if (eof() || peek() != expected)
        {
            throw JsonParseError(pMessage);
        }
        ++m_pos;
    }

    static void checkDepth(
        const std::vector<Frame> &stack
    )
    {
        if (stack.size() >= kMaxNestingDepth)
        {
            throw JsonParseError("JSON nesting exceeds maximum depth");
        }
    }

    void enterArray(
        std::vector<Frame> &stack,
        JsonValue          &root,
        bool               &bHasRoot
    )
    {
        ++m_pos; // '['
        skipWhitespace();
        if (!eof() && peek() == ']')
        {
            ++m_pos;
            completeValue(JsonValue(JsonValue::Array{}), stack, root, bHasRoot);
            return;
        }
        checkDepth(stack);
        stack.push_back(
            Frame{
                .bObject    = false,
                .pendingKey = {},
                .container  = JsonValue(JsonValue::Array{}),
            }
        );
    }

    void enterObject(
        std::vector<Frame> &stack,
        JsonValue          &root,
        bool               &bHasRoot
    )
    {
        ++m_pos; // '{'
        skipWhitespace();
        if (!eof() && peek() == '}')
        {
            ++m_pos;
            completeValue(
                JsonValue(JsonValue::Object{}), stack, root, bHasRoot
            );
            return;
        }
        checkDepth(stack);
        std::string key = parseString();
        skipWhitespace();
        expectChar(':', "expected ':' after JSON object key");
        stack.push_back(
            Frame{
                .bObject    = true,
                .pendingKey = std::move(key),
                .container  = JsonValue(JsonValue::Object{}),
            }
        );
    }

    void completeValue(
        JsonValue           value,
        std::vector<Frame> &stack,
        JsonValue          &root,
        bool               &bHasRoot
    )
    {
        while (true)
        {
            if (stack.empty())
            {
                root     = std::move(value);
                bHasRoot = true;
                return;
            }

            Frame &top = stack.back();
            if (top.bObject)
            {
                top.container.asObject().push_back(
                    JsonMember{
                        .key   = std::move(top.pendingKey),
                        .value = std::move(value),
                    }
                );
                top.pendingKey.clear();
            }
            else
            {
                top.container.asArray().push_back(std::move(value));
            }

            skipWhitespace();
            if (eof())
            {
                throw JsonParseError("unterminated JSON container");
            }

            const char next = peek();
            if (next == ',')
            {
                ++m_pos;
                if (top.bObject)
                {
                    skipWhitespace();
                    top.pendingKey = parseString();
                    skipWhitespace();
                    expectChar(':', "expected ':' after JSON object key");
                }
                return;
            }

            const char closeChar = top.bObject ? '}' : ']';
            if (next != closeChar)
            {
                throw JsonParseError(
                    top.bObject ? "expected ',' or '}' in JSON object"
                                : "expected ',' or ']' in JSON array"
                );
            }
            ++m_pos;
            value = std::move(top.container);
            stack.pop_back();
        }
    }

    JsonValue parsePrimitive()
    {
        const char ch = peek();
        if (ch == '"')
        {
            return JsonValue(parseString());
        }
        if (ch == 't')
        {
            consumeLiteral("true");
            return JsonValue(true);
        }
        if (ch == 'f')
        {
            consumeLiteral("false");
            return JsonValue(false);
        }
        if (ch == 'n')
        {
            consumeLiteral("null");
            return JsonValue{};
        }
        if (ch == '-' || isAsciiDigit(ch))
        {
            return JsonValue(parseNumber());
        }
        throw JsonParseError("unexpected token in JSON value");
    }

    void consumeLiteral(
        std::string_view literal
    )
    {
        if (m_input.substr(m_pos, literal.size()) != literal)
        {
            throw JsonParseError("invalid JSON literal");
        }
        m_pos += literal.size();
    }

    uint32_t parseHex4()
    {
        if (m_pos + 4U > m_input.size())
        {
            throw JsonParseError("truncated \\u escape in JSON string");
        }
        uint32_t value = 0U;
        for (size_t i = 0U; i < 4U; ++i)
        {
            const int digit = hexDigitValue(get());
            if (digit < 0)
            {
                throw JsonParseError("invalid hex digit in \\u escape");
            }
            value = (value << 4U) | static_cast<uint32_t>(digit);
        }
        return value;
    }

    void parseUnicodeEscape(
        std::string &out
    )
    {
        uint32_t codePoint = parseHex4();
        if (codePoint >= 0xD800U && codePoint <= 0xDBFFU)
        {
            if (m_pos + 2U > m_input.size() || m_input[m_pos] != '\\' ||
                m_input[m_pos + 1U] != 'u')
            {
                throw JsonParseError("unpaired high surrogate in JSON string");
            }
            m_pos              += 2U;
            const uint32_t low  = parseHex4();
            if (low < 0xDC00U || low > 0xDFFFU)
            {
                throw JsonParseError("invalid low surrogate in JSON string");
            }
            codePoint =
                0x10000U + (((codePoint - 0xD800U) << 10U) | (low - 0xDC00U));
        }
        else if (codePoint >= 0xDC00U && codePoint <= 0xDFFFU)
        {
            throw JsonParseError("unpaired low surrogate in JSON string");
        }
        appendUtf8(out, codePoint);
    }

    void parseEscape(
        std::string &out
    )
    {
        if (eof())
        {
            throw JsonParseError("unterminated escape in JSON string");
        }
        switch (get())
        {
            case '"': out.push_back('"'); return;
            case '\\': out.push_back('\\'); return;
            case '/': out.push_back('/'); return;
            case 'b': out.push_back('\b'); return;
            case 'f': out.push_back('\f'); return;
            case 'n': out.push_back('\n'); return;
            case 'r': out.push_back('\r'); return;
            case 't': out.push_back('\t'); return;
            case 'u': parseUnicodeEscape(out); return;
            default: throw JsonParseError("invalid escape in JSON string");
        }
    }

    std::string parseString()
    {
        expectChar('"', "expected '\"' starting JSON string");
        std::string out;
        while (!eof())
        {
            const char ch = get();
            if (ch == '"')
            {
                return out;
            }
            if (ch == '\\')
            {
                parseEscape(out);
                continue;
            }
            if (static_cast<unsigned char>(ch) < 0x20U)
            {
                throw JsonParseError("unescaped control character in JSON");
            }
            out.push_back(ch);
        }
        throw JsonParseError("unterminated JSON string");
    }

    JsonValue::Number parseNumber()
    {
        const size_t start = m_pos;
        if (!eof() && peek() == '-')
        {
            ++m_pos;
        }
        if (eof() || !isAsciiDigit(peek()))
        {
            throw JsonParseError("invalid JSON number");
        }
        if (peek() == '0')
        {
            ++m_pos;
        }
        else
        {
            while (!eof() && isAsciiDigit(peek()))
            {
                ++m_pos;
            }
        }
        if (!eof() && peek() == '.')
        {
            ++m_pos;
            if (eof() || !isAsciiDigit(peek()))
            {
                throw JsonParseError("invalid fraction in JSON number");
            }
            while (!eof() && isAsciiDigit(peek()))
            {
                ++m_pos;
            }
        }
        if (!eof() && (peek() == 'e' || peek() == 'E'))
        {
            ++m_pos;
            if (!eof() && (peek() == '+' || peek() == '-'))
            {
                ++m_pos;
            }
            if (eof() || !isAsciiDigit(peek()))
            {
                throw JsonParseError("invalid exponent in JSON number");
            }
            while (!eof() && isAsciiDigit(peek()))
            {
                ++m_pos;
            }
        }
        return JsonValue::Number{
            .raw = std::string(m_input.substr(start, m_pos - start)),
        };
    }

    std::string_view m_input;
    size_t           m_pos = 0U;
};

} // namespace

JsonValue::JsonValue()                                 = default;
JsonValue::~JsonValue()                                = default;
JsonValue::JsonValue(const JsonValue &)                = default;
JsonValue &JsonValue::operator=(const JsonValue &)     = default;
JsonValue::JsonValue(JsonValue &&) noexcept            = default;
JsonValue &JsonValue::operator=(JsonValue &&) noexcept = default;

JsonValue::JsonValue
(
    bool bValue
)
: m_data(bValue)
{
}

JsonValue::JsonValue
(
    Number number
)
: m_data(std::move(number))
{
}

JsonValue::JsonValue
(
    std::string text
)
: m_data(std::move(text))
{
}

JsonValue::JsonValue
(
    Array items
)
: m_data(std::move(items))
{
}

JsonValue::JsonValue
(
    Object members
)
: m_data(std::move(members))
{
}

const JsonValue *
JsonValue::find
(
    std::string_view key
) const
{
    if (!isObject())
    {
        return nullptr;
    }
    const auto &members = asObject();
    for (const auto &member : std::views::reverse(members))
    {
        if (member.key == key)
        {
            return &member.value;
        }
    }
    return nullptr;
}

JsonValue
JsonValue::parse
(
    std::string_view input
)
{
    Parser parser(input);
    return parser.parseDocument();
}

} // namespace embr::boot::detail
