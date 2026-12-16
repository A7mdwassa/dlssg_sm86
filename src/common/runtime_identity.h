#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "common/device_sm.h"

namespace dlssg::runtime {

struct KnownRuntime {
    std::string_view file_name;
    std::string_view version;
    std::string_view sha256;
    uint32_t size;
    uint32_t max_generated_frames;
    std::string_view runtime_model; // "310.9.16" or "310.9"
};

inline constexpr KnownRuntime kDlssg310916{
    "nvngx_dlssg.dll",
    "310.9.16.0",
    "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72",
    7506544u,
    5u,
    "310.9.16",
};

inline constexpr KnownRuntime kDlssg3109{
    "nvngx_dlssg.dll",
    "310.9.1.0",
    "ff6e90eb78b827927dff5b4ecc6b1c870c2e9bca29ed9f48c7d348cc9e170b82",
    7460976u,
    5u,
    "310.9",
};

inline constexpr KnownRuntime kDlssSr310916{
    "nvngx_dlss.dll",
    "310.9.16.0",
    "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2",
    74187376u,
    0u,
    "310.9.16",
};

inline constexpr KnownRuntime kDlssRr310900{
    "nvngx_dlssd.dll",
    "310.9.0.0",
    "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf",
    79669360u,
    0u,
    "310.9.0",
};

inline constexpr std::string_view kDefaultRuntimeModel = "310.9.16";
inline constexpr std::string_view kDefaultRuntimeSha256 = kDlssg310916.sha256;
inline constexpr std::string_view kDefaultRuntimeVersion = kDlssg310916.version;

inline constexpr std::optional<KnownRuntime> findBySha256(std::string_view sha256) noexcept {
    if (sha256 == kDlssg310916.sha256) return kDlssg310916;
    if (sha256 == kDlssg3109.sha256) return kDlssg3109;
    if (sha256 == kDlssSr310916.sha256) return kDlssSr310916;
    if (sha256 == kDlssRr310900.sha256) return kDlssRr310900;
    return std::nullopt;
}

inline constexpr bool isValidSha256Hex(std::string_view s) noexcept {
    if (s.size() != 64) return false;
    for (char c : s) {
        const bool digit = c >= '0' && c <= '9';
        const bool lower = c >= 'a' && c <= 'f';
        if (!digit && !lower) return false;
    }
    return true;
}

} // namespace dlssg::runtime
