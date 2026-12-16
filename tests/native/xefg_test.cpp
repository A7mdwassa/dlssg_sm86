#include "test_harness.h"

#include <string>
#include <unordered_set>

#include "backend/xefg/xefg_descriptors.h"
#include "backend/xefg/xefg_engine.h"
#include "backend/xefg/xefg_handles.h"
#include "backend/xefg/xefg_images.h"
#include "backend/xefg/xefg_limits.h"
#include "backend/xefg/xefg_m15_routes.h"

using namespace dlssg::xefg;

TEST_CASE(xefg_model_selection_and_ceiling) {
    auto d = modelFor(1);
    CHECK(d.valid);
    CHECK_EQ(d.model, Model::Model18);
    CHECK_EQ(d.max_generated_frames, 1u);
    CHECK_EQ(d.reason, "single_generated_frame");

    d = modelFor(2);
    CHECK(d.valid);
    CHECK_EQ(d.model, Model::Model15);
    CHECK_EQ(d.max_generated_frames, 2u);
    CHECK_EQ(d.reason, "multi_frame");

    d = modelFor(3);
    CHECK(d.valid);
    CHECK_EQ(d.model, Model::Model15);
    CHECK_EQ(d.max_generated_frames, 3u);

    d = modelFor(0);
    CHECK(d.valid);
    CHECK_EQ(d.model, Model::Model15);
    CHECK_EQ(d.max_generated_frames, 3u);
    CHECK_EQ(d.reason, "runtime_count");

    d = modelFor(4);
    CHECK(!d.valid);
    CHECK_EQ(d.reason, "max_generated_frames_unsupported");

    d = modelFor(3, false);
    CHECK(!d.valid);
    CHECK_EQ(d.reason, "XeSS engine not built");

    CHECK(usesModel15ForTwoX(2));
    CHECK(usesModel15ForTwoX(3));
    CHECK(!usesModel15ForTwoX(1));
    CHECK_EQ(kMaxGeneratedFrames, 3u);
    CHECK_EQ(std::string_view(modelName(Model::Model18)), "model18");
    CHECK_EQ(std::string_view(modelName(Model::Model15)), "model15");
}

TEST_CASE(xefg_synthetic_handles_below_optiscaler_threshold) {
    SyntheticHandleTable table;
    std::unordered_set<uint32_t> ids;
    for (int i = 0; i < 1000; ++i) {
        const uint32_t id = table.allocate();
        CHECK(id != 0);
        CHECK(id < kOptiScalerHandleThreshold);
        CHECK(ids.insert(id).second);
        CHECK(table.contains(id));
    }
    CHECK_EQ(table.liveCount(), 1000u);
    CHECK(table.release(*ids.begin()));
    CHECK(!table.contains(*ids.begin()));
    CHECK_EQ(table.liveCount(), 999u);
    table.reset();
    CHECK_EQ(table.liveCount(), 0u);
    // Allocation after release still stays below the threshold.
    const uint32_t id = table.allocate();
    CHECK(id >= kFirstSyntheticHandle);
    CHECK(id < kOptiScalerHandleThreshold);
}

TEST_CASE(xefg_image_variant_selection) {
    CHECK_EQ(chooseVariant(75, false, false), ImageVariant::Cubin75);
    CHECK_EQ(chooseVariant(86, false, false), ImageVariant::Cubin86);
    CHECK_EQ(chooseVariant(89, false, false), ImageVariant::SharedPtx);
    CHECK_EQ(chooseVariant(89, true, true), ImageVariant::SharedPtx);
    CHECK_EQ(chooseVariant(100, true, true), ImageVariant::BlackwellPtx);
    CHECK_EQ(chooseVariant(100, false, true), ImageVariant::SharedPtx);
    CHECK_EQ(chooseVariant(100, true, false), ImageVariant::SharedPtx);
    CHECK_EQ(chooseVariant(120, true, true), ImageVariant::BlackwellPtx);

    CHECK_EQ(variantSuffix(ImageVariant::Cubin75), "_75");
    CHECK_EQ(variantSuffix(ImageVariant::Cubin86), "_86");
    CHECK_EQ(variantSuffix(ImageVariant::BlackwellPtx), "_BW");
    CHECK_EQ(variantSuffix(ImageVariant::SharedPtx), "_PTX");
    CHECK_EQ(variantSuffix(ImageVariant::Original), "");
    CHECK_EQ(resourceNameFor("c3d_s1a", ImageVariant::Cubin86), "c3d_s1a_86");
    CHECK_EQ(resourceNameFor("c3d_s1a", ImageVariant::Original), "c3d_s1a");
    CHECK(isPtxVariant(ImageVariant::BlackwellPtx));
    CHECK(isPtxVariant(ImageVariant::SharedPtx));
    CHECK(!isPtxVariant(ImageVariant::Cubin86));
}

