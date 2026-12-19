#include "backend/runtimes/310_9_x/backend_core.h"

#include "common/mod_api.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "pack/fg_manifest.h"
#include "pack/sha256.h"

using namespace dlssg::backend;

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "common/bridge.h"
#include "common/device_sm.h"
#include "common/kernel_selection.h"

namespace {

using CreateCuModuleFn = int32_t(__stdcall*)(void*, const void*, uint32_t, void**);
using GetGpuArchitectureFn = uint32_t(__stdcall*)();
using GetGpuFn = uint32_t(__stdcall*)(void*);
using PopulateParametersFn = int64_t(__stdcall*)(void*, void*, void*);
using EvaluateFeatureFn = uint64_t(__stdcall*)(void*, void*, void*, void*);

struct ImageBlob {
    const uint8_t* data = nullptr;
    uint32_t size = 0;
};

struct WindowsBackendState {
    std::mutex mutex;
    uint32_t log_level = 2;
    bool log_to_file = true;
    std::wstring log_path;
    std::string exe_name;

    bool installed = false;
    bool active = false;
    bool original = false;
    bool turing_host = false;
    uint32_t physical_sm = 0;
    uint32_t physical_arch = 0;
    uint32_t target_sm = 86;
    bool use_cubin = false;
    const dlssg::profile::RuntimeProfile* profile = nullptr;
    HMODULE runtime_module = nullptr;
    HMODULE pack_module = nullptr;
    std::wstring pack_path;
    fgPack::Manifest manifest;
    std::unordered_map<std::string, const fgPack::KernelRow*> kernel_by_identity;
    std::unordered_map<uint32_t, ImageBlob> images;
    uint32_t image_count = 0;
    uint64_t image_bytes = 0;

    uint32_t max_generated_frames = 3;
    CreateCuModuleFn real_create_cu_module = nullptr;
    GetGpuArchitectureFn real_get_gpu_architecture = nullptr;
    GetGpuFn real_get_gpu = nullptr;
    PopulateParametersFn real_populate = nullptr;
    EvaluateFeatureFn real_evaluate_feature = nullptr;
    void* evaluate_hook_target = nullptr;
    bool hooks_installed = false;
    bool pack_found = false;
    bool pack_accepted = false;
};

WindowsBackendState& winState() {
    static WindowsBackendState value;
    return value;
}

std::atomic<uint64_t> gCuSubstituted{0};
std::atomic<uint64_t> gCuPassthrough{0};
std::atomic<uint64_t> gEvalCalls{0};
std::atomic<uint64_t> gEvalMfgCalls{0};
std::atomic<uint32_t> gEvalLastCount{0};
std::atomic<uint32_t> gEvalLastIndex{0};
std::atomic<uint64_t> gEvalLastStatus{0};

std::string jsonEscape(std::string_view input) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8);
    for (const unsigned char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += kHex[(c >> 4) & 0x0f];
                    out += kHex[c & 0x0f];
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string jsonString(std::string_view name, std::string_view value) {
    return "\"" + std::string(name) + "\":\"" + jsonEscape(value) + "\"";
}

std::string jsonNumber(std::string_view name, int64_t value) {
    return "\"" + std::string(name) + "\":" + std::to_string(value);
}

std::string jsonBool(std::string_view name, bool value) {
    return "\"" + std::string(name) + "\":" + (value ? "true" : "false");
}

std::string wideToUtf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value.data(),
                                           static_cast<int>(value.size()), nullptr,
                                           0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(std::string_view value) {
    if (value.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        out.data(), needed);
    return out;
}

std::wstring modulePathW(HMODULE module) {
    wchar_t path[MAX_PATH * 4] = {};
    const DWORD length = GetModuleFileNameW(module, path,
                                            static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) return {};
    return std::wstring(path, length);
}

std::wstring parentDir(std::wstring path) {
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    return path.substr(0, slash);
}

std::wstring fileNameW(std::wstring path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

void logEvent(uint32_t level, std::string_view event, std::string_view fields) {
    WindowsBackendState& state = winState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.log_path.empty() || !state.log_to_file || state.log_level == 0 ||
        level > state.log_level) {
        return;
    }
    SYSTEMTIME local{};
    GetLocalTime(&local);
    char timestamp[64] = {};
    std::snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02u %02u:%02u:%02u.%03u",
                  local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute,
                  local.wSecond, local.wMilliseconds);
    const char letter = level <= 1 ? 'E' : (level == 2 ? 'I' : 'D');
    std::string line(timestamp);
    line += "  pid ";
    line += std::to_string(GetCurrentProcessId());
    line += "  ";
    line += state.exe_name.empty() ? "unknown" : state.exe_name;
    line += "  ";
    line += letter;
    line += "  {\"event\":\"";
    line += jsonEscape(event);
    line += '"';
    if (!fields.empty()) {
        line += ',';
        line += fields;
    }
    line += "}\n";
    HANDLE file = CreateFileW(state.log_path.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(file);
}

bool readFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
        size.QuadPart > (512ll * 1024ll * 1024ll)) {
        CloseHandle(file);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t offset = 0;
    while (offset < out.size()) {
        DWORD chunk = 0;
        const DWORD want = static_cast<DWORD>(
            std::min<size_t>(out.size() - offset, 1u << 20));
        if (!ReadFile(file, out.data() + offset, want, &chunk, nullptr) || chunk == 0) {
            CloseHandle(file);
            return false;
        }
        offset += chunk;
    }
    CloseHandle(file);
    return true;
}

