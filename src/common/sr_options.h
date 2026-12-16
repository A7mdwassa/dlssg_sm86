#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/frame_limits.h"
#include "common/kernel_selection.h"
#include "common/spoof_policy.h"
#include "common/device_sm.h"

namespace dlssg::sr {

enum class Mode : uint8_t {
    Off,
    AutoInt8,
    AutoPerf,
    MInt8,
    LInt8,
    MPerf,
    LPerf,
    MFp16,
    LFp16,
};

enum class Tier : uint8_t {
    Dlaa = 0,
    Quality,
    Balanced,
    Performance,
    UltraPerformance,
    UltraQuality,
    Count,
};

enum class TierAction : uint8_t {
    Auto,   // follow Mode's per-tier schedule
    Native, // leave this quality tier to NVIDIA's kernels
    Off,    // disabled for this tier
    MInt8,
    LInt8,
    MPerf,
    LPerf,
    MFp16,
    LFp16,
};

enum class KernelImage : uint8_t {
    Auto,
    Ptx,
    Cubin,
};

enum class KernelSetSM : uint8_t {
    Auto,
    Sm75,
    Sm86,
    Sm120,
};

struct Options {
    Mode mode = Mode::Off;
    std::array<TierAction, static_cast<std::size_t>(Tier::Count)> tiers{};
    bool mode_key_present = false;
    bool auxiliary = true;
    KernelImage kernel_image = KernelImage::Auto;
    KernelSetSM kernel_set_sm = KernelSetSM::Auto;
    uint32_t observe_frames = 1;
};

inline constexpr std::size_t tierIndex(Tier tier) noexcept {
    return static_cast<std::size_t>(tier);
}

inline constexpr std::string_view modeName(Mode mode) noexcept {
    switch (mode) {
        case Mode::Off: return "Off";
        case Mode::AutoInt8: return "Auto-INT8";
        case Mode::AutoPerf: return "Auto-PERF";
        case Mode::MInt8: return "M-INT8";
        case Mode::LInt8: return "L-INT8";
        case Mode::MPerf: return "M-PERF";
        case Mode::LPerf: return "L-PERF";
        case Mode::MFp16: return "M-FP16";
        case Mode::LFp16: return "L-FP16";
    }
    return "Off";
}

inline constexpr std::string_view tierName(Tier tier) noexcept {
    switch (tier) {
        case Tier::Dlaa: return "DLAA";
        case Tier::Quality: return "Quality";
        case Tier::Balanced: return "Balanced";
        case Tier::Performance: return "Performance";
        case Tier::UltraPerformance: return "UltraPerformance";
        case Tier::UltraQuality: return "UltraQuality";
        default: return "Unknown";
    }
}

inline constexpr std::string_view tierShortName(Tier tier) noexcept {
    switch (tier) {
        case Tier::Dlaa: return "DLAA";
        case Tier::Quality: return "Q";
        case Tier::Balanced: return "B";
        case Tier::Performance: return "P";
        case Tier::UltraPerformance: return "UP";
        case Tier::UltraQuality: return "UQ";
        default: return "?";
    }
}

inline constexpr std::string_view actionName(TierAction action) noexcept {
    switch (action) {
        case TierAction::Auto: return "Auto";
        case TierAction::Native: return "Native";
        case TierAction::Off: return "Off";
        case TierAction::MInt8: return "M-INT8";
        case TierAction::LInt8: return "L-INT8";
        case TierAction::MPerf: return "M-PERF";
        case TierAction::LPerf: return "L-PERF";
        case TierAction::MFp16: return "M-FP16";
        case TierAction::LFp16: return "L-FP16";
    }
    return "Auto";
}

inline constexpr std::string_view kernelImageName(KernelImage image) noexcept {
    switch (image) {
        case KernelImage::Auto: return "Auto";
        case KernelImage::Ptx: return "Ptx";
        case KernelImage::Cubin: return "Cubin";
    }
    return "Auto";
}

inline constexpr std::string_view kernelSetSmName(KernelSetSM value) noexcept {
    switch (value) {
        case KernelSetSM::Auto: return "Auto";
        case KernelSetSM::Sm75: return "75";
        case KernelSetSM::Sm86: return "86";
        case KernelSetSM::Sm120: return "120";
    }
    return "Auto";
}

inline std::optional<Mode> parseMode(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v == "off") return Mode::Off;
    if (v == "auto-int8") return Mode::AutoInt8;
    if (v == "auto-perf") return Mode::AutoPerf;
    if (v == "m-int8") return Mode::MInt8;
    if (v == "l-int8") return Mode::LInt8;
    if (v == "m-perf") return Mode::MPerf;
    if (v == "l-perf") return Mode::LPerf;
    if (v == "m-fp16") return Mode::MFp16;
    if (v == "l-fp16") return Mode::LFp16;
    return std::nullopt;
}

inline std::optional<TierAction> parseTierAction(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v == "auto") return TierAction::Auto;
    if (v == "native") return TierAction::Native;
    if (v == "off") return TierAction::Off;
    if (v == "m-int8") return TierAction::MInt8;
    if (v == "l-int8") return TierAction::LInt8;
    if (v == "m-perf") return TierAction::MPerf;
    if (v == "l-perf") return TierAction::LPerf;
    if (v == "m-fp16") return TierAction::MFp16;
    if (v == "l-fp16") return TierAction::LFp16;
    return std::nullopt;
}

