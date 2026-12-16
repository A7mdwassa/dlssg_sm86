#pragma once

#include <cstdint>
#include <unordered_set>

namespace dlssg::xefg {

// Synthetic NGX handles stay strictly below OptiScaler's 1,000,000 threshold so
// Engine=XeSS keeps working when paired with OptiScaler.
inline constexpr uint32_t kOptiScalerHandleThreshold = 1000000u;
inline constexpr uint32_t kFirstSyntheticHandle = 0x10000u;

class SyntheticHandleTable {
public:
    uint32_t allocate() {
        if (live_.size() >= static_cast<std::size_t>(kOptiScalerHandleThreshold - kFirstSyntheticHandle)) {
            return 0;
        }
        while (next_ == 0 || next_ >= kOptiScalerHandleThreshold || live_.count(next_) != 0) {
            next_ = (next_ == 0 || next_ + 1 >= kOptiScalerHandleThreshold)
                        ? kFirstSyntheticHandle
                        : next_ + 1;
            if (live_.size() >= static_cast<std::size_t>(kOptiScalerHandleThreshold - kFirstSyntheticHandle)) {
                return 0;
            }
        }
        const uint32_t id = next_;
        live_.insert(id);
        next_ = id + 1 >= kOptiScalerHandleThreshold ? kFirstSyntheticHandle : id + 1;
        return id;
    }

    bool release(uint32_t id) { return live_.erase(id) != 0; }
    bool contains(uint32_t id) const { return live_.count(id) != 0; }
    std::size_t liveCount() const noexcept { return live_.size(); }
    void reset() { live_.clear(); next_ = kFirstSyntheticHandle; }

private:
    uint32_t next_ = kFirstSyntheticHandle;
    std::unordered_set<uint32_t> live_;
};

} // namespace dlssg::xefg