bool sha256File(const std::wstring& path, std::string& hex) {
    std::vector<uint8_t> bytes;
    if (!readFileBytes(path, bytes)) return false;
    dlssg::sha256::Hasher hasher;
    hasher.updateBytes(bytes.data(), bytes.size());
    hex = hasher.hexFinish();
    return true;
}

bool runtimeModuleLooksValid(HMODULE module) {
    if (module == nullptr) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(module, &info, sizeof(info)) == 0) return false;
    if (info.Type != MEM_IMAGE) return false;
    const auto* base = reinterpret_cast<const uint8_t*>(info.AllocationBase);
    if (base == nullptr || reinterpret_cast<uintptr_t>(base) != reinterpret_cast<uintptr_t>(module)) return false;
    __try {
        if (base[0] != 'M' || base[1] != 'Z') return false;
        const auto pe_offset = *reinterpret_cast<const uint32_t*>(base + 0x3c);
        if (pe_offset > 0x10000000u) return false;
        const uint8_t* pe = base + pe_offset;
        if (pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

struct GpuInfo {
    bool cuda_available = false;
    uint32_t sm = 0;
    uint32_t arch = 0;
    uint32_t cuda_version = 0;
    std::string name;
};

GpuInfo detectGpu(uint32_t route_flags) {
    GpuInfo out;
    HMODULE cuda = LoadLibraryW(L"nvcuda.dll");
    if (cuda == nullptr) cuda = LoadLibraryW(L"nvcuda64.dll");
    if (cuda != nullptr) {
        using CuInitFn = int(__stdcall*)(unsigned int);
        using CuDeviceGetCountFn = int(__stdcall*)(int*);
        using CuDeviceGetFn = int(__stdcall*)(int*, int);
        using CuDeviceGetAttributeFn = int(__stdcall*)(int*, int, int);
        using CuDeviceGetNameFn = int(__stdcall*)(char*, int, int);
        using CuDriverGetVersionFn = int(__stdcall*)(int*);
        auto cuInit = reinterpret_cast<CuInitFn>(GetProcAddress(cuda, "cuInit"));
        auto cuDeviceGetCount = reinterpret_cast<CuDeviceGetCountFn>(
            GetProcAddress(cuda, "cuDeviceGetCount"));
        auto cuDeviceGet = reinterpret_cast<CuDeviceGetFn>(
            GetProcAddress(cuda, "cuDeviceGet"));
        auto cuDeviceGetAttribute = reinterpret_cast<CuDeviceGetAttributeFn>(
            GetProcAddress(cuda, "cuDeviceGetAttribute"));
        auto cuDeviceGetName = reinterpret_cast<CuDeviceGetNameFn>(
            GetProcAddress(cuda, "cuDeviceGetName"));
        auto cuDriverGetVersion = reinterpret_cast<CuDriverGetVersionFn>(
            GetProcAddress(cuda, "cuDriverGetVersion"));
        int version = 0;
        if (cuInit != nullptr && cuDriverGetVersion != nullptr &&
            cuInit(0) == 0 && cuDriverGetVersion(&version) == 0) {
            out.cuda_version = static_cast<uint32_t>(version);
            out.cuda_available = true;
        }
        int count = 0;
        if (out.cuda_available && cuDeviceGetCount != nullptr &&
            cuDeviceGetCount(&count) == 0 && count > 0) {
            bool found = false;
            for (int i = 0; i < count && i < 32; ++i) {
                int dev = 0;
                if (cuDeviceGet == nullptr || cuDeviceGet(&dev, i) != 0) continue;
                int major = 0, minor = 0;
                if (cuDeviceGetAttribute == nullptr ||
                    cuDeviceGetAttribute(&major, 75, dev) != 0 ||
                    cuDeviceGetAttribute(&minor, 76, dev) != 0) {
                    continue;
                }
                char name[256] = {};
                if (cuDeviceGetName != nullptr) {
                    cuDeviceGetName(name, sizeof(name), dev);
                }
                const uint32_t sm = static_cast<uint32_t>(major * 10 + minor);
                const bool rtx = dlssg::sm::isRtxName(name);
                const uint32_t preferred = (route_flags & dlssg::bridge::kFlagTargetSm75) ? 75u : 86u;
                if (!found || (rtx && sm == preferred) ||
                    (rtx && !dlssg::sm::isRtxName(out.name))) {
                    out.sm = sm;
                    out.name = name;
                    found = true;
                    if (rtx && sm == preferred) break;
                }
            }
            if (!found) {
                int major = 0, minor = 0, dev = 0;
                if (cuDeviceGet != nullptr && cuDeviceGet(&dev, 0) == 0 &&
                    cuDeviceGetAttribute != nullptr &&
                    cuDeviceGetAttribute(&major, 75, dev) == 0 &&
                    cuDeviceGetAttribute(&minor, 76, dev) == 0) {
                    out.sm = static_cast<uint32_t>(major * 10 + minor);
                    char name[256] = {};
                    if (cuDeviceGetName != nullptr) {
                        cuDeviceGetName(name, sizeof(name), dev);
                        out.name = name;
                    }
                }
            }
        }
    }
    if (!out.cuda_available || out.sm == 0) {
        out.cuda_available = true;
        out.cuda_version = out.cuda_version == 0 ? dlssg::sm::kMinCudaVersion : out.cuda_version;
        out.sm = (route_flags & dlssg::bridge::kFlagTargetSm75) ? 75u : 86u;
        out.name = "NVIDIA RTX (fallback)";
    }
    switch (out.sm) {
        case 75: out.arch = dlssg::sm::kArchTuring; break;
        case 86: out.arch = dlssg::sm::kArchAmpere; break;
        case 89: out.arch = dlssg::sm::kArchAda; break;
        case 100:
        case 120: out.arch = dlssg::sm::kArchBlackwell; break;
        default: out.arch = dlssg::sm::kArchAmpere; break;
    }
    return out;
}

std::string identityKey(std::string_view sha256, uint64_t size) {
    return std::string(sha256) + ":" + std::to_string(size);
}

bool loadPackResource(HMODULE pack, LPCWSTR name, std::string_view& out) {
    HRSRC resource = FindResourceW(pack, name, MAKEINTRESOURCEW(10));
    if (resource == nullptr) return false;
    const DWORD size = SizeofResource(pack, resource);
    if (size == 0) return false;
    HGLOBAL loaded = LoadResource(pack, resource);
    if (loaded == nullptr) return false;
    const void* data = LockResource(loaded);
    if (data == nullptr) return false;
    out = std::string_view(static_cast<const char*>(data), size);
    return true;
}

bool loadPackResourceById(HMODULE pack, uint32_t id, std::string_view& out) {
    wchar_t name[16] = {};
    std::swprintf(name, std::size(name), L"%u", id);
    HRSRC resource = FindResourceW(pack, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (resource == nullptr) return false;
    const DWORD size = SizeofResource(pack, resource);
    if (size == 0) return false;
    HGLOBAL loaded = LoadResource(pack, resource);
    if (loaded == nullptr) return false;
    const void* data = LockResource(loaded);
    if (data == nullptr) return false;
    out = std::string_view(static_cast<const char*>(data), size);
    return true;
}

uint32_t imageIdForKernel(const fgPack::KernelRow& row, uint32_t target_sm,
                          bool use_cubin) {
    const fgPack::ImageIds& family =
        target_sm == 75 ? row.images.sm75 : row.images.sm86;
    return use_cubin ? family.cubin : family.ptx;
}

bool buildPack(const std::wstring& pack_path, const std::wstring& runtime_path,
               const std::string& runtime_sha, uint32_t target_sm, bool use_cubin,
               bool& pack_found, bool& pack_accepted, std::string& reject_reason,
               std::string& reject_detail) {
    WindowsBackendState& state = winState();
    state.pack_path = pack_path;
    pack_found = false;
    pack_accepted = false;
    reject_reason.clear();
    reject_detail.clear();

    const DWORD attrs = GetFileAttributesW(pack_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        reject_reason = "kernel_pack_missing";
        return false;
    }
    pack_found = true;
    HMODULE pack = LoadLibraryExW(pack_path.c_str(), nullptr,
                                  LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (pack == nullptr) {
        reject_reason = "kernel_pack_rejected";
        reject_detail = "LoadLibraryExW failed";
        return false;
    }
    state.pack_module = pack;

    std::string_view manifest_bytes;
    if (!loadPackResource(pack, L"MANIFEST", manifest_bytes)) {
        reject_reason = "manifest_missing";
        return false;
    }
    const std::string backend_model(dlssg::runtime::kDefaultRuntimeModel);
    fgPack::OpenResult opened = fgPack::open(manifest_bytes, backend_model);
    if (!opened.ok) {
        reject_reason = "kernel_pack_rejected";
        reject_detail = opened.reason + ": " + opened.detail;
        return false;
    }
    const auto& manifest = opened.manifest;
    bool runtime_known = false;
    for (const auto& row : manifest.runtimes) {
        if (row.sha256 == runtime_sha) {
            runtime_known = true;
            break;
        }
    }
    if (!runtime_known) {
        reject_reason = "kernel_pack_rejected";
        reject_detail = "runtime_coverage: manifest does not list this runtime";
        return false;
    }
    bool target_known = false;
    for (const uint32_t target : manifest.targets) {
        if (target == target_sm) target_known = true;
    }
    if (!target_known) {
        reject_reason = "kernel_pack_rejected";
        reject_detail = "target: pack has no target " + std::to_string(target_sm);
        return false;
    }

    std::unordered_map<std::string, const fgPack::KernelRow*> lookup;
    std::unordered_map<uint32_t, ImageBlob> images;
    std::unordered_map<uint32_t, std::string_view> resource_views;
    uint64_t image_bytes = 0;
    for (const auto& row : manifest.kernels) {
        const uint32_t id = imageIdForKernel(row, target_sm, use_cubin);
        const fgPack::ImageEntry* entry = opened.findImage(id);
        if (entry == nullptr) {
            reject_reason = "kernel_pack_rejected";
            reject_detail = "missing_resource: image " + std::to_string(id);
            return false;
        }
        auto resource_it = resource_views.find(id);
        if (resource_it == resource_views.end()) {
            std::string_view bytes;
            if (!loadPackResourceById(pack, id, bytes)) {
                reject_reason = "missing_resource";
                reject_detail = "resource " + std::to_string(id);
                return false;
            }
            if (bytes.size() != entry->bytes) {
                reject_reason = "resource_size";
                reject_detail = "resource " + std::to_string(id);
                return false;
            }
            dlssg::sha256::Hasher hasher;
            hasher.update(std::string_view(bytes.data(), bytes.size()));
            if (hasher.hexFinish() != entry->sha256) {
                reject_reason = "kernel_pack_rejected";
                reject_detail = "digest: resource " + std::to_string(id);
                return false;
            }
            resource_it = resource_views.emplace(id, bytes).first;
            images.emplace(id, ImageBlob{
                reinterpret_cast<const uint8_t*>(bytes.data()),
                static_cast<uint32_t>(bytes.size())});
            image_bytes += bytes.size();
        }
        lookup.emplace(identityKey(row.blob_sha256, row.blob_bytes), &row);
    }

    state.manifest = std::move(opened.manifest);
    state.kernel_by_identity.clear();
    for (const auto& row : state.manifest.kernels) {
        const uint32_t id = imageIdForKernel(row, target_sm, use_cubin);
        state.kernel_by_identity.emplace(identityKey(row.blob_sha256, row.blob_bytes), &row);
        (void)id;
    }
    state.images = std::move(images);
    state.image_count = static_cast<uint32_t>(state.images.size());
    state.image_bytes = image_bytes;
    (void)runtime_path;
    pack_accepted = true;
    return true;
}

int32_t __stdcall hookedCreateCuModule(void* device, const void* blob, uint32_t size,
                                       void** out_module) {
    WindowsBackendState& state = winState();
    CreateCuModuleFn real = state.real_create_cu_module;
    if (real == nullptr) return -1;
    if (state.active && !state.original && blob != nullptr && size > 0) {
        dlssg::sha256::Hasher hasher;
        hasher.updateBytes(static_cast<const uint8_t*>(blob), size);
        const std::string key = identityKey(hasher.hexFinish(), size);
        auto found = state.kernel_by_identity.find(key);
        if (found != state.kernel_by_identity.end() && found->second != nullptr) {
            const uint32_t id = imageIdForKernel(*found->second, state.target_sm,
                                                 state.use_cubin);
            auto image = state.images.find(id);
            if (image != state.images.end() && image->second.data != nullptr) {
                const uint32_t out_size = image->second.size;
                const int32_t result = real(device, image->second.data, out_size,
                                            out_module);
                const uint64_t count = gCuSubstituted.fetch_add(1) + 1;
                if (count <= 12) {
                    logEvent(2, "cu_module_substituted",
                             jsonNumber("n", count) + "," +
                                 jsonNumber("size_in", size) + "," +
                                 jsonNumber("size_out", out_size) + "," +
                                 jsonNumber("status", result));
                }
                return result;
            }
        }
        const uint64_t missed = gCuPassthrough.fetch_add(1) + 1;
        if (missed <= 4) {
            logEvent(2, "cu_module_passthrough",
                     jsonNumber("n", missed) + "," +
                         jsonNumber("size", size));
        }
    }
    return real(device, blob, size, out_module);
}

uint32_t __stdcall hookedGetGpuArchitecture() {
    WindowsBackendState& state = winState();
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4) {
        logEvent(2, "hook_get_gpu_arch", jsonNumber("reported", dlssg::sm::kArchBlackwell));
    }
    (void)state;
    return dlssg::sm::kArchBlackwell;
}

uint32_t __stdcall hookedGetGpu(void* self) {
    (void)self;
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4) {
        logEvent(2, "hook_get_gpu", jsonNumber("arch", dlssg::sm::kArchBlackwell));
    }
    // The runtime uses its virtual getGPU answer for the multi-frame
    // architecture gate inside PopulateParameters / CreateFeature / Evaluate.
    // Report Blackwell there while getSM keeps selecting the physical SM86/SM75
    // network family; the kernel modules are substituted separately.
    return dlssg::sm::kArchBlackwell;
}

int64_t __stdcall hookedPopulateParameters(void* a1, void* a2, void* params) {
    WindowsBackendState& state = winState();
    PopulateParametersFn real = state.real_populate;
    if (real == nullptr) return 0;
    const int64_t status = real(a1, a2, params);
    if (params != nullptr) {
        void** vtable = *reinterpret_cast<void***>(params);
        uint32_t old_value = 0;
        uint64_t get_status = 0;
        if (vtable != nullptr && vtable[12] != nullptr) {
            using GetUintFn = uint64_t(__stdcall*)(void*, const char*, uint32_t*);
            auto get_value = reinterpret_cast<GetUintFn>(vtable[12]);
            get_status = get_value(params, "DLSSG.MultiFrameCountMax", &old_value);
        }
        bool set_ok = false;
        if (status == 1 && state.max_generated_frames > 0 &&
            vtable != nullptr && vtable[4] != nullptr) {
            using SetUintFn = uint64_t(__stdcall*)(void*, const char*, uint64_t);
            auto set_value = reinterpret_cast<SetUintFn>(vtable[4]);
            set_value(params, "DLSSG.MultiFrameCountMax",
                      state.max_generated_frames);
            set_ok = true;
        }
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 12) {
            logEvent(2, "hook_populate",
                     jsonNumber("status", status) + "," +
                         jsonNumber("get_status", get_status) + "," +
                         jsonNumber("old_max", old_value) + "," +
                         jsonNumber("new_max", state.max_generated_frames) + "," +
                         jsonBool("set", set_ok));
        }
    }
    return status;
}

uint64_t __stdcall hookedEvaluateFeature(void* feature_instance, void* cmdlist,
                                        void* params, void* out_data) {
    WindowsBackendState& state = winState();
    EvaluateFeatureFn real = state.real_evaluate_feature;
    if (real == nullptr) return 0xBAD00002u;
    const uint64_t status =
        real(feature_instance, cmdlist, params, out_data);

    uint32_t count = 0;
    uint32_t index = 0;
    uint32_t max_count = 0;
    uint64_t count_status = 0;
    uint64_t index_status = 0;
    uint64_t max_status = 0;
    if (params != nullptr) {
        void** vtable = *reinterpret_cast<void***>(params);
        if (vtable != nullptr && vtable[12] != nullptr) {
            using GetUintFn = uint64_t(__stdcall*)(void*, const char*, uint32_t*);
            auto get_value = reinterpret_cast<GetUintFn>(vtable[12]);
            count_status = get_value(params, "DLSSG.MultiFrameCount", &count);
            index_status = get_value(params, "DLSSG.MultiFrameIndex", &index);
            max_status = get_value(params, "DLSSG.MultiFrameCountMax", &max_count);
        }
    }
    const uint64_t call = gEvalCalls.fetch_add(1) + 1;
    if (count > 1) gEvalMfgCalls.fetch_add(1);
    gEvalLastCount.store(count);
    gEvalLastIndex.store(index);
    gEvalLastStatus.store(status);

    auto fields = [&](uint64_t n) {
        return jsonNumber("n", n) + "," +
               jsonNumber("status", status) + "," +
               jsonNumber("mfc_status", count_status) + "," +
               jsonNumber("mfc", count) + "," +
               jsonNumber("mfi_status", index_status) + "," +
               jsonNumber("mfi", index) + "," +
               jsonNumber("max_status", max_status) + "," +
               jsonNumber("max", max_count) + "," +
               jsonNumber("cu_substituted", gCuSubstituted.load()) + "," +
               jsonNumber("cu_passthrough", gCuPassthrough.load());
    };
    if (call <= 8 || (call % 600) == 0) {
        logEvent(2, "evaluate_sample", fields(call));
    }
    if (count > 1) {
        static std::atomic<bool> mfgLogged{false};
        if (!mfgLogged.exchange(true)) {
            logEvent(2, "evaluate_mfg_first", fields(call));
        }
    }
    return status;
}

bool installInlineHook(uint8_t* target, void* detour, size_t copy_bytes,
                       void** trampoline_out) {
    if (target == nullptr || detour == nullptr || trampoline_out == nullptr ||
        copy_bytes < 5 || copy_bytes > 12) {
        return false;
    }
    auto* trampoline = static_cast<uint8_t*>(VirtualAlloc(
        nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (trampoline == nullptr) return false;
    std::memcpy(trampoline, target, copy_bytes);
    // absolute jump back to target + copy_bytes
    trampoline[copy_bytes + 0] = 0x48;
    trampoline[copy_bytes + 1] = 0xB8;
    const uint64_t resume = reinterpret_cast<uint64_t>(target + copy_bytes);
    std::memcpy(trampoline + copy_bytes + 2, &resume, sizeof(resume));
    trampoline[copy_bytes + 10] = 0xFF;
    trampoline[copy_bytes + 11] = 0xE0;

    const int64_t delta = reinterpret_cast<int64_t>(detour) -
                          (reinterpret_cast<int64_t>(target) + 5);
    if (delta < INT32_MIN || delta > INT32_MAX) {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return false;
    }
    DWORD old_protect = 0;
    if (!VirtualProtect(target, copy_bytes, PAGE_EXECUTE_READWRITE, &old_protect)) {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return false;
    }
    target[0] = 0xE9;
    const int32_t rel32 = static_cast<int32_t>(delta);
    std::memcpy(target + 1, &rel32, sizeof(rel32));
    FlushInstructionCache(GetCurrentProcess(), target, 5);
    DWORD ignored = 0;
    VirtualProtect(target, copy_bytes, old_protect, &ignored);
    *trampoline_out = trampoline;
    return true;
}

bool isJumpTo(uint8_t* target, void* detour) {
    if (target == nullptr || detour == nullptr || target[0] != 0xE9) {
        return false;
    }
    int32_t rel = 0;
    std::memcpy(&rel, target + 1, sizeof(rel));
    const uintptr_t destination =
        reinterpret_cast<uintptr_t>(target + 5) + static_cast<intptr_t>(rel);
    return destination == reinterpret_cast<uintptr_t>(detour);
}

bool runtimeHooksActive(const dlssg::profile::RuntimeProfile& profile,
                        HMODULE runtime) {
    if (runtime == nullptr) return false;
    auto* base = reinterpret_cast<uint8_t*>(runtime);
    WindowsBackendState& state = winState();
    bool active =
        isJumpTo(base + profile.rva_0038,
                 reinterpret_cast<void*>(&hookedCreateCuModule)) &&
        isJumpTo(base + profile.rva_minimum_arch,
                 reinterpret_cast<void*>(&hookedGetGpuArchitecture)) &&
        isJumpTo(base + profile.rva_00a4,
                 reinterpret_cast<void*>(&hookedGetGpu)) &&
        isJumpTo(base + profile.rva_populate,
                 reinterpret_cast<void*>(&hookedPopulateParameters));
    if (active && state.evaluate_hook_target != nullptr) {
        active = isJumpTo(static_cast<uint8_t*>(state.evaluate_hook_target),
                          reinterpret_cast<void*>(&hookedEvaluateFeature));
    }
    return active;
}

bool installRuntimeHooks(const dlssg::profile::RuntimeProfile& profile,
                         HMODULE runtime) {
    WindowsBackendState& state = winState();
    auto* base = reinterpret_cast<uint8_t*>(runtime);
    if (profile.rva_0038 == 0 || profile.rva_minimum_arch == 0 ||
        profile.rva_00a4 == 0 || profile.rva_populate == 0) {
        return false;
    }
    if (state.hooks_installed && state.runtime_module == runtime &&
        runtimeHooksActive(profile, runtime)) {
        return true;
    }
    void* trampoline = nullptr;
    if (!installInlineHook(base + profile.rva_0038,
                           reinterpret_cast<void*>(&hookedCreateCuModule), 5,
                           &trampoline)) {
        return false;
    }
    state.real_create_cu_module = reinterpret_cast<CreateCuModuleFn>(trampoline);
    if (!installInlineHook(base + profile.rva_minimum_arch,
                           reinterpret_cast<void*>(&hookedGetGpuArchitecture), 5,
                           &trampoline)) {
        return false;
    }
    state.real_get_gpu_architecture =
        reinterpret_cast<GetGpuArchitectureFn>(trampoline);
    if (!installInlineHook(base + profile.rva_00a4,
                           reinterpret_cast<void*>(&hookedGetGpu), 6,
                           &trampoline)) {
        return false;
    }
    state.real_get_gpu = reinterpret_cast<GetGpuFn>(trampoline);
    if (!installInlineHook(base + profile.rva_populate,
                           reinterpret_cast<void*>(&hookedPopulateParameters), 5,
                           &trampoline)) {
        return false;
    }
    state.real_populate = reinterpret_cast<PopulateParametersFn>(trampoline);
    state.real_evaluate_feature = nullptr;
    state.evaluate_hook_target = nullptr;
    if (profile.rva_006c != 0) {
        uint8_t* evaluate_target = base + profile.rva_006c;
        static constexpr uint8_t kEvaluatePrefix[] = {
            0x48, 0x89, 0x5c, 0x24, 0x18};
        if (std::memcmp(evaluate_target, kEvaluatePrefix,
                        sizeof(kEvaluatePrefix)) == 0 &&
            installInlineHook(evaluate_target,
                              reinterpret_cast<void*>(&hookedEvaluateFeature),
                              sizeof(kEvaluatePrefix), &trampoline)) {
            state.real_evaluate_feature =
                reinterpret_cast<EvaluateFeatureFn>(trampoline);
            state.evaluate_hook_target = evaluate_target;
        } else {
            logEvent(1, "evaluate_hook_skipped",
                     jsonString("reason", "unexpected_prologue"));
        }
    }
    state.hooks_installed = true;
    logEvent(2, "hooks_installed",
             jsonNumber("cu_module", profile.rva_0038) + "," +
                 jsonNumber("min_arch", profile.rva_minimum_arch) + "," +
                 jsonNumber("get_gpu", profile.rva_00a4) + "," +
                 jsonNumber("populate", profile.rva_populate) + "," +
                 jsonBool("evaluate", state.evaluate_hook_target != nullptr));
    return true;
}

} // namespace

extern "C" {

uint32_t DlssgMod_GetInfo(DlssgModBackendInfo* info) {
    if (info == nullptr || info->size != DLSSG_MOD_BACKEND_INFO_SIZE ||
        info->abi != DLSSG_MOD_ABI) {
        return 0xFFFFFFFFu;
    }
    BackendState& s = state();
    info->max_generated_frames = s.max_generated_frames;
    info->id = dlssg::abi::kBackendId;
    info->runtime_sha256 = dlssg::runtime::kDefaultRuntimeSha256.data();
    if (!s.installed && s.runtime_version == "pending") {
        info->runtime_version = "pending";
        info->kernel_pack_found = 0;
        info->kernel_pack_outcome = 0;
        info->kernel_pack_model = nullptr;
        info->kernel_pack_schema = nullptr;
        info->kernel_pack_manifest = nullptr;
        return 0;
    }
    info->runtime_version = s.runtime_version.empty() ? "pending" : s.runtime_version.c_str();
    info->kernel_pack_found = s.kernel_pack_found ? 1u : 0u;
    info->kernel_pack_outcome = s.kernel_pack_outcome;
    info->kernel_pack_model = s.kernel_pack_model.empty() ? nullptr : s.kernel_pack_model.c_str();
    info->kernel_pack_schema = s.kernel_pack_schema.empty() ? nullptr : s.kernel_pack_schema.c_str();
    info->kernel_pack_manifest =
        s.kernel_pack_manifest.empty() ? nullptr : s.kernel_pack_manifest.c_str();
    return 0;
}

int32_t DlssgMod_Install(const DlssgModOptions* options) {
    if (options == nullptr || options->size != DLSSG_MOD_OPTIONS_SIZE ||
        options->abi != DLSSG_MOD_ABI || options->module == nullptr ||
        options->tuning.size != DLSSG_MOD_TUNING_SIZE ||
        options->tuning.abi != DLSSG_MOD_ABI) {
        return -1;
    }
    HMODULE runtime = static_cast<HMODULE>(options->module);
    if (!runtimeModuleLooksValid(runtime)) return -1;

    WindowsBackendState& ws = winState();
    ws.log_level = options->tuning.log_level;
    ws.log_to_file = options->tuning.log_to_file != 0;
    ws.log_path = options->log_path != nullptr ? options->log_path : L"";
    {
        wchar_t exe[MAX_PATH * 4] = {};
        const DWORD len = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
        if (len > 0 && len < std::size(exe)) {
            ws.exe_name = wideToUtf8(fileNameW(std::wstring(exe, len)));
        }
    }

    const std::wstring runtime_path = modulePathW(runtime);
    std::string runtime_sha;
    if (runtime_path.empty() || !sha256File(runtime_path, runtime_sha)) {
        return -1;
    }
    const dlssg::profile::RuntimeProfile* profile =
        dlssg::profile::profileForSha256(runtime_sha);
    if (profile == nullptr || !dlssg::profile::profileConsistent(*profile)) {
        logEvent(1, "install_failed", jsonString("reason", "unknown_runtime_sha256") +
                                           "," + jsonString("runtime_sha256", runtime_sha));
        return -1;
    }

    GpuInfo gpu = detectGpu(options->route_flags);
    const bool target75 = (options->route_flags & dlssg::bridge::kFlagTargetSm75) != 0;
    const bool pinTarget = (options->route_flags & dlssg::bridge::kFlagPinTarget) != 0;
    const uint32_t target_sm = dlssg::kernels::targetSmFor(
        gpu.sm, pinTarget, target75);
    if (gpu.sm < target_sm) {
        logEvent(1, "install_failed", jsonString("reason", "GPU is below the selected kernel target"));
        return -1;
    }
    const bool original = (options->route_flags & dlssg::bridge::kFlagKernelImageOriginal) != 0;
    const bool explicit_ptx = (options->route_flags & dlssg::bridge::kFlagKernelImagePtx) != 0;
    const bool explicit_cubin = (options->route_flags & dlssg::bridge::kFlagKernelImageCubin) != 0;
    bool use_cubin = false;
    if (!original) {
        if (explicit_ptx) use_cubin = false;
        else if (explicit_cubin) use_cubin = (gpu.sm == target_sm) && (target_sm == 75 || target_sm == 86);
        else use_cubin = (gpu.sm == target_sm) && (target_sm == 75 || target_sm == 86);
    }

    if (!original && ws.hooks_installed && ws.active &&
        ws.runtime_module == runtime && ws.target_sm == target_sm &&
        ws.use_cubin == use_cubin && runtimeHooksActive(*profile, runtime)) {
        ws.max_generated_frames = options->tuning.max_generated_frames;
        logEvent(2, "hooks_reused",
                 jsonNumber("max_generated_frames", ws.max_generated_frames));
        return 0;
    }

    HMODULE self_module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&DlssgMod_Install),
                            &self_module) ||
        self_module == nullptr) {
        return -1;
    }
    const std::wstring backend_path = modulePathW(self_module);
    const std::wstring backend_dir = parentDir(backend_path);
    const std::wstring module_dir = parentDir(backend_dir);
    const std::wstring pack_path = module_dir + L"\\kernels\\fg_kernels.dll";

    bool pack_found = false;
    bool pack_accepted = false;
    std::string reject_reason;
    std::string reject_detail;
    if (!original) {
        buildPack(pack_path, runtime_path, runtime_sha, target_sm, use_cubin,
                  pack_found, pack_accepted, reject_reason, reject_detail);
    }

    const std::string pack_model = pack_accepted ? ws.manifest.model : std::string();
    const std::string pack_schema = pack_accepted ? std::to_string(ws.manifest.schema) : std::string();
    const std::string pack_manifest = pack_accepted ? ws.manifest.id : std::string();
    InstallInput input;
    input.actual_sm = gpu.sm;
    input.arch_code = gpu.arch;
    input.gpu_name = gpu.name;
    input.cuda_available = gpu.cuda_available;
    input.cuda_version = gpu.cuda_available ? gpu.cuda_version : dlssg::sm::kMinCudaVersion;
    input.force_sm86_route = (options->route_flags & dlssg::bridge::kFlagForceSm86Route) != 0;
    input.simulate_ampere = (options->route_flags & dlssg::bridge::kFlagSimulateAmpere) != 0;
    input.target_sm75 = target75;
    input.pin_target = pinTarget;
    input.kernel_image_ptx = explicit_ptx;
    input.kernel_image_cubin = explicit_cubin;
    input.kernel_image_original = original;
    input.pack_found = pack_found;
    input.pack_accepted = pack_accepted;
    input.pack_has_cubin = pack_accepted;
    input.max_generated_frames = options->tuning.max_generated_frames;
    input.pack_model = pack_model;
    input.pack_schema = pack_schema;
    input.pack_manifest = pack_manifest;
    input.pack_reason = reject_detail.empty() ? std::string_view(reject_reason)
                                               : std::string_view(reject_detail);
    input.runtime_model = std::string_view(dlssg::runtime::kDefaultRuntimeModel);
    input.runtime_version = std::string_view(profile->version);
    InstallDecision decision = decideInstall(input);

    BackendState& s = state();
    s.installed = false;
    s.turing_host = decision.turing_host;
    s.max_generated_frames = profile->max_generated_frames;
    s.runtime_version = profile->version;
    s.kernel_pack_found = pack_found;
    s.kernel_pack_outcome = !original && pack_accepted ? 1u
                            : (!original && pack_found && !pack_accepted ? 3u
                            : (!original ? 2u : 0u));
    s.kernel_pack_model = pack_accepted ? ws.manifest.model : std::string();
    s.kernel_pack_schema = pack_accepted ? std::to_string(ws.manifest.schema) : std::string();
    s.kernel_pack_manifest = pack_accepted ? ws.manifest.id : std::string();
    s.last_decision = decision;

    if (!original && !pack_accepted) {
        logEvent(1, reject_reason.empty() ? "kernel_pack_rejected" : reject_reason,
                 jsonString("path", wideToUtf8(pack_path)) + "," +
                     jsonString("reason", reject_detail.empty() ? reject_reason : reject_detail));
        logEvent(1, "fg_kernels_unavailable",
                 jsonString("reason", reject_reason.empty() ? "kernel_pack_rejected" : reject_reason));
        logEvent(2, "install",
                 jsonBool("active", false) + "," +
                     jsonNumber("actual_sm", gpu.sm) + "," +
                     jsonNumber("target_sm", target_sm) + "," +
                     jsonString("gpu", gpu.name) + "," +
                     jsonString("runtime_version", profile->version) + "," +
                     jsonString("image", "original"));
        return 0;
    }

    ws.profile = profile;
    ws.runtime_module = runtime;
    ws.max_generated_frames = options->tuning.max_generated_frames;
    ws.physical_sm = gpu.sm;
    ws.physical_arch = gpu.arch;
    ws.target_sm = target_sm;
    ws.turing_host = decision.turing_host;
    ws.use_cubin = use_cubin;
    ws.original = original;
    ws.active = !original;
    ws.pack_found = pack_found;
    ws.pack_accepted = pack_accepted;

    if (!original && !installRuntimeHooks(*profile, runtime)) {
        ws.active = false;
        logEvent(1, "install_failed", jsonString("reason", "hook_install_failed"));
        return -1;
    }

    s.installed = true;
    if (pack_accepted) {
        logEvent(2, "kernel_pack",
                 jsonString("manifest", ws.manifest.id) + "," +
                     jsonString("model", ws.manifest.model) + "," +
                     jsonNumber("schema", ws.manifest.schema) + "," +
                     jsonNumber("fusion_abi", ws.manifest.fusion_abi) + "," +
                     jsonNumber("kernels", ws.manifest.kernels.size()) + "," +
                     jsonNumber("images", ws.image_count) + "," +
                     jsonNumber("image_bytes", ws.image_bytes) + "," +
                     jsonString("selected_image", use_cubin ? "cubin" : "ptx") + "," +
                     jsonNumber("target_sm", target_sm) + "," +
                     jsonString("path", wideToUtf8(pack_path)));
    }
    logEvent(2, "install",
             jsonBool("active", ws.active) + "," +
                 jsonNumber("actual_sm", gpu.sm) + "," +
                 jsonNumber("target_sm", target_sm) + "," +
                 jsonBool("turing_host", ws.turing_host) + "," +
                 jsonString("gpu", gpu.name) + "," +
                 jsonString("runtime_sha256", runtime_sha) + "," +
                 jsonString("runtime_profile", profile->version) + "," +
                 jsonString("image", original ? "original" : (use_cubin ? "cubin" : "ptx")) + "," +
                 jsonBool("optimized_kernels", ws.active) + "," +
                 jsonBool("kernel_pack_found", pack_found) + "," +
                 jsonBool("kernel_pack_accepted", pack_accepted) + "," +
                 jsonString("kernel_pack", original ? "not_needed" : (pack_accepted ? "accepted" : "rejected")));
    return 0;
}

