#include "test_harness.h"

#include <vector>

#include "backend/snippet/set_choice.h"
#include "backend/snippet/weight_buffers.h"
#include "backend/snippet/shader_registry.h"

using namespace dlssg::snippet;

TEST_CASE(set_choice_selects_network_tier_and_sm) {
    const std::vector<KernelSetCandidate> sets = {
        {"rr2_sm75", 75, "rr2", false, true, true, false, true, ""},
        {"rr2_perf_sm86", 86, "rr2", true, false, true, false, true, ""},
        {"rr2_sm86", 86, "rr2", false, false, true, false, true, ""},
        {"sr310_sm86", 86, "sr310.9.16", false, false, false, false, true, ""},
    };
    const std::span<const KernelSetCandidate> span(sets);

    SetChoiceRequest req;
    req.selection_sm = 86;
    req.device_sm = 86;
    req.network = "rr2";
    req.want_perf = false;
    auto choice = chooseSet(span, req);
    CHECK(choice.ok);
    CHECK(choice.chosen != nullptr);
    CHECK_EQ(choice.chosen->id, "rr2_sm86");
    CHECK(!choice.width_gate_waived);
    CHECK(choice.reason.empty());

    req.want_perf = true;
    choice = chooseSet(span, req);
    CHECK(choice.ok);
    CHECK_EQ(choice.chosen->id, "rr2_perf_sm86");

    req.selection_sm = 75;
    req.want_perf = false;
    choice = chooseSet(span, req);
    CHECK(choice.ok);
    CHECK_EQ(choice.chosen->id, "rr2_sm75");

    req.selection_sm = 86;
    req.network = "sr310.9.16";
    req.want_perf = false;
    req.require_native_launches = true;
    choice = chooseSet(span, req);
    CHECK(choice.ok);
    CHECK_EQ(choice.chosen->id, "sr310_sm86");

    // Foreign-architecture override chooses that SM and waives width gate.
    req.selection_sm = 75;
    req.device_sm = 86;
    req.network = "rr2";
    req.foreign_arch_override = true;
    choice = chooseSet(span, req);
    CHECK(choice.ok);
    CHECK(choice.width_gate_waived);
    CHECK_EQ(choice.chosen->arch_sm, 75u);

    // No set for the requested SM / network.
    req.selection_sm = 120;
    req.foreign_arch_override = false;
    choice = chooseSet(span, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::DeviceSmNotInSet);
    CHECK_EQ(choice.reason, "device_sm_not_in_set");

    req.selection_sm = 86;
    req.network = "unknown-network";
    choice = chooseSet(span, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::SetForAnotherNetwork);
    CHECK_EQ(choice.reason, "set_for_another_network");
}

TEST_CASE(set_choice_rejects_perf_mix_and_full_int8) {
    const std::vector<KernelSetCandidate> only_mixed = {
        {"rr2_sm86", 86, "rr2", false, false, true, false, true, ""},
    };
    SetChoiceRequest req;
    req.selection_sm = 86;
    req.device_sm = 86;
    req.network = "rr2";
    req.want_perf = true;
    auto choice = chooseSet(only_mixed, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::NotAPerformanceSet);
    CHECK_EQ(choice.reason, "not_a_performance-tier_set");

    const std::vector<KernelSetCandidate> only_perf = {
        {"rr2_perf_sm86", 86, "rr2", true, false, true, false, true, ""},
    };
    req.want_perf = false;
    choice = chooseSet(only_perf, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::NotAMixedSet);

    const std::vector<KernelSetCandidate> full_no_native = {
        {"rr2_sm86_full", 86, "rr2", false, true, false, false, true, ""},
    };
    choice = chooseSet(full_no_native, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::FullInt8NeedsNativeLaunches);
    CHECK_EQ(choice.reason, "full_int8_needs_native_launches");

    // Placeholder and invalid sets are skipped and reported.
    const std::vector<KernelSetCandidate> placeholder = {
        {"placeholder", 86, "rr2", false, false, false, true, true, "placeholder"},
    };
    choice = chooseSet(placeholder, req);
    CHECK(!choice.ok);
    CHECK(!choice.reason.empty());

    const std::vector<KernelSetCandidate> invalid_only = {
        {"bad", 86, "rr2", false, false, false, false, false, "digest_mismatch"},
    };
    choice = chooseSet(invalid_only, req);
    CHECK(!choice.ok);
    CHECK_EQ(choice.error, SetChoiceError::NoSetForDevice);

    // A full set with native launches is acceptable.
    const std::vector<KernelSetCandidate> full_with_native = {
        {"rr2_sm86_native2", 86, "rr2", false, true, true, false, true, ""},
    };
    choice = chooseSet(full_with_native, req);
    CHECK(choice.ok);
}

