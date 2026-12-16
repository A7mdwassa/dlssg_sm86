#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/json_lite.h"

namespace dlssg::packutil {

inline bool isLowerHexSha256(std::string_view value) noexcept {
    if (value.size() != 64) return false;
    for (char c : value) {
        const bool digit = c >= '0' && c <= '9';
        const bool lower = c >= 'a' && c <= 'f';
        if (!digit && !lower) return false;
    }
    return true;
}

inline bool getString(const json_lite::Value& object, std::string_view key,
                      std::string& out) {
    if (!object.isObject()) return false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isString()) return false;
    out = value->string_value;
    return true;
}

inline bool requireNonEmptyString(const json_lite::Value& object, std::string_view key,
                                  std::string& out) {
    return getString(object, key, out) && !out.empty();
}

inline bool getBool(const json_lite::Value& object, std::string_view key, bool& out) {
    if (!object.isObject()) return false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isBool()) return false;
    out = value->boolean;
    return true;
}

inline bool optBool(const json_lite::Value& object, std::string_view key, bool default_value,
                    bool& out) {
    if (!object.isObject()) return false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr) {
        out = default_value;
        return true;
    }
    if (!value->isBool()) return false;
    out = value->boolean;
    return true;
}

inline bool getUint64(const json_lite::Value& object, std::string_view key,
                      std::uint64_t& out) {
    if (!object.isObject()) return false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isInt() || value->int_value < 0) return false;
    out = static_cast<std::uint64_t>(value->int_value);
    return true;
}

inline bool getUint32(const json_lite::Value& object, std::string_view key,
                      std::uint32_t& out) {
    std::uint64_t wide = 0;
    if (!getUint64(object, key, wide)) return false;
    if (wide > std::numeric_limits<std::uint32_t>::max()) return false;
    out = static_cast<std::uint32_t>(wide);
    return true;
}

inline bool optUint32(const json_lite::Value& object, std::string_view key,
                      std::uint32_t default_value, std::uint32_t& out) {
    if (!object.isObject() || !object.contains(key)) {
        out = default_value;
        return true;
    }
    return getUint32(object, key, out);
}

inline bool getInt64(const json_lite::Value& object, std::string_view key,
                     std::int64_t& out) {
    if (!object.isObject()) return false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isInt()) return false;
    out = value->int_value;
    return true;
}

inline bool getUint32Value(const json_lite::Value& value, std::uint32_t& out) noexcept {
    if (!value.isInt() || value.int_value < 0) return false;
    if (static_cast<std::uint64_t>(value.int_value) >
        std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    out = static_cast<std::uint32_t>(value.int_value);
    return true;
}

inline bool getUint64Value(const json_lite::Value& value, std::uint64_t& out) noexcept {
    if (!value.isInt() || value.int_value < 0) return false;
    out = static_cast<std::uint64_t>(value.int_value);
    return true;
}

inline const json_lite::Value* arrayField(const json_lite::Value& object, std::string_view key) {
    if (!object.isObject()) return nullptr;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isArray()) return nullptr;
    return value;
}

inline const json_lite::Value* objectField(const json_lite::Value& object, std::string_view key) {
    if (!object.isObject()) return nullptr;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr || !value->isObject()) return nullptr;
    return value;
}

// A pack path is a slash-separated relative path with no empty, "." or ".."
// components, no drive prefix, and no backslashes/control characters.
inline bool isSafePackRelativePath(std::string_view path, std::string& why) {
    why.clear();
    if (path.empty()) {
        why = "empty path";
        return false;
    }
    if (path.front() == '/' || path.front() == '\\') {
        why = "absolute path";
        return false;
    }
    if (path.find('\\') != std::string_view::npos) {
        why = "backslash in path";
        return false;
    }
    if (path.size() >= 2 && path[1] == ':') {
        why = "drive-qualified path";
        return false;
    }
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t slash = path.find('/', start);
        const std::string_view part = slash == std::string_view::npos
                                          ? path.substr(start)
                                          : path.substr(start, slash - start);
        if (part.empty()) {
            why = "empty path component";
            return false;
        }
        if (part == "." || part == "..") {
            why = "path traversal component";
            return false;
        }
        for (char c : part) {
            const unsigned char uc = static_cast<unsigned char>(c);
            if (uc < 0x20 || uc == 0x7F) {
                why = "control character in path";
                return false;
            }
        }
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return true;
}

inline bool isSafeSetDirectoryName(std::string_view name) {
    if (name.empty()) return false;
    if (name == "." || name == "..") return false;
    for (char c : name) {
        const unsigned char uc = static_cast<unsigned char>(c);
        const bool ok = (uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') ||
                        (uc >= '0' && uc <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return name.find("..") == std::string_view::npos;
}

inline bool isSafeResourceName(std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    if (name.find("..") != std::string_view::npos) return false;
    for (char c : name) {
        const unsigned char uc = static_cast<unsigned char>(c);
        const bool ok = (uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') ||
                        (uc >= '0' && uc <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return true;
}

inline std::string upperAscii(std::string_view input) {
    std::string out(input);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

inline bool pathIsInsideSet(std::string_view path, std::string_view set) {
    if (set.empty()) return false;
    return path.size() > set.size() + 1 && path.substr(0, set.size()) == set &&
           path[set.size()] == '/';
}

inline std::string pathDirectory(std::string_view path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

inline std::string pathBaseName(std::string_view path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string_view::npos ? std::string(path)
                                           : std::string(path.substr(slash + 1));
}

} // namespace dlssg::packutil
