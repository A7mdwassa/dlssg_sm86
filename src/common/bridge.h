#pragma once

#include <cstdint>

namespace dlssg::bridge {

// ModOptions::route_flags / bridge route bits. Recovered from version.dll
// INI lowering (sub_180019680) and docs/ARCHITECTURE.md.
inline constexpr uint32_t kFlagForceSm86Route = 1u << 0;
inline constexpr uint32_t kFlagSimulateAmpere = 1u << 1;
inline constexpr uint32_t kFlagMultiFrameRequested = 1u << 2;
inline constexpr uint32_t kFlagBase = 1u << 3;

inline constexpr uint32_t kFlagKernelImagePtx = 1u << 4;
inline constexpr uint32_t kFlagKernelImageCubin = 1u << 5;
inline constexpr uint32_t kFlagOptimized = 1u << 6;
inline constexpr uint32_t kFlagDisableFusionsShift = 8;
inline constexpr uint32_t kFlagCatmullRomWarp = 1u << 14;

// Set when image patches are disabled (Optimized=0 or explicit ImagePatches=0).
inline constexpr uint32_t kFlagImagePatches = 1u << 18;

// DLSSG Preset pin bits recovered from the shipped proxy: A=bit25, B=bit26,
// C=bit25|bit26.
inline constexpr uint32_t kFlagPresetA = 1u << 25;
inline constexpr uint32_t kFlagPresetB = 1u << 26;
inline constexpr uint32_t kFlagPresetC = kFlagPresetA | kFlagPresetB;
inline constexpr uint32_t kFlagTargetSm75 = 1u << 21;
inline constexpr uint32_t kFlagNoTuringHost = 1u << 22;
inline constexpr uint32_t kFlagPinTarget = 1u << 23;
inline constexpr uint32_t kFlagKernelImageOriginal = 1u << 24;

inline constexpr uint32_t kFlagRetiredSkipRealCopy = 1u << 27; // never reused
inline constexpr uint32_t kFlagRetiredSm75Family = 1u << 29;   // never reused
inline constexpr uint32_t kFlagImageApprox = 1u << 30;

inline constexpr uint32_t kFusionDecoderUpscaleAdd1x1 = 1u << 0;
inline constexpr uint32_t kFusionDecoder1x1Pair = 1u << 1;
inline constexpr uint32_t kFusionInitialMergeConvPre = 1u << 2;
inline constexpr uint32_t kFusionConv0Pooling = 1u << 3;
inline constexpr uint32_t kFusionResidualChain = 1u << 4;
inline constexpr uint32_t kFusionCentralBlockBlock1Conv0 = 1u << 5;
inline constexpr uint32_t kFusionAll = 0x3fu;

inline constexpr uint32_t kStatsSize = 104; // 0x68

// Order/names for the tail are recovered from SM86Bridge_GetStats at RVA
// 0x5ec00; the last three fields are explicitly documented append-only fields.
struct SM86BridgeStats {
    uint32_t size;               // offset 0, must equal 104
    uint32_t active;             // offset 4
    uint32_t actualSM;           // offset 8
    uint32_t targetSM;           // offset 12 (append-era value copied here)
    uint32_t flags;              // offset 16
    uint32_t reserved0;          // offset 20
    uint64_t creates;            // offset 24
    uint64_t createFailures;     // offset 32
    uint64_t evaluates;          // offset 40
    uint64_t optimizedLaunches;  // offset 48 (forced zero in 0.4.3-bugfix2 stub path)
    uint64_t fusedLaunches;      // offset 56
    uint64_t fusedKernels;       // offset 64
    uint64_t runtimeLaunches;    // offset 72
    uint64_t turingHostOverrides;// offset 80
    uint64_t realCopiesSkipped;  // offset 88 (retired, always 0)
    uint64_t reserved1;          // offset 96
};

static_assert(sizeof(SM86BridgeStats) == kStatsSize);

} // namespace dlssg::bridge
