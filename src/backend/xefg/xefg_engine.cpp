#include "backend/xefg/xefg_engine.h"

namespace dlssg::xefg {

const char* flowResolutionName(FlowResolution flow) noexcept {
    switch (flow) {
        case FlowResolution::Coarse: return "Coarse";
        case FlowResolution::Middle: return "Middle";
        case FlowResolution::Fine: return "Fine";
        case FlowResolution::CoarseAt4K: return "CoarseAt4K";
    }
    return "Middle";
}

const char* useHudlessName(UseHudless value) noexcept {
    switch (value) {
        case UseHudless::Auto: return "Auto";
        case UseHudless::Off: return "0";
        case UseHudless::Strict: return "1";
    }
    return "Auto";
}

const char* modeName(Mode mode) noexcept {
    return mode == Mode::Performance ? "Performance" : "Quality";
}

bool xefgEngineBuilt() noexcept {
#ifdef DLSSG_XEFG_ABSENT
    return false;
#else
    return true;
#endif
}

InstallResult installXefg(const Config& config) {
    InstallResult out;
    out.use_hudless = config.use_hudless;
    out.mode = config.mode;
    out.no_fallback_to_dlss = true;

    if (!config.engine_built || !xefgEngineBuilt()) {
        out.reason = "XeSS engine not built";
        return out;
    }
    if (!config.pack_loaded) {
        out.reason = "xefg_unavailable";
        return out;
    }
    if (!config.perf_manifest_ok) {
        out.reason = "perf_pack_missing";
        return out;
    }
    out.model = modelFor(config.max_generated_frames, true);
    if (!out.model.valid) {
        out.reason = out.model.reason;
        return out;
    }
    if (out.model.model == Model::Model18 && !config.manifest18_ok) {
        out.reason = "model18_missing";
        return out;
    }
    if (out.model.model == Model::Model15 && !config.manifest15_ok) {
        out.reason = "model15_missing";
        return out;
    }
    out.resolved_flow = resolveFlowForOutput(config.flow_resolution, config.output_width,
                                             config.output_height);
    out.ok = true;
    out.reason = {};
    return out;
}

CreateVeto vetoCreate(const Config& config, uint32_t backbuffer_format,
                      bool has_hudless, bool has_ui, bool mvec_jittered) {
    (void)has_ui;
    (void)mvec_jittered; // ported jittered-MV support (DLSSG.MvecJittered=1)
    if (!config.engine_built || !config.pack_loaded) {
        return {true, "xefg_unavailable"};
    }
    if (!isAcceptedBackbufferFormat(backbuffer_format)) {
        return {true, "xefg_unsupported_format"};
    }
    if (config.use_hudless == UseHudless::Strict && !has_hudless) {
        return {true, "xefg_hudless_missing"};
    }
    return {false, {}};
}

} // namespace dlssg::xefg
