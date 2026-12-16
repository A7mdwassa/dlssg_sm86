#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/frame_limits.h"
#include "ini_parse.h"
#include "runtime_request.h"

// INI layout and cross-key rules for the two frame-generation engines.
// Pure logic only: the Win32 loader reads the file and logs the results.

namespace dlssg::ini {

using limits::Engine;

inline constexpr std::string_view engineName(Engine engine) noexcept {
    return engine == Engine::Xess ? "XeSS" : "DLSS";
}

inline constexpr uint32_t engineCeilingFrames(Engine engine) noexcept {
    return limits::ceilingFor(engine);
}

inline constexpr bool engineFrameCeilingExceeded(Engine engine,
                                                 uint32_t frames) noexcept {
    return frames > limits::ceilingFor(engine);
}

inline std::optional<Engine> parseEngine(std::string_view raw) {
    const std::string value = lowerAscii(trimAscii(raw));
    if (value == "dlss") return Engine::Dlss;
    if (value == "xess") return Engine::Xess;
    return std::nullopt;
}

enum class FeatureGroup : uint8_t {
    None = 0,
    FrameGeneration,
    SuperResolution,
    RayReconstruction,
    Logging,
    Debug,
    Marker,
    Capture,
    CaptureSr,
    FrameTiming,
    CrashRecord,
    MfgProbe,
};

inline FeatureGroup iniGroupOf(std::string_view section,
                               std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));

    if (s == "logging") {
        if (k == "frametiming") return FeatureGroup::FrameTiming;
        if (k == "crashrecord") return FeatureGroup::CrashRecord;
        if (k == "level" || k == "file" || k == "directory" ||
            k == "evaluateevery") {
            return FeatureGroup::Logging;
        }
        return FeatureGroup::Debug;
    }
    if (s == "debug") {
        if (k == "mfgprobe") return FeatureGroup::MfgProbe;
        if (k.rfind("capturesr", 0) == 0 || k.rfind("capturerr", 0) == 0 ||
            k == "capturerr") {
            return FeatureGroup::CaptureSr;
        }
        if (k.rfind("capture", 0) == 0) return FeatureGroup::Capture;
        if (k == "markgeneratedframes" || k.rfind("marker", 0) == 0 ||
            k == "debughud") {
            return FeatureGroup::Marker;
        }
        return FeatureGroup::Debug;
    }
    if (s == "superresolution") return FeatureGroup::SuperResolution;
    if (s == "rayreconstruction") return FeatureGroup::RayReconstruction;
    if (s == "runtime") {
        if (k == "srmode" || k == "srpath") return FeatureGroup::SuperResolution;
        if (k == "rrmode" || k == "rrpath") return FeatureGroup::RayReconstruction;
        return FeatureGroup::FrameGeneration;
    }
    if (s == "general" || s == "framegeneration" || s == "dlssg" ||
        s == "xessfg" || s == "compatibility" || s == "backends") {
        return FeatureGroup::FrameGeneration;
    }
    return FeatureGroup::None;
}

inline std::string_view iniDiagnosticOf(std::string_view section,
                                        std::string_view key) {
    switch (iniGroupOf(section, key)) {
        case FeatureGroup::FrameTiming: return "frame_timing";
        case FeatureGroup::CrashRecord: return "crash_record";
        case FeatureGroup::MfgProbe: return "mfg_probe";
        case FeatureGroup::CaptureSr: return "capture_sr";
        case FeatureGroup::Capture: return "capture";
        case FeatureGroup::Marker: return "marker";
        case FeatureGroup::Logging: return "logging";
        case FeatureGroup::Debug: return "debug";
        default: return "";
    }
}

inline std::string_view iniInvalidEffect(FeatureGroup group) noexcept {
    switch (group) {
        case FeatureGroup::FrameGeneration:
            return "frame generation is not enabled (as [General] Enabled=0): the game's own nvngx_dlssg.dll request is forwarded unchanged; fix this value to turn it on";
        case FeatureGroup::SuperResolution:
            return "super resolution is not enabled (as [SuperResolution] Mode=Off); fix this value to turn it on";
        case FeatureGroup::RayReconstruction:
            return "ray reconstruction is not enabled (as [RayReconstruction] Mode=Off); fix this value to turn it on";
        case FeatureGroup::Logging:
            return "this logging key keeps its default, because it governs the log that carries this record; everything else is unaffected";
        case FeatureGroup::Debug:
        case FeatureGroup::Marker:
        case FeatureGroup::Capture:
        case FeatureGroup::CaptureSr:
        case FeatureGroup::FrameTiming:
        case FeatureGroup::CrashRecord:
        case FeatureGroup::MfgProbe:
            return "this diagnostic key is not applied; everything else is unaffected";
        case FeatureGroup::None:
            return "";
    }
    return "";
}