TEST_CASE(weight_binding_gate) {
    std::vector<WeightBinding> ok = {
        {"weights.0", 1024, 1024, 0, 0},
        {"weights.1", 512, 512, 1024, 1024},
    };
    auto result = validateWeightGate(ok);
    CHECK(result.usable());
    CHECK_EQ(result.waivers, 0u);

    auto mismatch = ok;
    mismatch[1].observed_bytes = 256;
    result = validateWeightGate(mismatch);
    CHECK(!result.usable());
    CHECK_EQ(result.result, WeightGateResult::BindingMismatch);
    CHECK_EQ(result.reason, "weight_binding_mismatch");

    // Foreign-architecture override waives width only, counting each binding.
    result = validateWeightGate(mismatch, true);
    CHECK(result.usable());
    CHECK_EQ(result.waivers, 1u);

    auto offset = ok;
    offset[0].observed_offset = 16;
    result = validateWeightGate(offset, true);
    CHECK(!result.usable());
    CHECK_EQ(result.result, WeightGateResult::OffsetMismatch);
    CHECK_EQ(result.reason, "weight_offset_mismatch");

    auto no_width = ok;
    no_width[0].expected_bytes = 0;
    no_width[0].observed_bytes = 1024;
    result = validateWeightGate(no_width);
    CHECK(!result.usable());
    CHECK_EQ(result.result, WeightGateResult::SetDeclaresNoWeightWidth);

    auto unverifiable = ok;
    unverifiable[0].expected_bytes = 0;
    unverifiable[0].observed_bytes = 0;
    result = validateWeightGate(unverifiable);
    CHECK_EQ(result.result, WeightGateResult::Unverifiable);

    auto special = ok;
    special[0].specialization_present = false;
    CHECK_EQ(validateWeightGate(special).result, WeightGateResult::SpecializationMissing);
    special = ok;
    special[0].specialization_hash_ok = false;
    CHECK_EQ(validateWeightGate(special).result, WeightGateResult::SpecializationHashMismatch);
    special = ok;
    special[0].block_ok = false;
    CHECK_EQ(validateWeightGate(special).result, WeightGateResult::BlockMismatch);
}

TEST_CASE(shader_registry_lookup_and_duplicates) {
    ShaderRegistry reg;
    CHECK(reg.add(ShaderDescriptor{"Kernel_OutputPull", "entry_output_pull", 152, true, false,
                                   "ptx_9001", "cubin_9101", "abc"}));
    CHECK(reg.add(ShaderDescriptor{"Kernel_OutputPushFine", "entry_output_push", 72, true, false,
                                   "ptx_9000", "cubin_9100", "def"}));
    CHECK(reg.add(ShaderDescriptor{"Kernel_BlendCandidatesFused", "entry_blend", 240, false, true,
                                   "", "", ""}));
    CHECK(!reg.add(ShaderDescriptor{"Kernel_OutputPull", "dup", 0, false, true, "", "", ""}));
    CHECK_EQ(reg.size(), 3u);
    CHECK(reg.findByName("Kernel_OutputPull") != nullptr);
    CHECK_EQ(reg.findByName("Kernel_OutputPull")->param_bytes, 152u);
    CHECK(reg.findByEntry("entry_blend") != nullptr);
    CHECK(reg.findByName("missing") == nullptr);
    const auto replaced = reg.replacedShaders();
    CHECK_EQ(replaced.size(), 2u);
    CHECK_EQ(replaced[0]->name, "Kernel_OutputPull");
}
