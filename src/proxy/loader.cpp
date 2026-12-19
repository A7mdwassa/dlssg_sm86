// Shared proxy loader (compiled once per proxy name).
//
// On Linux this translation unit only exposes the portable proxy identity
// exports and helper; the Win32 implementation is guarded by _WIN32 and is
// syntax-checked against tests/fixtures/proxy/win32_stubs.

#include "proxy/proxy_forward.h"

#include "common/bridge.h"
#include "common/frame_limits.h"
#include "common/kernel_selection.h"
#include "common/mod_api.h"
#include "common/rr_options.h"
#include "common/runtime_identity.h"
#include "common/spoof_policy.h"
#include "common/sr_options.h"
#include "proxy/backend_options.h"
#include "proxy/file_hash.h"
#include "proxy/ini_engines.h"
#include "proxy/ini_parse.h"
#include "proxy/runtime_request.h"
#include "proxy/loader/arch_spoof.h"
#include "proxy/loader/log.h"
#include "proxy/loader/nvapi_cu_bridge.h"

#if defined(DLSSG_TARGET_WINMM)
#include "proxy/generated/winmm/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::winmm;
#elif defined(DLSSG_TARGET_DBGHELP)
#include "proxy/generated/dbghelp/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::dbghelp;
#elif defined(DLSSG_TARGET_DINPUT8)
#include "proxy/generated/dinput8/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::dinput8;
#elif defined(DLSSG_TARGET_DXGI)
#include "proxy/generated/dxgi/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::dxgi;
#elif defined(DLSSG_TARGET_D3D12)
#include "proxy/generated/d3d12/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::d3d12;
#else
#include "proxy/generated/version/proxy.h"
namespace proxy_gen = dlssg::proxy::generated::version;
#endif

#if defined(_WIN32)
#define DLSSG_PROXY_EXPORT extern "C" __declspec(dllexport)
#else
#define DLSSG_PROXY_EXPORT extern "C"
#endif

// Initial role is 1 (active), matching the shipped binaries' data; DllMain's
// mutex election changes it to 2 (standby) for a later proxy. Constant init.
static int g_proxy_role_value = static_cast<int>(dlssg::proxy::kRoleActive);

DLSSG_PROXY_EXPORT const wchar_t* DlssgProxy_Name() noexcept {
    return proxy_gen::kProxyFileWide;
}

DLSSG_PROXY_EXPORT int DlssgProxy_Role() noexcept {
    return g_proxy_role_value;
}

namespace dlssg::proxy {

bool loaderBuiltForWindows() noexcept {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

} // namespace dlssg::proxy

#ifdef _WIN32

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "proxy/loader/detours_api.h"

extern "C" void* g_proxy_forward_table[proxy_gen::kSystemExportCount];

namespace {

using namespace dlssg;
using namespace dlssg::proxy;

std::string wideToUtf8(const wchar_t* wide) {
    if (wide == nullptr) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0,
                                           nullptr, nullptr);
    if (needed <= 1) return {};
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr,
                        nullptr);
    return out;
}

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                           static_cast<int>(utf8.size()),
                                           nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                        out.data(), needed);
    return out;
}

std::wstring dirOfWide(std::wstring_view path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring_view::npos ? std::wstring()
                                             : std::wstring(path.substr(0, slash));
}

