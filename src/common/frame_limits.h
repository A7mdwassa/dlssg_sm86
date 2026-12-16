#pragma once

#include <cstdint>

namespace dlssg::limits {

inline constexpr uint32_t kMaxGeneratedFrames = 5;      // DLSS-G 6X (310.9.16)
inline constexpr uint32_t kMaxXefgGeneratedFrames = 3;  // XeSS-FG 4X
inline constexpr uint32_t kMaxTier = 3;                 // Optimized=0..3
inline constexpr uint32_t kMinEvaluateEvery = 1;
inline constexpr uint32_t kMaxEvaluateEvery = 1000000;
inline constexpr uint32_t kDefaultEvaluateEvery = 120;
inline constexpr uint32_t kMinMarkerScale = 1;
inline constexpr uint32_t kMaxMarkerScale = 8;
inline constexpr uint32_t kMaxMarkerCoord = 65535;
inline constexpr uint32_t kMaxObserveFramesSr = 64;
inline constexpr uint32_t kMaxObserveFramesRr = 64;
inline constexpr uint32_t kMaxCaptureEvaluates = 100000;
inline constexpr uint32_t kMaxCaptureSrFrames = 4096;
inline constexpr uint32_t kMaxCaptureSrBursts = 4096;

enum class Engine : uint32_t {
    Dlss = 0,
    Xess = 1,
};

inline constexpr uint32_t ceilingFor(Engine engine) noexcept {
    return engine == Engine::Xess ? kMaxXefgGeneratedFrames : kMaxGeneratedFrames;
}

inline constexpr bool generatedFramesSupported(Engine engine, uint32_t frames) noexcept {
    return frames <= ceilingFor(engine);
}

} // namespace dlssg::limits
