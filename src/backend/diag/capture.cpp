#include "backend/diag/capture.h"

namespace dlssg::capture {

Validation validateFgOptions(const Options& options) {
    if (options.evaluates > 100000u) return {false, "capture_evaluates_range"};
    if (options.skip > 100000000u) return {false, "capture_skip_range"};
    if (options.start_on_reset > 2u) return {false, "capture_start_on_reset_range"};
    if (options.start_key > 0xfeu) return {false, "capture_start_key_invalid"};
    return {true, {}};
}

std::string_view startModeName(uint32_t start_on_reset) noexcept {
    switch (start_on_reset) {
        case 0: return "immediate";
        case 1: return "reset_or_new_feature";
        case 2: return "new_feature";
        default: return "invalid";
    }
}

StartResult decideStart(const Options& options, const StartInputs& inputs) {
    const Validation v = validateFgOptions(options);
    if (!v.valid) return {false, false, false, v.reason};
    if (options.evaluates == 0) return {false, false, false, "disabled"};
    if (inputs.elapsed_ms_since_arm >= kFgStartTimeoutMs) {
        return {false, false, true, "start_timeout"};
    }
    if (options.start_key != 0 && !inputs.key_down) {
        return {false, true, false, "waiting_for_key"};
    }
    if (options.start_on_reset == 0) return {true, false, false, "immediate"};
    if (options.start_on_reset == 2) {
        if (inputs.feature_created) return {true, false, false, "new_feature"};
        return {false, true, false, "waiting_for_reset"};
    }
    // 1: Reset frame or first Evaluate of a newly created feature, whichever
    // comes first.
    if (inputs.feature_created) return {true, false, false, "new_feature"};
    if (inputs.reset) return {true, false, false, "reset"};
    return {false, true, false, "waiting_for_reset"};
}

ManifestInfo fgManifestInfo(bool ray_reconstruction) {
    if (ray_reconstruction) return {kRrManifestSchema, kRrFeatureId, true};
    return {kFgManifestSchema, kFgFeatureId, false};
}

ManifestInfo srManifestInfo() {
    return {kSrManifestSchema, kSrFeatureId, false};
}

ManifestInfo rrManifestInfo() {
    return {kRrManifestSchema, kRrFeatureId, true};
}

PlaneKind classifyPlane(bool is_buffer, uint32_t sample_count, bool subsampled_video,
                        bool typeless, bool depth_stencil_multiplane,
                        uint32_t dimension) {
    if (is_buffer) return PlaneKind::Buffer;
    if (sample_count > 1) return PlaneKind::SkipMsaa;
    if (subsampled_video) return PlaneKind::SkipSubsampledVideo;
    if (dimension != 3) return PlaneKind::UnsupportedDimension; // D3D12_RESOURCE_DIMENSION_TEXTURE2D == 3
    if (typeless) return PlaneKind::TypelessIntermediate;
    if (depth_stencil_multiplane) return PlaneKind::DepthMultiPlane;
    return PlaneKind::Texture;
}

} // namespace dlssg::capture