std::string leafUtf8(const std::string& path) {
    const auto slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

void appendField(std::string& fields, std::string field) {
    if (!fields.empty()) fields += ',';
    fields += std::move(field);
}

struct PendingLog {
    log::Level level = log::Level::Error;
    std::string event;
    std::string fields;
};

enum class BackendOutcome {
    Ok = 0,
    NotLoaded,
    MissingExports,
    HandshakeFailed,
    RuntimeMismatch,
    InstallFailed,
};

struct BackendApi {
    HMODULE module = nullptr;
    DlssgModGetInfoFn get_info = nullptr;
    DlssgModInstallFn install = nullptr;
    DlssgModTuringHostFn turing_host = nullptr;
    DlssgModConfigureSrTiersFn configure_sr_tiers = nullptr;
    DlssgModConfigureSrFn configure_sr = nullptr;
    DlssgModInstallSrFn install_sr = nullptr;
    DlssgModConfigureRrFn configure_rr = nullptr;
    DlssgModInstallRrFn install_rr = nullptr;
    DlssgModConfigureXefgFn configure_xefg = nullptr;
    DlssgModConfigureImageApproxFn configure_image_approx = nullptr;
    DlssgModConfigureDetailRestoreFn configure_detail_restore = nullptr;
};

struct Settings {
    bool general_enabled = true;
    bool fg_enabled = true; // ends up false if Enabled=0 or an invalid key
    limits::Engine engine = limits::Engine::Dlss;
    uint32_t max_generated_frames = 3;
    uint32_t optimized_tier = 0;
    char preset = 'A';
    bool preset_auto_warning = false;

    bool spoof_key_present = false;
    bool spoof_install = true;
    bool spoof_explicit_key = false;
    spoof::ArchSpoofValue spoof_value = spoof::ArchSpoofValue::Blackwell;
    bool linux_cu_module_bridge = true;

    bool force_sm86 = false;
    bool simulate_ampere = false;
    kernels::RequestedImage kernel_image = kernels::RequestedImage::Auto;
    std::string router = "Auto";
    uint32_t disable_fusions = 0;
    int image_patches = -1;
    int image_approx = -1;
    uint32_t image_approx_mask = 0;
    bool image_approx_mask_set = false;
    uint32_t catmull_rom_warp = 0;
    bool fg_mode_performance = false;
    uint32_t route_flags = 0;

    runtimeRequest::RuntimeMode runtime_mode = runtimeRequest::RuntimeMode::Bundled;
    std::string runtime_path;
    runtimeRequest::RuntimeMode sr_mode = runtimeRequest::RuntimeMode::Bundled;
    std::string sr_path;
    runtimeRequest::RuntimeMode rr_mode = runtimeRequest::RuntimeMode::Bundled;
    std::string rr_path;
    bool rr_hook_game_own = false;

    bool sr_enabled = false;
    sr::Options sr_options;
    std::string sr_kernel_set = "dlssg_sm86\\sr";
    bool rr_enabled = false;
    rr::Options rr_options;
    std::string rr_kernel_set = "dlssg_sm86\\rr";
    ini::FlowResolution xefg_flow = ini::FlowResolution::Middle;
    ini::UseHudless xefg_hudless = ini::UseHudless::Auto;
    bool xefg_mode_performance = false;
    bool frame_timing = false;
    bool crash_record = true;
    uint32_t marker_scale = 3;
    bool marker_enabled = false;
    uint32_t evaluate_every = 120;

    uint32_t warnings = 0;
    uint32_t invalid = 0;
    std::vector<std::string> invalid_effects;
    log::Config log_config;
};

struct LoaderState {
    HMODULE module = nullptr;
    std::wstring proxy_path;
    std::wstring proxy_dir;
    std::string proxy_dir_utf8;
    std::string proxy_path_utf8;
    std::wstring ini_path;
    std::string proxy_sha256;
    HANDLE election_mutex = nullptr;
    std::mutex settings_mutex;
    bool settings_loaded = false;
    Settings settings;
    spoof::Peek startup_peek;
    bool hooks_installed = false;
    std::recursive_mutex backend_mutex;
    bool backend_load_attempted = false;
    bool backend_loaded = false;
    std::string backend_runtime_sha256;
    BackendApi backend;
    bool fg_install_attempted = false;
    bool fg_ready = false;
    bool sr_install_attempted = false;
    bool sr_ready = false;
    bool rr_install_attempted = false;
    bool rr_ready = false;
    bool forward_resolved = false;
    uint32_t forward_resolved_count = 0;
    std::vector<std::string> forward_missing_names;
    std::string log_path_wide_storage;
    std::wstring log_path_wide;
};

LoaderState& loaderState() {
    static LoaderState instance;
    return instance;
}

intptr_t WINAPI proxyMissingForward() {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return 0;
}

bool readFileUtf8(const std::wstring& path, std::string& out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    char buffer[4096];
    DWORD got = 0;
    out.clear();
    while (ReadFile(file, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
        out.append(buffer, got);
        if (out.size() > 4u * 1024u * 1024u) break;
    }
    CloseHandle(file);
    return true;
}

void logNow(log::Level level, std::string_view event,
            std::string_view fields = {}) {
    log::write(level, event, fields);
}

std::string invalidFields(std::string_view section, std::string_view key,
                          std::string_view value, std::string_view allowed,
                          std::string_view reason, std::string_view effect) {
    std::string fields;
    appendField(fields, log::jsonStringField("section", section));
    appendField(fields, log::jsonStringField("key", key));
    appendField(fields, log::jsonStringField("value", value));
    appendField(fields, log::jsonStringField("allowed", allowed));
    appendField(fields, log::jsonStringField("reason", reason));
    appendField(fields, log::jsonStringField("effect", effect));
    return fields;
}

std::string warningFields(std::string_view section, std::string_view key,
                          std::string_view value, std::string_view defaultValue,
                          std::string_view reason, std::string_view effect) {
    std::string fields;
    appendField(fields, log::jsonStringField("section", section));
    appendField(fields, log::jsonStringField("key", key));
    appendField(fields, log::jsonStringField("value", value));
    appendField(fields, log::jsonStringField("default", defaultValue));
    appendField(fields, log::jsonStringField("reason", reason));
    appendField(fields, log::jsonStringField("effect", effect));
    return fields;
}

void recordInvalid(Settings& settings, std::vector<PendingLog>& pending,
                   std::string_view section, std::string_view key,
                   std::string_view value, std::string_view allowed,
                   std::string_view reason, bool& fg_enabled) {
    const auto group = ini::iniGroupOf(section, key);
    ++settings.invalid;
    settings.invalid_effects.emplace_back(ini::iniInvalidEffect(group));
    if (group == ini::FeatureGroup::FrameGeneration) fg_enabled = false;
    pending.push_back(PendingLog{
        log::Level::Error, "configuration_invalid",
        invalidFields(section, key, value, allowed, reason,
                      ini::iniInvalidEffect(group))});
}

void recordWarning(Settings& settings, std::vector<PendingLog>& pending,
                   std::string_view section, std::string_view key,
                   std::string_view value, std::string_view defaultValue,
                   std::string_view reason,
                   std::string_view effect = "no effect in this configuration; every other key and the mod itself are unaffected") {
    ++settings.warnings;
    pending.push_back(PendingLog{
        log::Level::Info, "configuration_warning",
        warningFields(section, key, value, defaultValue, reason, effect)});
}

void recordInvalidDiag(Settings& settings, std::vector<PendingLog>& pending,
                       std::string_view section, std::string_view key,
                       std::string_view value, std::string_view allowed,
                       std::string_view reason) {
    ++settings.invalid;
    settings.invalid_effects.emplace_back(ini::iniInvalidEffect(
        ini::iniGroupOf(section, key)));
    pending.push_back(PendingLog{
        log::Level::Error, "configuration_invalid",
        invalidFields(section, key, value, allowed, reason,
                      ini::iniInvalidEffect(ini::iniGroupOf(section, key)))});
}

std::string configuredPathFor(std::string_view configured,
                              std::string_view defaultValue,
                              bool expandEnvironment, bool& ok) {
    ok = true;
    std::string path(configured.empty() ? defaultValue : configured);
    if (expandEnvironment) {
        std::wstring wide = utf8ToWide(path);
        wchar_t expanded[1024] = {};
        const DWORD length =
            ExpandEnvironmentStringsW(wide.c_str(), expanded, 1024);
        if (length > 0 && length <= 1024) {
            path = wideToUtf8(expanded);
        }
    }
    return path;
}

std::wstring resolveFilePath(std::string_view proxy_dir,
                             std::string_view configured,
                             std::string_view defaultValue,
                             bool expandEnvironment) {
    bool ok = true;
    std::string path =
        configuredPathFor(configured, defaultValue, expandEnvironment, ok);
    if (!runtimeRequest::isAbsolutePath(path)) {
        const std::string joined =
            runtimeRequest::resolveAgainst(proxy_dir, path);
        return utf8ToWide(joined);
    }
    return utf8ToWide(path);
}

void parseSettingsText(const std::string& text, Settings& settings,
                       std::vector<PendingLog>& pending) {
    const auto parsed = ini::parse(text);
    const auto& doc = parsed.document;
    if (!parsed.ok()) {
        ++settings.invalid;
        settings.fg_enabled = false;
        pending.push_back(PendingLog{
            log::Level::Error, "configuration_invalid",
            invalidFields("", "", "", "valid INI syntax",
                          parsed.errors.empty() ? "invalid INI"
                                                : parsed.errors.front().message,
                          ini::iniInvalidEffect(ini::FeatureGroup::FrameGeneration))});
    }

    auto textValue = [&](std::string_view section, std::string_view key) {
        const auto value = doc.get(section, key);
        return value ? *value : std::string();
    };

    // [Logging] keys govern the log that carries configuration_invalid, so
    // they keep their default on a bad value (the invalid record is queued).
    settings.log_config.level = log::Level::Info;
    {
        const auto raw = doc.get("Logging", "Level");
        if (raw) {
            const auto parsed_level = ini::inRange(
                ini::parseWholeText(*raw), 0, 3, "a whole number from 0 to 3");
            if (parsed_level.status == ini::Status::Ok) {
                settings.log_config.level =
                    static_cast<log::Level>(parsed_level.value);
            } else {
                recordInvalid(settings, pending, "Logging", "Level", *raw,
                              "a whole number from 0 to 3", parsed_level.reason,
                              settings.fg_enabled);
            }
        }
    }
    {
        const auto raw = doc.get("Logging", "Directory");
        settings.log_config.directory = raw && !raw->empty()
                                            ? *raw
                                            : std::string(
                                                  runtimeRequest::paths::kLogsDirectory);
    }
    {
        const auto parsed_bool = ini::getBool(doc, "Logging", "File");
        if (parsed_bool.status == ini::Status::Ok) {
            settings.log_config.file = parsed_bool.value;
        } else if (parsed_bool.status == ini::Status::Invalid) {
            recordInvalidDiag(settings, pending, "Logging", "File",
                              textValue("Logging", "File"), "0 or 1",
                              parsed_bool.reason);
        }
    }
    {
        const auto parsed_int =
            ini::getIntInRange(doc, "Logging", "EvaluateEvery", 1, 1000000,
                               "a whole number from 1 to 1000000");
        if (parsed_int.status == ini::Status::Ok) {
            settings.evaluate_every =
                static_cast<uint32_t>(parsed_int.value);
        } else if (parsed_int.status == ini::Status::Invalid) {
            recordInvalidDiag(settings, pending, "Logging", "EvaluateEvery",
                              textValue("Logging", "EvaluateEvery"),
                              "a whole number from 1 to 1000000",
                              parsed_int.reason);
        }
    }

    // [General] Enabled
    {
        const auto parsed_bool = ini::getBool(doc, "General", "Enabled");
        if (parsed_bool.status == ini::Status::Ok) {
            settings.general_enabled = parsed_bool.value;
        } else if (parsed_bool.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "General", "Enabled",
                          textValue("General", "Enabled"), "0 or 1",
                          parsed_bool.reason, settings.fg_enabled);
        }
        if (!settings.general_enabled) settings.fg_enabled = false;
    }

    // [FrameGeneration]
    {
        const auto raw_engine = doc.get("FrameGeneration", "Engine");
        if (raw_engine) {
            const auto engine = ini::parseEngine(*raw_engine);
            if (engine) {
                settings.engine = *engine;
            } else {
                recordInvalid(settings, pending, "FrameGeneration", "Engine",
                              *raw_engine, "DLSS or XeSS",
                              "not DLSS or XeSS", settings.fg_enabled);
            }
        }
        const auto max_frames =
            ini::readMaxGeneratedFrames(doc, settings.engine);
        if (max_frames.present) {
            if (max_frames.valid) {
                settings.max_generated_frames = max_frames.value;
            } else if (max_frames.exceeds_engine_ceiling) {
                settings.fg_enabled = false;
                std::string fields;
                appendField(fields, log::jsonStringField("engine", "xess"));
                appendField(fields,
                            log::jsonNumberField("max_generated_frames",
                                                 max_frames.value));
                appendField(fields, log::jsonNumberField(
                                        "supported",
                                        ini::engineCeilingFrames(settings.engine)));
                appendField(fields, log::jsonStringField(
                                        "effect",
                                        "frame generation is not enabled"));
                appendField(fields, log::jsonStringField(
                                        "remedy",
                                        "set [FrameGeneration] MaxGeneratedFrames to 0..3 for Engine=XeSS"));
                pending.push_back(PendingLog{
                    log::Level::Error, "max_generated_frames_unsupported", fields});
            } else {
                recordInvalid(settings, pending, "FrameGeneration",
                              "MaxGeneratedFrames",
                              textValue("FrameGeneration", "MaxGeneratedFrames"),
                              "a whole number from 0 to 5", max_frames.reason,
                              settings.fg_enabled);
            }
        }
        const auto catmull = ini::getIntInRange(
            doc, "FrameGeneration", "CatmullRomWarp", 0, 2,
            "a whole number from 0 to 2");
        if (catmull.status == ini::Status::Ok) {
            settings.catmull_rom_warp = static_cast<uint32_t>(catmull.value);
        } else if (catmull.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "FrameGeneration", "CatmullRomWarp",
                          textValue("FrameGeneration", "CatmullRomWarp"),
                          "0, 1 or 2", catmull.reason, settings.fg_enabled);
        }
    }

    // [DLSSG]
    {
        const auto optimized = ini::readOptimized(doc);
        if (optimized.status == ini::Status::Ok) {
            settings.optimized_tier = static_cast<uint32_t>(optimized.value);
        } else if (optimized.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "DLSSG", "Optimized",
                          textValue("DLSSG", "Optimized"),
                          ini::factoryValueForOtherEngineKey("DLSSG", "Optimized"),
                          optimized.reason, settings.fg_enabled);
        }
        const auto preset = ini::readPreset(doc);
        if (preset.valid) {
            settings.preset = preset.preset;
            if (preset.warning) {
                recordWarning(settings, pending, "DLSSG", "Preset",
                              textValue("DLSSG", "Preset"), "a",
                              preset.reason);
            }
        } else {
            recordInvalid(settings, pending, "DLSSG", "Preset",
                          textValue("DLSSG", "Preset"), "A, B or C",
                          preset.reason, settings.fg_enabled);
        }
        if (const auto raw_mode = doc.get("DLSSG", "Mode")) {
            const auto mode = ini::parsePerformanceMode(*raw_mode);
            if (!mode) {
                recordInvalid(settings, pending, "DLSSG", "Mode", *raw_mode,
                              "Quality or Performance",
                              "not Quality or Performance",
                              settings.fg_enabled);
            } else {
                settings.fg_mode_performance =
                    *mode == ini::PerformanceMode::Performance;
            }
        }
        if (const auto raw_bridge = doc.get("DLSSG", "LinuxCuModuleBridge")) {
            const std::string value =
                ini::lowerAscii(ini::trimAscii(*raw_bridge));
            if (value.empty() || value == "auto" || value == "true" || value == "1") {
                settings.linux_cu_module_bridge = true;
            } else if (value == "false" || value == "0") {
                settings.linux_cu_module_bridge = false;
            } else {
                recordInvalid(settings, pending, "DLSSG", "LinuxCuModuleBridge",
                              *raw_bridge, "Auto, true or false",
                              "not Auto, true or false", settings.fg_enabled);
            }
        }
    }

    // [XeSSFG]
    {
        const auto raw = doc.get("XeSSFG", "FlowResolution");
        if (raw) {
            const auto flow = ini::parseFlowResolution(*raw);
            if (!flow) {
                recordInvalid(settings, pending, "XeSSFG", "FlowResolution", *raw,
                              "Coarse, Middle, Fine or CoarseAt4K",
                              "not Coarse, Middle, Fine or CoarseAt4K",
                              settings.fg_enabled);
            } else {
                settings.xefg_flow = *flow;
            }
        }
        const auto raw_hudless = doc.get("XeSSFG", "UseHudless");
        if (raw_hudless) {
            const auto hudless = ini::parseUseHudless(*raw_hudless);
            if (!hudless) {
                recordInvalid(settings, pending, "XeSSFG", "UseHudless",
                              *raw_hudless, "Auto, 0 or 1",
                              "Auto, 0 or 1", settings.fg_enabled);
            } else {
                settings.xefg_hudless = *hudless;
            }
        }
        if (const auto raw_mode = doc.get("XeSSFG", "Mode")) {
            const auto mode = ini::parsePerformanceMode(*raw_mode);
            if (!mode) {
                recordInvalid(settings, pending, "XeSSFG", "Mode", *raw_mode,
                              "Quality or Performance",
                              "Quality or Performance", settings.fg_enabled);
            } else {
                settings.xefg_mode_performance =
                    *mode == ini::PerformanceMode::Performance;
            }
        }
        if (settings.engine == limits::Engine::Dlss) {
            for (const auto& entry : doc.entriesIn("XeSSFG")) {
                if (ini::ignoredForEngineWithValue(entry.section, entry.key,
                                                   entry.value,
                                                   settings.engine)) {
                    recordWarning(settings, pending, entry.section, entry.key,
                                  entry.value, "(ignored)",
                                  ini::ignoredReason(settings.engine),
                                  "ignored under Engine=DLSS");
                }
            }
        }
    }

    // Old names/places (warning or configuration_invalid) and removed keys.
    for (const auto& entry : doc.entries) {
        const auto old = ini::classifyOldKey(doc, entry.section, entry.key);
        if (old.status == ini::OldKeyStatus::Warning) {
            recordWarning(settings, pending, entry.section, entry.key,
                          entry.value, old.default_value, old.reason);
        } else if (old.status == ini::OldKeyStatus::Invalid) {
            recordInvalid(settings, pending, entry.section, entry.key,
                          entry.value, old.replacement, old.reason,
                          settings.fg_enabled);
        }
    }

    // [Compatibility]
    {
        const auto raw_spoof = doc.get("Compatibility", "SpoofArchToGame");
        if (raw_spoof) {
            const std::string value = ini::lowerAscii(ini::trimAscii(*raw_spoof));
            if (value.empty() || value == "auto") {
                settings.spoof_install = true;
                settings.spoof_explicit_key = false;
            } else if (value == "0" || value == "1") {
                settings.spoof_key_present = true;
                settings.spoof_explicit_key = true;
                settings.spoof_install = value == "1";
            } else {
                settings.spoof_install = true;
                recordInvalid(settings, pending, "Compatibility",
                              "SpoofArchToGame", *raw_spoof,
                              "Auto, 0 or 1", "not Auto, 0 or 1",
                              settings.fg_enabled);
            }
        }
        const auto raw_value = doc.get("Compatibility", "SpoofArchValue");
        if (raw_value) {
            const auto value =
                spoof::parseArchSpoofValueStrict(*raw_value);
            if (value) {
                settings.spoof_value = *value;
            } else {
                recordInvalid(settings, pending, "Compatibility",
                              "SpoofArchValue", *raw_value,
                              "Auto, Ada or Blackwell",
                              "not Auto, Ada or Blackwell",
                              settings.fg_enabled);
            }
        }
        const auto force = ini::getBool(doc, "Compatibility", "ForceSM86Route");
        if (force.status == ini::Status::Ok) {
            settings.force_sm86 = force.value;
        } else if (force.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "Compatibility", "ForceSM86Route",
                          textValue("Compatibility", "ForceSM86Route"), "0 or 1",
                          force.reason, settings.fg_enabled);
        }
        const auto sim = ini::getBool(doc, "Compatibility", "SimulateAmpere");
        if (sim.status == ini::Status::Ok) {
            settings.simulate_ampere = sim.value;
        } else if (sim.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "Compatibility", "SimulateAmpere",
                          textValue("Compatibility", "SimulateAmpere"), "0 or 1",
                          sim.reason, settings.fg_enabled);
        }
        if (const auto sim_reason = ini::validateSimulateAmpere(doc)) {
            recordInvalid(settings, pending, "Compatibility", "SimulateAmpere",
                          textValue("Compatibility", "SimulateAmpere"),
                          "ForceSM86Route=1 when SimulateAmpere=1", *sim_reason,
                          settings.fg_enabled);
        }
        const auto raw_router = doc.get("Compatibility", "Router");
        if (raw_router) {
            const std::string value = ini::lowerAscii(ini::trimAscii(*raw_router));
            if (value == "auto") {
                settings.router = "Auto";
            } else if (value == "sm75") {
                settings.router = "SM75";
            } else if (value == "sm86") {
                settings.router = "SM86";
            } else {
                recordInvalid(settings, pending, "Compatibility", "Router",
                              *raw_router, "Auto, SM86 or SM75",
                              "not Auto, SM86 or SM75", settings.fg_enabled);
            }
        }
        const auto raw_image = doc.get("Compatibility", "KernelImage");
        if (raw_image) {
            const auto image = kernels::parseImageRequest(*raw_image, true);
            if (image.valid) {
                settings.kernel_image = image.image;
            } else {
                recordInvalid(settings, pending, "Compatibility", "KernelImage",
                              *raw_image, "Auto, Cubin, PTX or Original",
                              image.reason, settings.fg_enabled);
            }
        }
        const auto fusions = ini::getIntInRange(doc, "Compatibility",
                                                "DisableFusions", 0, 63,
                                                "a whole number from 0 to 63");
        if (fusions.status == ini::Status::Ok) {
            settings.disable_fusions = static_cast<uint32_t>(fusions.value);
        } else if (fusions.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "Compatibility", "DisableFusions",
                          textValue("Compatibility", "DisableFusions"),
                          "a whole number from 0 to 63", fusions.reason,
                          settings.fg_enabled);
        }
        const auto patches = ini::getBool(doc, "Compatibility", "ImagePatches");
        if (patches.status == ini::Status::Ok) {
            settings.image_patches = patches.value ? 1 : 0;
        } else if (patches.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "Compatibility", "ImagePatches",
                          textValue("Compatibility", "ImagePatches"), "0 or 1",
                          patches.reason, settings.fg_enabled);
        }
        if (const auto raw_approx = doc.get("FrameGeneration", "ImageApprox")) {
            const auto approx = ini::parseBoolText(*raw_approx);
            if (approx.status == ini::Status::Ok) {
                settings.image_approx = approx.value ? 1 : 0;
            } else {
                recordInvalid(settings, pending, "FrameGeneration", "ImageApprox",
                              *raw_approx, "0 or 1", approx.reason,
                              settings.fg_enabled);
            }
        } else if (doc.has("Compatibility", "ImageApprox")) {
            const auto approx = ini::getBool(doc, "Compatibility", "ImageApprox");
            if (approx.status == ini::Status::Ok) {
                settings.image_approx = approx.value ? 1 : 0;
            }
        }
        const auto raw_mask = doc.get("FrameGeneration", "ImageApproxMask");
        if (raw_mask) {
            const auto mask = ini::parseWholeText(*raw_mask);
            if (mask.status == ini::Status::Ok && mask.value >= 0) {
                settings.image_approx_mask =
                    static_cast<uint32_t>(mask.value);
                settings.image_approx_mask_set = true;
            } else {
                recordInvalid(settings, pending, "FrameGeneration",
                              "ImageApproxMask", *raw_mask,
                              "a bitmask",
                              mask.status == ini::Status::Ok
                                  ? "below the minimum of 0"
                                  : mask.reason,
                              settings.fg_enabled);
            }
        }
    }

    // [Runtime]
    {
        const auto raw = doc.get("Runtime", "Mode");
        auto mode = runtimeRequest::parseRuntimeMode(raw ? *raw : "Bundled");
        if (!mode.valid) {
            recordInvalid(settings, pending, "Runtime", "Mode",
                          textValue("Runtime", "Mode"),
                          "Bundled, External or Pinned", mode.reason,
                          settings.fg_enabled);
        } else {
            settings.runtime_mode = mode.mode;
            if (mode.warning) {
                recordWarning(settings, pending, "Runtime", "Mode", *raw,
                              "bundled", mode.reason,
                              "Bundled is used: the packaged runtime answers the request");
            }
        }
        settings.runtime_path =
            raw || doc.has("Runtime", "Path")
                ? textValue("Runtime", "Path")
                : std::string(runtimeRequest::paths::kFgRuntime);

        const auto raw_srmode = doc.get("Runtime", "SRMode");
        if (raw_srmode) {
            auto sr_mode = runtimeRequest::parseRuntimeMode(*raw_srmode);
            if (!sr_mode.valid) {
                settings.sr_enabled = false;
                recordInvalid(settings, pending, "Runtime", "SRMode", *raw_srmode,
                              "Bundled, External or Pinned", sr_mode.reason,
                              settings.fg_enabled);
            } else {
                settings.sr_mode = sr_mode.mode;
                if (sr_mode.warning) {
                    recordWarning(settings, pending, "Runtime", "SRMode",
                                  *raw_srmode, "bundled", sr_mode.reason);
                }
            }
        } else {
            settings.sr_mode = settings.runtime_mode;
        }
        settings.sr_path =
            doc.has("Runtime", "SRPath")
                ? textValue("Runtime", "SRPath")
                : std::string(runtimeRequest::paths::kSrRuntime);

        const auto raw_rrmode = doc.get("Runtime", "RRMode");
        if (raw_rrmode) {
            const std::string value = ini::lowerAscii(ini::trimAscii(*raw_rrmode));
            if (value == "auto") {
                settings.rr_mode = runtimeRequest::RuntimeMode::Bundled;
                settings.rr_hook_game_own = true;
            } else {
                auto rr_mode = runtimeRequest::parseRuntimeMode(*raw_rrmode);
                if (!rr_mode.valid) {
                    settings.rr_enabled = false;
                    recordInvalid(settings, pending, "Runtime", "RRMode",
                                  *raw_rrmode, "Bundled, External, Auto or Pinned",
                                  rr_mode.reason, settings.fg_enabled);
                } else {
                    settings.rr_mode = rr_mode.mode;
                }
            }
        } else {
            settings.rr_mode = settings.runtime_mode;
        }
        settings.rr_path =
            doc.has("Runtime", "RRPath")
                ? textValue("Runtime", "RRPath")
                : std::string(runtimeRequest::paths::kRrRuntime);
    }

    // [SuperResolution]
    {
        const auto raw = doc.get("SuperResolution", "Mode");
        if (raw) {
            const auto mode = sr::parseMode(*raw);
            if (!mode) {
                settings.sr_enabled = false;
                recordInvalid(settings, pending, "SuperResolution", "Mode", *raw,
                              "Off, Auto-INT8, Auto-PERF, M-INT8, L-INT8, M-PERF, L-PERF, M-FP16 or L-FP16",
                              "not a valid SuperResolution Mode",
                              settings.fg_enabled);
            } else {
                settings.sr_options.mode = *mode;
                settings.sr_options.mode_key_present = true;
                settings.sr_enabled = sr::modeEnabled(*mode);
            }
        }
        const auto aux = ini::getBool(doc, "SuperResolution", "Auxiliary");
        if (aux.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "SuperResolution", "Auxiliary",
                          textValue("SuperResolution", "Auxiliary"), "0 or 1",
                          aux.reason, settings.fg_enabled);
        } else if (aux.status == ini::Status::Ok) {
            settings.sr_options.auxiliary = aux.value;
        }
        const auto raw_image = doc.get("SuperResolution", "KernelImage");
        if (raw_image) {
            const auto image = sr::parseKernelImage(*raw_image);
            if (!image) {
                recordInvalid(settings, pending, "SuperResolution", "KernelImage",
                              *raw_image, "Auto, PTX or Cubin",
                              "not Auto, PTX or Cubin", settings.fg_enabled);
            } else {
                settings.sr_options.kernel_image = *image;
            }
        }
        const auto raw_sm = doc.get("SuperResolution", "KernelSetSM");
        if (raw_sm) {
            const auto sm = sr::parseKernelSetSm(*raw_sm);
            if (!sm) {
                recordInvalid(settings, pending, "SuperResolution", "KernelSetSM",
                              *raw_sm, "Auto, 75, 86 or 120",
                              "not Auto, 75, 86 or 120", settings.fg_enabled);
            } else {
                settings.sr_options.kernel_set_sm = *sm;
            }
        }
        if (const auto raw_set = doc.get("SuperResolution", "KernelSet")) {
            if (!raw_set->empty()) settings.sr_kernel_set = *raw_set;
        }
        const char* tier_keys[static_cast<std::size_t>(sr::Tier::Count)] = {
            "TierDLAA", "TierQuality", "TierBalanced",
            "TierPerformance", "TierUltraPerformance", "TierUltraQuality"};
        for (std::size_t i = 0; i < static_cast<std::size_t>(sr::Tier::Count); ++i) {
            const auto raw_tier = doc.get("SuperResolution", tier_keys[i]);
            if (!raw_tier) continue;
            const auto action = sr::parseTierAction(*raw_tier);
            if (!action) {
                settings.sr_enabled = false;
                recordInvalid(settings, pending, "SuperResolution", tier_keys[i],
                              *raw_tier,
                              "Auto, Native, Off, M-INT8, L-INT8, M-PERF, L-PERF, M-FP16 or L-FP16",
                              "not one of the tier actions", settings.fg_enabled);
            } else {
                settings.sr_options.tiers[i] = *action;
            }
        }
        const auto observe = ini::getIntInRange(doc, "SuperResolution",
                                                "ObserveFrames", 0, 64,
                                                "a whole number from 0 to 64");
        if (observe.status == ini::Status::Ok) {
            settings.sr_options.observe_frames =
                static_cast<uint32_t>(observe.value);
        } else if (observe.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "SuperResolution", "ObserveFrames",
                          textValue("SuperResolution", "ObserveFrames"),
                          "a whole number from 0 to 64", observe.reason,
                          settings.fg_enabled);
        }
        if (const auto reason = sr::validate(settings.sr_options)) {
            settings.sr_enabled = false;
            recordInvalid(settings, pending, "SuperResolution", "Mode",
                          textValue("SuperResolution", "Mode"),
                          "a single family, INT8 or PERF",
                          *reason, settings.fg_enabled);
        }
    }

    // [RayReconstruction]
    {
        const auto raw = doc.get("RayReconstruction", "Mode");
        if (raw) {
            const auto mode = rr::parseMode(*raw);
            if (!mode) {
                settings.rr_enabled = false;
                recordInvalid(settings, pending, "RayReconstruction", "Mode",
                              *raw, "Off, Mixed or Performance",
                              "not Off, Mixed or Performance",
                              settings.fg_enabled);
            } else {
                settings.rr_options.mode = *mode;
                settings.rr_options.mode_key_present = true;
                settings.rr_enabled = rr::modeEnabled(*mode);
            }
        }
        const auto observe = ini::getIntInRange(doc, "RayReconstruction",
                                                "Observe", 0, 4096,
                                                "a whole number from 0 to 4096");
        if (observe.status == ini::Status::Ok) {
            settings.rr_options.observe =
                static_cast<uint32_t>(observe.value);
        } else if (observe.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "RayReconstruction", "Observe",
                          textValue("RayReconstruction", "Observe"),
                          "a whole number from 0 to 4096", observe.reason,
                          settings.fg_enabled);
        }
        const auto observe_frames = ini::getIntInRange(
            doc, "RayReconstruction", "ObserveFrames", 1, 64,
            "a whole number from 1 to 64");
        if (observe_frames.status == ini::Status::Ok) {
            settings.rr_options.observe_frames =
                static_cast<uint32_t>(observe_frames.value);
        } else if (observe_frames.status == ini::Status::Invalid) {
            recordInvalid(settings, pending, "RayReconstruction",
                          "ObserveFrames",
                          textValue("RayReconstruction", "ObserveFrames"),
                          "a whole number from 1 to 64", observe_frames.reason,
                          settings.fg_enabled);
        }
        if (const auto raw_set = doc.get("RayReconstruction", "KernelSet")) {
            if (!raw_set->empty()) settings.rr_kernel_set = *raw_set;
        }
        const auto raw_image = doc.get("RayReconstruction", "KernelImage");
        if (raw_image) {
            const auto image = rr::parseKernelImage(*raw_image);
            if (!image) {
                recordInvalid(settings, pending, "RayReconstruction",
                              "KernelImage", *raw_image, "auto, ptx or cubin",
                              "not auto, ptx or cubin", settings.fg_enabled);
            } else {
                settings.rr_options.kernel_image = *image;
            }
        }
        if (const auto reason = rr::validate(settings.rr_options)) {
            settings.rr_enabled = false;
            recordInvalid(settings, pending, "RayReconstruction", "Mode",
                          textValue("RayReconstruction", "Mode"),
                          "Observe 0..4096, ObserveFrames 1..64",
                          *reason, settings.fg_enabled);
        }
    }

    // [Logging] FrameTiming / CrashRecord and [Debug] diagnostics.
    {
        const auto ft = ini::getBool(doc, "Logging", "FrameTiming");
        if (ft.status == ini::Status::Ok) {
            settings.frame_timing = ft.value;
        } else if (ft.status == ini::Status::Invalid) {
            recordInvalidDiag(settings, pending, "Logging", "FrameTiming",
                              textValue("Logging", "FrameTiming"), "0 or 1",
                              ft.reason);
        }
        const auto crash = ini::getBool(doc, "Logging", "CrashRecord");
        if (crash.status == ini::Status::Ok) {
            settings.crash_record = crash.value;
        } else if (crash.status == ini::Status::Invalid) {
            settings.crash_record = false;
            recordInvalidDiag(settings, pending, "Logging", "CrashRecord",
                              textValue("Logging", "CrashRecord"), "0 or 1",
                              crash.reason);
        }
        const auto marker = ini::getBool(doc, "Debug", "MarkGeneratedFrames");
        if (marker.status == ini::Status::Ok) {
            settings.marker_enabled = marker.value;
        } else if (marker.status == ini::Status::Invalid) {
            settings.marker_enabled = false;
            recordInvalidDiag(settings, pending, "Debug", "MarkGeneratedFrames",
                              textValue("Debug", "MarkGeneratedFrames"),
                              "0 or 1", marker.reason);
        }
        const auto marker_scale = ini::getIntInRange(doc, "Debug",
                                                     "MarkerScale", 1, 8,
                                                     "a whole number from 1 to 8");
        if (marker_scale.status == ini::Status::Ok) {
            settings.marker_scale =
                static_cast<uint32_t>(marker_scale.value);
        } else if (marker_scale.status == ini::Status::Invalid) {
            settings.marker_enabled = false;
            recordInvalidDiag(settings, pending, "Debug", "MarkerScale",
                              textValue("Debug", "MarkerScale"),
                              "a whole number from 1 to 8",
                              marker_scale.reason);
        }
        struct DiagnosticIntKey {
            const char* key;
            int64_t minimum;
            int64_t maximum;
        };
        const DiagnosticIntKey int_keys[] = {
            {"MarkerX", 0, 65535},
            {"MarkerY", 0, 65535},
            {"Capture", 0, 100000},
            {"CaptureSkip", 0, 100000000},
            {"CaptureSR", 0, 4096},
            {"CaptureSRBursts", 0, 4096},
            {"CaptureSRStride", 1, 100000},
            {"CaptureSRMaxGB", 0, 4096},
            {"CaptureStartOnReset", 0, 2},
            {"MfgProbe", 0, 2},
        };
        for (const auto& entry : int_keys) {
            const auto value =
                ini::getIntInRange(doc, "Debug", entry.key, entry.minimum,
                                   entry.maximum);
            if (value.status == ini::Status::Invalid) {
                recordInvalidDiag(settings, pending, "Debug", entry.key,
                                  textValue("Debug", entry.key),
                                  "a whole number in range", value.reason);
            }
        }
        for (const char* key : {"CaptureAsyncCopy", "CaptureLean", "CaptureNoStall",
                                "CaptureSRDedup", "CaptureSRLean",
                                "CaptureSRNoStall", "CaptureSRStartOnCreate"}) {
            const auto value = ini::getBool(doc, "Debug", key);
            if (value.status == ini::Status::Invalid) {
                recordInvalidDiag(settings, pending, "Debug", key,
                                  textValue("Debug", key), "0 or 1",
                                  value.reason);
            }
        }
    }

    // XeSS engine sees DLSS-only keys as ignored warnings unless factory.
    if (settings.engine == limits::Engine::Xess) {
        for (const auto& entry : doc.entries) {
            if (!ini::ignoredForEngineWithValue(entry.section, entry.key,
                                                entry.value, settings.engine)) {
                continue;
            }
            recordWarning(settings, pending, entry.section, entry.key,
                          entry.value, "(ignored)",
                          ini::ignoredReason(settings.engine),
                          "ignored under Engine=XeSS");
        }
    }

    uint32_t flags = 0;
    if (settings.force_sm86) flags |= bridge::kFlagForceSm86Route;
    if (settings.simulate_ampere) flags |= bridge::kFlagSimulateAmpere;
    if (settings.router == "SM75") {
        flags |= bridge::kFlagTargetSm75 | bridge::kFlagPinTarget;
    } else if (settings.router == "SM86") {
        flags |= bridge::kFlagPinTarget;
    }
    if (settings.max_generated_frames > 1) {
        flags |= bridge::kFlagMultiFrameRequested;
    }
    switch (settings.kernel_image) {
        case kernels::RequestedImage::Ptx:
            flags |= bridge::kFlagKernelImagePtx;
            break;
        case kernels::RequestedImage::Cubin:
            flags |= bridge::kFlagKernelImageCubin;
            break;
        case kernels::RequestedImage::Original:
            flags |= bridge::kFlagKernelImageOriginal;
            break;
        case kernels::RequestedImage::Auto:
            break;
    }
    backendOptions::FgRouteFlagInput fg_flags;
    fg_flags.optimized_tier = settings.optimized_tier;
    fg_flags.disable_fusions = settings.disable_fusions;
    fg_flags.image_patches = settings.image_patches;
    fg_flags.image_approx = settings.image_approx;
    fg_flags.catmull_rom_warp = settings.catmull_rom_warp;
    flags |= backendOptions::optimizedRouteFlags(fg_flags);
    flags |= backendOptions::presetRouteFlags(settings.preset);
    settings.route_flags = flags;
}

