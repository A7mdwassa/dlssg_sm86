#include "test_harness.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include "detours.h"
#endif

#include "proxy/ini_parse.h"
#include "proxy/ini_engines.h"
#include "proxy/runtime_request.h"
#include "proxy/file_hash.h"
#include "proxy/proxy_forward.h"
#include "proxy/loader/log.h"
#include "proxy/loader/arch_spoof.h"
#include "proxy/generated/version/proxy.h"
#include "proxy/generated/winmm/proxy.h"

extern "C" const wchar_t* DlssgProxy_Name() noexcept;
extern "C" int DlssgProxy_Role() noexcept;

using namespace dlssg;

TEST_CASE(proxy_ini_tokenizer_and_lookup) {
    const std::string text =
        "\xef\xbb\xbf; leading comment\r\n"
        "[General]\r\n"
        "Enabled = 1 \r\n"
        "UnknownKey=hello=world\r\n"
        "\r\n"
        "  ; indented comment\n"
        "[FrameGeneration]\n"
        "Engine=XeSS\n"
        "MaxGeneratedFrames=3\n";
    const auto parsed = ini::parse(text);
    CHECK(parsed.ok());
    CHECK_EQ(parsed.document.entries.size(), 4u);
    CHECK_EQ(*parsed.document.get("general", "enabled"), "1");
    CHECK_EQ(*parsed.document.get("GENERAL", "ENABLED"), "1");
    CHECK_EQ(*parsed.document.get("General", "UnknownKey"), "hello=world");
    CHECK(parsed.document.has("framegeneration", "engine"));
    CHECK(!parsed.document.has("frameGeneration", "missing"));
    CHECK(!parsed.document.get("general", "missing").has_value());
    CHECK_EQ(parsed.document.entriesIn("general").size(), 2u);
    CHECK(parsed.document.hasSection("FrameGeneration"));

    // Duplicate keys: the later occurrence wins (Windows profile lookup
    // semantics), while both lines remain in the parsed entry list.
    const auto duplicate = ini::parse("[A]\nX=1\nX=2\n");
    CHECK(duplicate.ok());
    CHECK_EQ(*duplicate.document.get("A", "X"), "2");
    CHECK_EQ(duplicate.document.entries.size(), 2u);

    const auto malformed = ini::parse("[General\nEnabled=1\nNoEquals\nKey=1\n[Bad] trailing\n");
    CHECK(!malformed.ok());
    CHECK(!malformed.errors.empty());
    CHECK(!malformed.document.has("", "Enabled"));
}

TEST_CASE(proxy_ini_typed_getters_are_strict) {
    const auto parsed = ini::parse(
        "[Test]\n"
        "Good=42\n"
        "Negative=-7\n"
        "Plus=+9\n"
        "Fraction=1.5\n"
        "Word=abc\n"
        "Empty=\n"
        "Spaced= 12 \n"
        "Bool1=1\n"
        "Bool0=0\n"
        "BoolBad=true\n"
        "Hex=0x10\n"
        "Huge=999999999999999999999999999\n");
    CHECK(parsed.ok());
    const auto& doc = parsed.document;

    CHECK_EQ(ini::getInt(doc, "Test", "Good").value, 42);
    CHECK_EQ(ini::getInt(doc, "Test", "Negative").value, -7);
    CHECK_EQ(ini::getInt(doc, "Test", "Plus").value, 9);
    CHECK_EQ(ini::getInt(doc, "Test", "Spaced").value, 12);
    CHECK_EQ(ini::getInt(doc, "Test", "Missing").status, ini::Status::Missing);
    for (const char* key : {"Fraction", "Word", "Empty", "Hex", "Huge"}) {
        const auto result = ini::getInt(doc, "Test", key);
        CHECK_EQ(result.status, ini::Status::Invalid);
        CHECK_EQ(result.reason, "not a whole number");
    }

    CHECK_EQ(ini::getBool(doc, "Test", "Bool1").value, true);
    CHECK_EQ(ini::getBool(doc, "Test", "Bool0").value, false);
    CHECK_EQ(ini::getBool(doc, "Test", "BoolBad").status, ini::Status::Invalid);
    CHECK_EQ(ini::getBool(doc, "Test", "BoolBad").reason, "not 0 or 1");
    CHECK_EQ(ini::getBool(doc, "Test", "Missing").status, ini::Status::Missing);

    const auto below = ini::getIntInRange(doc, "Test", "Negative", 0, 5);
    CHECK_EQ(below.status, ini::Status::Invalid);
    CHECK(below.reason.find("below the minimum of 0") != std::string::npos);
    const auto above = ini::inRange(ini::parseWholeText("6"), 0, 5, "a whole number from 0 to 5");
    CHECK_EQ(above.status, ini::Status::Invalid);
    CHECK(above.reason.find("above the maximum of 5") != std::string::npos);
    CHECK(above.reason.find("a whole number from 0 to 5") != std::string::npos);
    CHECK_EQ(ini::inRange(ini::parseWholeText("5"), 0, 5).status, ini::Status::Ok);
}

