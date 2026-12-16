#include "backend/ngx/fg_gate.h"

#include <algorithm>
#include <utility>

namespace dlssg::ngx {

namespace {
int observerRank(ObserverKind kind) noexcept {
    switch (kind) {
        case ObserverKind::CaptureSr:
        case ObserverKind::CaptureFg:
            return 0;
        case ObserverKind::Timing:
            return 1;
        case ObserverKind::FgEngine:
            return 2;
    }
    return 1;
}
} // namespace

void FgGate::addEvaluateObserver(ObserverKind kind, EvaluateMiddleware middleware) {
    if (!middleware) return;
    observers_.push_back(Observer{kind, next_sequence_++, std::move(middleware)});
    std::stable_sort(observers_.begin(), observers_.end(),
                     [](const Observer& a, const Observer& b) {
                         const int ra = observerRank(a.kind);
                         const int rb = observerRank(b.kind);
                         if (ra != rb) return ra < rb;
                         return a.sequence < b.sequence;
                     });
}

void FgGate::setCreateObserver(CreateObserver observer) {
    create_observer_ = std::move(observer);
}

void FgGate::ensureSummaryReason(std::string_view reason) {
    if (!summary_.summary_emitted) {
        summary_.summary_emitted = true;
        summary_.summary_reason = std::string(reason);
    }
}

NgxResult FgGate::create(FeatureDescriptor& desc,
                         const std::function<NgxResult(FeatureDescriptor&)>& real) {
    ++summary_.create_calls;

    NgxResult result = kNgxFailInvalidParameter;
    if (desc.id == FeatureId::FrameGeneration && (refused_ || create_veto_)) {
        result = refused_ ? summary_.refusal_status : kNgxFailFeatureRefused;
        if (result == 0) result = kNgxFailFeatureRefused;
        ++summary_.create_failures;
    } else if (!real) {
        result = kNgxFailInvalidParameter;
        ++summary_.create_failures;
    } else {
        result = real(desc);
        if (result == kNgxSuccess) {
            ++summary_.create_successes;
            ++summary_.features_created;
        } else {
            ++summary_.create_failures;
        }
    }
    summary_.last_create_status = result;
    if (create_observer_) create_observer_(desc, result);
    return result;
}

void FgGate::noteEvaluate(uint64_t tick_ms) {
    ++summary_.evaluates;
    has_last_evaluate_tick_ = true;
    last_evaluate_tick_ms_ = tick_ms;
    ensureSummaryReason("first_evaluate");
}

NgxResult FgGate::evaluate(EvaluateCall& call,
                           const std::function<NgxResult(EvaluateCall&)>& real) {
    // The first timed Evaluate emits the summary record; diagnostics observers
    // decide their own timing because the Windows adapter adds the tick value.
    ensureSummaryReason("first_evaluate");
    ++summary_.evaluates;

    std::vector<Observer> ordered = observers_;
    EvaluateNext tail = [&real](EvaluateCall& c) -> NgxResult {
        if (!real) return kNgxFailInvalidParameter;
        return real(c);
    };
    for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
        EvaluateNext next = std::move(tail);
        EvaluateMiddleware middleware = it->middleware;
        tail = [middleware = std::move(middleware), next = std::move(next)](EvaluateCall& c) {
            return middleware(c, next);
        };
    }
    return tail(call);
}

void FgGate::vetoFrameGenerationCreate(bool veto, std::string_view reason) {
    create_veto_ = veto;
    if (veto) {
        summary_.refusal_reason = std::string(reason);
        if (summary_.refusal_status == 0) summary_.refusal_status = kNgxFailFeatureRefused;
    }
}

void FgGate::refuseFrameGeneration(std::string_view reason, uint32_t status) {
    refused_ = true;
    summary_.frame_generation_refused = true;
    summary_.refusal_reason = std::string(reason);
    summary_.refusal_status = status == 0 ? kNgxFailFeatureRefused : status;
}

RewriteResult FgGate::bridgeRequirements(FeatureRequirements& requirements,
                                         uint32_t physical_arch) {
    ++summary_.requirements_count;
    RewriteResult result = rewriteRequirements(requirements, physical_arch);
    if (result.changed) ++summary_.turing_host_overrides;
    return result;
}

void FgGate::noteEnvironment() {
    ++summary_.environment_count;
}

void FgGate::noteCapability(uint32_t status, bool available) {
    ++summary_.capability_count;
    summary_.last_capability_status = status;
    summary_.capability_available = available;
}

void FgGate::noteProcessExit(uint64_t tick_ms) {
    summary_.exit_written = true;
    if (has_last_evaluate_tick_ && tick_ms >= last_evaluate_tick_ms_) {
        summary_.last_evaluate_age_ms = tick_ms - last_evaluate_tick_ms_;
    }
    ensureSummaryReason("process_exit");
}

const FgGateSummary& FgGate::snapshot(uint64_t current_tick_ms) const noexcept {
    if (has_last_evaluate_tick_ && current_tick_ms >= last_evaluate_tick_ms_) {
        summary_.last_evaluate_age_ms = current_tick_ms - last_evaluate_tick_ms_;
    }
    return summary_;
}

} // namespace dlssg::ngx