void initializeSettings() {
    LoaderState& state = loaderState();
    std::lock_guard<std::mutex> lock(state.settings_mutex);
    if (state.settings_loaded) return;

    Settings& settings = state.settings;
    if (state.proxy_sha256.empty()) {
        const auto proxy_hash = proxy::hashFile(state.proxy_path_utf8);
        if (proxy_hash.ok) state.proxy_sha256 = proxy_hash.sha256;
    }
    settings.log_config.proxy_dir = state.proxy_dir_utf8;
    settings.log_config.proxy_path = state.proxy_path_utf8;
    settings.log_config.proxy_sha256 = state.proxy_sha256;
    wchar_t exe_path[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe_path, MAX_PATH) > 0) {
        settings.log_config.exe = leafUtf8(wideToUtf8(exe_path));
    }
    settings.log_config.pid = static_cast<uint32_t>(GetCurrentProcessId());

    std::vector<PendingLog> pending;
    std::string text;
    if (!readFileUtf8(state.ini_path, text)) {
        // No INI file uses all factory defaults.
        text.clear();
    }
    parseSettingsText(text, settings, pending);
    nvapi_bridge::setBridgeEnabled(settings.linux_cu_module_bridge);
    log::init(settings.log_config);
    state.log_path_wide = utf8ToWide(log::logFilePath());

    if (!state.forward_missing_names.empty()) {
        std::string names;
        for (const auto& name : state.forward_missing_names) {
            if (!names.empty()) names += ',';
            names += "\"" + log::jsonEscape(name) + "\"";
        }
        std::string fields;
        appendField(fields, log::jsonStringField("library", proxy_gen::kProxyFile));
        appendField(fields, log::jsonNumberField(
                                "resolved", state.forward_resolved_count));
        appendField(fields, log::jsonNumberField(
                                "missing",
                                state.forward_missing_names.size()));
        appendField(fields, log::jsonRawField("missing_names", "[" + names + "]"));
        logNow(log::Level::Error, "proxy_forward_incomplete", fields);
    }

    std::string proxies;
    appendField(proxies, log::jsonStringField("active", proxy_gen::kProxyFile));
    appendField(proxies, log::jsonRawField("standby", "[]"));

    for (const auto& record : pending) {
        logNow(record.level, record.event, record.fields);
    }

    std::string config_fields;
    appendField(config_fields,
                log::jsonBoolField("enabled", settings.fg_enabled));
    appendField(config_fields,
                log::jsonBoolField("frame_generation", settings.fg_enabled));
    appendField(config_fields, log::jsonStringField(
                                   "engine", ini::engineName(settings.engine)));
    appendField(config_fields,
                log::jsonStringField("runtime_mode",
                                     runtimeRequest::runtimeModeName(
                                         settings.runtime_mode)));
    appendField(config_fields, log::jsonNumberField(
                                   "optimized_tier", settings.optimized_tier));
    std::string kernel_image_name = "Auto";
    if (settings.kernel_image == kernels::RequestedImage::Ptx) {
        kernel_image_name = "PTX";
    } else if (settings.kernel_image == kernels::RequestedImage::Cubin) {
        kernel_image_name = "Cubin";
    } else if (settings.kernel_image == kernels::RequestedImage::Original) {
        kernel_image_name = "Original";
    }
    appendField(config_fields,
                log::jsonStringField("kernel_image", kernel_image_name));
    appendField(config_fields,
                log::jsonStringField("router", settings.router));
    appendField(config_fields, log::jsonBoolField(
                                   "spoof_arch_to_game", settings.spoof_install));
    appendField(config_fields, log::jsonStringField(
                                   "spoof_arch_value",
                                   settings.spoof_value ==
                                           spoof::ArchSpoofValue::Ada
                                       ? "ada"
                                       : settings.spoof_value ==
                                                 spoof::ArchSpoofValue::Blackwell
                                             ? "blackwell"
                                             : "auto"));
    appendField(config_fields,
                log::jsonNumberField("warnings", settings.warnings));
    if (settings.invalid > 0) {
        appendField(config_fields,
                    log::jsonNumberField("invalid", settings.invalid));
    }
    appendField(config_fields, log::jsonRawField("proxies", "{" + proxies + "}"));
    logNow(log::Level::Info, "configuration", config_fields);

    // Match the full parse against the early kernel32-only peek. The early
    // read decides the whole process; a mismatch is only recorded.
    arch_spoof::install(arch_spoof::Trigger::Settings, state.startup_peek);
    arch_spoof::onSettingsParsed(settings.general_enabled,
                                 settings.spoof_install,
                                 settings.spoof_value);
    state.settings_loaded = true;
}