TEST_CASE(proxy_ini_engine_layout_and_ceilings) {
    using namespace dlssg::ini;
    CHECK_EQ(parseEngine("DLSS"), limits::Engine::Dlss);
    CHECK_EQ(parseEngine("xess"), limits::Engine::Xess);
    CHECK(!parseEngine("fsr").has_value());
    CHECK_EQ(engineName(limits::Engine::Dlss), "DLSS");
    CHECK_EQ(engineName(limits::Engine::Xess), "XeSS");
    CHECK_EQ(engineCeilingFrames(limits::Engine::Dlss), 5u);
    CHECK_EQ(engineCeilingFrames(limits::Engine::Xess), 3u);
    CHECK(!engineFrameCeilingExceeded(limits::Engine::Dlss, 5));
    CHECK(engineFrameCeilingExceeded(limits::Engine::Dlss, 6));
    CHECK(!engineFrameCeilingExceeded(limits::Engine::Xess, 3));
    CHECK(engineFrameCeilingExceeded(limits::Engine::Xess, 4));

    auto max = parseMaxGeneratedFramesText("5", limits::Engine::Dlss);
    CHECK(max.present);
    CHECK(max.valid);
    CHECK_EQ(max.value, 5u);
    CHECK(!max.exceeds_engine_ceiling);

    max = parseMaxGeneratedFramesText("4", limits::Engine::Xess);
    CHECK(!max.valid);
    CHECK(max.exceeds_engine_ceiling);
    CHECK_EQ(max.reason, "max_generated_frames_unsupported");

    max = parseMaxGeneratedFramesText("99", limits::Engine::Dlss);
    CHECK(!max.valid);
    CHECK(!max.exceeds_engine_ceiling);
    CHECK(max.reason.find("above the maximum of 5") != std::string::npos);

    max = parseMaxGeneratedFramesText("abc", limits::Engine::Dlss);
    CHECK(!max.valid);
    CHECK_EQ(max.reason, "not a whole number");

    const auto doc = parse("[FrameGeneration]\nMaxGeneratedFrames=3\n").document;
    const auto missing = readMaxGeneratedFrames(parse("[FrameGeneration]\n").document, limits::Engine::Dlss);
    CHECK(!missing.present);
    CHECK(missing.valid);
    CHECK_EQ(missing.value, 3u);
    CHECK_EQ(readMaxGeneratedFrames(doc, limits::Engine::Xess).value, 3u);

    const auto opt_ok = parseOptimizedText("2");
    CHECK_EQ(opt_ok.status, Status::Ok);
    CHECK_EQ(opt_ok.value, 2);
    const auto opt_bad = parseOptimizedText("7");
    CHECK_EQ(opt_bad.status, Status::Invalid);
    CHECK(opt_bad.reason.find("above the maximum of 3") != std::string::npos);
    CHECK_EQ(parseOptimizedText("x").status, Status::Invalid);

    const auto preset_auto = parsePresetText("Auto");
    CHECK(preset_auto.valid);
    CHECK(preset_auto.warning);
    CHECK_EQ(preset_auto.preset, 'A');
    const auto preset_b = parsePresetText("b");
    CHECK(preset_b.valid);
    CHECK(!preset_b.warning);
    CHECK_EQ(preset_b.preset, 'B');
    const auto preset_empty = parsePresetText("");
    CHECK(!preset_empty.valid);
    CHECK_EQ(parsePresetText("C").preset, 'C');

    CHECK_EQ(flowResolutionCode(FlowResolution::Coarse), 0x410u);
    CHECK_EQ(flowResolutionCode(FlowResolution::Middle), 0x408u);
    CHECK_EQ(flowResolutionCode(FlowResolution::Fine), 0x208u);
    CHECK_EQ(flowResolutionCode(FlowResolution::CoarseAt4K), 0x1410u);
    CHECK_EQ(parseFlowResolution("coarseat4k"), FlowResolution::CoarseAt4K);
    CHECK(!parseFlowResolution("Ultra").has_value());
    CHECK_EQ(parseUseHudless("Auto"), UseHudless::Auto);
    CHECK_EQ(parseUseHudless("0"), UseHudless::Off);
    CHECK_EQ(parseUseHudless("1"), UseHudless::Strict);
    CHECK(!parseUseHudless("yes").has_value());
}

TEST_CASE(proxy_ini_old_names_and_removed_keys) {
    using namespace dlssg::ini;

    // Old places are no longer read: warning beside the new key or with the
    // default value, configuration_invalid when alone with another value.
    auto doc = parse("[DLSSG]\nOptimized=1\n[FrameGeneration]\nOptimized=1\n").document;
    auto result = classifyOldKey(doc, "FrameGeneration", "Optimized");
    CHECK_EQ(result.status, OldKeyStatus::Warning);
    CHECK_EQ(result.replacement, "[DLSSG] Optimized");
    CHECK_EQ(result.default_value, "(no effect)");

    doc = parse("[FrameGeneration]\nOptimized=1\n").document;
    result = classifyOldKey(doc, "FrameGeneration", "Optimized");
    CHECK_EQ(result.status, OldKeyStatus::Invalid);
    CHECK_EQ(result.replacement, "[DLSSG] Optimized");

    doc = parse("[FrameGeneration]\nOptimized=0\n").document;
    CHECK_EQ(classifyOldKey(doc, "FrameGeneration", "Optimized").status,
             OldKeyStatus::Warning);

    doc = parse("[Compatibility]\nOptimizedKernels=2\n").document;
    result = classifyOldKey(doc, "Compatibility", "OptimizedKernels");
    CHECK_EQ(result.status, OldKeyStatus::Invalid);
    CHECK_EQ(result.replacement, "[DLSSG] Optimized");
    doc = parse("[Compatibility]\nOptimizedKernels=0\n").document;
    CHECK_EQ(classifyOldKey(doc, "Compatibility", "OptimizedKernels").status,
             OldKeyStatus::Warning);

    doc = parse("[Compatibility]\nPreset=B\n").document;
    result = classifyOldKey(doc, "Compatibility", "Preset");
    CHECK_EQ(result.status, OldKeyStatus::Invalid);
    CHECK_EQ(result.replacement, "[DLSSG] Preset");
    doc = parse("[DLSSG]\nPreset=A\n[Compatibility]\nPreset=B\n").document;
    CHECK_EQ(classifyOldKey(doc, "Compatibility", "Preset").status,
             OldKeyStatus::Warning);
    doc = parse("[Compatibility]\nPreset=Auto\n").document;
    CHECK_EQ(classifyOldKey(doc, "Compatibility", "Preset").status,
             OldKeyStatus::Warning);

    doc = parse("[Compatibility]\nImageApprox=1\n").document;
    result = classifyOldKey(doc, "Compatibility", "ImageApprox");
    CHECK_EQ(result.status, OldKeyStatus::Warning);
    CHECK_EQ(result.default_value, "(honoured)");
    doc = parse("[Compatibility]\nImageApprox=1\n[FrameGeneration]\nImageApprox=0\n").document;
    result = classifyOldKey(doc, "Compatibility", "ImageApprox");
    CHECK_EQ(result.status, OldKeyStatus::Warning);
    CHECK_EQ(result.default_value, "(ignored)");
    doc = parse("[Compatibility]\nImageApprox=maybe\n").document;
    CHECK_EQ(classifyOldKey(doc, "Compatibility", "ImageApprox").status,
             OldKeyStatus::Invalid);

    // Removed keys are ignored silently, never warning/error.
    for (const auto& [section, key] : std::vector<std::pair<const char*, const char*>>{
             {"Runtime", "CacheDirectory"},
             {"Backends", "Anything"},
             {"FrameGeneration", "SkipRepeatedRealCopy"},
             {"Compatibility", "AccelerateNewerGpus"},
             {"Compatibility", "SM75Family"},
             {"Logging", "DebugOutput"},
             {"Debug", "QueueTrace"},
             {"Debug", "CaptureSRFrames"},
             {"Debug", "CaptureSRAsyncCopy"},
             {"XeSSFG", "Runner"},
             {"SuperResolution", "Tier"},
             {"SuperResolution", "Int8"},
         }) {
        CHECK(isRemovedKey(section, key));
        const auto removedDoc = parse(std::string("[") + section + "]\n" + key + "=1\n").document;
        CHECK_EQ(classifyOldKey(removedDoc, section, key).status,
                 OldKeyStatus::Removed);
    }
    CHECK(!isRemovedKey("Runtime", "Path"));
    CHECK(!isRemovedKey("FrameGeneration", "MaxGeneratedFrames"));
}