inline std::string_view iniInvalidEffect(std::string_view section,
                                         std::string_view key) {
    return iniInvalidEffect(iniGroupOf(section, key));
}

inline bool isDlssOnlyKey(std::string_view section, std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));
    if (s == "dlssg") return true;
    if (s == "framegeneration") {
        return k == "catmullromwarp" || k == "imageapprox" ||
               k == "imageapproxmask" || k == "optimized";
    }
    if (s == "compatibility") {
        return k == "kernelimage" || k == "router" || k == "disablefusions" ||
               k == "imagepatches" || k == "imageapprox" ||
               k == "optimizedkernels" || k == "preset";
    }
    return false;
}

inline bool isXessOnlyKey(std::string_view section, std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));
    return s == "xessfg" && (k == "flowresolution" || k == "usehudless" ||
                             k == "mode");
}

inline bool ignoredForEngine(std::string_view section, std::string_view key,
                             Engine engine) {
    if (engine == Engine::Dlss) return isXessOnlyKey(section, key);
    return isDlssOnlyKey(section, key);
}

// Factory / effective-default value of a key belonging to one engine. A key
// of the other engine only produces `ignored under Engine=...` when it differs
// from this value (the factory INI therefore logs no warning under either
// engine). An absent value uses its default; an explicit unrecognised value is
// treated as non-factory so it still warns.
inline std::string_view factoryValueForOtherEngineKey(std::string_view section,
                                                      std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));
    if (s == "dlssg") {
        if (k == "optimized") return "1";
        if (k == "preset") return "A";
        if (k == "mode") return "Quality";
    }
    if (s == "xessfg") {
        if (k == "mode") return "Quality";
        if (k == "flowresolution") return "Middle";
        if (k == "usehudless") return "Auto";
    }
    if (s == "framegeneration") {
        if (k == "catmullromwarp") return "0";
        if (k == "imageapprox") return "0";
    }
    if (s == "compatibility") {
        if (k == "kernelimage") return "Auto";
        if (k == "router") return "Auto";
        if (k == "disablefusions") return "0";
        if (k == "imagepatches") return "1";
        if (k == "imageapprox") return "0";
    }
    return "";
}

inline bool ignoredForEngineWithValue(std::string_view section,
                                      std::string_view key,
                                      std::string_view value, Engine engine) {
    if (!ignoredForEngine(section, key, engine)) return false;
    const std::string actual = lowerAscii(trimAscii(value));
    const std::string expected =
        lowerAscii(trimAscii(factoryValueForOtherEngineKey(section, key)));
    if (expected.empty()) return true;
    if (actual == expected) return false;
    if (key == "useHudless" && actual == "0" && expected == "auto") return false;
    return true;
}

inline std::string ignoredReason(Engine engine) {
    return std::string("ignored under Engine=") + std::string(engineName(engine));
}

inline bool isRemovedKey(std::string_view section, std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));
    if (s == "backends") return true;
    if (s == "runtime") return k == "cachedirectory";
    if (s == "framegeneration") return k == "skiprepeatedrealcopy";
    if (s == "compatibility") {
        return k == "acceleratenewergpus" || k == "hardwarebilinear" ||
               k == "launchchains" || k == "plainvariant" ||
               k == "chainblock0" || k == "sm75family";
    }
    if (s == "logging") return k == "debugoutput";
    if (s == "debug") {
        return k == "queuetrace" || k == "ngxlog" || k == "ngxloglevel" ||
               k == "captureinputs" || k == "captureoutputs" ||
               k == "capture" "ring" "slots" || k == "capturevrammb" ||
               k == "capturesrframes" || k == "capturesrskip" ||
               k == "capturesrringslots" || k == "capturesrmemorymb" ||
               k == "capturesrvrammb" || k == "capturesrasynccopy";
    }
    if (s == "xessfg") return k == "runner";
    if (s == "superresolution") {
        return k == "int8" || k == "int8l" || k == "int8m" ||
               k == "forcepreset" || k == "forcepresetdlaa" ||
               k == "forcepresetquality" || k == "forcepresetbalanced" ||
               k == "forcepresetperformance" ||
               k == "forcepresetultraperformance" ||
               k == "forcepresetultraquality" || k == "tier";
    }
    return false;
}

