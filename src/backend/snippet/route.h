#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "common/sr_options.h"
#include "backend/snippet/set_choice.h"

namespace dlssg::snippet {

enum class Api : uint8_t {
    D3D12 = 0,
    Vulkan,
};

struct SrRouteRequest {
    dlssg::sr::Options options;
    Api api = Api::D3D12;
    bool gate_allowed = false;
    std::string_view gate_reason;
    bool pack_found = false;
    bool pack_valid = false;
    bool device_on_list_at_create = true;
    bool input_is_ldr_tonemapped = false;
    uint32_t device_sm = 0;
    std::span<const KernelSetCandidate> candidates;
};

struct RouteDecision {
    bool snippet_substituted = false; // nvngx_dlss.dll / dlssd.dll replaced
    bool kernels_replaced = false;
    bool route_inert = false;         // preset pinned but no kernel route active
    bool auxiliary_allowed = false;
    bool auxiliary_refused = false;
    bool ldr_by_design = false;
    bool refuse_int8_feature = false;
    std::string_view disabled_reason;
    std::string_view log_event;
    SetChoice set_choice;
};

// Per-feature decision: an INT8/PERF tier is refused at CreateFeature when the
// route is inert for this input family, the device is not on the list, or no
// usable set was loaded. Native/FP16 tiers on the same session are unaffected.
inline bool srFeatureRefusedAtCreate(const dlssg::sr::Options& options,
                                     dlssg::sr::Tier tier,
                                     bool set_usable,
                                     bool device_on_list) noexcept {
    const auto action = dlssg::sr::effectiveAction(options, tier);
    if (!dlssg::sr::isAcceleratedAction(action)) return false;
    return !set_usable || !device_on_list;
}

} // namespace dlssg::snippet
