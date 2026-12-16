#include "backend/xefg/xefg_descriptors.h"

#include <algorithm>
#include <string>

namespace dlssg::xefg {

namespace {
constexpr XefgAsset kWeightAssets[] = {
#define DLSSG_XEFG_ASSET(name, bytes, sha, model) XefgAsset{name, bytes, sha, model},
#include "backend/xefg/xe_assets.inc"
#undef DLSSG_XEFG_ASSET
};

constexpr XefgAsset kCudaAssets[] = {
#define DLSSG_XEFG_CUDA(name, bytes, sha, model) XefgAsset{name, bytes, sha, model},
#include "backend/xefg/xe_cuda.inc"
#undef DLSSG_XEFG_CUDA
};

constexpr XefgDispatch kGraphDispatches[] = {
#define DLSSG_XEFG_DISPATCH(index, name, models, has_bw, bytes) \
    XefgDispatch{index, name, models, has_bw, bytes},
#include "backend/xefg/xe_graph.inc"
#undef DLSSG_XEFG_DISPATCH
};

char lowerChar(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lowerChar(a[i]) != lowerChar(b[i])) return false;
    }
    return true;
}

bool endsWithIgnoreCase(std::string_view text, std::string_view suffix) noexcept {
    if (text.size() < suffix.size()) return false;
    return equalsIgnoreCase(text.substr(text.size() - suffix.size()), suffix);
}
} // namespace

std::span<const XefgAsset> weightAssets() noexcept {
    return {kWeightAssets, sizeof(kWeightAssets) / sizeof(kWeightAssets[0])};
}

std::span<const XefgAsset> cudaAssets() noexcept {
    return {kCudaAssets, sizeof(kCudaAssets) / sizeof(kCudaAssets[0])};
}

std::span<const XefgDispatch> graphDispatches() noexcept {
    return {kGraphDispatches, sizeof(kGraphDispatches) / sizeof(kGraphDispatches[0])};
}

std::span<const ::dlssg::generated::pack_metadata::XefgManifestDescriptor> manifests() noexcept {
    return {::dlssg::generated::pack_metadata::kXefgManifests,
            ::dlssg::generated::pack_metadata::kXefgManifestCount};
}

const XefgAsset* findAsset(std::string_view name, uint32_t model) noexcept {
    for (const auto& a : weightAssets()) {
        if (equalsIgnoreCase(a.name, name) && (model == 0 || a.model == model)) return &a;
    }
    for (const auto& a : cudaAssets()) {
        if (equalsIgnoreCase(a.name, name) && (model == 0 || a.model == model)) return &a;
    }
    return nullptr;
}

const XefgAsset* findCudaImage(std::string_view base_name, ImageVariant variant,
                               uint32_t model) noexcept {
    std::string target(base_name);
    const auto suffix = variantSuffix(variant);
    if (!suffix.empty()) target += suffix;
    for (const auto& a : cudaAssets()) {
        if (a.model == model && equalsIgnoreCase(a.name, target)) return &a;
    }
    return nullptr;
}

uint32_t bwImageCount(uint32_t model) noexcept {
    uint32_t count = 0;
    for (const auto& a : cudaAssets()) {
        if (a.model == model && endsWithIgnoreCase(a.name, "_bw")) ++count;
    }
    return count;
}

std::span<const generated::XefgShaderAsset> shadersForModel(uint32_t model) noexcept {
    if (model == 18) {
        return {generated::kModel18Shaders, generated::kModel18ShadersCount};
    }
    return {generated::kModel15Shaders, generated::kModel15ShadersCount};
}

} // namespace dlssg::xefg
