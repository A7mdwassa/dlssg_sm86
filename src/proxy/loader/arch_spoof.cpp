#include "proxy/loader/arch_spoof.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "common/device_sm.h"
#include "proxy/loader/detours_api.h"
#include "proxy/loader/log.h"
#include "proxy/loader/nvapi_cu_bridge.h"

namespace dlssg::proxy::arch_spoof {

namespace {

std::string archValueName(spoof::ArchSpoofValue value) {
    switch (value) {
        case spoof::ArchSpoofValue::Ada: return "ada";
        case spoof::ArchSpoofValue::Blackwell: return "blackwell";
        case spoof::ArchSpoofValue::Auto: return "auto";
    }
    return "auto";
}

} // namespace

void DelayedLog::push(bool automatic, std::string event, std::string fields,
                      int level) {
    pending_.push_back(Pending{SpoofRecord{automatic, level, std::move(event),
                                           std::move(fields)}});
}

std::vector<SpoofRecord> DelayedLog::drain() {
    std::vector<SpoofRecord> out;
    if (!settings_ready_) return out;
    std::vector<Pending> kept;
    kept.reserve(pending_.size());
    for (auto& entry : pending_) {
        const bool ready =
            !entry.record.automatic || automatic_released_;
        if (ready) {
            out.push_back(std::move(entry.record));
        } else {
            kept.push_back(std::move(entry));
        }
    }
    pending_ = std::move(kept);
    return out;
}

std::string installedFields(Trigger trigger, bool automatic,
                            spoof::ArchSpoofValue value) {
    std::string out;
    out += log::jsonStringField("trigger", triggerName(trigger));
    out += ',';
    out += log::jsonBoolField("default", automatic);
    out += ',';
    const uint32_t reported_turing =
        value == spoof::ArchSpoofValue::Ada ? sm::kArchAda : sm::kArchBlackwell;
    const uint32_t reported_ampere =
        value == spoof::ArchSpoofValue::Blackwell ? sm::kArchBlackwell : sm::kArchAda;
    out += log::jsonStringField("spoof_arch_value", archValueName(value));
    out += ',';
    out += log::jsonNumberField("reported_arch_turing", reported_turing);
    out += ',';
    out += log::jsonNumberField("reported_arch_ampere", reported_ampere);
    out += ',';
    out += log::jsonRawField(
        "rewrites_archs",
        "[" + std::to_string(reported_turing) + "," +
            std::to_string(reported_ampere) + "]");
    out += ',';
    out += log::jsonRawField(
        "excluded_modules",
        R"(["_nvngx.dll","nvapi.dll","sm86_backend.dll","\\driverstore\\filerepository\\","\\nvidia\\ngx\\models\\"])");
    out += ',';
    out += log::jsonNumberField("struct_version", 1);
    return out;
}

std::string appliedFields(std::string_view module_path, uint32_t offset,
                          uint32_t real_arch, uint32_t reported_arch) {
    std::string out;
    out += log::jsonStringField("caller", module_path);
    out += ',';
    out += log::jsonStringField("path", module_path);
    out += ',';
    out += log::jsonNumberField("offset", offset);
    out += ',';
    out += log::jsonNumberField("real_arch", real_arch);
    out += ',';
    out += log::jsonNumberField("reported_arch", reported_arch);
    return out;
}

std::string excludedFields(std::string_view module_path, uint32_t real_arch) {
    std::string out;
    out += log::jsonStringField("caller", module_path);
    out += ',';
    out += log::jsonStringField("path", module_path);
    out += ',';
    out += log::jsonNumberField("real_arch", real_arch);
    return out;
}

std::string inertFields(uint32_t real_arch) {
    std::string out;
    out += log::jsonNumberField("real_arch", real_arch);
    out += ',';
    out += log::jsonRawField("rewritten_archs", "[432,400]");
    return out;
}

std::string mismatchFields(const spoof::Peek& peek, bool parsed_enabled,
                           bool parsed_install,
                           spoof::ArchSpoofValue parsed_value) {
    std::string out;
    out += log::jsonRawField(
        "peek",
        "{" + log::jsonBoolField("enabled", peek.enabled) + "," +
            log::jsonBoolField("install_spoof", peek.install_spoof) + "," +
            log::jsonStringField("value", archValueName(peek.value)) + "}");
    out += ',';
    out += log::jsonRawField(
        "parsed",
        "{" + log::jsonBoolField("enabled", parsed_enabled) + "," +
            log::jsonBoolField("install_spoof", parsed_install) + "," +
            log::jsonStringField("value", archValueName(parsed_value)) + "}");
    out += ',';
    out += log::jsonStringField(
        "reason",
        "the first read stands for the whole process: what the game is told about the GPU architecture never changes mid-session");
    return out;
}

#ifdef _WIN32

#include <windows.h>

namespace {

using NvapiQueryInterfaceFn = void* (*)(uint32_t);
using NvapiGpuGetArchInfoFn = int (*)(void*, void*);

// NvAPI_GPU_GetArchInfo interface id (NVAPI fixed interface GUID).
// Verified against the shipped version.dll (cmp ebx, 0xd8265d24).
constexpr uint32_t kNvapiGpuGetArchInfoId =
    kNvapiGpuGetArchInfoInterfaceId;
constexpr char kNvapiExportName[] = "nvapi_QueryInterface";

struct NvapiArchInfo {
    uint32_t version;
    uint32_t architecture;
    uint32_t implementation;
    uint32_t revision;
};

struct WindowsState {
    std::mutex mutex;
    DelayedLog queue;
    spoof::Peek peek;
    spoof::Policy policy;
    bool peek_valid = false;
    bool install_attempted = false;
    bool install_ok = false;
    bool settings_seen = false;
    bool turing_host = false;
    bool inert_logged = false;
    NvapiQueryInterfaceFn original_query = nullptr;
    NvapiGpuGetArchInfoFn original_get_arch = nullptr;
    std::vector<std::string> applied_modules;
    std::vector<std::string> excluded_modules;
};

WindowsState& state() {
    static WindowsState instance;
    return instance;
}

void flushReady() {
    std::vector<SpoofRecord> records;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.settings_seen) return;
        records = s.queue.drain();
    }
    for (const auto& record : records) {
        log::write(static_cast<log::Level>(record.level), record.event,
                   record.fields);
    }
}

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

