#include "test_harness.h"

#include <vector>

#include "backend/snippet/net_profile.h"
#include "backend/snippet/rr_310_9/rr_route.h"
#include "backend/snippet/sr_310_7/sr_route.h"
#include "backend/snippet/sr_sha.h"
#include "common/sr_options.h"
#include "common/rr_options.h"

using namespace dlssg::snippet;

namespace {
std::vector<KernelSetCandidate> srSets() {
    return {
        {"sr86_int8", 86, "sr310.9.16", false, true, true, false, true, ""},
        {"sr86_perf", 86, "sr310.9.16", true, false, true, false, true, ""},
        {"sr75_int8", 75, "sr310.9.16", false, true, true, false, true, ""},
        {"sr75_perf", 75, "sr310.9.16", true, false, true, false, true, ""},
    };
}
std::vector<KernelSetCandidate> rrSets() {
    return {
        {"set_sm_86", 86, "rr2", false, false, true, false, true, ""},
        {"set_sm_86_perf", 86, "rr2", true, false, true, false, true, ""},
        {"set_sm_75", 75, "rr2", false, false, true, false, true, ""},
    };
}
SrRouteRequest srBase() {
    SrRouteRequest r;
    r.options.mode = dlssg::sr::Mode::MInt8;
    r.api = Api::D3D12;
    r.gate_allowed = true;
    r.pack_found = true;
    r.pack_valid = true;
    r.device_on_list_at_create = true;
    r.device_sm = 86;
    return r;
}
} // namespace

TEST_CASE(snippet_runtime_identity_constants) {
    CHECK(isSrRuntimeSha(kSrRuntimeSha256));
    CHECK(isRrRuntimeSha(kRrRuntimeSha256));
    CHECK(srRuntimeMatches(kSrRuntimeSha256, kSrRuntimeSize));
    CHECK(!srRuntimeMatches(kRrRuntimeSha256, kRrRuntimeSize));
    CHECK(rrRuntimeMatches(kRrRuntimeSha256, kRrRuntimeSize));
    CHECK_EQ(kSrRuntimeVersion, "310.9.16.0");
    CHECK_EQ(kRrRuntimeVersion, "310.9.0.0");
    CHECK_EQ(kRr2Profile.feature_id, 13u);
    CHECK_EQ(kRr2Profile.total_launches, 16u);
    CHECK_EQ(kRr2Profile.native_launches, 2u);
    CHECK_EQ(kRr2Profile.replaced_launches, 14u);
    CHECK_EQ(kRr2Profile.preset_letters, "EDF");
    CHECK_EQ(kSrProfile.feature_id, 1u);
    CHECK_EQ(kSrProfile.preset_letters, "KLM");
    CHECK_EQ(rstBoxNameFor(NetworkKind::Rr2, false), "rr2");
    CHECK_EQ(rstBoxNameFor(NetworkKind::Rr2, true), "rr2_perf");
}

TEST_CASE(sr_route_off_and_gate) {
    auto sets = srSets();
    SrRouteRequest r = srBase();
    r.options.mode = dlssg::sr::Mode::Off;
    r.candidates = sets;
    auto d = sr_310_7::decideSrRoute(r);
    CHECK(!d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK_EQ(d.disabled_reason, "mode_off");

    r = srBase();
    r.gate_allowed = false;
    r.gate_reason = "device_not_rtx";
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(!d.snippet_substituted);
    CHECK_EQ(d.disabled_reason, "device_not_rtx");

    r = srBase();
    r.gate_allowed = false;
    r.gate_reason = "driver_below_floor";
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(!d.snippet_substituted);
    CHECK_EQ(d.disabled_reason, "driver_below_floor");
}

TEST_CASE(sr_route_int8_and_perf_selection) {
    auto sets = srSets();
    SrRouteRequest r = srBase();
    r.options.mode = dlssg::sr::Mode::MInt8;
    r.candidates = sets;
    auto d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.kernels_replaced);
    CHECK(!d.refuse_int8_feature);
    CHECK(d.set_choice.ok);
    CHECK(d.set_choice.chosen != nullptr);
    CHECK_EQ(d.set_choice.chosen->id, "sr86_int8");
    CHECK(d.auxiliary_allowed);

    r.options.mode = dlssg::sr::Mode::MPerf;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.kernels_replaced);
    CHECK(d.set_choice.ok);
    CHECK_EQ(d.set_choice.chosen->id, "sr86_perf");

    // Vulkan refuses auxiliary rewrites unconditionally but can still route SR.
    r.api = Api::Vulkan;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.auxiliary_allowed);
    CHECK(d.auxiliary_refused);
    CHECK(d.kernels_replaced);

    // RTX 20 chooses the sm_75 set.
    r = srBase();
    r.device_sm = 75;
    r.options.mode = dlssg::sr::Mode::LPerf;
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.kernels_replaced);
    CHECK_EQ(d.set_choice.chosen->id, "sr75_perf");

    // KernelSetSM=75 on an sm_86 card selects the sm_75 set and waives widths.
    r = srBase();
    r.device_sm = 86;
    r.options.mode = dlssg::sr::Mode::MInt8;
    r.options.kernel_set_sm = dlssg::sr::KernelSetSM::Sm75;
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.kernels_replaced);
    CHECK(d.set_choice.ok);
    CHECK_EQ(d.set_choice.chosen->id, "sr75_int8");
    CHECK(d.set_choice.width_gate_waived);

    // KernelSetSM=120 on a 3070 has no set in the released pack -> refused.
    r.options.kernel_set_sm = dlssg::sr::KernelSetSM::Sm120;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK(d.route_inert);
    CHECK(d.refuse_int8_feature);
    CHECK_EQ(d.disabled_reason, "kernel_set_override_missing");
}

