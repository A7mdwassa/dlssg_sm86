#include "backend/diag/marker.h"

#include "common/frame_limits.h"

namespace dlssg::diag {

std::optional<MarkerRect> markerRect(const MarkerConfig& config) {
    if (!config.enabled) return std::nullopt;
    if (config.scale < limits::kMinMarkerScale || config.scale > limits::kMaxMarkerScale) {
        return std::nullopt;
    }
    if (config.x > limits::kMaxMarkerCoord || config.y > limits::kMaxMarkerCoord) {
        return std::nullopt;
    }
    return MarkerRect{config.x, config.y, 24u * config.scale, 9u * config.scale};
}

std::string markerText(uint32_t index, uint32_t total) {
    return "FG " + std::to_string(index) + "/" + std::to_string(total);
}

bool shouldDrawMarker(const MarkerConfig& config, bool is_real_frame, bool reset_flag,
                      uint32_t index, uint32_t total) {
    if (!config.enabled || is_real_frame || reset_flag) return false;
    if (!markerRect(config).has_value()) return false;
    return index >= 1 && index <= total && total > 0;
}

} // namespace dlssg::diag
