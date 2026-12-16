#pragma once

#include <cstdint>
#include <string_view>

namespace dlssg::sm {

inline constexpr uint32_t kSm75 = 75;
inline constexpr uint32_t kSm86 = 86;
inline constexpr uint32_t kSm89 = 89;
inline constexpr uint32_t kSm90 = 90;
inline constexpr uint32_t kSm100 = 100;
inline constexpr uint32_t kSm120 = 120;

// NVAPI / NGX GPU architecture identifiers.
inline constexpr uint32_t kArchTuring = 0x160;
inline constexpr uint32_t kArchAmpere = 0x170;
inline constexpr uint32_t kArchAda = 0x190;
inline constexpr uint32_t kArchBlackwell = 0x1b0;

// R580 / CUDA 13.0 floor (CUDA version is encoded as 1000 * major + 10 * minor).
inline constexpr uint32_t kMinCudaVersion = 13000;
inline constexpr uint32_t kMinDriverMajor = 580;
inline constexpr uint32_t kMinDriverNumber = 58000;

inline constexpr uint32_t code(uint32_t major, uint32_t minor) noexcept {
    return major * 10u + minor;
}

inline constexpr char lowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

inline constexpr bool containsCaseInsensitive(std::string_view haystack,
                                              std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool equal = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (lowerAscii(haystack[i + j]) != lowerAscii(needle[j])) {
                equal = false;
                break;
            }
        }
        if (equal) return true;
    }
    return false;
}

inline constexpr bool isRtxName(std::string_view name) noexcept {
    return containsCaseInsensitive(name, "RTX");
}

inline constexpr bool isTuring(uint32_t arch) noexcept { return arch == kArchTuring; }
inline constexpr bool isAmpere(uint32_t arch) noexcept { return arch == kArchAmpere; }

inline constexpr bool driverMeetsFloor(uint32_t cudaVersion) noexcept {
    return cudaVersion >= kMinCudaVersion;
}

} // namespace dlssg::sm
