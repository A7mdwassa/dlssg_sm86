#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/frame_limits.h"

namespace dlssg::diag {

struct TimingOptions {
    bool file_enabled = true;
    bool frame_timing_enabled = false;
    bool crash_record_enabled = true;
    uint32_t log_level = 2; // 0 off, 1 errors, 2 info, 3 trace
    uint32_t evaluate_every = limits::kDefaultEvaluateEvery;
};

std::optional<std::string_view> validateTimingOptions(const TimingOptions& options);
bool shouldLogEvaluate(uint64_t zero_based_index, uint32_t evaluate_every,
                       uint32_t log_level) noexcept;

std::string frameTimingSessionHeader(uint32_t pid, std::string_view exe,
                                     std::string_view started_utc,
                                     std::string_view gpu_name,
                                     std::string_view ini_path,
                                     uint64_t timestamp_frequency,
                                     std::string_view list_type);
std::string frameTimingContextLine(uint64_t frame, std::string_view context);
std::string frameTimingEndLine(uint64_t frames, uint64_t late, uint64_t lost,
                               bool capped, uint64_t timed_evaluates,
                               uint64_t failed_evaluates, uint64_t vulkan_evaluates,
                               uint64_t untimed, uint64_t launches_in_bracket,
                               uint64_t launches_other_list, uint64_t launches_outside);

} // namespace dlssg::diag
