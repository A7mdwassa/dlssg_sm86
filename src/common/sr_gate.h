#pragma once

#include <cstdint>
#include <string_view>

#include "common/device_class.h"
#include "common/device_sm.h"
#include "common/sr_options.h"
#include "common/rr_options.h"

namespace dlssg::gates {

struct GateResult {
    bool allowed = false;
    std::string_view reason; // empty when allowed; "disabled" for Mode=Off
};

struct SrGateInput {
    bool mode_enabled = false;
    bool cuda_available = false;
    bool driver_floor_ok = false;
    bool device_name_known = true;
    std::string_view device_name;
    uint32_t sm = 0;
    bool pack_found = false;
    bool pack_valid = false;
    bool pack_has_device_set = false;
};

// Loader's SR device gate (uses the pack's gate summary, never the full pack).
inline constexpr GateResult srGate(const SrGateInput& in) noexcept {
    if (!in.mode_enabled) return {false, "disabled"};
    if (!in.cuda_available) return {false, "no_device"};
    if (!in.driver_floor_ok) return {false, "driver_below_floor"};
    if (!in.device_name_known) return {false, "device_name_unknown"};
    if (!sm::isRtxName(in.device_name)) return {false, "device_not_rtx"};
    if (in.sm != sm::kSm75 && in.sm != sm::kSm86) return {false, "device_not_supported"};
    if (!in.pack_found) return {false, "no_kernel_set"};
    if (!in.pack_valid) return {false, "pack_rejected"};
    if (!in.pack_has_device_set) return {false, "no_set_for_this_device"};
    return {true, {}};
}

struct RrGateInput {
    bool mode_enabled = false;
    bool cuda_available = false;
    bool driver_floor_ok = false;
    bool device_name_known = true;
    std::string_view device_name;
    uint32_t sm = 0;
    bool pack_found = false;
    bool pack_valid = false;
    bool pack_has_mixed_set_for_device = false;
};

// RR gate requires an RTX card, a usable mixed set declaring the device, and
// CUDA 13.0 / R580 or newer.
inline constexpr GateResult rrGate(const RrGateInput& in) noexcept {
    if (!in.mode_enabled) return {false, "disabled"};
    if (!in.cuda_available) return {false, "no_device"};
    if (!in.driver_floor_ok) return {false, "driver_below_floor"};
    if (!in.device_name_known) return {false, "device_name_unknown"};
    if (!sm::isRtxName(in.device_name)) return {false, "device_not_rtx"};
    if (!in.pack_found) return {false, "no_kernel_set"};
    if (!in.pack_valid) return {false, "pack_rejected"};
    if (in.sm != sm::kSm75 && in.sm != sm::kSm86) return {false, "device_not_supported"};
    if (!in.pack_has_mixed_set_for_device) return {false, "no_mixed_set_for_this_device"};
    return {true, {}};
}

inline constexpr GateResult srDeviceGateAtCreate(bool int8_or_perf_action,
                                                 bool device_on_list) noexcept {
    if (!int8_or_perf_action) return {true, {}};
    if (!device_on_list) return {false, "device_not_on_list"};
    return {true, {}};
}

} // namespace dlssg::gates