TEST_CASE(sr_route_fp16_ldr_pack_missing_and_refusal) {
    auto sets = srSets();
    SrRouteRequest r = srBase();
    r.options.mode = dlssg::sr::Mode::MFp16;
    r.candidates = sets;
    auto d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK(d.route_inert);
    CHECK(!d.refuse_int8_feature);

    r = srBase();
    r.input_is_ldr_tonemapped = true;
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK(d.ldr_by_design);
    CHECK_EQ(d.disabled_reason, "mvlo_ldr");
    CHECK(!d.refuse_int8_feature);

    r = srBase();
    r.pack_found = false;
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK(d.route_inert);
    CHECK(d.refuse_int8_feature);
    CHECK_EQ(d.disabled_reason, "sr_kernels_unavailable");

    r = srBase();
    r.device_on_list_at_create = false;
    r.candidates = sets;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.refuse_int8_feature);
    CHECK_EQ(d.disabled_reason, "device_not_on_list");

    r = srBase();
    r.device_sm = 86;
    const std::vector<KernelSetCandidate> wrong = {
        {"only75", 75, "sr310.9.16", false, true, true, false, true, ""},
    };
    r.candidates = wrong;
    d = sr_310_7::decideSrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(!d.kernels_replaced);
    CHECK(d.route_inert);
    CHECK(d.refuse_int8_feature);

    // Smart auto schedule: only accelerated tiers are refused when no set.
    dlssg::sr::Options auto_opts;
    auto_opts.mode = dlssg::sr::Mode::AutoInt8;
    CHECK(!srFeatureRefusedAtCreate(auto_opts, dlssg::sr::Tier::Dlaa, false, true));
    CHECK(!srFeatureRefusedAtCreate(auto_opts, dlssg::sr::Tier::Quality, false, true));
    CHECK(srFeatureRefusedAtCreate(auto_opts, dlssg::sr::Tier::Performance, false, true));
    CHECK(srFeatureRefusedAtCreate(auto_opts, dlssg::sr::Tier::UltraPerformance, false, true));
    CHECK(!srFeatureRefusedAtCreate(auto_opts, dlssg::sr::Tier::Performance, true, true));
}

TEST_CASE(rr_route_mixed_performance_observe_and_refusals) {
    using namespace dlssg::snippet::rr_310_9;
    auto sets = rrSets();
    RrRouteRequest r;
    r.options.mode = dlssg::rr::Mode::Mixed;
    r.gate_allowed = true;
    r.driver_floor_ok = true;
    r.pack_found = true;
    r.pack_valid = true;
    r.device_sm = 86;
    r.candidates = sets;

    auto d = decideRrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.preset_pinned);
    CHECK(d.kernels_replaced);
    CHECK(!d.observe_only);
    CHECK(!d.disabled);
    CHECK(d.set_choice.ok);
    CHECK_EQ(d.chosen_set, "set_sm_86");

    r.options.mode = dlssg::rr::Mode::Performance;
    d = decideRrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.kernels_replaced);
    CHECK_EQ(d.chosen_set, "set_sm_86_perf");

    r.options.observe = 10;
    d = decideRrRoute(r);
    CHECK(d.snippet_substituted);
    CHECK(d.preset_pinned);
    CHECK(d.observe_only);
    CHECK(!d.kernels_replaced);
    CHECK_EQ(d.chosen_set, "set_sm_86_perf");

    r.options.observe = 0;
    r.driver_floor_ok = false;
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK(!d.snippet_substituted);
    CHECK(d.driver_below_preset_f_minimum);
    CHECK_EQ(d.disabled_reason, "driver_below_preset_f_minimum");

    r.driver_floor_ok = true;
    r.gate_allowed = false;
    r.gate_reason = "device_not_rtx";
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK(!d.snippet_substituted);
    CHECK_EQ(d.disabled_reason, "device_not_rtx");

    r.gate_allowed = true;
    r.pack_found = false;
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK(!d.snippet_substituted);
    CHECK_EQ(d.disabled_reason, "no_mixed_set_for_this_device");

    // Full INT8 set without native launches is refused.
    r.pack_found = true;
    const std::vector<KernelSetCandidate> full = {
        {"full_rr2", 86, "rr2", false, true, false, false, true, ""},
    };
    r.options.mode = dlssg::rr::Mode::Mixed;
    r.candidates = full;
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK(d.full_int8_refused);
    CHECK_EQ(d.disabled_reason, "full_int8_needs_native_launches");

    // Performance mode does not accept the Mixed set.
    r.options.mode = dlssg::rr::Mode::Performance;
    const std::vector<KernelSetCandidate> only_mixed = {
        {"rr2", 86, "rr2", false, false, true, false, true, ""},
    };
    r.candidates = only_mixed;
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK_EQ(d.disabled_reason, "not_a_performance-tier_set");

    r.options.mode = dlssg::rr::Mode::Off;
    r.candidates = sets;
    d = decideRrRoute(r);
    CHECK(d.disabled);
    CHECK_EQ(d.disabled_reason, "mode_off");
}