std::string modulePathForAddress(void* address, HMODULE* module_out = nullptr) {
    if (address == nullptr) return {};
    HMODULE module = nullptr;
    // GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS = 0x00000004
    if (!GetModuleHandleExW(0x00000004u,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        module == nullptr) {
        return {};
    }
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    if (module_out != nullptr) *module_out = module;
    return wideToUtf8(path);
}

void* hookNvapiQueryInterface(uint32_t id);

bool installExportRedirect(HMODULE nvapi, NvapiQueryInterfaceFn* original_out) {
    if (nvapi == nullptr) return false;
    auto target = reinterpret_cast<NvapiQueryInterfaceFn>(
        GetProcAddress(nvapi, kNvapiExportName));
    if (target == nullptr) return false;
    NvapiQueryInterfaceFn trampoline = target;
    // Detours patches the function prologue directly, so hooking does not
    // depend on executable padding in nvapi64.dll (dxvk-nvapi has none) or
    // on writing an absolute pointer into the PE's 32-bit export RVA table.
    if (DetourTransactionBegin() != 0) return false;
    DetourUpdateThread(GetCurrentThread());
    const long attach_status =
        DetourAttach(reinterpret_cast<void**>(&trampoline),
                     reinterpret_cast<void*>(&hookNvapiQueryInterface));
    if (attach_status != 0) {
        DetourTransactionAbort();
        return false;
    }
    if (DetourTransactionCommit() != 0) return false;
    *original_out = trampoline;
    return true;
}


int hookedNvapiGpuGetArchInfo(void* gpu, void* info_pointer) {
    NvapiGpuGetArchInfoFn original = nullptr;
    spoof::Policy policy;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_get_arch;
        policy = s.policy;
    }
    if (original == nullptr || info_pointer == nullptr) return -1;
    const int status = original(gpu, info_pointer);
    if (status != 0) return status;

    auto* info = reinterpret_cast<NvapiArchInfo*>(info_pointer);
    const uint32_t real_arch = info->architecture;
    nvapi_bridge::observeRealArch(real_arch);

    void* caller = nullptr;
    RtlCaptureStackBackTrace(0, 1, &caller, nullptr);
    HMODULE caller_module = nullptr;
    const std::string caller_path = modulePathForAddress(caller, &caller_module);

    uint32_t reported = real_arch;
    const bool rewritten =
        spoof::applySpoofForCaller(real_arch, caller_path, policy, reported);
    if (rewritten) {
        info->architecture = reported;
        const uint32_t offset =
            caller_module != nullptr
                ? static_cast<uint32_t>(
                      reinterpret_cast<uintptr_t>(caller) -
                      reinterpret_cast<uintptr_t>(caller_module))
                : 0u;
        bool should_flush = false;
        {
            WindowsState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            if (std::find(s.applied_modules.begin(), s.applied_modules.end(),
                          caller_path) == s.applied_modules.end()) {
                s.applied_modules.push_back(caller_path);
                s.queue.push(policy.automatic, "arch_spoof_applied",
                             appliedFields(caller_path, offset, real_arch,
                                           reported),
                             2);
            }
            if (real_arch == sm::kArchTuring) s.turing_host = true;
            if (spoof::releaseRecords(policy, s.turing_host, true)) {
                s.queue.releaseAutomatic();
                should_flush = s.settings_seen;
            }
        }
        if (should_flush) flushReady();
    } else if (!caller_path.empty() && spoof::isExcludedModule(caller_path)) {
        bool should_flush = false;
        {
            WindowsState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            if (std::find(s.excluded_modules.begin(), s.excluded_modules.end(),
                          caller_path) == s.excluded_modules.end()) {
                s.excluded_modules.push_back(caller_path);
                s.queue.push(policy.automatic, "arch_spoof_excluded",
                             excludedFields(caller_path, real_arch), 2);
            }
            should_flush = s.settings_seen;
        }
        if (should_flush) flushReady();
    } else if (policy.install && real_arch != sm::kArchTuring &&
               real_arch != sm::kArchAmpere) {
        bool should_flush = false;
        {
            WindowsState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            if (!s.inert_logged) {
                s.inert_logged = true;
                s.queue.push(policy.automatic, "arch_spoof_inert",
                             inertFields(real_arch), 2);
            }
            should_flush = s.settings_seen;
        }
        if (should_flush) flushReady();
    }
    return status;
}

