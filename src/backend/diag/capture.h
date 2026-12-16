#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "backend/diag/capture_options.h"

namespace dlssg::capture {

inline constexpr uint32_t kFgFeatureId = 11;
inline constexpr uint32_t kSrFeatureId = 1;
inline constexpr uint32_t kRrFeatureId = 13;
inline constexpr uint32_t kFgManifestSchema = 1;
inline constexpr uint32_t kSrManifestSchema = 2;
inline constexpr uint32_t kRrManifestSchema = 3;
inline constexpr uint32_t kDefaultSrMaxGb = 8;
inline constexpr int64_t kFgStartTimeoutMs = 180000;
inline constexpr uint32_t kDefaultSrStartKey = 0x2D; // Insert

struct Options {
    uint32_t evaluates = 0;          // 0..100000
    uint32_t skip = 0;               // 0..1e8
    uint32_t start_on_reset = 1;     // 0 immediate, 1 reset/new feature, 2 new feature
    uint32_t start_key = 0;          // 0 or VK
    bool no_stall = false;
    bool lean = false;
    bool async_copy = true;
    uint32_t memory_mb = 0;
    uint32_t feature_id = kFgFeatureId;
    std::string directory = "dlssg_sm86\\capture";
};

struct Validation {
    bool valid = true;
    std::string_view reason;
};

Validation validateFgOptions(const Options& options);
std::string_view startModeName(uint32_t start_on_reset) noexcept;

struct StartInputs {
    bool feature_created = false;
    bool reset = false;
    bool key_down = false;
    int64_t elapsed_ms_since_arm = 0;
};

struct StartResult {
    bool start = false;
    bool waiting = false;
    bool timed_out = false;
    std::string_view reason;
};

StartResult decideStart(const Options& options, const StartInputs& inputs);

struct SrOptions {
    uint32_t frames = 0;        // 0..4096
    uint32_t stride = 1;        // 1..100000
    uint32_t bursts = 1;        // 0..4096
    uint32_t max_gb = 0;        // 0..4096
    bool dedup = true;
    bool start_on_create = false;
    bool lean = true;
    bool no_stall = true;
    uint32_t start_key = kDefaultSrStartKey;
    uint32_t feature_id = kSrFeatureId;
    std::string directory = "dlssg_sm86\\capture_sr";
};

struct SrOptionsValidation {
    bool valid = true;
    std::string_view reason;
    bool start_on_create_forced_off = false;
    bool max_gb_defaulted = false;
    uint32_t effective_max_gb = 0;
    bool one_burst_per_key = true;
};

SrOptionsValidation validateSrOptions(const SrOptions& options);

struct ManifestInfo {
    uint32_t schema = kFgManifestSchema;
    uint32_t feature_id = kFgFeatureId;
    bool rr = false;
};

ManifestInfo fgManifestInfo(bool ray_reconstruction);
ManifestInfo srManifestInfo();
ManifestInfo rrManifestInfo();

enum class PlaneKind : uint8_t {
    Texture = 0,
    Buffer,
    DepthMultiPlane,
    TypelessIntermediate,
    SkipMsaa,
    SkipSubsampledVideo,
    UnsupportedDimension,
};

PlaneKind classifyPlane(bool is_buffer, uint32_t sample_count, bool subsampled_video,
                        bool typeless, bool depth_stencil_multiplane,
                        uint32_t dimension);

} // namespace dlssg::capture
