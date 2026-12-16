#include "test_harness.h"

#include <cmath>
#include <string>
#include <vector>

#include "backend/ngx/fg_gate.h"
#include "backend/ngx/ngx_abi.h"
#include "backend/ngx/ngx_dispatch.h"
#include "backend/ngx/param_store.h"
#include "backend/ngx/requirements_status.h"

using namespace dlssg::ngx;

TEST_CASE(ngx_param_value_cross_conversions) {
    const auto i = ParamValue::fromInt(3);
    CHECK_EQ(i.asInt(), 3);
    CHECK_EQ(i.asUInt(), 3u);
    CHECK(std::fabs(i.asFloat() - 3.0f) < 1e-6f);
    CHECK(std::fabs(i.asDouble() - 3.0) < 1e-9);
    CHECK_EQ(i.asBytes(), 3u);

    const auto f = ParamValue::fromFloat(400061.78125f);
    CHECK_EQ(f.asInt(), 400061);
    CHECK_EQ(f.asUInt(), 400061u);
    CHECK_EQ(f.asBytes(), 0x61abdu);
    CHECK(std::fabs(f.asDouble() - static_cast<double>(400061.78125f)) < 1e-6);

    const auto neg = ParamValue::fromFloat(-2.9f);
    CHECK_EQ(neg.asInt(), -2);
    CHECK_EQ(neg.asUInt(), static_cast<uint32_t>(-2));

    const auto d = ParamValue::fromDouble(7.25);
    CHECK_EQ(d.asInt(), 7);
    CHECK(std::fabs(d.asFloat() - 7.25f) < 1e-6f);

    const auto bytes = ParamValue::fromBytes(0x1122334455667788ULL);
    CHECK_EQ(bytes.asBytes(), 0x1122334455667788ULL);
    CHECK_EQ(bytes.asUInt(), 0x55667788u);
}

TEST_CASE(ngx_param_store_and_slot_groups) {
    ParamStore store;
    store.setInt("DLSSG.MultiFrameIndex", 3);
    store.setFloat("DLSSG.CameraPosY", 400061.78125f);
    store.setUInt("DLSSG.Reset", 1);

    CHECK_EQ(store.readInt("DLSSG.MultiFrameIndex"), 3);
    CHECK(std::fabs(store.readFloat("DLSSG.MultiFrameIndex") - 3.0f) < 1e-6f);
    CHECK(std::fabs(store.readDouble("DLSSG.MultiFrameIndex") - 3.0) < 1e-9);
    CHECK_EQ(store.readBytes("DLSSG.MultiFrameIndex"), 3u);
    CHECK_EQ(store.readUInt("DLSSG.Reset"), 1u);
    CHECK_EQ(store.readInt("missing", 42), 42);

    const auto as_float = readBySlot(store, "DLSSG.MultiFrameIndex", param_slot::kGetterFloat);
    CHECK(as_float.has_value());
    CHECK(std::fabs(as_float->asFloat() - 3.0f) < 1e-6f);
    const auto as_bytes = readBySlot(store, "DLSSG.MultiFrameIndex", param_slot::kGetterBytes);
    CHECK(as_bytes.has_value());
    CHECK_EQ(as_bytes->asUInt(), 3u);
    const auto missing = readBySlot(store, "missing", param_slot::kGetterInt);
    CHECK(!missing.has_value());

    CHECK_EQ(getterGroupOwner(param_slot::kGetterPtr8), 0x40u);
    CHECK_EQ(getterGroupOwner(param_slot::kGetter8), 0x40u);
    CHECK_EQ(getterGroupOwner(param_slot::kGetterInt), 0x58u);
    const auto members = getterGroupMembers(param_slot::kGetterPtr8);
    CHECK_EQ(members[0], 0x40u);
    CHECK_EQ(members[1], 0x48u);
    CHECK_EQ(kDistinctGetterImplementations, 7u);
    CHECK_EQ(kGetterSlots.size(), 8u);
}

