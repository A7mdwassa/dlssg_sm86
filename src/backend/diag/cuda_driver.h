#pragma once

#include <cstdint>

#include "common/device_sm.h"

namespace dlssg::diag {

// CUDA driver version is 1000 * major + 10 * minor (e.g. 13000 = CUDA 13.0).
inline constexpr uint32_t kCudaFloor = dlssg::sm::kMinCudaVersion; // 13000

struct DriverInfo {
    uint32_t cuda_version = 0;
    uint32_t nvapi_driver = 0; // 58000 = R580
    bool driver_known = false;
};

inline constexpr bool driverMeetsFloor(uint32_t cuda_version) noexcept {
    return cuda_version >= kCudaFloor;
}

inline constexpr bool driverInfoMeetsFloor(const DriverInfo& info) noexcept {
    return driverMeetsFloor(info.cuda_version);
}

inline constexpr const char* kDriverFloorName = "R580 (CUDA 13.0)";

} // namespace dlssg::diag