void resolveForwardersFromSystem() {
    LoaderState& state = loaderState();
    if (state.forward_resolved) return;
    state.forward_resolved = true;
    wchar_t system_dir[MAX_PATH] = {};
    const UINT length = GetSystemDirectoryW(system_dir, MAX_PATH);
    HMODULE system_module = nullptr;
    if (length > 0 && length < MAX_PATH) {
        std::wstring path(system_dir);
        path += L"\\";
        path += proxy_gen::kProxyFileWide;
        system_module = LoadLibraryExW(path.c_str(), nullptr, 0);
    }
    if (system_module == nullptr) {
        system_module = GetModuleHandleW(proxy_gen::kProxyFileWide);
    }
    for (uint32_t i = 0; i < proxy_gen::kSystemExportCount; ++i) {
        const auto& spec = proxy_gen::kSystemExports[i];
        FARPROC proc = nullptr;
        if (system_module != nullptr) {
            if (spec.name != nullptr) {
                proc = GetProcAddress(system_module, spec.name);
            } else {
                proc = GetProcAddress(
                    system_module,
                    reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(spec.ordinal)));
            }
        }
        if (proc != nullptr) {
            g_proxy_forward_table[i] = reinterpret_cast<void*>(proc);
            ++state.forward_resolved_count;
        } else {
            g_proxy_forward_table[i] =
                reinterpret_cast<void*>(&proxyMissingForward);
            if (spec.name != nullptr) {
                state.forward_missing_names.emplace_back(spec.name);
            } else {
                state.forward_missing_names.emplace_back(
                    "#" + std::to_string(spec.ordinal));
            }
        }
    }
}

