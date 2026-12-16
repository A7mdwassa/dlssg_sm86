#include "backend/snippet/sr_310_7/sr_route.h"

namespace dlssg::snippet::sr_310_7 {

RouteDecision decideSrRoute(const SrRouteRequest& request) {
    RouteDecision out;
    const dlssg::sr::Options& opts = request.options;

    if (opts.mode == dlssg::sr::Mode::Off) {
        out.disabled_reason = "mode_off";
        return out;
    }
    if (!request.gate_allowed) {
        out.disabled_reason = request.gate_reason.empty() ? "disabled" : request.gate_reason;
        return out;
    }

    out.snippet_substituted = true;
    if (request.input_is_ldr_tonemapped) {
        // LDR (tone-mapped) input is refused by design before any kernel is
        // built; the Mode's preset is still pinned on NVIDIA's own kernels.
        out.ldr_by_design = true;
        out.route_inert = true;
        out.disabled_reason = "mvlo_ldr";
        out.log_event = "sr_family";
        return out;
    }

    if (!dlssg::sr::usesAcceleratedKernels(opts)) {
        // FP16 mode: snippet replaced and preset pinned, runtime kernels run.
        out.route_inert = true;
        return out;
    }

    const bool accelerated_tier_action = dlssg::sr::wantsPerfSet(opts) ||
                                         dlssg::sr::effectiveAction(
                                             opts, dlssg::sr::Tier::Performance) ==
                                             dlssg::sr::TierAction::MInt8 ||
                                         dlssg::sr::effectiveAction(
                                             opts, dlssg::sr::Tier::UltraPerformance) ==
                                             dlssg::sr::TierAction::LInt8;
    (void)accelerated_tier_action;

    const uint32_t selection_sm = dlssg::sr::selectionSm(opts, request.device_sm);
    SetChoiceRequest set_req;
    set_req.selection_sm = selection_sm;
    set_req.device_sm = request.device_sm;
    set_req.network = "sr310.9.16";
    set_req.want_perf = dlssg::sr::wantsPerfSet(opts);
    set_req.foreign_arch_override = selection_sm != request.device_sm;
    set_req.require_native_launches = !set_req.want_perf;

    out.auxiliary_allowed = opts.auxiliary && request.api == Api::D3D12;
    if (opts.auxiliary && request.api == Api::Vulkan) {
        out.auxiliary_refused = true;
        out.log_event = "auxiliary_refused";
    }

    if (!request.pack_found || !request.pack_valid) {
        // The snippet is still substituted and the route installed without a
        // set; features given INT8 are refused at CreateFeature. Runtime FP16
        // kernels never stand in for the INT8 tier.
        out.route_inert = true;
        out.refuse_int8_feature = true;
        out.disabled_reason = "sr_kernels_unavailable";
        if (out.log_event.empty()) out.log_event = "sr_kernel_set";
        return out;
    }

    if (selection_sm > request.device_sm && opts.kernel_set_sm != dlssg::sr::KernelSetSM::Auto) {
        // No forward JIT to a newer architecture is possible; override missing.
        out.route_inert = true;
        out.refuse_int8_feature = true;
        out.disabled_reason = "kernel_set_override_missing";
        out.log_event = "sr_kernel_set_override";
        return out;
    }

    out.set_choice = chooseSet(request.candidates, set_req);
    if (!out.set_choice.ok) {
        out.route_inert = true;
        out.refuse_int8_feature = true;
        out.disabled_reason = out.set_choice.reason;
        if (out.log_event.empty()) out.log_event = "sr_kernels_unavailable";
        return out;
    }

    out.kernels_replaced = true;
    if (!request.device_on_list_at_create) {
        // The physical rendering device is not in the pack list: every INT8
        // feature is refused at CreateFeature, FP16 tiers run as configured.
        out.refuse_int8_feature = true;
        out.disabled_reason = "device_not_on_list";
        out.log_event = "sr_kernels_unavailable";
    }
    return out;
}

} // namespace dlssg::snippet::sr_310_7
