#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/frame_limits.h"
#include "common/spoof_policy.h"

namespace dlssg::rr {

enum class Mode : uint8_t {
    Off,
    Mixed,       // strict-equivalence rr2 set
    Performance, // Stage-2 rr2_perf set
};

enum class KernelImage : uint8_t {
    Auto,
    Ptx,
    Cubin,
};

struct Options {
    Mode mode = Mode::Off;
    bool mode_key_present = false;
    uint32_t observe = 0;          // 0..4096
    uint32_t observe_frames = 1;   // 1..64
    KernelImage kernel_image = KernelImage::Auto;
};

inline constexpr std::string_view modeName(Mode mode) noexcept {
    switch (mode) {
        case Mode::Off: return "Off";
        case Mode::Mixed: return "Mixed";
        case Mode::Performance: return "Performance";
    }
    return "Off";
}

inline constexpr std::string_view kernelImageName(KernelImage image) noexcept {
    switch (image) {
        case KernelImage::Auto: return "auto";
        case KernelImage::Ptx: return "ptx";
        case KernelImage::Cubin: return "cubin";
    }
    return "auto";
}

inline std::optional<Mode> parseMode(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v.empty() || v == "off") return Mode::Off;
    if (v == "mixed") return Mode::Mixed;
    if (v == "performance") return Mode::Performance;
    return std::nullopt;
}

inline std::optional<KernelImage> parseKernelImage(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v == "auto") return KernelImage::Auto;
    if (v == "ptx") return KernelImage::Ptx;
    if (v == "cubin") return KernelImage::Cubin;
    return std::nullopt;
}

inline constexpr bool modeEnabled(Mode mode) noexcept { return mode != Mode::Off; }

inline constexpr bool wantsPerfSet(Mode mode) noexcept { return mode == Mode::Performance; }

inline constexpr bool cubinPreferred(KernelImage image) noexcept {
    return image == KernelImage::Auto || image == KernelImage::Cubin;
}

// Parser / option validation. Empty Mode is accepted as Off (docs: "an empty
// value is Off"); any other unrecognized string is configuration_invalid.
inline std::optional<std::string_view> validate(const Options& options) {
    if (options.mode == Mode::Off) return std::nullopt;
    if (options.observe > 4096) return "observe_range";
    if (options.observe_frames < 1 || options.observe_frames > limits::kMaxObserveFramesRr) {
        return "observe_frames_range";
    }
    return std::nullopt;
}

} // namespace dlssg::rr
