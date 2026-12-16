#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "common/rr_options.h"
#include "backend/snippet/set_choice.h"
#include "backend/snippet/route.h"

namespace dlssg::snippet::rr_310_9 {

struct RrRouteRequest {
    dlssg::rr::Options options;
    bool gate_allowed = false;
    std::string_view gate_reason;
    bool driver_floor_ok = true;
    bool pack_found = false;
    bool pack_valid = false;
    uint32_t device_sm = 0;
    std::span<const KernelSetCandidate> candidates;
};

struct RrRouteDecision {
    bool snippet_substituted = false;
    bool kernels_replaced = false;
    bool preset_pinned = false;
    bool observe_only = false;
    bool disabled = false;
    bool full_int8_refused = false;
    bool cubin_fallback_allowed = true;
    bool driver_below_preset_f_minimum = false;
    std::string_view disabled_reason;
    std::string_view chosen_set;
    SetChoice set_choice;
};

// RR gate fails toward the game's own snippet: missing/unusable set, old
// driver, or non-usable pack all forward nvngx_dlssd.dll unchanged. With a
// usable set, Mixed selects rr2 (14 of 16 launches replaced, native_launches
// required) and Performance selects rr2_perf. Observe keeps the snippet and
// preset but replaces nothing.
inline RrRouteDecision decideRrRoute(const RrRouteRequest& request) {
    RrRouteDecision out;
    const dlssg::rr::Options& opts = request.options;
    if (opts.mode == dlssg::rr::Mode::Off) {
        out.disabled = true;
        out.disabled_reason = "mode_off";
        out.cubin_fallback_allowed = false;
        return out;
    }
    if (!request.driver_floor_ok) {
        out.disabled = true;
        out.driver_below_preset_f_minimum = true;
        out.disabled_reason = "driver_below_preset_f_minimum";
        out.cubin_fallback_allowed = false;
        return out;
    }
    if (!request.gate_allowed) {
        out.disabled = true;
        out.disabled_reason = request.gate_reason.empty() ? "disabled" : request.gate_reason;
        out.cubin_fallback_allowed = false;
        return out;
    }

    if (!request.pack_found || !request.pack_valid) {
        out.disabled = true;
        out.disabled_reason = "no_mixed_set_for_this_device";
        out.cubin_fallback_allowed = false;
        return out;
    }

    SetChoiceRequest set_req;
    set_req.selection_sm = request.device_sm;
    set_req.device_sm = request.device_sm;
    set_req.network = "rr2";
    set_req.want_perf = opts.mode == dlssg::rr::Mode::Performance;
    set_req.foreign_arch_override = false;
    // Both RR modes reserve their matching strict set: Mixed uses rr2 with
    // native_launches; Performance uses rr2_perf. A full INT8 set is refused.
    set_req.require_native_launches = true;

    out.set_choice = chooseSet(request.candidates, set_req);
    if (!out.set_choice.ok) {
        out.disabled = true;
        out.full_int8_refused =
            out.set_choice.error == SetChoiceError::FullInt8NeedsNativeLaunches;
        out.disabled_reason = out.set_choice.reason;
        out.cubin_fallback_allowed = false;
        return out;
    }

    out.snippet_substituted = true;
    out.preset_pinned = true; // preset F pinned on every tier
    out.chosen_set = out.set_choice.chosen ? std::string_view(out.set_choice.chosen->id)
                                           : std::string_view{};
    if (opts.observe > 0) {
        out.observe_only = true;
        out.kernels_replaced = false;
    } else {
        out.kernels_replaced = true;
    }
    // Unlike FG/SR, a refused RR cubin falls back to the PTX container.
    out.cubin_fallback_allowed = true;
    return out;
}

} // namespace dlssg::snippet::rr_310_9
