#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "backend/ngx/ngx_abi.h"
#include "backend/ngx/requirements_status.h"

namespace dlssg::ngx {

enum class ObserverKind : uint8_t {
    CaptureSr = 0, // outer observer around the timed call
    CaptureFg = 1,
    Timing = 2,    // GPU timestamp brackets around the inner engine
    FgEngine = 3,  // innermost engine replacement (XeSS) or fallback to real
};

using EvaluateNext = std::function<NgxResult(EvaluateCall&)>;
using EvaluateMiddleware = std::function<NgxResult(EvaluateCall&, const EvaluateNext&)>;
using CreateObserver = std::function<void(const FeatureDescriptor&, NgxResult)>;

struct FgGateSummary {
    uint64_t environment_count = 0;
    uint64_t requirements_count = 0;
    uint64_t capability_count = 0;
    uint64_t create_calls = 0;
    uint64_t create_successes = 0;
    uint64_t create_failures = 0;
    uint32_t last_create_status = 0;
    uint64_t features_created = 0;
    uint64_t evaluates = 0;
    uint64_t turing_host_overrides = 0;
    bool summary_emitted = false;
    std::string summary_reason;
    bool exit_written = false;
    uint64_t last_evaluate_age_ms = 0;
    bool frame_generation_refused = false;
    std::string refusal_reason;
    uint32_t refusal_status = 0;
    bool capability_available = false;
    uint32_t last_capability_status = 0;
};

// Portable state machine for src/backend/ngx/fg_gate.{h,cpp}. The Windows
// adapter owns the single Detours trampoline on the NGX core's
// CreateFeature/EvaluateFeature exports plus the deferred LoadLibrary watch;
// this class owns ordering, refusal, observation and summary semantics.
class FgGate {
public:
    void addEvaluateObserver(ObserverKind kind, EvaluateMiddleware middleware);
    void setCreateObserver(CreateObserver observer);

    NgxResult create(FeatureDescriptor& desc, const std::function<NgxResult(FeatureDescriptor&)>& real);
    NgxResult evaluate(EvaluateCall& call, const std::function<NgxResult(EvaluateCall&)>& real);

    void vetoFrameGenerationCreate(bool veto, std::string_view reason = "engine_create_veto");
    void refuseFrameGeneration(std::string_view reason,
                               uint32_t status = kNgxFailFeatureRefused);
    bool frameGenerationRefused() const noexcept { return refused_; }
    bool frameGenerationCreateVetoed() const noexcept { return create_veto_; }

    RewriteResult bridgeRequirements(FeatureRequirements& requirements, uint32_t physical_arch);
    void noteEnvironment();
    void noteCapability(uint32_t status, bool available);
    void noteProcessExit(uint64_t tick_ms);
    void noteEvaluate(uint64_t tick_ms);

    const FgGateSummary& snapshot(uint64_t current_tick_ms = 0) const noexcept;
    std::size_t observerCount() const noexcept { return observers_.size(); }

private:
    struct Observer {
        ObserverKind kind;
        uint64_t sequence;
        EvaluateMiddleware middleware;
    };

    void ensureSummaryReason(std::string_view reason);

    std::vector<Observer> observers_;
    uint64_t next_sequence_ = 0;
    CreateObserver create_observer_;
    mutable FgGateSummary summary_{};
    bool refused_ = false;
    bool create_veto_ = false;
    bool has_last_evaluate_tick_ = false;
    uint64_t last_evaluate_tick_ms_ = 0;
};

} // namespace dlssg::ngx
