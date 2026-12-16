#pragma once

#include <cstdint>
#include <string_view>

namespace dlssg::snippet {

enum class NetworkKind : uint8_t {
    Sr310916, // feature 1
    Rr2,      // feature 13, 310.9.0.0
};

// RR2 (preset F) has sixteen network launches; the Mixed set leaves the two
// encoders (enc0 / enc1) on NVIDIA's kernels and replaces the other fourteen.
inline constexpr uint32_t kRr2TotalLaunches = 16;
inline constexpr uint32_t kRr2NativeLaunches = 2;
inline constexpr uint32_t kRr2ReplacedLaunches = 14;
inline constexpr char kRr2Preset = 'F';
inline constexpr char kSrPresetM = 'M';
inline constexpr char kSrPresetL = 'L';
inline constexpr char kSrPresetK = 'K';
inline constexpr uint32_t kSrKernelCount = 12;

struct NetworkProfile {
    NetworkKind kind;
    uint32_t feature_id;
    uint32_t total_launches;
    uint32_t native_launches;
    uint32_t replaced_launches;
    std::string_view preset_letters;
};

inline constexpr NetworkProfile kRr2Profile{
    NetworkKind::Rr2, 13, kRr2TotalLaunches, kRr2NativeLaunches,
    kRr2ReplacedLaunches, "EDF"};

inline constexpr NetworkProfile kSrProfile{
    NetworkKind::Sr310916, 1, kSrKernelCount, 0, kSrKernelCount, "KLM"};

inline constexpr std::string_view networkName(NetworkKind kind) noexcept {
    return kind == NetworkKind::Rr2 ? "rr2" : "sr310.9.16";
}

inline constexpr std::string_view rstBoxNameFor(NetworkKind kind, bool perf) noexcept {
    if (kind == NetworkKind::Rr2) return perf ? "rr2_perf" : "rr2";
    return perf ? "sr310_perf" : "sr310";
}

} // namespace dlssg::snippet
