#pragma once

#include <algorithm>
#include <cmath>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Minimal strict JSON DOM used by the kernel-pack readers and portable tests.
// - rejects duplicate object keys, trailing data, invalid UTF-8, unpaired
//   surrogates, raw control characters, and non-finite numbers
// - preserves integer values exactly (needed for resource ids, sizes and masks)
// - tolerates unknown object fields; callers validate the fields they know
namespace json_lite {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    bool integer = false;
    std::int64_t int_value = 0;
    double number_value = 0.0;
    std::string string_value;
    std::vector<Value> array_value;
    std::vector<std::string> object_keys;
    std::vector<Value> object_values;

    bool isNull() const noexcept { return type == Type::Null; }
    bool isBool() const noexcept { return type == Type::Bool; }
    bool isNumber() const noexcept { return type == Type::Number; }
    bool isInt() const noexcept { return type == Type::Number && integer; }
    bool isString() const noexcept { return type == Type::String; }
    bool isArray() const noexcept { return type == Type::Array; }
    bool isObject() const noexcept { return type == Type::Object; }

    const Value* find(std::string_view key) const noexcept {
        if (type != Type::Object) return nullptr;
        for (std::size_t i = 0; i < object_keys.size(); ++i) {
            if (object_keys[i] == key) return &object_values[i];
        }
        return nullptr;
    }

    std::size_t objectSize() const noexcept {
        return type == Type::Object ? object_keys.size() : 0;
    }

    bool contains(std::string_view key) const noexcept { return find(key) != nullptr; }
};

struct ParseResult {
    bool ok = false;
    Value value;
    std::string error;
    std::size_t offset = 0;
};

namespace detail {

inline bool validUtf8Sequence(std::string_view input, std::size_t& index) noexcept {
    const auto byte = [&](std::size_t i) -> unsigned char {
        return static_cast<unsigned char>(input[i]);
    };
    const unsigned char c = byte(index);
    if (c < 0x80) {
        ++index;
        return true;
    }
    auto isCont = [&](std::size_t i) { return i < input.size() && (byte(i) & 0xC0) == 0x80; };
    if (c >= 0xC2 && c <= 0xDF) {
        if (!isCont(index + 1)) return false;
        index += 2;
        return true;
    }
    if (c >= 0xE0 && c <= 0xEF) {
        if (index + 2 >= input.size() || !isCont(index + 1) || !isCont(index + 2)) return false;
        const unsigned char c1 = byte(index + 1);
        if (c == 0xE0 && c1 < 0xA0) return false; // overlong
        if (c == 0xED && c1 >= 0xA0) return false; // UTF-16 surrogate
        index += 3;
        return true;
    }
    if (c >= 0xF0 && c <= 0xF4) {
        if (index + 3 >= input.size() || !isCont(index + 1) || !isCont(index + 2) ||
            !isCont(index + 3)) {
            return false;
        }
        const unsigned char c1 = byte(index + 1);
        if (c == 0xF0 && c1 < 0x90) return false; // overlong
        if (c == 0xF4 && c1 > 0x8F) return false; // > U+10FFFF
        index += 4;
        return true;
    }
    return false;
}

inline void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline int hexDigit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    ParseResult run() {
        ParseResult result;
        skipWhitespace();
        Value value;
        if (!parseValue(value, 0)) {
            result.error = error_;
            result.offset = offset_;
            return result;
        }
        skipWhitespace();
        if (offset_ != input_.size()) {
            result.error = "trailing characters after JSON value";
            result.offset = offset_;
            return result;
        }
        result.ok = true;
        result.value = std::move(value);
        result.offset = offset_;
        return result;
    }

private:
    std::string_view input_;
    std::size_t offset_ = 0;
    std::string error_;

    bool fail(std::string message) {
        if (error_.empty()) error_ = std::move(message);
        return false;
    }

