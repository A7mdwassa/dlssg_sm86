#pragma once

#include <cstdint>
#include <string_view>

#include "common/device_sm.h"

namespace dlssg::kernels {

enum class Family : uint32_t {
    Sm75 = 75,
    Sm86 = 86,
};

enum class RequestedImage : uint8_t {
    Auto = 0,
    Ptx,
    Cubin,
    Original,
};

enum class SelectedImage : uint8_t {
    Original = 0,
    CubinSm75,
    PtxSm75,
    CubinSm86,
    PtxSm86,
};

struct FamilyChoice {
    Family family;
    uint32_t target_sm;      // 75 or 86
    bool cubin_available;    // choose() maps only physical 75 / 86 to cubin
    const char* name;        // "sm75" / "sm86"
};

// Single family decision function: 75 -> sm_75, 86 -> sm_86, everything else
// PTX of the sm_86 family.
inline constexpr FamilyChoice choose(uint32_t physical_sm) noexcept {
    if (physical_sm == sm::kSm75) return {Family::Sm75, 75, true, "sm75"};
    if (physical_sm == sm::kSm86) return {Family::Sm86, 86, true, "sm86"};
    return {Family::Sm86, 86, false, "sm86"};
}

inline constexpr uint32_t targetSmFor(uint32_t physical_sm, bool pin_target,
                                      bool target_sm75) noexcept {
    if (target_sm75) return 75;
    if (pin_target) return 86;
    return choose(physical_sm).target_sm;
}

inline constexpr bool cubinCacheUsable(uint32_t physical_sm) noexcept {
    // PTX -> cubin cache is enabled on RTX 40 (sm_89) and disabled on Blackwell
    // (physical SM 10.0 and above) because cuLink and NvAPI sample D3D12
    // textures differently there.
    return physical_sm < sm::kSm100;
}

inline constexpr std::string_view imageName(SelectedImage image) noexcept {
    switch (image) {
        case SelectedImage::Original: return "original";
        case SelectedImage::CubinSm75: return "cubin_sm75";
        case SelectedImage::PtxSm75: return "ptx_sm75";
        case SelectedImage::CubinSm86: return "cubin_sm86";
        case SelectedImage::PtxSm86: return "ptx_sm86";
    }
    return "original";
}

inline constexpr bool isCubin(SelectedImage image) noexcept {
    return image == SelectedImage::CubinSm75 || image == SelectedImage::CubinSm86;
}

inline constexpr bool isPtx(SelectedImage image) noexcept {
    return image == SelectedImage::PtxSm75 || image == SelectedImage::PtxSm86;
}

struct ImageSelection {
    bool ok = true;
    SelectedImage image = SelectedImage::Original;
    std::string_view reason; // non-empty only on refusal
};

// Rules from docs/ARCHITECTURE.md and docs/INSTALL.en.md:
// - inactive route / Original => no replacement; image "original".
// - Original is incompatible with an explicit PTX/Cubin request (checked before
//   this function by parseKernelImageRequest).
// - Ptx always selects PTX of the target family.
// - Cubin requires a physical SM exactly matching the target family and a pack
//   that carries cubins; no silent PTX fallback.
// - Auto prefers the cubin of the target family when physical SM matches it and
//   the pack has cubins, otherwise PTX of the target family.
inline constexpr ImageSelection select(RequestedImage requested,
                                       uint32_t physical_sm,
                                       uint32_t target_sm,
                                       bool route_active,
                                       bool pack_has_cubin) noexcept {
    const bool target75 = target_sm == 75;
    const SelectedImage cubin = target75 ? SelectedImage::CubinSm75 : SelectedImage::CubinSm86;
    const SelectedImage ptx = target75 ? SelectedImage::PtxSm75 : SelectedImage::PtxSm86;

    if (!route_active) {
        if (requested == RequestedImage::Original || requested == RequestedImage::Auto) {
            return {true, SelectedImage::Original, {}};
        }
        // An explicit image request with an inactive route still resolves to
        // original kernels; the caller records kernel_image_requested.
        return {true, SelectedImage::Original, {}};
    }
    if (requested == RequestedImage::Original) {
        return {true, SelectedImage::Original, {}};
    }
    if (requested == RequestedImage::Ptx) {
        return {true, ptx, {}};
    }

    const bool exact_match = (physical_sm == 75 && target75) ||
                             (physical_sm == 86 && !target75);
    if (requested == RequestedImage::Cubin) {
        if (physical_sm != 75 && physical_sm != 86) {
            return {false, SelectedImage::Original, "no_sm89_sm120_cubin"};
        }
        if (!exact_match) return {false, SelectedImage::Original, "target_mismatch"};
        if (!pack_has_cubin) return {false, SelectedImage::Original, "pack_has_no_cubin"};
        return {true, cubin, {}};
    }

    // Auto
    if (exact_match && pack_has_cubin) return {true, cubin, {}};
    return {true, ptx, {}};
}

struct ImageRequest {
    bool valid = true;
    RequestedImage image = RequestedImage::Auto;
    bool explicit_request = false;
    std::string_view reason;
};

inline ImageRequest parseImageRequest(std::string_view raw, bool allow_original = true) {
    if (raw == "Auto" || raw == "auto") return {true, RequestedImage::Auto, false, {}};
    if (raw == "PTX" || raw == "Ptx" || raw == "ptx") {
        return {true, RequestedImage::Ptx, true, {}};
    }
    if (raw == "Cubin" || raw == "cubin") {
        return {true, RequestedImage::Cubin, true, {}};
    }
    if (allow_original && (raw == "Original" || raw == "original")) {
        return {true, RequestedImage::Original, true, {}};
    }
    return {false, RequestedImage::Auto, false, "invalid_kernel_image"};
}

} // namespace dlssg::kernels
