#include "proxy/loader/arch_spoof.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "common/device_sm.h"
#include "proxy/loader/log.h"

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
    out += log::jsonStringField("spoof_arch_value", archValueName(value));
    out += ',';
    out += log::jsonNumberField("reported_arch_turing", sm::kArchBlackwell);
    out += ',';
    out += log::jsonNumberField("reported_arch_ampere", sm::kArchAda);
    out += ',';
    out += log::jsonRawField("rewrites_archs", "[432,400]");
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
constexpr uint32_t kNvapiGpuGetArchInfoId = 0xA4B3B8F6u;
constexpr char kNvapiExportName[] = "nvapi_QueryInterface";
constexpr size_t kTrampolineSize = 14;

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

uint8_t* findExecutablePadding(uint8_t* base, IMAGE_NT_HEADERS* nt,
                               size_t length) {
    IMAGE_SECTION_HEADER* section =
        reinterpret_cast<IMAGE_SECTION_HEADER*>(
            reinterpret_cast<uint8_t*>(&nt->OptionalHeader) +
            nt->FileHeader.SizeOfOptionalHeader);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if ((section[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        uint8_t* start = base + section[i].VirtualAddress;
        size_t size = section[i].Misc.VirtualSize;
        if (size == 0) size = section[i].SizeOfRawData;
        size_t run = 0;
        for (size_t index = size; index > 0; --index) {
            const uint8_t byte = start[index - 1];
            if (byte == 0x00 || byte == 0xcc) {
                ++run;
                if (run == length) return start + (index - 1);
            } else {
                run = 0;
            }
        }
    }
    return nullptr;
}

void* hookNvapiQueryInterface(uint32_t id);

bool installExportRedirect(HMODULE nvapi, NvapiQueryInterfaceFn* original_out) {
    if (nvapi == nullptr) return false;
    uint8_t* base = reinterpret_cast<uint8_t*>(nvapi);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_DATA_DIRECTORY& export_directory =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (export_directory.VirtualAddress == 0 || export_directory.Size == 0) {
        return false;
    }
    auto* exports = reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(
        base + export_directory.VirtualAddress);
    auto* function_table = reinterpret_cast<DWORD*>(
        base + exports->AddressOfFunctions);
    auto* name_table =
        reinterpret_cast<DWORD*>(base + exports->AddressOfNames);
    auto* ordinal_table =
        reinterpret_cast<WORD*>(base + exports->AddressOfNameOrdinals);

    bool found = false;
    uint32_t function_index = 0;
    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        const char* name = reinterpret_cast<const char*>(base + name_table[i]);
        if (std::strcmp(name, kNvapiExportName) == 0) {
            const WORD index = ordinal_table[i];
            if (index >= exports->NumberOfFunctions) return false;
            function_index = index;
            found = true;
            break;
        }
    }
    if (!found) return false;

    uint8_t** entry = reinterpret_cast<uint8_t**>(
        &function_table[function_index]);
    uint8_t* target = *entry;
    uint8_t* trampoline = findExecutablePadding(base, nt, kTrampolineSize);
    if (trampoline == nullptr) return false;

    DWORD old_protect = 0;
    if (!VirtualProtect(trampoline, kTrampolineSize,
                        PAGE_EXECUTE_READWRITE, &old_protect)) {
        return false;
    }
    uint8_t code[kTrampolineSize] = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t hook_address =
        reinterpret_cast<uintptr_t>(&hookNvapiQueryInterface);
    std::memcpy(code + 6, &hook_address, sizeof(hook_address));
    std::memcpy(trampoline, code, kTrampolineSize);
    DWORD ignored = 0;
    VirtualProtect(trampoline, kTrampolineSize, old_protect, &ignored);
    FlushInstructionCache(GetCurrentProcess(), trampoline, kTrampolineSize);
    *original_out = reinterpret_cast<NvapiQueryInterfaceFn>(target);
    *entry = trampoline;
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
    } else {
        peek.value = spoof::ArchSpoofValue::Auto;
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
