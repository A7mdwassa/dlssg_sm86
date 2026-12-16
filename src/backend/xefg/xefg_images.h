#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "common/device_sm.h"

namespace dlssg::xefg {

enum class ImageVariant : uint8_t {
    Cubin75 = 0,
    Cubin86,
    BlackwellPtx, // .bw compute_86 PTX image, SM >= 10.0 only
    SharedPtx,    // shared PTX (compute_75 on Turing shapes)
    Original,     // model-18/15 plain resource with no suffix
};

// Family decision uses the same single rule as frame generation/SR:
// sm_75 -> cubin .75, sm_86 -> cubin .86, everything else -> PTX. On Blackwell
// (SM >= 10.0) INT8 tensor-core kernels use .bw when the pack carries it;
// every other kernel keeps the shared PTX.
inline constexpr ImageVariant chooseVariant(uint32_t physical_sm,
                                            bool int8_tensor_core_kernel,
                                            bool has_bw_image) noexcept {
    if (physical_sm == dlssg::sm::kSm75) return ImageVariant::Cubin75;
    if (physical_sm == dlssg::sm::kSm86) return ImageVariant::Cubin86;
    if (physical_sm >= dlssg::sm::kSm100 && int8_tensor_core_kernel && has_bw_image) {
        return ImageVariant::BlackwellPtx;
    }
    return ImageVariant::SharedPtx;
}

inline constexpr std::string_view variantSuffix(ImageVariant variant) noexcept {
    switch (variant) {
        case ImageVariant::Cubin75: return "_75";
        case ImageVariant::Cubin86: return "_86";
        case ImageVariant::BlackwellPtx: return "_BW";
        case ImageVariant::SharedPtx: return "_PTX";
        case ImageVariant::Original: return "";
    }
    return "";
}

inline std::string resourceNameFor(std::string_view kernel,
                                   ImageVariant variant) {
    const std::string_view suffix = variantSuffix(variant);
    if (suffix.empty()) return std::string(kernel);
    return std::string(kernel) + std::string(suffix);
}

inline constexpr bool isPtxVariant(ImageVariant variant) noexcept {
    return variant == ImageVariant::BlackwellPtx || variant == ImageVariant::SharedPtx;
}

} // namespace dlssg::xefg
