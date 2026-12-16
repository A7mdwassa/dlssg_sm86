#pragma once

#include <cstdint>

#include "backend/ngx/ngx_abi.h"

namespace dlssg::ngx {

struct NgxHookPointers {
    CreateFeatureFn real_create_feature = nullptr;
    EvaluateFeatureFn real_evaluate_feature = nullptr;
    GetFeatureRequirementsFn real_get_feature_requirements = nullptr;
};

// Portable dispatcher for the single NGX-core trampolines. The Windows fg_gate
// adapter fills these with Detours trampolines; no hook is installed twice.
class NgxDispatch {
public:
    void bind(NgxHookPointers pointers) noexcept { pointers_ = pointers; }
    const NgxHookPointers& pointers() const noexcept { return pointers_; }

    NgxResult create(FeatureDescriptor& desc) const {
        return pointers_.real_create_feature ? pointers_.real_create_feature(&desc)
                                             : kNgxFailInvalidParameter;
    }
    NgxResult evaluate(EvaluateCall& call) const {
        return pointers_.real_evaluate_feature ? pointers_.real_evaluate_feature(&call)
                                               : kNgxFailInvalidParameter;
    }
    NgxResult requirements(FeatureId id, void* out) const {
        return pointers_.real_get_feature_requirements
                   ? pointers_.real_get_feature_requirements(id, out)
                   : kNgxFailInvalidParameter;
    }

private:
    NgxHookPointers pointers_{};
};

} // namespace dlssg::ngx