inline std::optional<KernelImage> parseKernelImage(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v == "auto") return KernelImage::Auto;
    if (v == "ptx") return KernelImage::Ptx;
    if (v == "cubin") return KernelImage::Cubin;
    return std::nullopt;
}

inline std::optional<KernelSetSM> parseKernelSetSm(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v == "auto") return KernelSetSM::Auto;
    if (v == "75" || v == "sm75" || v == "sm_75") return KernelSetSM::Sm75;
    if (v == "86" || v == "sm86" || v == "sm_86") return KernelSetSM::Sm86;
    if (v == "120" || v == "sm120" || v == "sm_120") return KernelSetSM::Sm120;
    return std::nullopt;
}

inline constexpr bool modeEnabled(Mode mode) noexcept { return mode != Mode::Off; }

inline constexpr bool isFp16Mode(Mode mode) noexcept {
    return mode == Mode::MFp16 || mode == Mode::LFp16;
}

inline constexpr bool isForcedInt8Mode(Mode mode) noexcept {
    return mode == Mode::MInt8 || mode == Mode::LInt8;
}

inline constexpr bool isForcedPerfMode(Mode mode) noexcept {
    return mode == Mode::MPerf || mode == Mode::LPerf;
}

inline constexpr bool isInt8Action(TierAction action) noexcept {
    return action == TierAction::MInt8 || action == TierAction::LInt8;
}

inline constexpr bool isPerfAction(TierAction action) noexcept {
    return action == TierAction::MPerf || action == TierAction::LPerf;
}

inline constexpr bool isFp16Action(TierAction action) noexcept {
    return action == TierAction::MFp16 || action == TierAction::LFp16;
}

inline constexpr bool isAcceleratedAction(TierAction action) noexcept {
    return isInt8Action(action) || isPerfAction(action);
}

// Smart auto schedule: upper quality tiers stay Native; Performance picks M,
// UltraPerformance picks L.
inline constexpr TierAction defaultAction(Mode mode, Tier tier) noexcept {
    switch (mode) {
        case Mode::Off: return TierAction::Off;
        case Mode::AutoInt8:
            if (tier == Tier::Performance) return TierAction::MInt8;
            if (tier == Tier::UltraPerformance) return TierAction::LInt8;
            return TierAction::Native;
        case Mode::AutoPerf:
            if (tier == Tier::Performance) return TierAction::MPerf;
            if (tier == Tier::UltraPerformance) return TierAction::LPerf;
            return TierAction::Native;
        case Mode::MInt8: return TierAction::MInt8;
        case Mode::LInt8: return TierAction::LInt8;
        case Mode::MPerf: return TierAction::MPerf;
        case Mode::LPerf: return TierAction::LPerf;
        case Mode::MFp16: return TierAction::MFp16;
        case Mode::LFp16: return TierAction::LFp16;
    }
    return TierAction::Off;
}

inline constexpr TierAction effectiveAction(const Options& options, Tier tier) noexcept {
    if (options.mode == Mode::Off) return TierAction::Off;
    const TierAction configured = options.tiers[tierIndex(tier)];
    if (configured == TierAction::Auto) return defaultAction(options.mode, tier);
    return configured;
}

// Returns a structured reason when the session policy cannot be satisfied.
// Precision (M/L-INT8) and Performance (M/L-PERF) sets cannot be mixed.
inline std::optional<std::string_view> validate(const Options& options) {
    if (options.mode == Mode::Off) return std::nullopt;
    if (options.observe_frames > limits::kMaxObserveFramesSr) return "observe_frames_range";

    bool int8 = false;
    bool perf = false;
    for (std::size_t i = 0; i < static_cast<std::size_t>(Tier::Count); ++i) {
        const TierAction action = effectiveAction(options, static_cast<Tier>(i));
        if (isInt8Action(action)) int8 = true;
        if (isPerfAction(action)) perf = true;
    }
    if (int8 && perf) return "mixed_int8_and_perf_tiers";
    return std::nullopt;
}

inline bool usesAcceleratedKernels(const Options& options) noexcept {
    for (std::size_t i = 0; i < static_cast<std::size_t>(Tier::Count); ++i) {
        if (isAcceleratedAction(effectiveAction(options, static_cast<Tier>(i)))) return true;
    }
    return false;
}

inline constexpr bool cubinFirst(KernelImage image) noexcept {
    return image == KernelImage::Auto || image == KernelImage::Cubin;
}

inline constexpr bool wantsPerfSet(const Options& options) noexcept {
    for (std::size_t i = 0; i < static_cast<std::size_t>(Tier::Count); ++i) {
        if (isPerfAction(effectiveAction(options, static_cast<Tier>(i)))) return true;
    }
    return false;
}

inline constexpr bool forcedPtx(const Options& options) noexcept {
    return options.kernel_set_sm != KernelSetSM::Auto || options.kernel_image == KernelImage::Ptx;
}

inline constexpr uint32_t selectionSm(const Options& options, uint32_t physical_sm) noexcept {
    switch (options.kernel_set_sm) {
        case KernelSetSM::Auto: return physical_sm;
        case KernelSetSM::Sm75: return 75;
        case KernelSetSM::Sm86: return 86;
        case KernelSetSM::Sm120: return 120;
    }
    return physical_sm;
}

} // namespace dlssg::sr
