#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dlssg::fg {

enum class RouterMode : uint8_t {
    Auto = 0,
    Sm86,
    Sm75,
};

struct AdapterInfo {
    uint32_t sm = 0;
    std::string name;
    uint32_t luid_low = 0;
    uint32_t luid_high = 0;
};

inline constexpr RouterMode routerFromFlags(uint32_t route_flags,
                                            uint32_t target_sm75_flag,
                                            uint32_t pin_target_flag) noexcept {
    if (route_flags & target_sm75_flag) return RouterMode::Sm75;
    if (route_flags & pin_target_flag) return RouterMode::Sm86;
    return RouterMode::Auto;
}

// Adapter selection rules from docs/ARCHITECTURE.md (COMPAT C74):
// - a fixture-selected device index wins;
// - Router=SM75 searches for a Turing card and never falls back to Ampere;
// - Router=SM86 / ForceSM86Route prefers the SM86 card, otherwise a card above
//   SM86 for the forced route; a card below SM86 is refused;
// - Auto prefers SM86, then SM75, then the first adapter (RTX 40/50 route).
inline constexpr int chooseAdapterIndex(std::span<const AdapterInfo> adapters,
                                        RouterMode router,
                                        bool force_route = false,
                                        int fixture_index = -1) noexcept {
    if (fixture_index >= 0 && static_cast<std::size_t>(fixture_index) < adapters.size()) {
        return fixture_index;
    }
    if (adapters.empty()) return -1;
    if (router == RouterMode::Sm75) {
        for (std::size_t i = 0; i < adapters.size(); ++i) {
            if (adapters[i].sm == 75) return static_cast<int>(i);
        }
        return -1;
    }
    if (router == RouterMode::Sm86 || force_route) {
        for (std::size_t i = 0; i < adapters.size(); ++i) {
            if (adapters[i].sm == 86) return static_cast<int>(i);
        }
        if (force_route) {
            for (std::size_t i = 0; i < adapters.size(); ++i) {
                if (adapters[i].sm > 86) return static_cast<int>(i);
            }
        }
        return -1;
    }
    for (std::size_t i = 0; i < adapters.size(); ++i) {
        if (adapters[i].sm == 86) return static_cast<int>(i);
    }
    for (std::size_t i = 0; i < adapters.size(); ++i) {
        if (adapters[i].sm == 75) return static_cast<int>(i);
    }
    return 0;
}

} // namespace dlssg::fg
