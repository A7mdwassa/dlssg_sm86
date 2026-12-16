#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Strict INI syntax and typed value helpers for the proxy loader.
//
// The INI parser is deliberately small and value-strict: invalid values are
// reported as `Invalid` with a reason instead of being replaced by a default
// or clamped (COMPAT C4/C97). Callers decide which feature group an invalid
// key disables; see ini_engines.h.

namespace dlssg::ini {

inline std::string trimAscii(std::string_view input) {
    std::size_t begin = 0;
    std::size_t end = input.size();
    while (begin < end && (input[begin] == ' ' || input[begin] == '\t' ||
                           input[begin] == '\r' || input[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (input[end - 1] == ' ' || input[end - 1] == '\t' ||
                           input[end - 1] == '\r' || input[end - 1] == '\n')) {
        --end;
    }
    return std::string(input.substr(begin, end - begin));
}

inline std::string lowerAscii(std::string_view input) {
    std::string out(input);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

struct Entry {
    std::string section;
    std::string key;
    std::string value;
    int line = 0;
};

struct ParseError {
    int line = 0;
    std::string message;
};

struct Document {
    std::vector<Entry> entries;

    std::optional<std::string> get(std::string_view section,
                                   std::string_view key) const {
        const std::string s = lowerAscii(section);
        const std::string k = lowerAscii(key);
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            if (lowerAscii(it->section) == s && lowerAscii(it->key) == k) {
                return it->value;
            }
        }
        return std::nullopt;
    }

    bool has(std::string_view section, std::string_view key) const {
        return get(section, key).has_value();
    }

    std::vector<Entry> entriesIn(std::string_view section) const {
        const std::string s = lowerAscii(section);
        std::vector<Entry> out;
        for (const auto& entry : entries) {
            if (lowerAscii(entry.section) == s) out.push_back(entry);
        }
        return out;
    }

    bool hasSection(std::string_view section) const {
        const std::string s = lowerAscii(section);
        for (const auto& entry : entries) {
            if (lowerAscii(entry.section) == s) return true;
        }
        return false;
    }
};

struct ParseResult {
    Document document;
    std::vector<ParseError> errors;

    bool ok() const noexcept { return errors.empty(); }
};

// Parses a UTF-8 INI file (an optional UTF-8 BOM is accepted). Lines are
// `[Section]`, `key=value`, blank, or `;` comment lines. The lookup methods are
// ASCII case-insensitive, matching GetPrivateProfileString.
inline ParseResult parse(std::string_view text) {
    ParseResult result;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xef &&
        static_cast<unsigned char>(text[1]) == 0xbb &&
        static_cast<unsigned char>(text[2]) == 0xbf) {
        text.remove_prefix(3);
    }

    std::size_t pos = 0;
    int line_number = 0;
    std::string current_section;
    bool have_section = false;

    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view raw = text.substr(pos, end - pos);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        ++line_number;

        const std::string line = trimAscii(raw);
        if (!line.empty() && line[0] != ';') {
            if (line.front() == '[') {
                const std::size_t close = line.find(']');
                const std::string trailing =
                    close == std::string::npos ? std::string()
                                               : trimAscii(std::string_view(line).substr(close + 1));
                if (close == std::string::npos || !trailing.empty() ||
                    trimAscii(std::string_view(line).substr(1, close - 1)).empty()) {
                    result.errors.push_back({line_number, "invalid section header"});
                } else {
                    current_section = trimAscii(std::string_view(line).substr(1, close - 1));
                    have_section = true;
                }
            } else {
                const std::size_t eq = line.find('=');
                if (eq == std::string::npos) {
                    result.errors.push_back({line_number, "expected key=value"});
                } else if (!have_section) {
                    result.errors.push_back({line_number, "key outside section"});
                } else {
                    const std::string key = trimAscii(std::string_view(line).substr(0, eq));
                    const std::string value = trimAscii(std::string_view(line).substr(eq + 1));
                    if (key.empty()) {
                        result.errors.push_back({line_number, "empty key"});
                    } else {
                        result.document.entries.push_back(
                            Entry{current_section, key, value, line_number});
                    }
                }
            }
        }

        if (end == text.size()) break;
        pos = end + 1;
    }
    return result;
}

enum class Status {
    Missing,
    Ok,
    Invalid,
};

struct StringValue {
    Status status = Status::Missing;
    std::string value;
};

struct IntValue {
    Status status = Status::Missing;
    int64_t value = 0;
    std::string reason;
};

struct BoolValue {
    Status status = Status::Missing;
    bool value = false;
    std::string reason;
};

inline StringValue getString(const Document& document, std::string_view section,
                             std::string_view key) {
    const auto raw = document.get(section, key);
    if (!raw) return {Status::Missing, {}};
    return {Status::Ok, *raw};
}

inline IntValue parseWholeText(std::string_view raw) {
    const std::string text = trimAscii(raw);
    IntValue out;
    if (text.empty()) {
        out.status = Status::Invalid;
        out.reason = "not a whole number";
        return out;
    }
    std::size_t index = 0;
    bool negative = false;
    if (text[index] == '+' || text[index] == '-') {
        negative = text[index] == '-';
        ++index;
        if (index == text.size()) {
            out.status = Status::Invalid;
            out.reason = "not a whole number";
            return out;
        }
    }
    for (std::size_t i = index; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            out.status = Status::Invalid;
            out.reason = "not a whole number";
            return out;
        }
    }
    int64_t value = 0;
    const auto parsed = std::from_chars(text.data() + index,
                                        text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        out.status = Status::Invalid;
        out.reason = "not a whole number";
        return out;
    }
    out.status = Status::Ok;
    out.value = negative ? -value : value;
    return out;
}

inline IntValue getInt(const Document& document, std::string_view section,
                       std::string_view key) {
    const auto raw = document.get(section, key);
    if (!raw) return {Status::Missing, 0, {}};
    return parseWholeText(*raw);
}

inline IntValue inRange(IntValue value, int64_t minimum, int64_t maximum,
                        std::string_view allowed = {}) {
    if (value.status != Status::Ok) return value;
    if (value.value < minimum) {
        value.status = Status::Invalid;
        value.reason = "below the minimum of " + std::to_string(minimum);
        if (!allowed.empty()) value.reason += " (allowed: " + std::string(allowed) + ")";
        return value;
    }
    if (value.value > maximum) {
        value.status = Status::Invalid;
        value.reason = "above the maximum of " + std::to_string(maximum);
        if (!allowed.empty()) value.reason += " (allowed: " + std::string(allowed) + ")";
        return value;
    }
    return value;
}

inline IntValue getIntInRange(const Document& document, std::string_view section,
                              std::string_view key, int64_t minimum, int64_t maximum,
                              std::string_view allowed = {}) {
    return inRange(getInt(document, section, key), minimum, maximum, allowed);
}

inline BoolValue parseBoolText(std::string_view raw) {
    const std::string text = trimAscii(raw);
    BoolValue out;
    if (text == "0") {
        out.status = Status::Ok;
        out.value = false;
        return out;
    }
    if (text == "1") {
        out.status = Status::Ok;
        out.value = true;
        return out;
    }
    out.status = Status::Invalid;
    out.reason = "not 0 or 1";
    return out;
}

inline BoolValue getBool(const Document& document, std::string_view section,
                         std::string_view key) {
    const auto raw = document.get(section, key);
    if (!raw) return {Status::Missing, false, {}};
    return parseBoolText(*raw);
}

} // namespace dlssg::ini