TEST_CASE(ngx_requirements_bridge_uses_physical_arch) {
    FeatureRequirements req;
    req.flags = 0x3;
    req.required_gpu_architecture = 0x190;
    const auto r = rewriteRequirements(req, 0x160);
    CHECK(r.changed);
    CHECK_EQ(r.before_flags, 3u);
    CHECK_EQ(r.before_arch, 0x190u);
    CHECK_EQ(r.after_flags, 0u);
    CHECK_EQ(r.after_arch, 0x160u);
    CHECK_EQ(req.flags, 0u);
    CHECK_EQ(req.required_gpu_architecture, 0x160u);

    const auto second = rewriteRequirements(req, 0x160);
    CHECK(!second.changed);

    CHECK_EQ(std::string_view(resultName(kNgxFailOutOfDate)), "out_of_date");
    CHECK_EQ(std::string_view(resultName(kNgxFailFeatureRefused)), "feature_refused");
    CHECK_EQ(kNgxFailFeatureRefused, 0xbad00001u);
    CHECK_EQ(kNgxFailOutOfDate, 0xbad0000bu);
}

TEST_CASE(ngx_dispatch_calls_bound_pointers) {
    int create_calls = 0;
    int eval_calls = 0;
    NgxDispatch dispatch;
    dispatch.bind(NgxHookPointers{
        .real_create_feature = [](FeatureDescriptor*) -> NgxResult { return kNgxSuccess; },
        .real_evaluate_feature = [](EvaluateCall*) -> NgxResult { return kNgxSuccess; },
        .real_get_feature_requirements = [](FeatureId, void*) -> NgxResult { return kNgxSuccess; },
    });
    FeatureDescriptor desc;
    EvaluateCall call;
    CHECK_EQ(dispatch.create(desc), kNgxSuccess);
    CHECK_EQ(dispatch.evaluate(call), kNgxSuccess);
    CHECK_EQ(dispatch.requirements(FeatureId::FrameGeneration, nullptr), kNgxSuccess);
    NgxDispatch empty;
    CHECK_EQ(empty.create(desc), kNgxFailInvalidParameter);
    (void)create_calls;
    (void)eval_calls;
}

TEST_CASE(fg_gate_observer_order_is_capture_timing_engine) {
    FgGate gate;
    std::vector<std::string> trace;
    gate.addEvaluateObserver(ObserverKind::FgEngine, [&trace](EvaluateCall& call, const EvaluateNext& next) {
        trace.push_back("engine-before");
        auto r = next(call);
        trace.push_back("engine-after");
        return r;
    });
    gate.addEvaluateObserver(ObserverKind::CaptureSr, [&trace](EvaluateCall& call, const EvaluateNext& next) {
        trace.push_back("capture-before");
        auto r = next(call);
        trace.push_back("capture-after");
        return r;
    });
    gate.addEvaluateObserver(ObserverKind::Timing, [&trace](EvaluateCall& call, const EvaluateNext& next) {
        trace.push_back("timing-before");
        auto r = next(call);
        trace.push_back("timing-after");
        return r;
    });
    CHECK_EQ(gate.observerCount(), 3u);
    EvaluateCall call;
    call.id = FeatureId::FrameGeneration;
    const auto result = gate.evaluate(call, [&trace](EvaluateCall&) {
        trace.push_back("real");
        return kNgxSuccess;
    });
    CHECK_EQ(result, kNgxSuccess);
    CHECK_EQ(trace.size(), 7u);
    CHECK_EQ(trace[0], "capture-before");
    CHECK_EQ(trace[1], "timing-before");
    CHECK_EQ(trace[2], "engine-before");
    CHECK_EQ(trace[3], "real");
    CHECK_EQ(trace[4], "engine-after");
    CHECK_EQ(trace[5], "timing-after");
    CHECK_EQ(trace[6], "capture-after");
    CHECK_EQ(gate.snapshot().evaluates, 1u);
    CHECK(gate.snapshot().summary_emitted);
    CHECK_EQ(gate.snapshot().summary_reason, "first_evaluate");
}

