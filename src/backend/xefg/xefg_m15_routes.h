#pragma once

#include <cstdint>
#include <string_view>

#include "backend/xefg/xefg_limits.h"

namespace dlssg::xefg {

enum class ExecRoute : uint8_t {
    Cuda = 0,
    Dxil,
};

// Per-dispatch route table measured for the CUDA runner:
// - model18: D2/D10/D22/D23 always DXIL; D24 scatter, D25 and (on Blackwell)
//   small dispatches route DXIL only on SM >= 10.0; D38 is DXIL only on a
//   COMPUTE command list (on DIRECT it is fused with D37).
// - model15: D03, D13-D17, D27 and D31 run their DXIL shaders; D02/D30 (and
//   D29 MV scatter) run DXIL on Blackwell, CUDA on RTX 20/30/40; the model-18
//   shared trunk/decoder/composite dispatches use model18 CUDA kernels.
// - model15's MV scatter D29 runs the project's own CUDA scatter kernel on
//   non-Blackwell hardware.
inline constexpr ExecRoute routeForDispatch(Model model, std::string_view dispatch,
                                            uint32_t physical_sm,
                                            bool compute_list = false) noexcept {
    const bool blackwell = physical_sm >= dlssg::sm::kSm100;
    if (model == Model::Model18) {
        if (dispatch == "D2" || dispatch == "D10" || dispatch == "D22" ||
            dispatch == "D23") {
            return ExecRoute::Dxil;
        }
        if (dispatch == "D24" || dispatch == "D25") {
            return blackwell ? ExecRoute::Dxil : ExecRoute::Cuda;
        }
        if (dispatch == "D38") return compute_list ? ExecRoute::Dxil : ExecRoute::Cuda;
        return ExecRoute::Cuda;
    }

    // Model 15
    if (dispatch == "D03" || dispatch == "D13" || dispatch == "D14" ||
        dispatch == "D15" || dispatch == "D16" || dispatch == "D17" ||
        dispatch == "D27" || dispatch == "D31") {
        return ExecRoute::Dxil;
    }
    if (dispatch == "D02" || dispatch == "D29" || dispatch == "D30") {
        return blackwell ? ExecRoute::Dxil : ExecRoute::Cuda;
    }
    return ExecRoute::Cuda;
}

inline constexpr std::string_view routeName(ExecRoute route) noexcept {
    return route == ExecRoute::Dxil ? "dxil" : "cuda";
}

inline constexpr bool isModel15OwnCudaDispatch(std::string_view dispatch) noexcept {
    return dispatch == "D02" || dispatch == "D28" || dispatch == "D30" ||
           dispatch == "D29" || dispatch == "D01";
}

} // namespace dlssg::xefg
