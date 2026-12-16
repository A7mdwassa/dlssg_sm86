#pragma once

#include <cstdint>
#include <string_view>

#include "backend/xefg/xefg_limits.h"

namespace dlssg::xefg {

enum class FlowResolution : uint32_t {
    Coarse = 0,
    Middle = 1,
    Fine = 2,
    CoarseAt4K = 3,
};

enum class UseHudless : uint8_t {
    Auto = 0,   // full frame including UI (same as 0 since 2026-11-10)
    Off = 1,    // legacy alias, full frame including UI
    Strict = 2, // strict HUD-less + UI composite, exits if absent
};

enum class Mode : uint8_t {
    Quality = 0,
    Performance = 1,
};

inline constexpr uint32_t kDxgiFormatR10G10B10A2Typeless = 23;
inline constexpr uint32_t kDxgiFormatR10G10B10A2Unorm = 24;
inline constexpr uint32_t kDxgiFormatR8G8B8A8Typeless = 27;
inline constexpr uint32_t kDxgiFormatR8G8B8A8Unorm = 28;
inline constexpr uint32_t kDxgiFormatB8G8R8A8Unorm = 87;
inline constexpr uint32_t kDxgiFormatB8G8R8A8Typeless = 90;

struct Config {
    bool engine_built = true;
    bool pack_loaded = false;
    bool manifest18_ok = false;
    bool manifest15_ok = false;
    bool perf_manifest_ok = true;
    uint32_t max_generated_frames = 3;
    FlowResolution flow_resolution = FlowResolution::Middle;
    UseHudless use_hudless = UseHudless::Auto;
    Mode mode = Mode::Quality;
    uint32_t output_width = 1920;
    uint32_t output_height = 1080;
};

struct InstallResult {
    bool ok = false;
    ModelDecision model;
    FlowResolution resolved_flow = FlowResolution::Middle;
    UseHudless use_hudless = UseHudless::Auto;
    Mode mode = Mode::Quality;
    bool no_fallback_to_dlss = true;
    std::string_view reason;
};

struct CreateVeto {
    bool veto = false;
    std::string_view reason;
};

inline constexpr FlowResolution resolveFlowForOutput(FlowResolution requested,
                                                      uint32_t width,
                                                      uint32_t height) noexcept {
    if (requested != FlowResolution::CoarseAt4K) return requested;
    const uint64_t pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
    const uint64_t threshold = 3840ull * 2160ull;
    return pixels >= threshold ? FlowResolution::Coarse : FlowResolution::Middle;
}

inline constexpr bool usesFullFrameWithUi(UseHudless value) noexcept {
    return value != UseHudless::Strict;
}

inline constexpr bool isAcceptedBackbufferFormat(uint32_t dxgi_format) noexcept {
    switch (dxgi_format) {
        case kDxgiFormatR10G10B10A2Typeless:
        case kDxgiFormatR10G10B10A2Unorm:
        case kDxgiFormatR8G8B8A8Typeless:
        case kDxgiFormatR8G8B8A8Unorm:
        case kDxgiFormatB8G8R8A8Unorm:
        case kDxgiFormatB8G8R8A8Typeless:
            return true;
        default:
            return false;
    }
}

InstallResult installXefg(const Config& config);
CreateVeto vetoCreate(const Config& config, uint32_t backbuffer_format,
                      bool has_hudless, bool has_ui, bool mvec_jittered);
const char* flowResolutionName(FlowResolution flow) noexcept;
const char* useHudlessName(UseHudless value) noexcept;
const char* modeName(Mode mode) noexcept;
bool xefgEngineBuilt() noexcept;

} // namespace dlssg::xefg
