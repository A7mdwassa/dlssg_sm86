#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace dlssg::diag {

struct MarkerConfig {
    bool enabled = false;
    uint32_t x = 8;
    uint32_t y = 8;
    uint32_t scale = 3; // binary default is 3 (1.5x enlarged marker)
};

struct MarkerRect {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

std::optional<MarkerRect> markerRect(const MarkerConfig& config);
std::string markerText(uint32_t index, uint32_t total);
bool shouldDrawMarker(const MarkerConfig& config, bool is_real_frame, bool reset_flag,
                      uint32_t index, uint32_t total);

} // namespace dlssg::diag