// LoadLibrary hooks.
using LoadLibraryWFn = HMODULE(WINAPI*)(LPCWSTR);
using LoadLibraryAFn = HMODULE(WINAPI*)(LPCSTR);
using LoadLibraryExWFn = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
using LoadLibraryExAFn = HMODULE(WINAPI*)(LPCSTR, HANDLE, DWORD);

LoadLibraryWFn g_realLoadLibraryW = nullptr;
LoadLibraryAFn g_realLoadLibraryA = nullptr;
LoadLibraryExWFn g_realLoadLibraryExW = nullptr;
LoadLibraryExAFn g_realLoadLibraryExA = nullptr;

struct PrepareResult {
    int action = 0; // 0 pass through, 1 substituted, 2 refused
    HMODULE module = nullptr;
};

DlssgModTuningOptions buildTuning(const Settings& settings) {
    DlssgModTuningOptions tuning = abi::defaultTuning();
    tuning.max_generated_frames = settings.max_generated_frames;
    tuning.log_level = static_cast<uint32_t>(settings.log_config.level);
    tuning.log_to_file = settings.log_config.file ? 1u : 0u;
    tuning.evaluate_every = settings.evaluate_every;
    tuning.marker_enabled = settings.marker_enabled ? 1u : 0u;
    tuning.marker_scale = settings.marker_scale;
    return tuning;
}

void logBackendUnusable(std::string_view feature, std::string_view kind,
                        std::string_view reason, std::string_view remedy,
                        std::string_view missing = {}) {
    std::string fields;
    appendField(fields, log::jsonStringField("kind", kind));
    appendField(fields, log::jsonStringField("reason", reason));
    if (!missing.empty()) {
        appendField(fields, log::jsonStringField("missing_names", missing));
    }
    appendField(fields, log::jsonStringField("remedy", remedy));
    logNow(log::Level::Error, "backend_unusable", fields);
    std::string install_fields;
    appendField(install_fields, log::jsonNumberField("status", -100));
    appendField(install_fields, log::jsonStringField("feature", feature));
    logNow(log::Level::Error, "backend_install", install_fields);
}

bool ensureBackendLoaded(std::string_view feature) {
    LoaderState& state = loaderState();
    if (state.backend_loaded) return true;
    if (state.backend_load_attempted) return false;
    state.backend_load_attempted = true;
    Settings& settings = state.settings;

    const std::wstring backend_path =
        state.proxy_dir + L"\\dlssg_sm86\\backend\\sm86_backend.dll";
    const std::string backend_utf8 = wideToUtf8(backend_path.c_str());
    const auto backend_hash = proxy::hashFile(backend_utf8);

    HMODULE module = g_realLoadLibraryExW != nullptr
                        ? g_realLoadLibraryExW(backend_path.c_str(), nullptr, 0)
                        : LoadLibraryExW(backend_path.c_str(), nullptr, 0);
    const DWORD load_error = module == nullptr ? GetLastError() : 0;
    std::string loaded_fields;
    appendField(loaded_fields, log::jsonStringField("path", backend_utf8));
    appendField(loaded_fields,
                log::jsonStringField("sha256",
                                     backend_hash.ok ? backend_hash.sha256 : ""));
    appendField(loaded_fields, log::jsonBoolField("loaded", module != nullptr));
    if (module == nullptr) {
        appendField(loaded_fields, log::jsonNumberField("load_error", load_error));
    }
    appendField(loaded_fields,
                log::jsonStringField("expected_runtime_sha256",
                                     runtime::kDefaultRuntimeSha256));
    appendField(loaded_fields,
                log::jsonStringField("expected_runtime_version",
                                     runtime::kDefaultRuntimeVersion));

    if (module == nullptr) {
        logNow(log::Level::Info, "backend_loaded", loaded_fields);
        logBackendUnusable(
            feature, "not_loaded",
            "the backend DLL could not be loaded (LoadLibraryExW failed): it is missing from this installation, or antivirus / Windows Smart App Control refused it",
            "check that dlssg_sm86\\backend\\sm86_backend.dll is next to the proxy and allow the whole dlssg_sm86 directory in the antivirus, or turn off Windows Smart App Control; this DLL ships signed and is never written at run time");
        return false;
    }

    BackendApi api;
    api.module = module;
    api.get_info =
        reinterpret_cast<DlssgModGetInfoFn>(GetProcAddress(module, "DlssgMod_GetInfo"));
    api.install =
        reinterpret_cast<DlssgModInstallFn>(GetProcAddress(module, "DlssgMod_Install"));
    api.turing_host = reinterpret_cast<DlssgModTuringHostFn>(
        GetProcAddress(module, "DlssgMod_TuringHost"));
    api.configure_sr_tiers = reinterpret_cast<DlssgModConfigureSrTiersFn>(
        GetProcAddress(module, "DlssgMod_ConfigureSrTiers"));
    api.configure_sr = reinterpret_cast<DlssgModConfigureSrFn>(
        GetProcAddress(module, "DlssgMod_ConfigureSr"));
    api.install_sr = reinterpret_cast<DlssgModInstallSrFn>(
        GetProcAddress(module, "DlssgMod_InstallSr"));
    api.configure_rr = reinterpret_cast<DlssgModConfigureRrFn>(
        GetProcAddress(module, "DlssgMod_ConfigureRr"));
    api.install_rr = reinterpret_cast<DlssgModInstallRrFn>(
        GetProcAddress(module, "DlssgMod_InstallRr"));
    api.configure_xefg = reinterpret_cast<DlssgModConfigureXefgFn>(
        GetProcAddress(module, "DlssgMod_ConfigureXefg"));
    api.configure_image_approx = reinterpret_cast<DlssgModConfigureImageApproxFn>(
        GetProcAddress(module, "DlssgMod_ConfigureImageApprox"));
    api.configure_detail_restore = reinterpret_cast<DlssgModConfigureDetailRestoreFn>(
        GetProcAddress(module, "DlssgMod_ConfigureDetailRestore"));

    const char* required_exports[] = {
        "DlssgMod_GetInfo",
        "DlssgMod_Install",
        "DlssgMod_ConfigureCapture",
        "DlssgMod_ConfigureCaptureSr",
        "DlssgMod_InstallCaptureSr",
        "DlssgMod_ConfigureDebugOverlay",
        "DlssgMod_InstallDebugOverlay",
        "DlssgMod_InstallFrameTiming",
        "DlssgMod_ConfigureCrashRecord",
        "DlssgMod_ConfigureSrTiers",
        "DlssgMod_ConfigureSr",
        "DlssgMod_InstallSr",
        "DlssgMod_ConfigureRr",
        "DlssgMod_InstallRr",
        "DlssgMod_ConfigureProbe",
        "DlssgMod_ConfigureImageApprox",
        "DlssgMod_ConfigureDetailRestore",
        "DlssgMod_ConfigureXefg",
        "DlssgMod_TuringHost",
    };
    std::string missing;
    for (const char* name : required_exports) {
        if (GetProcAddress(module, name) == nullptr) {
            if (!missing.empty()) missing += ',';
            missing += name;
        }
    }
    if (!missing.empty() || api.get_info == nullptr || api.install == nullptr ||
        api.configure_sr == nullptr || api.install_sr == nullptr ||
        api.configure_rr == nullptr || api.install_rr == nullptr ||
        api.configure_sr_tiers == nullptr || api.configure_xefg == nullptr ||
        api.configure_image_approx == nullptr ||
        api.configure_detail_restore == nullptr) {
        logNow(log::Level::Info, "backend_loaded", loaded_fields);
        logBackendUnusable(
            feature, "missing_exports",
            "the backend DLL loaded but lacks exports of this release (a proxy and a backend from two different releases in one installation)",
            "replace the whole dlssg_sm86 directory with the one from this release",
            missing);
        FreeLibrary(module);
        return false;
    }

    DlssgModBackendInfo info{};
    info.size = static_cast<uint32_t>(sizeof(info));
    info.abi = DLSSG_MOD_ABI;
    const uint32_t info_status = api.get_info(&info);
    std::string loaded2;
    appendField(loaded2, log::jsonStringField("path", backend_utf8));
    appendField(loaded2,
                log::jsonStringField("sha256",
                                     backend_hash.ok ? backend_hash.sha256 : ""));
    appendField(loaded2, log::jsonBoolField("loaded", true));
    appendField(loaded2, log::jsonNumberField("abi", info.abi));
    appendField(loaded2, log::jsonStringField("id", info.id ? info.id : ""));
    appendField(loaded2, log::jsonStringField("runtime_sha256",
                                              info.runtime_sha256 ? info.runtime_sha256 : ""));
    appendField(loaded2, log::jsonStringField("expected_runtime_sha256",
                                              runtime::kDefaultRuntimeSha256));
    appendField(loaded2, log::jsonStringField("expected_runtime_version",
                                              runtime::kDefaultRuntimeVersion));
    logNow(log::Level::Info, "backend_loaded", loaded2);

    if (info_status != 0 || !abi::handshakeValid(info) ||
        info.id == nullptr || info.runtime_sha256 == nullptr) {
        logBackendUnusable(
            feature, "abi_mismatch",
            "loader / backend ABI mismatch (a proxy and a backend from two different releases in one installation)",
            "use the proxy, backend and runtime from the same release");
        FreeLibrary(module);
        return false;
    }

    state.backend = api;
    state.backend_runtime_sha256 = info.runtime_sha256;
    state.backend_loaded = true;
    return true;
}