TEST_CASE(fg_gate_create_veto_and_refusal) {
    FgGate gate;
    gate.noteEnvironment();
    gate.noteCapability(0, false);

    FeatureRequirements req;
    req.flags = 1;
    req.required_gpu_architecture = 0x190;
    auto bridged = gate.bridgeRequirements(req, 0x160);
    CHECK(bridged.changed);
    CHECK_EQ(gate.snapshot().requirements_count, 1u);
    CHECK_EQ(gate.snapshot().turing_host_overrides, 1u);
    gate.bridgeRequirements(req, 0x160);
    CHECK_EQ(gate.snapshot().requirements_count, 2u);
    CHECK_EQ(gate.snapshot().turing_host_overrides, 1u);

    int real_calls = 0;
    auto real_create = [&real_calls](FeatureDescriptor&) {
        ++real_calls;
        return kNgxSuccess;
    };
    auto real_eval = [](EvaluateCall&) { return kNgxSuccess; };

    FeatureDescriptor fg;
    fg.id = FeatureId::FrameGeneration;
    FeatureDescriptor sr;
    sr.id = FeatureId::SuperResolution;

    CHECK_EQ(gate.create(sr, real_create), kNgxSuccess);
    CHECK_EQ(real_calls, 1);
    CHECK_EQ(gate.create(fg, real_create), kNgxSuccess);
    CHECK_EQ(real_calls, 2);

    gate.vetoFrameGenerationCreate(true, "xefg_unsupported_format");
    CHECK_EQ(gate.create(fg, real_create), kNgxFailFeatureRefused);
    CHECK_EQ(real_calls, 2);
    CHECK_EQ(gate.create(sr, real_create), kNgxSuccess);
    CHECK_EQ(real_calls, 3);

    gate.vetoFrameGenerationCreate(false);
    CHECK_EQ(gate.create(fg, real_create), kNgxSuccess);
    gate.refuseFrameGeneration("xefg_unavailable", kNgxFailFeatureRefused);
    CHECK(gate.frameGenerationRefused());
    CHECK_EQ(gate.create(fg, real_create), kNgxFailFeatureRefused);
    CHECK_EQ(gate.create(sr, real_create), kNgxSuccess);
    CHECK_EQ(real_calls, 5);

    EvaluateCall eval;
    eval.id = FeatureId::SuperResolution;
    CHECK_EQ(gate.evaluate(eval, real_eval), kNgxSuccess);
    CHECK_EQ(gate.snapshot().create_calls, 7u);
    CHECK_EQ(gate.snapshot().create_successes, 5u);
    CHECK_EQ(gate.snapshot().create_failures, 2u);
    CHECK_EQ(gate.snapshot().last_create_status, kNgxSuccess);
    CHECK_EQ(gate.snapshot().environment_count, 1u);
    CHECK_EQ(gate.snapshot().capability_count, 1u);

    gate.noteEvaluate(1000);
    gate.noteProcessExit(1250);
    CHECK(gate.snapshot().exit_written);
    CHECK_EQ(gate.snapshot().last_evaluate_age_ms, 250u);
    gate.noteEvaluate(2000);
    CHECK_EQ(gate.snapshot(2200).last_evaluate_age_ms, 200u);
}

TEST_CASE(fg_gate_summary_at_exit_if_never_evaluated) {
    FgGate gate;
    CHECK(!gate.snapshot().summary_emitted);
    gate.noteProcessExit(10);
    CHECK(gate.snapshot().summary_emitted);
    CHECK_EQ(gate.snapshot().summary_reason, "process_exit");
    CHECK(gate.snapshot().exit_written);
    CHECK_EQ(gate.snapshot().evaluates, 0u);
}
