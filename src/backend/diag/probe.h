#pragma once

#include <array>
#include <string_view>

namespace dlssg::diag {

inline constexpr std::string_view kCoreDlssgParams[] = {
    "DLSSG.Backbuffer", "DLSSG.Depth", "DLSSG.MVecs", "DLSSG.HUDLess", "DLSSG.UI",
    "DLSSG.UIAlpha", "DLSSG.OutputInterpolated", "DLSSG.OutputReal",
    "DLSSG.OutputDisableInterpolation", "DLSSG.InputBackbuffer", "DLSSG.Reset",
    "DLSSG.MultiFrameIndex", "DLSSG.MultiFrameCount", "DLSSG.MultiFrameCountMax",
    "DLSSG.MvecJittered", "DLSSG.MvecScale", "DLSSG.Jitter", "DLSSG.CameraPosY",
    "DLSSG.CmdQueue", "DLSSG.CommandQueue", "DLSSG.BackbufferFormat",
    "DLSSG.NoWarp", "DLSSG.BidirectionalDistortionField",
    "DLSSG.BackbufferSubrect", "DLSSG.DepthSubrect", "DLSSG.MVecsSubrect",
    "DLSSG.OutputInterpolatedSubrect", "DLSSG.OutputRealSubrect",
    "DLSSG.HUDLessSubrect", "DLSSG.UISubrect",
    "DLSS.Render.Subrect.Dimensions", "DLSS.Output.Subrect.Dimensions",
    "DLSS.Color", "DLSS.Depth", "DLSS.MotionVectors", "DLSS.Exposure",
    "DLSS.FeatureFlags", "DLSS.Preset", "DLSS.GPUArchitecture",
};

struct ProbeCatalogStats {
    std::size_t count = 0;
    bool has_duplicates = false;
    std::size_t subrect_count = 0;
};

inline constexpr ProbeCatalogStats probeCatalogStats() noexcept {
    ProbeCatalogStats s;
    s.count = sizeof(kCoreDlssgParams) / sizeof(kCoreDlssgParams[0]);
    for (std::size_t i = 0; i < s.count; ++i) {
        const auto name = kCoreDlssgParams[i];
        if (name.find("Subrect") != std::string_view::npos) ++s.subrect_count;
        for (std::size_t j = i + 1; j < s.count; ++j) {
            if (kCoreDlssgParams[j] == name) s.has_duplicates = true;
        }
    }
    return s;
}

inline constexpr bool isKnownParam(std::string_view name) noexcept {
    for (const auto n : kCoreDlssgParams) {
        if (n == name) return true;
    }
    return false;
}

} // namespace dlssg::diag