enum class OldKeyStatus : uint8_t {
    None = 0,
    Removed,
    Warning,
    Invalid,
};

struct OldKeyResult {
    OldKeyStatus status = OldKeyStatus::None;
    std::string_view replacement;
    std::string default_value;
    std::string reason;
};

// Classifies the recovered old names/places. `document` is needed because the
// rule depends on whether the new key is present. Removed keys return
// `Removed` (ignored without a warning).
inline OldKeyResult classifyOldKey(const Document& document,
                                   std::string_view section,
                                   std::string_view key) {
    const std::string s = lowerAscii(trimAscii(section));
    const std::string k = lowerAscii(trimAscii(key));
    if (isRemovedKey(section, key)) {
        return {OldKeyStatus::Removed, {}, {}, "identifier removed"};
    }

    const auto value = document.get(section, key);
    const std::string raw = value ? *value : std::string();

    auto oldOptimized = [&](std::string_view replacement) -> OldKeyResult {
        if (document.has("DLSSG", "Optimized") || trimAscii(raw) == "0") {
            return {OldKeyStatus::Warning, replacement, "(no effect)",
                    "no longer read since 2026-10-22"};
        }
        return {OldKeyStatus::Invalid, replacement, {},
                std::string("no longer read since 2026-10-22")};
    };

    if (s == "framegeneration" && k == "optimized") {
        return oldOptimized("[DLSSG] Optimized");
    }
    if (s == "compatibility" && k == "optimizedkernels") {
        return oldOptimized("[DLSSG] Optimized");
    }
    if (s == "compatibility" && k == "preset") {
        const std::string v = lowerAscii(trimAscii(raw));
        if (document.has("DLSSG", "Preset") || v == "a" || v == "auto") {
            return {OldKeyStatus::Warning, "[DLSSG] Preset", "(no effect)",
                    "no longer read since 2026-10-22"};
        }
        return {OldKeyStatus::Invalid, "[DLSSG] Preset", {},
                "no longer read since 2026-10-22"};
    }
    if (s == "compatibility" && k == "imageapprox") {
        const auto parsed = parseBoolText(raw);
        if (parsed.status == Status::Invalid) {
            return {OldKeyStatus::Invalid, "[FrameGeneration] ImageApprox", {},
                    parsed.reason};
        }
        if (document.has("FrameGeneration", "ImageApprox")) {
            return {OldKeyStatus::Warning, "[FrameGeneration] ImageApprox",
                    "(ignored)",
                    "the old name of [FrameGeneration] ImageApprox"};
        }
        return {OldKeyStatus::Warning, "[FrameGeneration] ImageApprox",
                "(honoured)",
                "the old name of [FrameGeneration] ImageApprox"};
    }
    return {};
}

inline IntValue parseOptimizedText(std::string_view raw) {
    return inRange(parseWholeText(raw), 0, 3, "a whole number from 0 to 3");
}

inline IntValue readOptimized(const Document& document) {
    const auto raw = document.get("DLSSG", "Optimized");
    if (!raw) return {Status::Missing, 0, {}};
    return parseOptimizedText(*raw);
}

struct PresetResult {
    bool valid = true;
    bool present = false;
    bool warning = false;
    char preset = 'A';
    std::string reason;
};

inline PresetResult parsePresetText(std::string_view raw) {
    PresetResult out;
    out.present = true;
    const std::string value = lowerAscii(trimAscii(raw));
    if (value == "a") {
        out.preset = 'A';
    } else if (value == "b") {
        out.preset = 'B';
    } else if (value == "c") {
        out.preset = 'C';
    } else if (value == "auto") {
        out.preset = 'A';
        out.warning = true;
        out.reason = "Auto was removed on 2026-10-22: the INI decides the preset, never the game or a driver profile";
    } else {
        out.valid = false;
        out.preset = 'A';
        out.reason = "not A, B or C";
    }
    return out;
}