    void skipWhitespace() noexcept {
        while (offset_ < input_.size()) {
            const char c = input_[offset_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++offset_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) noexcept {
        if (offset_ < input_.size() && input_[offset_] == expected) {
            ++offset_;
            return true;
        }
        return false;
    }

    bool parseValue(Value& out, int depth) {
        if (depth > 128) return fail("JSON nesting too deep");
        skipWhitespace();
        if (offset_ >= input_.size()) return fail("unexpected end of JSON");
        const char c = input_[offset_];
        switch (c) {
            case 'n': return parseLiteral("null", Value::Type::Null, out);
            case 't':
                if (!parseLiteral("true", Value::Type::Bool, out)) return false;
                out.boolean = true;
                return true;
            case 'f':
                if (!parseLiteral("false", Value::Type::Bool, out)) return false;
                out.boolean = false;
                return true;
            case '"': {
                out.type = Value::Type::String;
                return parseString(out.string_value);
            }
            case '[': return parseArray(out, depth);
            case '{': return parseObject(out, depth);
            default:
                if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
                return fail("unexpected character in JSON");
        }
    }

    bool parseLiteral(std::string_view literal, Value::Type type, Value& out) {
        if (input_.substr(offset_, literal.size()) != literal) {
            return fail("invalid JSON literal");
        }
        offset_ += literal.size();
        out.type = type;
        return true;
    }

    bool parseHex4(std::uint32_t& value) {
        if (offset_ + 4 > input_.size()) return fail("truncated unicode escape");
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const int d = hexDigit(input_[offset_++]);
            if (d < 0) return fail("invalid unicode escape");
            value = (value << 4) | static_cast<std::uint32_t>(d);
        }
        return true;
    }

    bool parseString(std::string& out) {
        if (!consume('"')) return fail("expected string");
        out.clear();
        while (offset_ < input_.size()) {
            const unsigned char c = static_cast<unsigned char>(input_[offset_]);
            if (c == '"') {
                ++offset_;
                return true;
            }
            if (c < 0x20) return fail("unescaped control character in JSON string");
            if (c == '\\') {
                ++offset_;
                if (offset_ >= input_.size()) return fail("truncated escape sequence");
                const char esc = input_[offset_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!parseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (offset_ + 2 > input_.size() || input_[offset_] != '\\' ||
                                input_[offset_ + 1] != 'u') {
                                return fail("unpaired high surrogate");
                            }
                            offset_ += 2;
                            std::uint32_t low = 0;
                            if (!parseHex4(low)) return false;
                            if (low < 0xDC00 || low > 0xDFFF) {
                                return fail("invalid low surrogate");
                            }
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return fail("unpaired low surrogate");
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("invalid escape sequence");
                }
                continue;
            }
            if (c < 0x80) {
                out.push_back(static_cast<char>(c));
                ++offset_;
                continue;
            }
            const std::size_t start = offset_;
            if (!validUtf8Sequence(input_, offset_)) return fail("invalid UTF-8 in JSON string");
            out.append(input_.substr(start, offset_ - start));
        }
        return fail("unterminated JSON string");
    }

    bool parseNumber(Value& out) {
        const std::size_t start = offset_;
        bool negative = consume('-');
        if (offset_ >= input_.size()) return fail("truncated number");
        if (input_[offset_] == '0') {
            ++offset_;
            if (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') {
                return fail("leading zero in number");
            }
        } else if (input_[offset_] >= '1' && input_[offset_] <= '9') {
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') {
                ++offset_;
            }
        } else {
            return fail("invalid number");
        }
        bool is_integer = true;
        if (consume('.')) {
            is_integer = false;
            if (offset_ >= input_.size() || input_[offset_] < '0' || input_[offset_] > '9') {
                return fail("invalid fractional part");
            }
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') {
                ++offset_;
            }
        }
        if (offset_ < input_.size() && (input_[offset_] == 'e' || input_[offset_] == 'E')) {
            is_integer = false;
            ++offset_;
            if (offset_ < input_.size() && (input_[offset_] == '+' || input_[offset_] == '-')) {
                ++offset_;
            }
            if (offset_ >= input_.size() || input_[offset_] < '0' || input_[offset_] > '9') {
                return fail("invalid exponent");
            }
            while (offset_ < input_.size() && input_[offset_] >= '0' && input_[offset_] <= '9') {
                ++offset_;
            }
        }
        const std::string_view token = input_.substr(start, offset_ - start);
        out.type = Value::Type::Number;
        out.integer = false;
        if (is_integer) {
            std::uint64_t magnitude = 0;
            std::size_t i = negative ? 1 : 0;
            bool overflow = false;
            const std::uint64_t limit = negative ? 9223372036854775808ULL : 9223372036854775807ULL;
            for (; i < token.size(); ++i) {
                const std::uint64_t digit = static_cast<std::uint64_t>(token[i] - '0');
                if (magnitude > (limit - digit) / 10) {
                    overflow = true;
                    break;
                }
                magnitude = magnitude * 10 + digit;
            }
            if (!overflow) {
                out.integer = true;
                if (negative) {
                    if (magnitude == 9223372036854775808ULL) {
                        out.int_value = INT64_MIN;
                    } else {
                        out.int_value = -static_cast<std::int64_t>(magnitude);
                    }
                } else {
                    out.int_value = static_cast<std::int64_t>(magnitude);
                }
                out.number_value = static_cast<double>(out.int_value);
                return true;
            }
        }
        // Fall back to strtod-like conversion without locale dependence issues:
        // copies are bounded by the input size and numbers in pack files are small.
        std::string copy(token);
        char* end = nullptr;
        const double parsed = std::strtod(copy.c_str(), &end);
        if (end == nullptr || end != copy.c_str() + copy.size()) return fail("invalid number");
        if (!std::isfinite(parsed)) return fail("non-finite number");
        out.number_value = parsed;
        return true;
    }

    bool parseArray(Value& out, int depth) {
        ++offset_; // '['
        out.type = Value::Type::Array;
        out.array_value.clear();
        skipWhitespace();
        if (consume(']')) return true;
        while (true) {
            Value item;
            if (!parseValue(item, depth + 1)) return false;
            out.array_value.push_back(std::move(item));
            skipWhitespace();
            if (consume(']')) return true;
            if (!consume(',')) return fail("expected ',' or ']' in array");
            skipWhitespace();
            if (offset_ < input_.size() && input_[offset_] == ']') {
                return fail("trailing comma in array");
            }
        }
    }

    bool parseObject(Value& out, int depth) {
        ++offset_; // '{'
        out.type = Value::Type::Object;
        out.object_keys.clear();
        out.object_values.clear();
        skipWhitespace();
        if (consume('}')) return true;
        while (true) {
            skipWhitespace();
            if (offset_ >= input_.size() || input_[offset_] != '"') {
                return fail("expected object key string");
            }
            std::string key;
            if (!parseString(key)) return false;
            for (const auto& existing : out.object_keys) {
                if (existing == key) return fail("duplicate object key: " + key);
            }
            skipWhitespace();
            if (!consume(':')) return fail("expected ':' after object key");
            Value value;
            if (!parseValue(value, depth + 1)) return false;
            out.object_keys.push_back(std::move(key));
            out.object_values.push_back(std::move(value));
            skipWhitespace();
            if (consume('}')) return true;
            if (!consume(',')) return fail("expected ',' or '}' in object");
            skipWhitespace();
            if (offset_ < input_.size() && input_[offset_] == '}') {
                return fail("trailing comma in object");
            }
        }
    }
};

} // namespace detail

inline ParseResult parse(std::string_view input) {
    detail::Parser parser(input);
    return parser.run();
}

} // namespace json_lite