TEST_CASE(xefg_dispatch_routes_model18_and_model15) {
    CHECK_EQ(routeForDispatch(Model::Model18, "D2", 86), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D10", 86), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D22", 86), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D23", 86), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D24", 89), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model18, "D24", 120), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D25", 89), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model18, "D25", 120), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D38", 86, false), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model18, "D38", 86, true), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model18, "D3", 86), ExecRoute::Cuda);

    for (const char* dxil : {"D03", "D13", "D14", "D15", "D16", "D17", "D27", "D31"}) {
        CHECK_EQ(routeForDispatch(Model::Model15, dxil, 86), ExecRoute::Dxil);
    }
    CHECK_EQ(routeForDispatch(Model::Model15, "D01", 86), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model15, "D28", 86), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model15, "D02", 86), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model15, "D02", 120), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model15, "D30", 86), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model15, "D30", 120), ExecRoute::Dxil);
    CHECK_EQ(routeForDispatch(Model::Model15, "D29", 86), ExecRoute::Cuda);
    CHECK_EQ(routeForDispatch(Model::Model15, "D29", 120), ExecRoute::Dxil);
    CHECK_EQ(routeName(ExecRoute::Dxil), "dxil");
    CHECK_EQ(routeName(ExecRoute::Cuda), "cuda");
    CHECK(isModel15OwnCudaDispatch("D02"));
    CHECK(isModel15OwnCudaDispatch("D28"));
    CHECK(!isModel15OwnCudaDispatch("D03"));
}

TEST_CASE(xefg_install_and_veto_rules) {
    Config cfg;
    cfg.pack_loaded = true;
    cfg.manifest18_ok = true;
    cfg.manifest15_ok = true;
    cfg.max_generated_frames = 3;
    auto r = installXefg(cfg);
    CHECK(r.ok);
    CHECK_EQ(r.model.model, Model::Model15);
    CHECK(r.no_fallback_to_dlss);
    CHECK_EQ(r.resolved_flow, FlowResolution::Middle);

    cfg.engine_built = false;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "XeSS engine not built");

    cfg = Config{};
    cfg.engine_built = true;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "xefg_unavailable");

    cfg.pack_loaded = true;
    cfg.perf_manifest_ok = false;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "perf_pack_missing");

    cfg.perf_manifest_ok = true;
    cfg.max_generated_frames = 4;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "max_generated_frames_unsupported");

    cfg.max_generated_frames = 1;
    cfg.manifest18_ok = false;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "model18_missing");

    cfg.manifest18_ok = true;
    r = installXefg(cfg);
    CHECK(r.ok);
    CHECK_EQ(r.model.model, Model::Model18);

    cfg.max_generated_frames = 3;
    cfg.manifest15_ok = false;
    r = installXefg(cfg);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "model15_missing");

    cfg.manifest15_ok = true;
    cfg.flow_resolution = FlowResolution::CoarseAt4K;
    cfg.output_width = 3840;
    cfg.output_height = 2160;
    r = installXefg(cfg);
    CHECK(r.ok);
    CHECK_EQ(r.resolved_flow, FlowResolution::Coarse);
    cfg.output_height = 1080;
    r = installXefg(cfg);
    CHECK_EQ(r.resolved_flow, FlowResolution::Middle);
    CHECK_EQ(resolveFlowForOutput(FlowResolution::Fine, 3840, 2160), FlowResolution::Fine);

    CHECK(usesFullFrameWithUi(UseHudless::Auto));
    CHECK(usesFullFrameWithUi(UseHudless::Off));
    CHECK(!usesFullFrameWithUi(UseHudless::Strict));
    CHECK_EQ(std::string_view(flowResolutionName(FlowResolution::CoarseAt4K)), "CoarseAt4K");
    CHECK_EQ(std::string_view(useHudlessName(UseHudless::Auto)), "Auto");
    CHECK_EQ(std::string_view(modeName(Mode::Performance)), "Performance");

    CHECK(isAcceptedBackbufferFormat(kDxgiFormatR8G8B8A8Unorm));
    CHECK(isAcceptedBackbufferFormat(kDxgiFormatB8G8R8A8Unorm));
    CHECK(isAcceptedBackbufferFormat(kDxgiFormatR10G10B10A2Unorm));
    CHECK(isAcceptedBackbufferFormat(kDxgiFormatR8G8B8A8Typeless));
    CHECK(isAcceptedBackbufferFormat(kDxgiFormatB8G8R8A8Typeless));
    CHECK(isAcceptedBackbufferFormat(kDxgiFormatR10G10B10A2Typeless));
    CHECK(!isAcceptedBackbufferFormat(2));
    CHECK(!isAcceptedBackbufferFormat(10));

    auto veto = vetoCreate(cfg, kDxgiFormatR8G8B8A8Unorm, false, true, false);
    CHECK(!veto.veto);
    veto = vetoCreate(cfg, 2, true, true, false);
    CHECK(veto.veto);
    CHECK_EQ(veto.reason, "xefg_unsupported_format");
    cfg.use_hudless = UseHudless::Strict;
    veto = vetoCreate(cfg, kDxgiFormatR8G8B8A8Unorm, false, true, false);
    CHECK(veto.veto);
    CHECK_EQ(veto.reason, "xefg_hudless_missing");
    veto = vetoCreate(cfg, kDxgiFormatR8G8B8A8Unorm, true, true, true);
    CHECK(!veto.veto);
    cfg.pack_loaded = false;
    veto = vetoCreate(cfg, kDxgiFormatR8G8B8A8Unorm, true, true, false);
    CHECK(veto.veto);
    CHECK_EQ(veto.reason, "xefg_unavailable");
}

