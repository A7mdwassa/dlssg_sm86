#include "backend/diag/capture.h"

namespace dlssg::capture {

SrOptionsValidation validateSrOptions(const SrOptions& options) {
    SrOptionsValidation out;
    if (options.frames > 4096u) return {false, "capture_sr_frames_range", false, false, 0, true};
    if (options.stride < 1u || options.stride > 100000u) {
        return {false, "capture_sr_stride_range", false, false, 0, true};
    }
    if (options.bursts > 4096u) return {false, "capture_sr_bursts_range", false, false, 0, true};
    if (options.max_gb > 4096u) return {false, "capture_sr_max_gb_range", false, false, 0, true};
    if (options.start_key > 0xfeu) {
        return {false, "capture_sr_start_key_invalid", false, false, 0, true};
    }
    if (options.frames == 0) {
        out.valid = true;
        out.effective_max_gb = 0;
        return out;
    }

    if (options.start_on_create && (options.stride != 1u || options.bursts != 1u)) {
        out.start_on_create_forced_off = true;
    }
    out.one_burst_per_key = true;

    if (options.bursts == 0 && options.max_gb == 0) {
        out.effective_max_gb = kDefaultSrMaxGb;
        out.max_gb_defaulted = true;
    } else {
        out.effective_max_gb = options.max_gb;
    }
    return out;
}

} // namespace dlssg::capture
