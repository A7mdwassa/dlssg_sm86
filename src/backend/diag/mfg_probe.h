#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dlssg::diag {

enum class MfgTraceLevel : uint8_t {
    Off = 0,
    Changes = 1,
    Trace = 2,
};

struct MfgEvent {
    enum class Kind : uint8_t { Set, Get };
    Kind kind = Kind::Get;
    std::string parameter;
    int slot = 0;
    uint64_t value = 0;
    std::string caller;
    uint32_t feature = 0;
};

class MfgProbe {
public:
    explicit MfgProbe(MfgTraceLevel level = MfgTraceLevel::Off) : level_(level) {}

    MfgTraceLevel level() const noexcept { return level_; }
    bool enabled() const noexcept { return level_ != MfgTraceLevel::Off; }
    bool traceEnabled() const noexcept { return level_ == MfgTraceLevel::Trace; }

    void recordSet(const std::string& parameter, int slot, uint64_t value,
                   const std::string& caller = {}, uint32_t feature = 0) {
        if (!enabled()) return;
        events_.push_back(MfgEvent{MfgEvent::Kind::Set, parameter, slot, value, caller, feature});
    }
    void recordGet(const std::string& parameter, int slot, uint64_t value,
                   const std::string& caller = {}, uint32_t feature = 0) {
        if (!enabled()) return;
        events_.push_back(MfgEvent{MfgEvent::Kind::Get, parameter, slot, value, caller, feature});
    }
    const std::vector<MfgEvent>& events() const noexcept { return events_; }
    std::size_t setCount() const noexcept {
        std::size_t n = 0;
        for (const auto& e : events_) n += e.kind == MfgEvent::Kind::Set ? 1u : 0u;
        return n;
    }
    std::size_t getCount() const noexcept { return events_.size() - setCount(); }
    void clear() { events_.clear(); }

private:
    MfgTraceLevel level_ = MfgTraceLevel::Off;
    std::vector<MfgEvent> events_;
};

} // namespace dlssg::diag
