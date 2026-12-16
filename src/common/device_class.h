#pragma once

#include <cstdint>
#include <string_view>

#include "common/device_sm.h"

namespace dlssg::device {

enum class GpuClass : uint8_t {
    Unknown = 0,
    NonRtx,
    RtxTuring,   // RTX 20, sm_75
    RtxAmpere,   // RTX 30, sm_86
    RtxOther,    // RTX 40 / 50 / future
};

inline constexpr GpuClass classify(uint32_t sm, std::string_view name) noexcept {
    if (!sm::isRtxName(name)) return GpuClass::NonRtx;
    if (sm == sm::kSm75) return GpuClass::RtxTuring;
    if (sm == sm::kSm86) return GpuClass::RtxAmpere;
    return GpuClass::RtxOther;
}

inline constexpr bool onSrDeviceList(uint32_t sm, std::string_view name) noexcept {
    return sm::isRtxName(name) && (sm == sm::kSm75 || sm == sm::kSm86);
}

inline constexpr bool onNewerGpuRoute(uint32_t sm, std::string_view name) noexcept {
    return sm::isRtxName(name) && (sm == sm::kSm89 || sm >= sm::kSm120);
}

inline constexpr bool isBlackwellPhysical(uint32_t sm) noexcept {
    return sm >= sm::kSm100;
}

} // namespace dlssg::device