inline PresetResult readPreset(const Document& document) {
    const auto raw = document.get("DLSSG", "Preset");
    if (!raw) return {true, false, false, 'A', {}};
    return parsePresetText(*raw);
}

struct MaxGeneratedFramesResult {
    bool present = false;
    bool valid = true;
    uint32_t value = 3; // factory default
    bool exceeds_engine_ceiling = false;
    std::string reason;
};

inline MaxGeneratedFramesResult parseMaxGeneratedFramesText(
    std::string_view raw, Engine engine) {
    MaxGeneratedFramesResult out;
    out.present = true;
    IntValue parsed = inRange(parseWholeText(raw), 0, 5,
                              "a whole number from 0 to 5");
    if (parsed.status != Status::Ok) {
        out.valid = false;
        out.reason = parsed.reason;
        return out;
    }
    out.value = static_cast<uint32_t>(parsed.value);
    if (engineFrameCeilingExceeded(engine, out.value)) {
        out.valid = false;
        out.exceeds_engine_ceiling = true;
        out.reason = "max_generated_frames_unsupported";
    }
    return out;
}

inline MaxGeneratedFramesResult readMaxGeneratedFrames(
    const Document& document, Engine engine) {
    const auto raw = document.get("FrameGeneration", "MaxGeneratedFrames");
    if (!raw) return {};
    return parseMaxGeneratedFramesText(*raw, engine);
}

enum class FlowResolution : uint8_t {
    Coarse,
    Middle,
    Fine,
    CoarseAt4K,
};

inline constexpr uint32_t flowResolutionCode(FlowResolution value) noexcept {
    switch (value) {
        case FlowResolution::Coarse: return 0x410;
        case FlowResolution::Middle: return 0x408;
        case FlowResolution::Fine: return 0x208;
        case FlowResolution::CoarseAt4K: return 0x1410;
    }
    return 0x408;
}

inline std::optional<FlowResolution> parseFlowResolution(std::string_view raw) {
    const std::string value = lowerAscii(trimAscii(raw));
    if (value == "coarse") return FlowResolution::Coarse;
    if (value == "middle") return FlowResolution::Middle;
    if (value == "fine") return FlowResolution::Fine;
    if (value == "coarseat4k") return FlowResolution::CoarseAt4K;
    return std::nullopt;
}

enum class UseHudless : uint8_t {
    Auto,
    Off,
    Strict,
};

inline std::optional<UseHudless> parseUseHudless(std::string_view raw) {
    const std::string value = lowerAscii(trimAscii(raw));
    if (value == "auto") return UseHudless::Auto;
    if (value == "0") return UseHudless::Off;
    if (value == "1") return UseHudless::Strict;
    return std::nullopt;
}

inline constexpr uint32_t useHudlessCode(UseHudless value) noexcept {
    switch (value) {
        case UseHudless::Off: return 0;
        case UseHudless::Strict: return 1;
        case UseHudless::Auto: return 2;
    }
    return 2;
}

enum class PerformanceMode : uint8_t {
    Quality = 0,
    Performance = 1,
};

inline std::optional<PerformanceMode> parsePerformanceMode(std::string_view raw) {
    const std::string value = lowerAscii(trimAscii(raw));
    if (value == "quality") return PerformanceMode::Quality;
    if (value == "performance") return PerformanceMode::Performance;
    return std::nullopt;
}

// SimulateAmpere=1 requires ForceSM86Route=1 (C114). Returns the invalid
// reason, or nullopt when the pair is valid (or SimulateAmpere is absent/0).
inline std::optional<std::string_view> validateSimulateAmpere(
    const Document& document) {
    const auto sim = getBool(document, "Compatibility", "SimulateAmpere");
    if (sim.status == Status::Invalid) return "not 0 or 1";
    if (sim.status != Status::Ok || !sim.value) return std::nullopt;
    const auto force = getBool(document, "Compatibility", "ForceSM86Route");
    if (force.status == Status::Invalid) return "not 0 or 1";
    if (force.status != Status::Ok || !force.value) {
        return "SimulateAmpere requires ForceSM86Route=1";
    }
    return std::nullopt;
}

} // namespace dlssg::ini