void* hookNvapiQueryInterface(uint32_t id) {
    NvapiQueryInterfaceFn original = nullptr;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_query;
    }
    if (original == nullptr) return nullptr;
    void* function = original(id);
    if (id == kNvapiGpuGetArchInfoId && function != nullptr) {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.original_get_arch = reinterpret_cast<NvapiGpuGetArchInfoFn>(function);
        return reinterpret_cast<void*>(&hookedNvapiGpuGetArchInfo);
    }
    if (void* bridged = nvapi_bridge::resolveInterface(id, function)) {
        return bridged;
    }
    return function;
}

void installLocked(Trigger trigger, const spoof::Peek& peek) {
    bool automatic = true;
    bool do_flush = false;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.peek = peek;
        s.policy = spoof::policyFromPeek(peek);
        s.peek_valid = true;
        automatic = !peek.explicit_spoof_key;
        if (!peek.install_spoof) {
            if (!s.install_attempted) {
                s.install_attempted = true;
                s.queue.push(automatic, "arch_spoof_disabled",
                             log::jsonBoolField("redirect_installed", false),
                             1);
            }
            do_flush = s.settings_seen;
        } else if (s.install_ok || s.install_attempted) {
            return;
        } else {
            HMODULE nvapi = GetModuleHandleW(L"nvapi64.dll");
            if (nvapi == nullptr) {
                if (trigger == Trigger::Settings ||
                    trigger == Trigger::Backend) {
                    s.queue.push(
                        automatic, "arch_spoof_unavailable",
                        log::jsonStringField("reason",
                                             "nvapi64.dll is not loaded"),
                        1);
                    do_flush = s.settings_seen;
                }
            } else {
                s.install_attempted = true;
                NvapiQueryInterfaceFn original = nullptr;
                if (installExportRedirect(nvapi, &original)) {
                    s.original_query = original;
                    s.install_ok = true;
                    s.queue.push(automatic, "arch_spoof_installed",
                                 installedFields(trigger, automatic, peek.value),
                                 2);
                } else {
                    s.queue.push(
                        automatic, "arch_spoof_unavailable",
                        log::jsonStringField(
                            "reason",
                            "nvapi64.dll could not be patched: no export directory, export nvapi_QueryInterface missing, module pin failed, or no usable free padding in an executable section"),
                        1);
                }
                do_flush = s.settings_seen;
            }
        }
    }
    if (do_flush) flushReady();
}

} // namespace