int32_t DlssgMod_TuringHost(void) {
    const BackendState& s = state();
    return (s.installed && s.turing_host) ? 1 : 0;
}

} // extern "C"

#else

extern "C" {

uint32_t DlssgMod_GetInfo(DlssgModBackendInfo* info) {
    if (info == nullptr || info->size != DLSSG_MOD_BACKEND_INFO_SIZE ||
        info->abi != DLSSG_MOD_ABI) {
        return 0xFFFFFFFFu;
    }
    BackendState& s = state();
    info->max_generated_frames = s.max_generated_frames;
    info->id = dlssg::abi::kBackendId;
    info->runtime_sha256 = dlssg::runtime::kDefaultRuntimeSha256.data();
    if (!s.installed && s.runtime_version == "pending") {
        info->runtime_version = "pending";
        info->kernel_pack_found = 0;
        info->kernel_pack_outcome = 0;
        info->kernel_pack_model = nullptr;
        info->kernel_pack_schema = nullptr;
        info->kernel_pack_manifest = nullptr;
        return 0;
    }
    info->runtime_version = s.runtime_version.empty() ? "pending" : s.runtime_version.c_str();
    info->kernel_pack_found = s.kernel_pack_found ? 1u : 0u;
    info->kernel_pack_outcome = s.kernel_pack_outcome;
    info->kernel_pack_model = s.kernel_pack_model.empty() ? nullptr : s.kernel_pack_model.c_str();
    info->kernel_pack_schema = s.kernel_pack_schema.empty() ? nullptr : s.kernel_pack_schema.c_str();
    info->kernel_pack_manifest =
        s.kernel_pack_manifest.empty() ? nullptr : s.kernel_pack_manifest.c_str();
    return 0;
}

int32_t DlssgMod_Install(const DlssgModOptions* options) {
    if (options == nullptr || options->size != DLSSG_MOD_OPTIONS_SIZE ||
        options->abi != DLSSG_MOD_ABI || options->module == nullptr ||
        options->tuning.size != DLSSG_MOD_TUNING_SIZE ||
        options->tuning.abi != DLSSG_MOD_ABI) {
        return -1;
    }
    return -1;
}

int32_t DlssgMod_TuringHost(void) {
    const BackendState& s = state();
    return (s.installed && s.turing_host) ? 1 : 0;
}

} // extern "C"

#endif