TEST_CASE(xefg_generated_descriptors_consistency) {
    const auto manifests_span = manifests();
    CHECK_EQ(manifests_span.size(), 3u);
    CHECK_EQ(std::string_view(manifests_span[0].resource), "MANIFEST");
    CHECK_EQ(std::string_view(manifests_span[1].resource), "MANIFEST_PERF");
    CHECK_EQ(std::string_view(manifests_span[2].resource), "MANIFEST15");
    CHECK_EQ(manifests_span[0].files, 361u);
    CHECK_EQ(manifests_span[1].files, 54u);
    CHECK_EQ(manifests_span[2].files, 230u);

    CHECK_EQ(weightAssets().size(), 208u); // 96 model18 + 108 model15 + 4 perf
    CHECK_EQ(cudaAssets().size(), 323u);   // 204 + 69 + 50
    CHECK(graphDispatches().size() > 90u);
    CHECK_EQ(bwImageCount(18), 21u);
    CHECK_EQ(bwImageCount(15), 9u);

    const XefgAsset* asset = findAsset("C3D_S1A_86", 18);
    CHECK(asset != nullptr);
    CHECK_EQ(asset->bytes, 16176u);
    CHECK_EQ(asset->model, 18u);
    CHECK(findAsset("c3d_s1a_86", 18) == asset);
    CHECK(findAsset("missing", 18) == nullptr);

    const XefgAsset* cubin86 = findCudaImage("c3d_s1a", ImageVariant::Cubin86, 18);
    CHECK(cubin86 != nullptr);
    CHECK(findCudaImage("c3d_s1a", ImageVariant::BlackwellPtx, 18) != nullptr);
    CHECK(findCudaImage("c3d_s1a", ImageVariant::Cubin75, 18) != nullptr);
    CHECK(findCudaImage("c3d_s1a", ImageVariant::SharedPtx, 18) != nullptr);
    CHECK(findCudaImage("c3d_s1a", ImageVariant::Cubin86, 15) == nullptr);

    CHECK_EQ(shadersForModel(18).size(), 61u);
    CHECK_EQ(shadersForModel(15).size(), 53u);
    CHECK(shadersForModel(18)[0].name != nullptr);
    CHECK_EQ(shadersForModel(18)[0].name, std::string_view("cs_08D9E47C405F0516"));

    bool saw_blackwell_dispatch = false;
    for (const auto& d : graphDispatches()) {
        if (d.has_bw) saw_blackwell_dispatch = true;
        CHECK(d.index < graphDispatches().size());
        CHECK(d.model_mask != 0);
        CHECK(d.base_name != nullptr);
        CHECK(d.base_name[0] != '\0');
    }
    CHECK(saw_blackwell_dispatch);
}