void logInstallFailure(std::string_view feature, std::string_view kind,
                       std::string_view reason, std::string_view remedy) {
    logBackendUnusable(feature, kind, reason, remedy);
}

bool installFgBackend(std::string_view runtime_sha,
                      std::string_view runtime_path_utf8,
                      HMODULE runtime_module) {
    LoaderState& state = loaderState();
    std::lock_guard<std::recursive_mutex> lock(state.backend_mutex);
    if (state.fg_install_attempted && !state.fg_ready) return false;
    state.fg_install_attempted = true;
    if (!ensureBackendLoaded("frame_generation")) return false;
    Settings& settings = state.settings;
    BackendApi& api = state.backend;

    if (state.backend_runtime_sha256.empty() ||
        runtime_sha != state.backend_runtime_sha256 ||
        runtime_sha != runtime::kDefaultRuntimeSha256) {
        std::string fields;
        appendField(fields, log::jsonStringField("kind", "runtime_mismatch"));
        appendField(fields, log::jsonStringField(
                                "reason",
                                "this backend is built for a different runtime SHA-256 than the module being installed"));
        appendField(fields, log::jsonStringField("path", runtime_path_utf8));
        appendField(fields, log::jsonStringField("sha256", runtime_sha));
        appendField(fields, log::jsonStringField(
                                "expected_runtime_sha256",
                                state.backend_runtime_sha256));
        appendField(fields, log::jsonStringField(
                                "remedy",
                                "replace dlssg_sm86\\runtime\\nvngx_dlssg.dll with the one from this release (the SHA-256 above)"));
        logNow(log::Level::Error, "backend_unusable", fields);
        std::string install_fields;
        appendField(install_fields, log::jsonNumberField("status", -100));
        appendField(install_fields, log::jsonStringField("feature", "frame_generation"));
        logNow(log::Level::Error, "backend_install", install_fields);
        return false;
    }

    DlssgModTuningOptions tuning = buildTuning(settings);
    if (api.configure_image_approx != nullptr) {
        const auto approx = backendOptions::makeImageApproxOptions(
            settings.optimized_tier, settings.image_approx_mask_set,
            settings.image_approx_mask, settings.fg_mode_performance);
        api.configure_image_approx(&approx);
    }
    if (api.configure_detail_restore != nullptr) {
        const auto detail = backendOptions::makeDetailRestoreOptions(
            settings.optimized_tier, settings.catmull_rom_warp);
        api.configure_detail_restore(&detail);
    }
    if (settings.engine == limits::Engine::Xess) {
        const auto xefg = backendOptions::makeXefgOptions(
            ini::flowResolutionCode(settings.xefg_flow),
            ini::useHudlessCode(settings.xefg_hudless),
            settings.xefg_mode_performance);
        int32_t cfg_status = -100;
        try {
            cfg_status = api.configure_xefg(&xefg);
        } catch (...) {
            cfg_status = -100;
        }
        (void)cfg_status;
    }

    DlssgModOptions options = abi::defaultOptions();
    // ModOptions::module is the loaded original runtime module handle: the
    // backend hashes that module's image to identify the runtime build.
    options.module = runtime_module;
    options.route_flags = settings.route_flags | bridge::kFlagBase;
    options.tuning = tuning;
    options.log_path =
        state.log_path_wide.empty() ? nullptr : state.log_path_wide.c_str();

    int32_t status = -100;
    try {
        status = api.install(&options);
    } catch (...) {
        status = -100;
    }
    DlssgModBackendInfo after{};
    after.size = static_cast<uint32_t>(sizeof(after));
    after.abi = DLSSG_MOD_ABI;
    api.get_info(&after);
    std::string install_fields;
    appendField(install_fields, log::jsonNumberField("status", status));
    appendField(install_fields, log::jsonStringField("feature", "frame_generation"));
    appendField(install_fields, log::jsonStringField("runtime_sha256", runtime_sha));
    appendField(install_fields, log::jsonNumberField("route_flags", options.route_flags));
    appendField(install_fields, log::jsonNumberField("optimized_tier", settings.optimized_tier));
    appendField(install_fields, log::jsonBoolField("image_patches",
        (options.route_flags & bridge::kFlagImagePatches) == 0 && settings.optimized_tier > 0));
    appendField(install_fields, log::jsonBoolField("fg_performance_mode", settings.fg_mode_performance));
    if (after.kernel_pack_model != nullptr || after.kernel_pack_schema != nullptr ||
        after.kernel_pack_manifest != nullptr ||
        after.kernel_pack_outcome != 0 || after.kernel_pack_found != 0) {
        std::string pack;
        appendField(pack, log::jsonBoolField("found", after.kernel_pack_found != 0));
        appendField(pack, log::jsonNumberField("outcome", after.kernel_pack_outcome));
        appendField(pack, log::jsonStringField("model", after.kernel_pack_model ? after.kernel_pack_model : ""));
        appendField(pack, log::jsonStringField("schema", after.kernel_pack_schema ? after.kernel_pack_schema : ""));
        appendField(pack, log::jsonStringField("manifest", after.kernel_pack_manifest ? after.kernel_pack_manifest : ""));
        appendField(install_fields, log::jsonRawField("kernel_pack", "{" + pack + "}"));
    } else {
        appendField(install_fields, log::jsonRawField("kernel_pack", "null"));
    }
    logNow(log::Level::Info, "backend_install", install_fields);

    if (status != 0) {
        logInstallFailure("frame_generation", "install_failed",
                          "DlssgMod_Install returned an error",
                          "check the backend log records and that the kernel pack and runtime match this release");
        return false;
    }
    state.fg_ready = true;
    if (api.turing_host != nullptr && api.turing_host() != 0) {
        arch_spoof::releaseSpoofRecords();
    }
    return true;
}

