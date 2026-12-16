#pragma once

#include <cstdint>
#include <string_view>

namespace dlssg::xefg {

inline constexpr uint32_t kMaxGeneratedFrames = 3; // 4X ceiling

enum class Model : uint8_t {
    Model18 = 18,
    Model15 = 15,
};

struct ModelDecision {
    bool valid = true;
    Model model = Model::Model15;
    uint32_t max_generated_frames = 3;
    std::string_view reason;
};

// One model per process: MaxGeneratedFrames==1 runs Intel model 18 (2X only);
// 2, 3 and 0 (the game's count, which may be above one) run the MFG-Unlocker
// model 15 port. Above 3 is refused, never clamped.
inline constexpr ModelDecision modelFor(uint32_t configured_max,
                                        bool engine_built = true) noexcept {
    if (!engine_built) return {false, Model::Model15, 0, "XeSS engine not built"};
    if (configured_max > kMaxGeneratedFrames) {
        return {false, Model::Model15, configured_max, "max_generated_frames_unsupported"};
    }
    if (configured_max == 1) {
        return {true, Model::Model18, 1, "single_generated_frame"};
    }
    if (configured_max == 0) {
        return {true, Model::Model15, kMaxGeneratedFrames, "runtime_count"};
    }
    return {true, Model::Model15, configured_max, "multi_frame"};
}

inline constexpr bool usesModel15ForTwoX(uint32_t configured_max) noexcept {
    return configured_max != 1;
}

inline constexpr const char* modelName(Model model) noexcept {
    return model == Model::Model18 ? "model18" : "model15";
}

} // namespace dlssg::xefg