spoof::Peek peekSpoofPolicy(const wchar_t* ini_path) noexcept {
    wchar_t enabled_w[64] = {};
    wchar_t spoof_w[64] = {};
    wchar_t value_w[64] = {};
    if (ini_path != nullptr) {
        GetPrivateProfileStringW(L"General", L"Enabled", L"", enabled_w, 63,
                                 ini_path);
        GetPrivateProfileStringW(L"Compatibility", L"SpoofArchToGame", L"",
                                 spoof_w, 63, ini_path);
        GetPrivateProfileStringW(L"Compatibility", L"SpoofArchValue", L"",
                                 value_w, 63, ini_path);
    }
    char enabled[64] = {};
    char spoof[64] = {};
    char value[64] = {};
    for (int i = 0; i < 63; ++i) {
        const wchar_t c = enabled_w[i];
        if (c == 0) break;
        enabled[i] = (c > 0 && c < 128) ? static_cast<char>(c) : '?';
    }
    for (int i = 0; i < 63; ++i) {
        const wchar_t c = spoof_w[i];
        if (c == 0) break;
        spoof[i] = (c > 0 && c < 128) ? static_cast<char>(c) : '?';
    }
    for (int i = 0; i < 63; ++i) {
        const wchar_t c = value_w[i];
        if (c == 0) break;
        value[i] = (c > 0 && c < 128) ? static_cast<char>(c) : '?';
    }

    auto normalize = [](char* buffer) {
        int begin = 0;
        int end = 0;
        while (buffer[end] != 0) ++end;
        while (begin < end && (buffer[begin] == ' ' || buffer[begin] == '\t')) {
            ++begin;
        }
        while (end > begin &&
               (buffer[end - 1] == ' ' || buffer[end - 1] == '\t' ||
                buffer[end - 1] == '\r' || buffer[end - 1] == '\n')) {
            --end;
        }
        for (int i = begin; i < end; ++i) {
            char c = buffer[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            buffer[i - begin] = c;
        }
        buffer[end - begin] = 0;
    };
    auto equals = [](const char* a, const char* b) {
        while (*a != 0 && *b != 0) {
            if (*a != *b) return false;
            ++a;
            ++b;
        }
        return *a == 0 && *b == 0;
    };
    normalize(enabled);
    normalize(spoof);
    normalize(value);

    spoof::Peek peek;
    peek.enabled = !equals(enabled, "0");
    if (enabled[0] == 0 || equals(spoof, "auto")) {
        peek.install_spoof = true;
        peek.explicit_spoof_key = false;
    } else if (equals(spoof, "0")) {
        peek.install_spoof = false;
        peek.explicit_spoof_key = true;
    } else if (equals(spoof, "1")) {
        peek.install_spoof = true;
        peek.explicit_spoof_key = true;
    } else {
        peek.install_spoof = true;
        peek.explicit_spoof_key = false;
    }
    if (equals(value, "ada") || equals(value, "0x190")) {
        peek.value = spoof::ArchSpoofValue::Ada;
        peek.explicit_value_key = true;
    } else if (equals(value, "blackwell") || equals(value, "0x1b0")) {
        peek.value = spoof::ArchSpoofValue::Blackwell;
        peek.explicit_value_key = true;
    } else if (equals(value, "auto")) {
        peek.value = spoof::ArchSpoofValue::Auto;
        peek.explicit_value_key = false;
    } else {
        peek.value = spoof::ArchSpoofValue::Blackwell;
        peek.explicit_value_key = false;
    }
    return peek;
}

void install(Trigger trigger, const spoof::Peek& peek) {
    installLocked(trigger, peek);
}

void onNvapiLoaded() {
    bool valid = false;
    spoof::Peek peek;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        valid = s.peek_valid;
        peek = s.peek;
    }
    if (!valid) {
        spoof::Peek defaults;
        defaults.enabled = true;
        defaults.install_spoof = true;
        installLocked(Trigger::NvapiLoad, defaults);
        return;
    }
    installLocked(Trigger::NvapiLoad, peek);
}

void onDependencyLoaded() {
    spoof::Peek peek;
    bool should_attempt = false;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.install_ok || s.install_attempted || !s.peek_valid) return;
        if (GetModuleHandleW(L"nvapi64.dll") == nullptr) return;
        peek = s.peek;
        should_attempt = true;
    }
    if (should_attempt) installLocked(Trigger::DependencyLoad, peek);
}

void onSettingsParsed(bool parsed_enabled, bool parsed_install,
                      spoof::ArchSpoofValue parsed_value) {
    bool mismatch = false;
    spoof::Peek peek;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.settings_seen = true;
        s.queue.setSettingsParsed();
        peek = s.peek;
        mismatch = s.peek_valid &&
                   !spoof::peekMatchesParsed(peek, parsed_enabled,
                                             parsed_install, parsed_value);
        if (mismatch) {
            s.queue.push(false, "spoof_policy_mismatch",
                         mismatchFields(peek, parsed_enabled, parsed_install,
                                        parsed_value),
                         1);
        }
    }
    flushReady();
}

void releaseSpoofRecords() {
    bool should_flush = false;
    {
        WindowsState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.turing_host = true;
        s.queue.releaseAutomatic();
        should_flush = s.settings_seen;
    }
    if (should_flush) flushReady();
}

void shutdown() {
    // No file I/O here: DllMain(DLL_PROCESS_DETACH) can run under the loader
    // lock. The log module is closed by the loader after settings are active,
    // not from here.
}

bool installed() noexcept {
    WindowsState& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.install_ok;
}

#endif // _WIN32

} // namespace dlssg::proxy::arch_spoof
