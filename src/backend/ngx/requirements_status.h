#pragma once

#include <cstdint>
#include <string_view>

#include "backend/ngx/ngx_abi.h"

namespace dlssg::ngx {

struct FeatureRequirements {
    uint32_t version = 1;
    uint32_t flags = 0;
    uint32_t required_gpu_architecture = 0;
    uint32_t required_os_version = 0;
    uint32_t required_driver_version = 0;
};

struct RewriteResult {
    bool changed = false;
    uint32_t before_flags = 0;
    uint32_t before_arch = 0;
    uint32_t after_flags = 0;
    uint32_t after_arch = 0;
};

// Physical core architecture is returned to the NGX core, never the spoofed
// hostArch() (Turing host tells the runtime 0x190 Ada, while the core compares
// against physical 0x160).
inline constexpr uint32_t coreArch(uint32_t physical_arch) noexcept {
    return physical_arch;
}

inline RewriteResult rewriteRequirements(FeatureRequirements& req,
                                         uint32_t physical_arch) noexcept {
    RewriteResult result;
    result.before_flags = req.flags;
    result.before_arch = req.required_gpu_architecture;
    req.flags = 0;
    req.required_gpu_architecture = coreArch(physical_arch);
    result.after_flags = req.flags;
    result.after_arch = req.required_gpu_architecture;
    result.changed = result.before_flags != result.after_flags ||
                     result.before_arch != result.after_arch;
    return result;
}

inline constexpr std::string_view resultName(uint32_t result) noexcept {
    switch (result) {
        case kNgxSuccess: return "success";
        case kNgxFailFeatureRefused: return "feature_refused";
        case kNgxFailInvalidParameter: return "invalid_parameter";
        case kNgxFailOutOfDate: return "out_of_date";
        case kNgxFailPresetFDriverGate: return "preset_f_driver_gate";
        default: return "error";
    }
}

} // namespace dlssg::ngx