std::wstring resolveKernelSetPath(std::string_view proxy_dir_utf8,
                                  const std::string& configured,
                                  const wchar_t* leaf_dll) {
    std::string path = configured;
    if (!runtimeRequest::isAbsolutePath(path)) {
        path = runtimeRequest::resolveAgainst(proxy_dir_utf8, path);
    }
    std::wstring resolved = utf8ToWide(path);
    const DWORD attrs = GetFileAttributesW(resolved.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES &&
        (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        std::wstring child = resolved + L"\\" + leaf_dll;
        if (GetFileAttributesW(child.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return child;
        }
    }
    return resolved;
}

bool installSrBackend(std::string_view runtime_sha,
                      std::string_view runtime_path_utf8,
                      const std::wstring& runtime_path_wide,
                      HMODULE runtime_module) {
    LoaderState& state = loaderState();
    std::lock_guard<std::recursive_mutex> lock(state.backend_mutex);
    if (state.sr_ready) return true;
    if (state.sr_install_attempted) return false;
    state.sr_install_attempted = true;
    if (!ensureBackendLoaded("super_resolution")) return false;
    Settings& settings = state.settings;
    BackendApi& api = state.backend;

    if (runtime_sha != runtime::kDlssSr310916.sha256) {
        std::string fields;
        appendField(fields, log::jsonStringField("kind", "runtime_mismatch"));
        appendField(fields, log::jsonStringField("reason",
            "the backend serves a different Super Resolution snippet"));
        appendField(fields, log::jsonStringField("path", runtime_path_utf8));
        appendField(fields, log::jsonStringField("sha256", runtime_sha));
        appendField(fields, log::jsonStringField("expected_runtime_sha256",
                                                 runtime::kDlssSr310916.sha256));
        logNow(log::Level::Error, "backend_unusable", fields);
        return false;
    }

    if (backendOptions::hasSrTierOverrides(settings.sr_options)) {
        const auto tiers = backendOptions::makeSrTiersOptions(settings.sr_options);
        int32_t tiers_status = -100;
        try {
            tiers_status = api.configure_sr_tiers(&tiers);
        } catch (...) {
            tiers_status = -100;
        }
        if (tiers_status != 0) {
            logInstallFailure("super_resolution", "sr_tiers_configure_failed",
                              "DlssgMod_ConfigureSrTiers returned an error",
                              "check the SuperResolution Tier* keys and the kernel pack");
            return false;
        }
    }
    const std::wstring kernel_set_path = resolveKernelSetPath(
        state.proxy_dir_utf8, settings.sr_kernel_set, L"sr_kernels.dll");
    const auto sr_options = backendOptions::makeSrOptions(
        settings.sr_options, kernel_set_path.c_str(), state.ini_path.c_str());
    int32_t configure_status = -100;
    try {
        configure_status = api.configure_sr(&sr_options);
    } catch (...) {
        configure_status = -100;
    }
    if (configure_status != 0) {
        logInstallFailure("super_resolution", "configure_failed",
                          "DlssgMod_ConfigureSr returned an error",
                          "check the [SuperResolution] keys and the kernel pack");
        return false;
    }

    DlssgModTuningOptions tuning = buildTuning(settings);
    const auto install = backendOptions::makeFeatureInstallOptions(
        state.log_path_wide.empty() ? nullptr : state.log_path_wide.c_str(),
        tuning, runtime_module, runtime_path_wide.c_str());
    int32_t status = -100;
    try {
        status = api.install_sr(&install);
    } catch (...) {
        status = -100;
    }
    std::string install_fields;
    appendField(install_fields, log::jsonNumberField("status", status));
    appendField(install_fields, log::jsonStringField("feature", "super_resolution"));
    appendField(install_fields, log::jsonStringField("runtime_sha256", runtime_sha));
    appendField(install_fields, log::jsonNumberField("configure_status", configure_status));
    appendField(install_fields, log::jsonStringField("mode",
        std::string(sr::modeName(settings.sr_options.mode))));
    logNow(log::Level::Info, "backend_install", install_fields);

    if (status != 0) {
        logInstallFailure("super_resolution", "install_failed",
                          "DlssgMod_InstallSr returned an error",
                          "check the backend log records and the SR kernel pack");
        return false;
    }
    state.sr_ready = true;
    return true;
}

bool installRrBackend(std::string_view runtime_sha,
                      std::string_view runtime_path_utf8,
                      const std::wstring& runtime_path_wide,
                      HMODULE runtime_module) {
    LoaderState& state = loaderState();
    std::lock_guard<std::recursive_mutex> lock(state.backend_mutex);
    if (state.rr_ready) return true;
    if (state.rr_install_attempted) return false;
    state.rr_install_attempted = true;
    if (!ensureBackendLoaded("ray_reconstruction")) return false;
    Settings& settings = state.settings;
    BackendApi& api = state.backend;

    if (runtime_sha != runtime::kDlssRr310900.sha256) {
        std::string fields;
        appendField(fields, log::jsonStringField("kind", "runtime_mismatch"));
        appendField(fields, log::jsonStringField("reason",
            "the backend serves a different Ray Reconstruction snippet"));
        appendField(fields, log::jsonStringField("path", runtime_path_utf8));
        appendField(fields, log::jsonStringField("sha256", runtime_sha));
        appendField(fields, log::jsonStringField("expected_runtime_sha256",
                                                 runtime::kDlssRr310900.sha256));
        logNow(log::Level::Error, "backend_unusable", fields);
        return false;
    }

    const std::wstring kernel_set_path = resolveKernelSetPath(
        state.proxy_dir_utf8, settings.rr_kernel_set, L"rr_kernels.dll");
    const auto rr_options = backendOptions::makeRrOptions(
        settings.rr_options, state.ini_path.c_str(), kernel_set_path.c_str());
    int32_t configure_status = -100;
    try {
        configure_status = api.configure_rr(&rr_options);
    } catch (...) {
        configure_status = -100;
    }
    if (configure_status != 0) {
        logInstallFailure("ray_reconstruction", "configure_failed",
                          "DlssgMod_ConfigureRr returned an error",
                          "check the [RayReconstruction] keys and the kernel pack");
        return false;
    }

    DlssgModTuningOptions tuning = buildTuning(settings);
    const auto install = backendOptions::makeFeatureInstallOptions(
        state.log_path_wide.empty() ? nullptr : state.log_path_wide.c_str(),
        tuning, runtime_module, runtime_path_wide.c_str());
    int32_t status = -100;
    try {
        status = api.install_rr(&install);
    } catch (...) {
        status = -100;
    }
    std::string install_fields;
    appendField(install_fields, log::jsonNumberField("status", status));
    appendField(install_fields, log::jsonStringField("feature", "ray_reconstruction"));
    appendField(install_fields, log::jsonStringField("runtime_sha256", runtime_sha));
    appendField(install_fields, log::jsonNumberField("configure_status", configure_status));
    logNow(log::Level::Info, "backend_install", install_fields);

    if (status != 0) {
        logInstallFailure("ray_reconstruction", "install_failed",
                          "DlssgMod_InstallRr returned an error",
                          "check the backend log records and the RR kernel pack");
        return false;
    }
    state.rr_ready = true;
    return true;
}

bool installBackendFor(runtimeRequest::Kind kind, std::string_view runtime_sha,
                       std::string_view runtime_path_utf8,
                       const std::wstring& runtime_path_wide,
                       HMODULE runtime_module) {
    switch (kind) {
        case runtimeRequest::Kind::FrameGeneration:
            return installFgBackend(runtime_sha, runtime_path_utf8, runtime_module);
        case runtimeRequest::Kind::SuperResolution:
            return installSrBackend(runtime_sha, runtime_path_utf8,
                                    runtime_path_wide, runtime_module);
        case runtimeRequest::Kind::RayReconstruction:
            return installRrBackend(runtime_sha, runtime_path_utf8,
                                    runtime_path_wide, runtime_module);
        default:
            return false;
    }
}

PrepareResult prepareLoadRequest(std::string_view requested, uint32_t flags) {
    PrepareResult result;
    LoaderState& state = loaderState();
    const auto cls = runtimeRequest::classify(requested, flags);
    if (!cls.isCodeLoad()) return result;
    if (cls.kind == runtimeRequest::Kind::Other ||
        cls.kind == runtimeRequest::Kind::Nvapi ||
        cls.kind == runtimeRequest::Kind::Streamline) {
        return result;
    }
    // Settings (and therefore log directory creation / file I/O) are read only
    // when a DLSS runtime is actually requested. Initializing on every unrelated
    // LoadLibrary call ran CRT file/path code under the loader lock and aborted
    // boot on Wine/Proton.
    if (!state.settings_loaded) initializeSettings();
    Settings& settings = state.settings;

    runtimeRequest::RuntimeMode mode = settings.runtime_mode;
    std::string configured = settings.runtime_path;
    std::string default_path(runtimeRequest::paths::kFgRuntime);
    std::string expected_sha(runtime::kDefaultRuntimeSha256);
    std::string expected_version(runtime::kDefaultRuntimeVersion);
    bool feature_enabled = settings.fg_enabled;
    if (cls.kind == runtimeRequest::Kind::SuperResolution) {
        mode = settings.sr_mode;
        configured = settings.sr_path;
        default_path = std::string(runtimeRequest::paths::kSrRuntime);
        expected_sha = runtime::kDlssSr310916.sha256;
        expected_version = runtime::kDlssSr310916.version;
        feature_enabled = settings.sr_enabled;
    } else if (cls.kind == runtimeRequest::Kind::RayReconstruction) {
        mode = settings.rr_mode;
        configured = settings.rr_path;
        default_path = std::string(runtimeRequest::paths::kRrRuntime);
        expected_sha = runtime::kDlssRr310900.sha256;
        expected_version = runtime::kDlssRr310900.version;
        feature_enabled = settings.rr_enabled;
    }

    if (!feature_enabled) {
        // Disabled feature: forward the game's request unchanged.
        return result;
    }

    const bool expand = mode == runtimeRequest::RuntimeMode::External;
    const std::wstring resolved_wide =
        (mode == runtimeRequest::RuntimeMode::Bundled)
            ? resolveFilePath(state.proxy_dir_utf8, std::string_view(),
                              default_path, false)
            : resolveFilePath(state.proxy_dir_utf8, configured, default_path,
                              expand);
    const std::string resolved_utf8 = wideToUtf8(resolved_wide.c_str());
    const auto hashed = proxy::hashFile(resolved_utf8);

    // If the game (or an earlier request) already mapped exactly this build,
    // adopt the existing module instead of loading a second copy.
    // Use GetModuleHandleExW for a pure lookup: GetModuleHandleW is hooked by
    // OptiScaler to lazily load nvngx_dlssg.dll through LoadLibraryW, which
    // would re-enter this LoadLibrary hook until the stack overflows.
    HMODULE existing = nullptr;
    const wchar_t* existing_name = nullptr;
    if (cls.kind == runtimeRequest::Kind::FrameGeneration) {
        existing_name = L"nvngx_dlssg.dll";
    } else if (cls.kind == runtimeRequest::Kind::SuperResolution) {
        existing_name = L"nvngx_dlss.dll";
    } else if (cls.kind == runtimeRequest::Kind::RayReconstruction) {
        existing_name = L"nvngx_dlssd.dll";
    }
    if (existing_name != nullptr &&
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            existing_name, &existing)) {
        existing = nullptr;
    }
    if (existing != nullptr) {
        wchar_t existing_path[MAX_PATH] = {};
        if (GetModuleFileNameW(existing, existing_path, MAX_PATH) > 0) {
            const auto existing_hash =
                proxy::hashFile(wideToUtf8(existing_path));
            if (existing_hash.ok && existing_hash.sha256 == expected_sha) {
                if (!installBackendFor(cls.kind, expected_sha, resolved_utf8,
                                       resolved_wide, existing)) {
                    result.action = 2;
                    return result;
                }
                std::string fields;
                appendField(fields, log::jsonStringField("mode",
                                                         runtimeRequest::runtimeModeName(mode)));
                appendField(fields, log::jsonStringField(
                                        "selected_source",
                                        runtimeRequest::selectedSourceName(
                                            runtimeRequest::selectedForMode(mode))));
                appendField(fields, log::jsonStringField(
                                        "source",
                                        runtimeRequest::sourceName(
                                            cls.source)));
                appendField(fields, log::jsonStringField("requested", requested));
                appendField(fields, log::jsonStringField("path", resolved_utf8));
                appendField(fields, log::jsonStringField("sha256", expected_sha));
                appendField(fields, log::jsonBoolField("adopted", true));
                logNow(log::Level::Info,
                       cls.kind == runtimeRequest::Kind::SuperResolution
                           ? "sr_runtime_adopted"
                           : cls.kind == runtimeRequest::Kind::RayReconstruction
                                 ? "rr_runtime_adopted"
                                 : runtimeRequest::redirectEvent(cls.kind),
                       fields);
                result.action = 1;
                result.module = existing;
                return result;
            }
        }
    }

    runtimeRequest::DecisionInput input;
    input.request = cls;
    input.mode = mode;
    input.sha256 = hashed.ok ? std::string_view(hashed.sha256) : std::string_view();
    input.expected_sha256 = expected_sha;
    input.expected_version = expected_version;
    input.resolved_exists = hashed.ok;
    const auto decision = runtimeRequest::decide(input);

    if (decision.action == runtimeRequest::Action::Refuse) {
        std::string fields;
        appendField(fields, log::jsonStringField("mode",
                                                 runtimeRequest::runtimeModeName(mode)));
        appendField(fields, log::jsonStringField("feature", decision.feature));
        appendField(fields, log::jsonStringField("requested", requested));
        appendField(fields, log::jsonStringField(
                                "configured", configured.empty() ? default_path
                                                                 : configured));
        appendField(fields, log::jsonStringField("path", resolved_utf8));
        appendField(fields, log::jsonStringField("sha256", hashed.ok ? hashed.sha256 : ""));
        appendField(fields, log::jsonStringField("expected_sha256", expected_sha));
        appendField(fields, log::jsonStringField("expected_version", expected_version));
        if (hashed.ok && hashed.sha256 != expected_sha) {
            const auto known =
                runtimeRequest::knownRuntimeBySha(hashed.sha256);
            if (known) {
                appendField(fields, log::jsonStringField("runtime_version",
                                                         known->version));
            }
        }
        appendField(fields, log::jsonStringField("reason", decision.reason));
        appendField(fields, log::jsonStringField(
                                "action",
                                std::string(decision.feature) +
                                    "_not_enabled: the " + cls.leaf +
                                    " load is refused"));
        if (mode == runtimeRequest::RuntimeMode::Bundled) {
            appendField(fields, log::jsonStringField(
                                    "runtime_sha256", expected_sha));
            appendField(fields, log::jsonStringField(
                                    "runtime_version", expected_version));
            appendField(fields, log::jsonStringField(
                                    "remedy",
                                    "replace dlssg_sm86\\runtime\\nvngx_dlssg.dll with the one from this release (the SHA-256 above)"));
        }
        logNow(log::Level::Error, decision.log_event, fields);
        result.action = 2;
        return result;
    }

    if (decision.action == runtimeRequest::Action::PassThrough) {
        if (!decision.log_event.empty()) {
            std::string fields;
            appendField(fields, log::jsonStringField("mode",
                                                     runtimeRequest::runtimeModeName(mode)));
            appendField(fields, log::jsonStringField("feature", decision.feature));
            appendField(fields, log::jsonStringField("requested", requested));
            appendField(fields, log::jsonStringField("path", resolved_utf8));
            appendField(fields, log::jsonStringField("reason", decision.reason));
            logNow(log::Level::Error, decision.log_event, fields);
        }
        return result;
    }

    // Substitute: log the redirect, load the verified file, install backend.
    {
        std::string fields;
        appendField(fields, log::jsonStringField("mode",
                                                 runtimeRequest::runtimeModeName(mode)));
        appendField(fields, log::jsonStringField(
                                "selected_source",
                                runtimeRequest::selectedSourceName(decision.selected)));
        appendField(fields, log::jsonStringField(
                                "source", runtimeRequest::sourceName(cls.source)));
        appendField(fields, log::jsonStringField("requested", requested));
        appendField(fields, log::jsonStringField("path", resolved_utf8));
        appendField(fields, log::jsonStringField("sha256", expected_sha));
        appendField(fields, log::jsonBoolField("game_runtime_used", false));
        logNow(log::Level::Info, decision.log_event, fields);
    }

    HMODULE loaded = g_realLoadLibraryExW != nullptr
                         ? g_realLoadLibraryExW(resolved_wide.c_str(), nullptr, 0)
                         : LoadLibraryExW(resolved_wide.c_str(), nullptr, 0);
    if (loaded == nullptr) {
        std::string fields;
        std::string action =
            std::string(decision.feature) + "_not_enabled: the " +
            cls.leaf + " load is refused";
        appendField(fields, log::jsonStringField("action", action));
        appendField(fields, log::jsonStringField("path", resolved_utf8));
        appendField(fields, log::jsonNumberField("load_error", GetLastError()));
        logNow(log::Level::Error, "runtime_selection_failed", fields);
        result.action = 2;
        return result;
    }

    if (!installBackendFor(cls.kind, expected_sha, resolved_utf8,
                           resolved_wide, loaded)) {
        std::string fields;
        std::string action =
            std::string(decision.feature) + "_not_enabled: the " +
            cls.leaf + " load is refused";
        appendField(fields, log::jsonStringField("action", action));
        appendField(fields, log::jsonStringField("path", resolved_utf8));
        logNow(log::Level::Error, "runtime_selection_failed", fields);
        FreeLibrary(loaded);
        result.action = 2;
        return result;
    }

    result.action = 1;
    result.module = loaded;
    return result;
}

void afterSuccessfulLoad(std::string_view requested, uint32_t flags,
                         HMODULE result) {
    if (result == nullptr) return;
    const auto cls = runtimeRequest::classify(requested, flags);
    if (!cls.isCodeLoad()) return;
    if (cls.kind == runtimeRequest::Kind::Nvapi) {
        arch_spoof::onNvapiLoaded();
    }
    arch_spoof::onDependencyLoaded();
}

HMODULE WINAPI hookedLoadLibraryW(LPCWSTR name) {
    if (name == nullptr) return g_realLoadLibraryW(name);
    try {
        const std::string requested = wideToUtf8(name);
        const PrepareResult prepared = prepareLoadRequest(requested, 0);
        if (prepared.action == 2) {
            SetLastError(ERROR_DLL_INIT_FAILED);
            return nullptr;
        }
        if (prepared.action == 1) return prepared.module;
        HMODULE result = g_realLoadLibraryW(name);
        afterSuccessfulLoad(requested, 0, result);
        return result;
    } catch (...) {
        return g_realLoadLibraryW(name);
    }
}

HMODULE WINAPI hookedLoadLibraryA(LPCSTR name) {
    if (name == nullptr) return g_realLoadLibraryA(name);
    try {
        const std::string requested(name);
        const PrepareResult prepared = prepareLoadRequest(requested, 0);
        if (prepared.action == 2) {
            SetLastError(ERROR_DLL_INIT_FAILED);
            return nullptr;
        }
        if (prepared.action == 1) return prepared.module;
        HMODULE result = g_realLoadLibraryA(name);
        afterSuccessfulLoad(requested, 0, result);
        return result;
    } catch (...) {
        return g_realLoadLibraryA(name);
    }
}

HMODULE WINAPI hookedLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) {
    if (name == nullptr) return g_realLoadLibraryExW(name, file, flags);
    try {
        const std::string requested = wideToUtf8(name);
        const PrepareResult prepared = prepareLoadRequest(requested, flags);
        if (prepared.action == 2) {
            SetLastError(ERROR_DLL_INIT_FAILED);
            return nullptr;
        }
        if (prepared.action == 1) return prepared.module;
        HMODULE result = g_realLoadLibraryExW(name, file, flags);
        afterSuccessfulLoad(requested, flags, result);
        return result;
    } catch (...) {
        return g_realLoadLibraryExW(name, file, flags);
    }
}