TEST_CASE(proxy_ini_groups_and_effects) {
    using namespace dlssg::ini;
    CHECK_EQ(iniGroupOf("FrameGeneration", "MaxGeneratedFrames"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("General", "Enabled"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("DLSSG", "Optimized"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("XeSSFG", "FlowResolution"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("Compatibility", "Router"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("Runtime", "Mode"), FeatureGroup::FrameGeneration);
    CHECK_EQ(iniGroupOf("Runtime", "SRMode"), FeatureGroup::SuperResolution);
    CHECK_EQ(iniGroupOf("Runtime", "SRPath"), FeatureGroup::SuperResolution);
    CHECK_EQ(iniGroupOf("SuperResolution", "Mode"), FeatureGroup::SuperResolution);
    CHECK_EQ(iniGroupOf("RayReconstruction", "Mode"), FeatureGroup::RayReconstruction);
    CHECK_EQ(iniGroupOf("Runtime", "RRPath"), FeatureGroup::RayReconstruction);
    CHECK_EQ(iniGroupOf("Logging", "Level"), FeatureGroup::Logging);
    CHECK_EQ(iniGroupOf("Logging", "EvaluateEvery"), FeatureGroup::Logging);
    CHECK_EQ(iniGroupOf("Logging", "FrameTiming"), FeatureGroup::FrameTiming);
    CHECK_EQ(iniGroupOf("Logging", "CrashRecord"), FeatureGroup::CrashRecord);
    CHECK_EQ(iniGroupOf("Debug", "MfgProbe"), FeatureGroup::MfgProbe);
    CHECK_EQ(iniGroupOf("Debug", "Capture"), FeatureGroup::Capture);
    CHECK_EQ(iniGroupOf("Debug", "CaptureSR"), FeatureGroup::CaptureSr);
    CHECK_EQ(iniGroupOf("Debug", "CaptureRR"), FeatureGroup::CaptureSr);
    CHECK_EQ(iniGroupOf("Debug", "MarkerScale"), FeatureGroup::Marker);
    CHECK_EQ(iniGroupOf("Debug", "MarkGeneratedFrames"), FeatureGroup::Marker);
    CHECK_EQ(iniGroupOf("Unknown", "Key"), FeatureGroup::None);

    CHECK_EQ(iniDiagnosticOf("Logging", "FrameTiming"), "frame_timing");
    CHECK_EQ(iniDiagnosticOf("Logging", "CrashRecord"), "crash_record");
    CHECK_EQ(iniDiagnosticOf("Debug", "MfgProbe"), "mfg_probe");
    CHECK_EQ(iniDiagnosticOf("Debug", "CaptureSR"), "capture_sr");
    CHECK_EQ(iniDiagnosticOf("Debug", "Capture"), "capture");
    CHECK_EQ(iniDiagnosticOf("Debug", "MarkerScale"), "marker");
    CHECK_EQ(iniDiagnosticOf("General", "Enabled"), "");
    CHECK(iniInvalidEffect(FeatureGroup::FrameGeneration).find("frame generation is not enabled") != std::string_view::npos);
    CHECK(iniInvalidEffect(FeatureGroup::SuperResolution).find("super resolution is not enabled") != std::string_view::npos);
    CHECK(iniInvalidEffect(FeatureGroup::Logging).find("keeps its default") != std::string_view::npos);
    CHECK(iniInvalidEffect(FeatureGroup::Marker).find("diagnostic key is not applied") != std::string_view::npos);
    CHECK_EQ(iniInvalidEffect(FeatureGroup::None), "");
}

TEST_CASE(proxy_ini_engine_exclusivity_and_simulate_ampere) {
    using namespace dlssg::ini;
    CHECK(isDlssOnlyKey("DLSSG", "Optimized"));
    CHECK(isDlssOnlyKey("FrameGeneration", "CatmullRomWarp"));
    CHECK(isDlssOnlyKey("Compatibility", "KernelImage"));
    CHECK(isXessOnlyKey("XeSSFG", "FlowResolution"));
    CHECK(!isDlssOnlyKey("Compatibility", "SpoofArchToGame"));
    CHECK(!isXessOnlyKey("Compatibility", "SpoofArchValue"));
    CHECK(ignoredForEngine("XeSSFG", "FlowResolution", limits::Engine::Dlss));
    CHECK(!ignoredForEngine("DLSSG", "Optimized", limits::Engine::Dlss));
    CHECK(ignoredForEngine("DLSSG", "Optimized", limits::Engine::Xess));
    CHECK(!ignoredForEngine("Compatibility", "ForceSM86Route", limits::Engine::Xess));
    CHECK(!ignoredForEngine("Compatibility", "SpoofArchToGame", limits::Engine::Dlss));
    CHECK(ignoredReason(limits::Engine::Xess) == "ignored under Engine=XeSS");
    CHECK(!ignoredForEngineWithValue("XeSSFG", "Mode", "Quality",
                                     limits::Engine::Dlss));
    CHECK(ignoredForEngineWithValue("XeSSFG", "Mode", "Performance",
                                    limits::Engine::Dlss));
    CHECK(!ignoredForEngineWithValue("DLSSG", "Optimized", "1",
                                     limits::Engine::Xess));
    CHECK(ignoredForEngineWithValue("DLSSG", "Optimized", "3",
                                    limits::Engine::Xess));

    auto doc = parse("[Compatibility]\nSimulateAmpere=1\n").document;
    CHECK(validateSimulateAmpere(doc).has_value());
    doc = parse("[Compatibility]\nSimulateAmpere=1\nForceSM86Route=1\n").document;
    CHECK(!validateSimulateAmpere(doc).has_value());
    doc = parse("[Compatibility]\nSimulateAmpere=0\n").document;
    CHECK(!validateSimulateAmpere(doc).has_value());
    doc = parse("[Compatibility]\nSimulateAmpere=yes\nForceSM86Route=1\n").document;
    CHECK(validateSimulateAmpere(doc).has_value());
}

TEST_CASE(proxy_runtime_request_classification) {
    using namespace dlssg::runtimeRequest;
    auto c = classify("C:\\Games\\Game\\nvngx_dlssg.dll");
    CHECK_EQ(c.kind, Kind::FrameGeneration);
    CHECK_EQ(c.source, Source::GameDir);
    CHECK_EQ(c.leaf, "nvngx_dlssg.dll");
    CHECK(!c.ota_path);
    CHECK(c.interceptable());

    c = classify("nvngx_dlssg.dll");
    CHECK_EQ(c.source, Source::Other);
    CHECK_EQ(c.kind, Kind::FrameGeneration);

    c = classify("C:\\Games\\Game\\nvngx_dlss.dll");
    CHECK_EQ(c.kind, Kind::SuperResolution);
    c = classify("nvngx_dlssd.dll");
    CHECK_EQ(c.kind, Kind::RayReconstruction);
    CHECK_EQ(classify("NVNGX_DLSSD.DLL").kind, Kind::RayReconstruction);

    // NGX OTA model-store snippets have .bin leaves and live under models\dlssg.
    c = classify("C:\\ProgramData\\NVIDIA\\NGX\\models\\dlssg\\versions\\20318464\\files\\160_E658700.bin");
    CHECK_EQ(c.kind, Kind::FrameGeneration);
    CHECK_EQ(c.source, Source::NgxModelStore);
    CHECK(c.ota_path);
    CHECK(c.interceptable());
    c = classify("C:\\ProgramData\\NVIDIA\\NGX\\models\\dlss\\versions\\1\\files\\160_E658700.bin");
    CHECK_EQ(c.kind, Kind::SuperResolution);
    CHECK_EQ(c.source, Source::NgxModelStore);
    c = classify("C:\\ProgramData\\NVIDIA\\NGX\\models\\dlssd\\versions\\1\\files\\160_E658700.bin");
    CHECK_EQ(c.kind, Kind::RayReconstruction);
    c = classify("C:\\ProgramData\\NVIDIA\\NGX\\models\\sl_dlss_g_0\\sl.dlss_g.dll");
    CHECK_EQ(c.kind, Kind::Streamline);

    c = classify("C:\\Windows\\System32\\DriverStore\\FileRepository\\nv_dispi.inf_amd64_x\\nvngx_dlssg.dll");
    CHECK_EQ(c.kind, Kind::FrameGeneration);
    CHECK_EQ(c.source, Source::DriverStore);
    CHECK_EQ(classify("C:\\Windows\\System32\\nvapi64.dll").kind, Kind::Nvapi);

    c = classify("C:\\Games\\Game\\nvngx_dlssg.dll", kDontResolveDllReferences);
    CHECK(c.dont_resolve);
    CHECK(!c.datafile);
    CHECK(!c.interceptable());
    c = classify("nvngx_dlssg.dll", kLoadLibraryAsDatafile);
    CHECK(c.datafile);
    CHECK(!c.dont_resolve);
    CHECK(!c.interceptable());
    CHECK(classify("nvngx_dlssg.dll", kLoadLibraryAsImageResource).datafile);
    CHECK(classify("nvngx_dlssg.dll", kLoadLibraryAsDatafileExclusive).datafile);
    CHECK(!classify("game.exe").isComputeRequest());
}

TEST_CASE(proxy_runtime_request_decisions) {
    using namespace dlssg::runtimeRequest;
    const std::string_view expected = runtime::kDefaultRuntimeSha256;

    DecisionInput in;
    in.request = classify("nvngx_dlssg.dll");
    in.mode = RuntimeMode::Bundled;
    in.resolved_exists = true;
    in.sha256 = expected;
    auto d = decide(in);
    CHECK_EQ(d.action, Action::Substitute);
    CHECK_EQ(d.selected, SelectedSource::Bundled);
    CHECK_EQ(d.log_event, "runtime_redirect");
    CHECK_EQ(d.feature, "frame_generation");
    CHECK_EQ(d.expected_sha256, expected);
    CHECK(!d.game_runtime_used);

    in.resolved_exists = false;
    in.sha256 = {};
    d = decide(in);
    CHECK_EQ(d.action, Action::Refuse);
    CHECK_EQ(d.selected, SelectedSource::GameOwn);
    CHECK_EQ(d.log_event, "bundled_runtime_unavailable");
    CHECK_EQ(d.reason, "missing");

    in.resolved_exists = true;
    in.sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    d = decide(in);
    CHECK_EQ(d.action, Action::Refuse);
    CHECK_EQ(d.reason, "sha256_mismatch");
    CHECK_EQ(d.log_event, "bundled_runtime_unavailable");

    in.mode = RuntimeMode::External;
    d = decide(in);
    CHECK_EQ(d.action, Action::Refuse);
    CHECK_EQ(d.log_event, "external_runtime_rejected");
    CHECK_EQ(d.feature, "frame_generation");
    CHECK_EQ(d.expected_version, runtime::kDefaultRuntimeVersion);

    in.mode = RuntimeMode::Pinned;
    d = decide(in);
    CHECK_EQ(d.action, Action::Refuse);
    CHECK_EQ(d.log_event, "pinned_runtime_rejected");

    in.mode = RuntimeMode::External;
    in.sha256 = expected;
    d = decide(in);
    CHECK_EQ(d.action, Action::Substitute);
    CHECK_EQ(d.selected, SelectedSource::External);
    CHECK_EQ(d.log_event, "runtime_redirect");

    in.mode = RuntimeMode::Pinned;
    d = decide(in);
    CHECK_EQ(d.selected, SelectedSource::Pinned);

    // Flags that change loading semantics pass through for every mode.
    in.mode = RuntimeMode::Bundled;
    in.request = classify("nvngx_dlssg.dll", kDontResolveDllReferences);
    d = decide(in);
    CHECK_EQ(d.action, Action::PassThrough);
    CHECK_EQ(d.reason, "dont_resolve_dll_references");
    CHECK(!d.game_runtime_used);
    in.request = classify("nvngx_dlssg.dll", kLoadLibraryAsDatafile);
    d = decide(in);
    CHECK_EQ(d.action, Action::PassThrough);
    CHECK_EQ(d.reason, "datafile");

    // Super Resolution uses the SR event names and refuses a bad file.
    in.request = classify("nvngx_dlss.dll");
    in.sha256 = "bad";
    d = decide(in);
    CHECK_EQ(d.action, Action::Refuse);
    CHECK_EQ(d.log_event, "sr_runtime_unavailable");
    CHECK_EQ(d.feature, "super_resolution");
    in.mode = RuntimeMode::Pinned;
    in.request = classify("nvngx_dlss.dll");
    d = decide(in);
    CHECK_EQ(d.log_event, "sr_pinned_runtime_rejected");

    // RR Bundled failure keeps the game's own snippet (documented RR rule).
    in.mode = RuntimeMode::Bundled;
    in.request = classify("nvngx_dlssd.dll");
    in.resolved_exists = false;
    in.sha256 = {};
    d = decide(in);
    CHECK_EQ(d.action, Action::PassThrough);
    CHECK_EQ(d.log_event, "rr_runtime_unavailable");
    CHECK(d.game_runtime_used);

    // Non-compute requests are never intercepted.
    in.request = classify("nvapi64.dll");
    d = decide(in);
    CHECK_EQ(d.action, Action::PassThrough);
    CHECK_EQ(d.log_event, "");

    // Auto is removed: runs as Bundled with one warning.
    const auto modeAuto = parseRuntimeMode("Auto");
    CHECK(modeAuto.valid);
    CHECK(modeAuto.warning);
    CHECK_EQ(modeAuto.mode, RuntimeMode::Bundled);
    CHECK(!parseRuntimeMode("bogus").valid);
    CHECK_EQ(parseRuntimeMode(" external ").mode, RuntimeMode::External);
    CHECK_EQ(selectedSourceName(SelectedSource::GameOwn), "game_own");

    CHECK_EQ(knownRuntimeBySha(runtime::kDefaultRuntimeSha256)->version, "310.9.16.0");
    CHECK_EQ(knownRuntimeByVersion("310.9.1.0")->sha256, runtime::kDlssg3109.sha256);
    CHECK(!knownRuntimeByVersion("999.0.0.0").has_value());

    CHECK_EQ(fgPaths.runtime, "dlssg_sm86\\runtime\\nvngx_dlssg.dll");
    CHECK_EQ(fgPaths.backend, "dlssg_sm86\\backend\\sm86_backend.dll");
    CHECK_EQ(fgPaths.sr_runtime, "dlssg_sm86\\sr\\nvngx_dlss.dll");
    CHECK_EQ(fgPaths.rr_runtime, "dlssg_sm86\\rr\\nvngx_dlssd.dll");
    CHECK_EQ(resolveAgainst("C:\\Games\\X", "dlssg_sm86/runtime/nvngx_dlssg.dll"),
             "C:\\Games\\X\\dlssg_sm86\\runtime\\nvngx_dlssg.dll");
    CHECK_EQ(resolveAgainst("C:\\Games\\X\\", "C:\\Other\\file.dll"),
             "C:\\Other\\file.dll");
    CHECK(isAbsolutePath("\\\\server\\share\\file.dll"));
    CHECK(isAbsolutePath("/tmp/file.dll"));
    CHECK(!isAbsolutePath("relative\\file.dll"));
}

TEST_CASE(proxy_sha256_known_vectors_and_file_hash) {
    using namespace dlssg::proxy;
    CHECK_EQ(sha256Hex(""),
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(sha256Hex("abc"),
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
             "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK_EQ(sha256Hex("The quick brown fox jumps over the lazy dog"),
             "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");

    // Streaming one million 'a' bytes in uneven chunks.
    Sha256 streaming;
    std::string chunk(7919, 'a');
    std::size_t remaining = 1000000;
    while (remaining > 0) {
        const std::size_t take = remaining < chunk.size() ? remaining : chunk.size();
        streaming.update(chunk.data(), take);
        remaining -= take;
    }
    CHECK_EQ(toHex(streaming.finish()),
             "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // Every possible split point around the SHA-256 padding boundary.
    const std::string boundary = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ!";
    const std::string whole = sha256Hex(boundary);
    for (std::size_t split = 0; split <= boundary.size(); ++split) {
        Sha256 part;
        part.update(std::string_view(boundary).substr(0, split));
        part.update(std::string_view(boundary).substr(split));
        CHECK_EQ(toHex(part.finish()), whole);
    }

    const auto temp_dir = std::filesystem::temp_directory_path();
    const auto temp_file = temp_dir / "dlssg_sm86_proxy_hash_test.bin";
    {
        std::ofstream out(temp_file, std::ios::binary | std::ios::trunc);
        out << "abc";
    }
    const auto hashed = hashFile(temp_file.string());
    CHECK(hashed.ok);
    CHECK_EQ(hashed.bytes, 3u);
    CHECK_EQ(hashed.sha256,
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::filesystem::remove(temp_file);

    const auto missing = hashFile((temp_dir / "dlssg_sm86_definitely_missing_hash_test.bin").string());
    CHECK(!missing.ok);
    CHECK_EQ(missing.error, "cannot_open");
}

TEST_CASE(proxy_role_election_and_forwarder_resolution) {
    using namespace dlssg::proxy;
    CHECK_EQ(electRole(false), Role::Active);
    CHECK_EQ(electRole(true), Role::Standby);
    CHECK_EQ(roleValue(Role::Active), 1u);
    CHECK_EQ(roleValue(Role::Standby), 2u);
    CHECK_EQ(std::string_view(roleName(Role::Active)), "active");
    CHECK_EQ(std::string_view(roleName(Role::Standby)), "standby");

    // version.dll: 17 named system exports.
    AvailableExports version_available;
    for (const auto& spec : dlssg::proxy::generated::version::kSystemExports) {
        if (spec.name != nullptr) version_available.names.emplace_back(spec.name);
    }
    auto resolution = resolveForwarders(
        dlssg::proxy::generated::version::kSystemExports,
        dlssg::proxy::generated::version::kSystemExportCount,
        version_available);
    CHECK(resolution.complete());
    CHECK_EQ(resolution.resolved, 17u);
    CHECK_EQ(resolution.total(), 17u);

    // Remove one name: reported missing, never fatal.
    version_available.names.pop_back();
    resolution = resolveForwarders(
        dlssg::proxy::generated::version::kSystemExports,
        dlssg::proxy::generated::version::kSystemExportCount,
        version_available);
    CHECK(!resolution.complete());
    CHECK_EQ(resolution.resolved, 16u);
    CHECK_EQ(resolution.missing.size(), 1u);
    CHECK_EQ(std::string_view(resolution.missing[0].name), "VerQueryValueW");
    CHECK_EQ(missingNamesSummary(resolution), "VerQueryValueW");

    // winmm has one ordinal-only export (ordinal 2) plus 180 named exports.
    AvailableExports winmm_available;
    for (const auto& spec : dlssg::proxy::generated::winmm::kSystemExports) {
        if (spec.name != nullptr) winmm_available.names.emplace_back(spec.name);
    }
    winmm_available.ordinals.push_back(2);
    resolution = resolveForwarders(
        dlssg::proxy::generated::winmm::kSystemExports,
        dlssg::proxy::generated::winmm::kSystemExportCount, winmm_available);
    CHECK(resolution.complete());
    CHECK_EQ(resolution.resolved, 181u);

    winmm_available.ordinals.clear();
    resolution = resolveForwarders(
        dlssg::proxy::generated::winmm::kSystemExports,
        dlssg::proxy::generated::winmm::kSystemExportCount, winmm_available);
    CHECK_EQ(resolution.resolved, 180u);
    CHECK_EQ(resolution.missing.size(), 1u);
    CHECK_EQ(resolution.missing[0].ordinal, 2u);
    CHECK(resolution.missing[0].name.empty());
    CHECK_EQ(missingNamesSummary(resolution), "#2");

    CHECK(std::wstring_view(DlssgProxy_Name()) == L"version.dll");
    CHECK_EQ(DlssgProxy_Role(), 1);
#ifndef _WIN32
    CHECK(!loaderBuiltForWindows());
#else
    CHECK(loaderBuiltForWindows());
#endif
}

TEST_CASE(proxy_log_formatting_and_file_output) {
    using namespace dlssg::proxy::log;
    CHECK_EQ(levelLetter(Level::Off), '-');
    CHECK_EQ(levelLetter(Level::Error), 'E');
    CHECK_EQ(levelLetter(Level::Info), 'I');
    CHECK_EQ(levelLetter(Level::Trace), 'D');
    CHECK_EQ(std::string_view(levelName(Level::Trace)), "trace");

    CHECK_EQ(jsonEscape("a\"b\\c\n\t\x01"), "a\\\"b\\\\c\\n\\t\\u0001");
    CHECK_EQ(jsonStringField("key", "va\"lue"), "\"key\":\"va\\\"lue\"");
    CHECK_EQ(jsonBoolField("enabled", true), "\"enabled\":true");
    CHECK_EQ(jsonNumberField("status", -100), "\"status\":-100");

    const std::string line =
        formatLine("2026-10-22 14:03:11.482", 12345, "Cyberpunk2077.exe",
                   Level::Error, "configuration_invalid", "\"key\":\"x\"");
    CHECK_EQ(line,
             "2026-10-22 14:03:11.482  pid 12345  Cyberpunk2077.exe  E  "
             "{\"event\":\"configuration_invalid\",\"key\":\"x\"}");
    const std::string bare =
        formatLine("2026-10-22 14:03:11.482", 7, "game.exe", Level::Info,
                   "configuration");
    CHECK_EQ(bare,
             "2026-10-22 14:03:11.482  pid 7  game.exe  I  "
             "{\"event\":\"configuration\"}");

    const auto temp_dir =
        std::filesystem::temp_directory_path() / "dlssg_sm86_proxy_log_test";
    std::filesystem::remove_all(temp_dir);
    const std::string temp_dir_string = temp_dir.string();
    CHECK(std::filesystem::path(resolveLogDirectory(temp_dir_string, "logs")) ==
          temp_dir / "logs");

    Config config;
    config.level = Level::Trace;
    config.file = true;
    config.directory = "logs";
    config.proxy_dir = temp_dir_string;
    config.pid = 4242;
    config.exe = "test.exe";
    config.proxy_path = "C:\\Game\\version.dll";
    config.proxy_sha256 = "abc";
    config.version = "0.4.3-bugfix2";
    CHECK(init(config));
    CHECK(initialized());
    CHECK(std::filesystem::path(logFilePath()) ==
          temp_dir / "logs" / "dlssg_sm86.log");
    write(Level::Error, "configuration_invalid", "\"key\":\"x\"");
    write(Level::Trace, "qualified");
    write(Level::Trace, "filtered_after_shutdown");
    // Level filtering: at Info, Trace records are dropped.
    Config info_config = config;
    info_config.level = Level::Info;
    CHECK(init(info_config));
    write(Level::Trace, "should_not_appear");
    write(Level::Info, "configuration", "\"enabled\":true");
    shutdown();

    std::string content;
    {
        std::ifstream input(temp_dir / "logs" / "dlssg_sm86.log");
        content.assign((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
    }
    CHECK(content.find("{\"event\":\"log_session\"") != std::string::npos);
    CHECK(content.find("\"exe\":\"test.exe\"") != std::string::npos);
    CHECK(content.find("\"pid\":4242") != std::string::npos);
    CHECK(content.find("\"implementation\":\"dlssg_sm86-open-source\"") != std::string::npos);
    CHECK(content.find(" E  {\"event\":\"configuration_invalid\",\"key\":\"x\"}") !=
          std::string::npos);
    CHECK(content.find(" D  {\"event\":\"qualified\"}") != std::string::npos);
    CHECK(content.find("should_not_appear") == std::string::npos);
    CHECK(content.find(" I  {\"event\":\"configuration\",\"enabled\":true}") !=
          std::string::npos);
    std::filesystem::remove_all(temp_dir);
}

TEST_CASE(proxy_arch_spoof_delayed_log_and_fields) {
    using namespace dlssg::proxy::arch_spoof;
    CHECK_EQ(kNvapiGpuGetArchInfoInterfaceId, 0xD8265D24u);
    CHECK_EQ(std::string_view(triggerName(Trigger::DllMain)), "dllmain");
    CHECK_EQ(std::string_view(triggerName(Trigger::NvapiLoad)), "nvapi_load");
    CHECK_EQ(std::string_view(triggerName(Trigger::DependencyLoad)),
             "dependency_load");
    CHECK_EQ(std::string_view(triggerName(Trigger::Settings)), "settings");
    CHECK_EQ(std::string_view(triggerName(Trigger::Backend)), "backend");
    CHECK(isEarlyTrigger(Trigger::DllMain));
    CHECK(isEarlyTrigger(Trigger::NvapiLoad));
    CHECK(isEarlyTrigger(Trigger::DependencyLoad));
    CHECK(!isEarlyTrigger(Trigger::Settings));
    CHECK(!isEarlyTrigger(Trigger::Backend));

    // Nothing drains before the full settings parse.
    DelayedLog queue;
    queue.push(true, "arch_spoof_installed", "\"trigger\":\"dllmain\"", 2);
    queue.push(false, "arch_spoof_disabled", "\"redirect_installed\":false", 1);
    CHECK_EQ(queue.pending(), 2u);
    CHECK(queue.drain().empty());
    queue.setSettingsParsed();
    auto drained = queue.drain();
    CHECK_EQ(drained.size(), 1u);
    CHECK_EQ(drained[0].event, "arch_spoof_disabled");
    CHECK_EQ(drained[0].level, 1);
    CHECK_EQ(queue.pending(), 1u);
    queue.releaseAutomatic();
    drained = queue.drain();
    CHECK_EQ(drained.size(), 1u);
    CHECK_EQ(drained[0].event, "arch_spoof_installed");
    CHECK(drained[0].automatic);
    CHECK(queue.empty());

    // Automatic records keep their original order on release.
    DelayedLog ordered;
    ordered.push(true, "arch_spoof_installed", {}, 2);
    ordered.push(true, "arch_spoof_applied", {}, 2);
    ordered.push(true, "arch_spoof_inert", {}, 2);
    ordered.setSettingsParsed();
    CHECK(ordered.drain().empty());
    ordered.releaseAutomatic();
    const auto records = ordered.drain();
    CHECK_EQ(records.size(), 3u);
    CHECK_EQ(records[0].event, "arch_spoof_installed");
    CHECK_EQ(records[1].event, "arch_spoof_applied");
    CHECK_EQ(records[2].event, "arch_spoof_inert");

    // releaseRecords policy from common/spoof_policy.h.
    dlssg::spoof::Policy automatic_policy; // install=true, automatic=true
    CHECK(!dlssg::spoof::releaseRecords(automatic_policy, false, true));
    CHECK(!dlssg::spoof::releaseRecords(automatic_policy, true, false));
    CHECK(dlssg::spoof::releaseRecords(automatic_policy, true, true));
    dlssg::spoof::Policy explicit_policy = automatic_policy;
    explicit_policy.automatic = false;
    CHECK(dlssg::spoof::releaseRecords(explicit_policy, false, false));
    explicit_policy.install = false;
    CHECK(!dlssg::spoof::releaseRecords(explicit_policy, true, true));

    const std::string installed =
        installedFields(Trigger::DllMain, true, dlssg::spoof::ArchSpoofValue::Auto);
    CHECK(installed.find("\"trigger\":\"dllmain\"") != std::string::npos);
    CHECK(installed.find("\"default\":true") != std::string::npos);
    CHECK(installed.find("\"spoof_arch_value\":\"auto\"") != std::string::npos);
    CHECK(installed.find("\"reported_arch_turing\":432") != std::string::npos);
    CHECK(installed.find("\"reported_arch_ampere\":400") != std::string::npos);
    CHECK(installed.find("\"excluded_modules\"") != std::string::npos);
    const std::string applied =
        appliedFields("C:\\Game\\sl.dlss_g.dll", 0x1234, 0x170, 0x190);
    CHECK(applied.find("\"path\":\"C:\\\\Game\\\\sl.dlss_g.dll\"") != std::string::npos);
    CHECK(applied.find("\"offset\":4660") != std::string::npos);
    CHECK(applied.find("\"real_arch\":368") != std::string::npos);
    CHECK(applied.find("\"reported_arch\":400") != std::string::npos);
    const std::string inert = inertFields(0x190);
    CHECK(inert.find("\"real_arch\":400") != std::string::npos);
    CHECK(inert.find("\"rewritten_archs\":[432,400]") != std::string::npos);

    dlssg::spoof::Peek peek;
    peek.enabled = true;
    peek.install_spoof = true;
    peek.explicit_spoof_key = false;
    peek.value = dlssg::spoof::ArchSpoofValue::Auto;
    const std::string mismatch =
        mismatchFields(peek, false, true, dlssg::spoof::ArchSpoofValue::Ada);
    CHECK(mismatch.find("\"peek\":{") != std::string::npos);
    CHECK(mismatch.find("\"parsed\":{") != std::string::npos);
    CHECK(mismatch.find("\"value\":\"ada\"") != std::string::npos);
    CHECK(mismatch.find("\"reason\":") != std::string::npos);
}

#ifdef _WIN32
TEST_CASE(proxy_windows_utf8_log_and_hash_paths) {
    const std::string base = std::filesystem::temp_directory_path().string();
    // UTF-8 bytes for "测试" inside an otherwise ASCII temp path.
    const std::string utf8_dir =
        base + "\\dlssg_utf8_\\xe6\\xb5\\x8b\\xe8\\xaf\\x95";
    std::error_code ec;
    std::filesystem::remove_all(utf8_dir, ec);

    dlssg::proxy::log::Config config;
    config.proxy_dir = utf8_dir;
    config.directory = "logs\\sub";
    config.exe = "utf8_test.exe";
    config.pid = 9001;
    CHECK(dlssg::proxy::log::init(config));
    dlssg::proxy::log::write(dlssg::proxy::log::Level::Info, "configuration");
    const std::string path = dlssg::proxy::log::logFilePath();
    const auto hashed = dlssg::proxy::hashFile(path);
    CHECK(hashed.ok);
    CHECK(hashed.bytes > 0);
    CHECK(hashed.sha256.size() == 64);
    dlssg::proxy::log::shutdown();
    std::filesystem::remove_all(utf8_dir, ec);
}

TEST_CASE(proxy_windows_unrelated_loadlibrary_does_not_abort) {
    // Optional integration fixture: built by build_windows_artifacts_msvc_wine.sh.
    HMODULE proxy = LoadLibraryW(L"proxies\\version.dll");
    if (proxy == nullptr) return;
    // This call used to initialize settings + hash the proxy under the loader
    // lock and abort with an unhandled std::system_error before the game booted.
    HMODULE missing = LoadLibraryW(L"dlssg_repro_missing_module_xyz.dll");
    CHECK(missing == nullptr);
    HMODULE known = LoadLibraryW(L"kernel32.dll");
    CHECK(known != nullptr);
    // Keep proxy pinned for the remainder of the process; the loader does not
    // unpatch Detours on process detach.
}

namespace {

using GetModuleHandleWFn = HMODULE(WINAPI*)(LPCWSTR);
GetModuleHandleWFn g_realGetModuleHandleW_forHookTest = nullptr;

HMODULE WINAPI hookedGetModuleHandleW_forHookTest(LPCWSTR name) {
    if (name != nullptr && _wcsicmp(name, L"nvngx_dlssg.dll") == 0) {
        // Simulates OptiScaler's kernel32 GetModuleHandleW hook, which lazily
        // loads the DLSS-G runtime through LoadLibraryW.
        return LoadLibraryW(L"dlssg_missing\\nvngx_dlssg.dll");
    }
    return g_realGetModuleHandleW_forHookTest(name);
}

} // namespace

TEST_CASE(proxy_windows_loadlibrary_hook_does_not_reenter_getmodulehandlew) {
    HMODULE proxy = LoadLibraryW(L"proxies\\version.dll");
    if (proxy == nullptr) return;

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC target = kernel32 != nullptr ? GetProcAddress(kernel32, "GetModuleHandleW") : nullptr;
    if (target == nullptr) return;

    g_realGetModuleHandleW_forHookTest = reinterpret_cast<GetModuleHandleWFn>(target);
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    LONG attachStatus = DetourAttach(reinterpret_cast<PVOID*>(&g_realGetModuleHandleW_forHookTest),
                                     reinterpret_cast<PVOID>(hookedGetModuleHandleW_forHookTest));
    CHECK_EQ(attachStatus, 0L);
    LONG commitStatus = DetourTransactionCommit();
    CHECK_EQ(commitStatus, 0L);

    // Before the fix this recursed between the proxy's LoadLibraryW hook and
    // the simulated GetModuleHandleW hook until STATUS_STACK_OVERFLOW.
    HMODULE result = LoadLibraryW(L"dlssg_missing\\nvngx_dlssg.dll");
    CHECK(result == nullptr);

    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    DetourDetach(reinterpret_cast<PVOID*>(&g_realGetModuleHandleW_forHookTest),
                 reinterpret_cast<PVOID>(hookedGetModuleHandleW_forHookTest));
    DetourTransactionCommit();
}
#endif
