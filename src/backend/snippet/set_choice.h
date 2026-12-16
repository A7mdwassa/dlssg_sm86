#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dlssg::snippet {

struct KernelSetCandidate {
    std::string id;
    uint32_t arch_sm = 0;
    std::string network;      // "rr2" / "sr310.9.16"
    bool perf_set = false;    // *_perf Stage-2 set
    bool full_pack = false;   // replaces every network launch (no native_launches)
    bool has_native_launches = false;
    bool placeholder = false;
    bool valid = true;
    std::string why;          // rejection reason from pack reader, when !valid
};

struct SetChoiceRequest {
    uint32_t selection_sm = 0; // device SM or KernelSetSM override
    uint32_t device_sm = 0;
    std::string_view network = "rr2";
    bool want_perf = false;
    bool foreign_arch_override = false;
    bool require_native_launches = true;
};

enum class SetChoiceError : uint8_t {
    None = 0,
    NoSetForDevice,
    DeviceSmNotInSet,
    SetForAnotherNetwork,
    PlaceholderSet,
    NotAPerformanceSet,
    NotAMixedSet,
    FullInt8NeedsNativeLaunches,
};

struct SetChoice {
    bool ok = false;
    const KernelSetCandidate* chosen = nullptr;
    SetChoiceError error = SetChoiceError::NoSetForDevice;
    std::string_view reason;
    bool width_gate_waived = false;
};

inline constexpr std::string_view setChoiceReason(SetChoiceError e) noexcept {
    switch (e) {
        case SetChoiceError::None: return "";
        case SetChoiceError::NoSetForDevice: return "no_set_for_this_device";
        case SetChoiceError::DeviceSmNotInSet: return "device_sm_not_in_set";
        case SetChoiceError::SetForAnotherNetwork: return "set_for_another_network";
        case SetChoiceError::PlaceholderSet: return "set_is_a_placeholder";
        case SetChoiceError::NotAPerformanceSet: return "not_a_performance-tier_set";
        case SetChoiceError::NotAMixedSet: return "not_a_mixed_set";
        case SetChoiceError::FullInt8NeedsNativeLaunches:
            return "full_int8_needs_native_launches";
    }
    return "no_set_for_this_device";
}

// Pick the set for the requested device architecture, network and tier family.
// Foreign-architecture override selects the override SM's set and waives the
// host weight-width gate. A set for another network, placeholder, missing
// native launches, or wrong *_perf family is refused rather than substituted.
inline SetChoice chooseSet(std::span<const KernelSetCandidate> candidates,
                           const SetChoiceRequest& request) {
    SetChoice out;
    bool saw_sm = false;
    bool saw_network = false;
    SetChoiceError fallback_error = SetChoiceError::NoSetForDevice;

    for (const auto& c : candidates) {
        if (c.arch_sm != request.selection_sm) continue;
        saw_sm = true;
        if (c.network != request.network) {
            if (fallback_error == SetChoiceError::NoSetForDevice) {
                fallback_error = SetChoiceError::SetForAnotherNetwork;
            }
            continue;
        }
        saw_network = true;
        if (c.placeholder) {
            if (fallback_error == SetChoiceError::NoSetForDevice) {
                fallback_error = SetChoiceError::PlaceholderSet;
            }
            continue;
        }
        if (!c.valid) continue;
        if (request.want_perf && !c.perf_set) {
            fallback_error = SetChoiceError::NotAPerformanceSet;
            continue;
        }
        if (!request.want_perf && c.perf_set) {
            fallback_error = SetChoiceError::NotAMixedSet;
            continue;
        }
        if (request.require_native_launches && c.full_pack && !c.has_native_launches) {
            fallback_error = SetChoiceError::FullInt8NeedsNativeLaunches;
            continue;
        }
        out.ok = true;
        out.chosen = &c;
        out.error = SetChoiceError::None;
        out.reason = {};
        out.width_gate_waived = request.foreign_arch_override;
        return out;
    }

    out.ok = false;
    if (!saw_sm) {
        out.error = SetChoiceError::DeviceSmNotInSet;
    } else if (!saw_network && fallback_error == SetChoiceError::NoSetForDevice) {
        out.error = SetChoiceError::SetForAnotherNetwork;
    } else {
        out.error = fallback_error;
    }
    out.reason = setChoiceReason(out.error);
    return out;
}

} // namespace dlssg::snippet