HMODULE WINAPI hookedLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    if (name == nullptr) return g_realLoadLibraryExA(name, file, flags);
    try {
        const std::string requested(name);
        const PrepareResult prepared = prepareLoadRequest(requested, flags);
        if (prepared.action == 2) {
            SetLastError(ERROR_DLL_INIT_FAILED);
            return nullptr;
        }
        if (prepared.action == 1) return prepared.module;
        HMODULE result = g_realLoadLibraryExA(name, file, flags);
        afterSuccessfulLoad(requested, flags, result);
        return result;
    } catch (...) {
        return g_realLoadLibraryExA(name, file, flags);
    }
}

void installLoadLibraryHooks() {
    HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    auto find = [&](const char* name) -> FARPROC {
        FARPROC proc = nullptr;
        if (kernelbase != nullptr) proc = GetProcAddress(kernelbase, name);
        if (proc == nullptr && kernel32 != nullptr) {
            proc = GetProcAddress(kernel32, name);
        }
        return proc;
    };
    g_realLoadLibraryW =
        reinterpret_cast<LoadLibraryWFn>(find("LoadLibraryW"));
    g_realLoadLibraryA =
        reinterpret_cast<LoadLibraryAFn>(find("LoadLibraryA"));
    g_realLoadLibraryExW =
        reinterpret_cast<LoadLibraryExWFn>(find("LoadLibraryExW"));
    g_realLoadLibraryExA =
        reinterpret_cast<LoadLibraryExAFn>(find("LoadLibraryExA"));

    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    if (g_realLoadLibraryW != nullptr) {
        DetourAttach(reinterpret_cast<void**>(&g_realLoadLibraryW),
                     reinterpret_cast<void*>(&hookedLoadLibraryW));
    }
    if (g_realLoadLibraryA != nullptr) {
        DetourAttach(reinterpret_cast<void**>(&g_realLoadLibraryA),
                     reinterpret_cast<void*>(&hookedLoadLibraryA));
    }
    if (g_realLoadLibraryExW != nullptr) {
        DetourAttach(reinterpret_cast<void**>(&g_realLoadLibraryExW),
                     reinterpret_cast<void*>(&hookedLoadLibraryExW));
    }
    if (g_realLoadLibraryExA != nullptr) {
        DetourAttach(reinterpret_cast<void**>(&g_realLoadLibraryExA),
                     reinterpret_cast<void*>(&hookedLoadLibraryExA));
    }
    DetourTransactionCommit();
    loaderState().hooks_installed = true;
}

void populateProxyState(HMODULE module) {
    LoaderState& state = loaderState();
    state.module = module;
    wchar_t path[1024] = {};
    if (GetModuleFileNameW(module, path, 1024) == 0) return;
    state.proxy_path = path;
    state.proxy_dir = dirOfWide(state.proxy_path);
    state.proxy_path_utf8 = wideToUtf8(state.proxy_path.c_str());
    state.proxy_dir_utf8 = wideToUtf8(state.proxy_dir.c_str());
    state.ini_path = state.proxy_dir + L"\\dlssg_sm86.ini";
    state.log_path_wide_storage.clear();
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        LoaderState& state = loaderState();
        populateProxyState(module);

        // Process-wide role election: first proxy active, later ones standby.
        const std::wstring mutex_name =
            L"Local\\DlssgSm86.Proxy." +
            std::to_wstring(static_cast<unsigned long>(GetCurrentProcessId()));
        HANDLE mutex = CreateMutexW(nullptr, FALSE, mutex_name.c_str());
        const bool already_exists = GetLastError() == ERROR_ALREADY_EXISTS;
        state.election_mutex = mutex;
        const proxy::Role role = proxy::electRole(already_exists);
        g_proxy_role_value = static_cast<int>(proxy::roleValue(role));

        // Standby proxies still resolve and forward every export, but install
        // no hooks, read no INI and write no log.
        resolveForwardersFromSystem();
        if (role == proxy::Role::Standby) return TRUE;

        // Kernel32-only peek decides the architecture spoof for the process
        // before the full INI can be parsed.
        state.startup_peek = arch_spoof::peekSpoofPolicy(state.ini_path.c_str());

        installLoadLibraryHooks();
        arch_spoof::install(arch_spoof::Trigger::DllMain, state.startup_peek);
        return TRUE;
    }
    if (reason == DLL_PROCESS_DETACH) {
        if (g_proxy_role_value == static_cast<int>(proxy::kRoleActive)) {
            // No file I/O here: DllMain(DLL_PROCESS_DETACH) can run under the
            // loader lock. Log records are flushed after each write.
            arch_spoof::shutdown();
        }
        return TRUE;
    }
    return TRUE;
}

#endif // _WIN32
