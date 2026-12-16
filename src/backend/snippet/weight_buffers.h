#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dlssg::snippet {

struct WeightBinding {
    std::string buffer;
    uint32_t expected_bytes = 0;
    uint32_t observed_bytes = 0;
    uint32_t expected_offset = 0;
    uint32_t observed_offset = 0;
    bool specialization_present = true;
    bool specialization_hash_ok = true;
    bool block_ok = true;
};

enum class WeightGateResult : uint8_t {
    Ok = 0,
    BindingMismatch,
    OffsetMismatch,
    Unverifiable,
    SetDeclaresNoWeightWidth,
    SpecializationMissing,
    SpecializationHashMismatch,
    BlockMismatch,
};

struct WeightGateOutcome {
    WeightGateResult result = WeightGateResult::Ok;
    std::string_view reason;
    uint32_t waivers = 0;
    bool usable() const noexcept { return result == WeightGateResult::Ok; }
};

inline constexpr std::string_view weightGateReason(WeightGateResult r) noexcept {
    switch (r) {
        case WeightGateResult::Ok: return "";
        case WeightGateResult::BindingMismatch: return "weight_binding_mismatch";
        case WeightGateResult::OffsetMismatch: return "weight_offset_mismatch";
        case WeightGateResult::Unverifiable: return "weight_binding_unverifiable";
        case WeightGateResult::SetDeclaresNoWeightWidth: return "set_declares_no_weight_width";
        case WeightGateResult::SpecializationMissing: return "specialization_missing";
        case WeightGateResult::SpecializationHashMismatch: return "specialization_hash_mismatch";
        case WeightGateResult::BlockMismatch: return "block_mismatch";
    }
    return "weight_binding_mismatch";
}

// Host weight-buffer width gate. Foreign-architecture KernelSetSM overrides
// waive only the width comparison and count one waiver per binding; the
// specialization/offset/block contracts still hold.
inline WeightGateOutcome validateWeightGate(const std::vector<WeightBinding>& bindings,
                                            bool waive_width_for_foreign_arch = false) {
    WeightGateOutcome out;
    for (const auto& b : bindings) {
        if (!b.specialization_present) {
            out.result = WeightGateResult::SpecializationMissing;
            break;
        }
        if (!b.specialization_hash_ok) {
            out.result = WeightGateResult::SpecializationHashMismatch;
            break;
        }
        if (!b.block_ok) {
            out.result = WeightGateResult::BlockMismatch;
            break;
        }
        if (b.expected_bytes == 0 && b.observed_bytes != 0) {
            out.result = WeightGateResult::SetDeclaresNoWeightWidth;
            break;
        }
        if (b.expected_bytes == 0 && b.observed_bytes == 0) {
            out.result = WeightGateResult::Unverifiable;
            break;
        }
        if (b.expected_offset != b.observed_offset) {
            out.result = WeightGateResult::OffsetMismatch;
            break;
        }
        if (b.expected_bytes != b.observed_bytes) {
            if (waive_width_for_foreign_arch) {
                ++out.waivers;
            } else {
                out.result = WeightGateResult::BindingMismatch;
                break;
            }
        }
    }
    out.reason = weightGateReason(out.result);
    return out;
}

} // namespace dlssg::snippet
