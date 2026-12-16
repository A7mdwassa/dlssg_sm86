#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace dlssg::fg {

inline bool isAbsolutePath(std::string_view path) noexcept {
    if (path.size() >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') ||
                             (path[0] >= 'a' && path[0] <= 'z')) &&
        path[1] == ':' && (path[2] == '\\' || path[2] == '/')) {
        return true;
    }
    if (path.size() >= 2 && ((path[0] == '\\' && path[1] == '\\') ||
                             (path[0] == '/' && path[1] == '/'))) {
        return true;
    }
    return !path.empty() && (path[0] == '\\' || path[0] == '/');
}

inline std::string joinPath(std::string_view base, std::string_view relative) {
    if (isAbsolutePath(relative)) return std::string(relative);
    std::string out(base);
    while (!out.empty() && (out.back() == '\\' || out.back() == '/')) out.pop_back();
    if (out.empty()) return std::string(relative);
    if (!relative.empty() && relative.front() == '\\') return out + std::string(relative);
    return out + "\\" + std::string(relative);
}

// Reject relative paths that could escape a pack/game directory if used as a
// resource or set path. Absolute paths are accepted only when allow_absolute.
inline bool isSafePath(std::string_view path, bool allow_absolute = true) noexcept {
    if (path.empty()) return false;
    if (path.find('\0') != std::string_view::npos) return false;
    if (!allow_absolute && isAbsolutePath(path)) return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find_first_of("\\/", start);
        const std::string_view part =
            path.substr(start, (end == std::string_view::npos ? path.size() : end) - start);
        if (part == "..") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

} // namespace dlssg::fg
