#include "backend/diag/frame_timing.h"

#include <sstream>

namespace dlssg::diag {

std::optional<std::string_view> validateTimingOptions(const TimingOptions& options) {
    if (options.evaluate_every < limits::kMinEvaluateEvery ||
        options.evaluate_every > limits::kMaxEvaluateEvery) {
        return "evaluate_every_out_of_range";
    }
    if (options.log_level > 3) return "log_level_out_of_range";
    return std::nullopt;
}

bool shouldLogEvaluate(uint64_t zero_based_index, uint32_t evaluate_every,
                       uint32_t log_level) noexcept {
    if (log_level == 0) return false;
    if (log_level >= 3 && zero_based_index < 12) return true;
    if (evaluate_every == 0) return false;
    return (zero_based_index % evaluate_every) == 0;
}

std::string frameTimingSessionHeader(uint32_t pid, std::string_view exe,
                                     std::string_view started_utc,
                                     std::string_view gpu_name,
                                     std::string_view ini_path,
                                     uint64_t timestamp_frequency,
                                     std::string_view list_type) {
    std::ostringstream out;
    out << "#\n# ==== session  pid " << pid << "  exe " << exe
        << "  started " << started_utc << "  gpu " << gpu_name << "\n";
    out << "# ini " << ini_path << "\n";
    out << "# GPU times: D3D12 timestamps around the NGX core's EvaluateFeature ("
        << timestamp_frequency << " Hz, " << list_type << " list); CPU times: QueryPerformanceCounter\n";
    out << "#    frame       t_ms     dt_ms    sr_ms    fg_ms  n   fgw_ms    gdt_ms   src_ms   fgc_ms  flags\n";
    return out.str();
}

std::string frameTimingContextLine(uint64_t frame, std::string_view context) {
    return "# context from frame " + std::to_string(frame) + ": " + std::string(context) + "\n";
}

std::string frameTimingEndLine(uint64_t frames, uint64_t late, uint64_t lost,
                               bool capped, uint64_t timed_evaluates,
                               uint64_t failed_evaluates, uint64_t vulkan_evaluates,
                               uint64_t untimed, uint64_t launches_in_bracket,
                               uint64_t launches_other_list, uint64_t launches_outside) {
    std::ostringstream out;
    out << "# end  frames " << frames << "  late " << late << "  lost " << lost
        << "  capped " << (capped ? "yes" : "no") << "  timed_evaluates "
        << timed_evaluates << "  failed_evaluates " << failed_evaluates
        << "  vulkan_evaluates " << vulkan_evaluates << "  untimed " << untimed
        << "  fg_launches_in_bracket " << launches_in_bracket
        << "  fg_launches_other_list " << launches_other_list
        << "  fg_launches_outside " << launches_outside;
    return out.str();
}

} // namespace dlssg::diag
