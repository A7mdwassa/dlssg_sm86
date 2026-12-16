#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "backend/generated/pack_metadata.h"
#include "backend/xefg/xefg_dxil_shaders.h"
#include "backend/xefg/xefg_images.h"

namespace dlssg::xefg {

struct XefgAsset {
    const char* name;
    uint64_t bytes;
    const char* sha256;
    uint32_t model; // 18, 15, 0 = perf pack
};

struct XefgDispatch {
    uint32_t index;
    const char* base_name;
    uint8_t model_mask; // bit0 model18, bit1 model15, bit2 perf
    bool has_bw;
    uint64_t bytes;
};

std::span<const XefgAsset> weightAssets() noexcept;
std::span<const XefgAsset> cudaAssets() noexcept;
std::span<const XefgDispatch> graphDispatches() noexcept;
std::span<const ::dlssg::generated::pack_metadata::XefgManifestDescriptor> manifests() noexcept;

const XefgAsset* findAsset(std::string_view name, uint32_t model = 0) noexcept;
const XefgAsset* findCudaImage(std::string_view base_name, ImageVariant variant,
                               uint32_t model) noexcept;
uint32_t bwImageCount(uint32_t model) noexcept;
std::span<const generated::XefgShaderAsset> shadersForModel(uint32_t model) noexcept;

} // namespace dlssg::xefg
