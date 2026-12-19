#include "proxy/loader/nvapi_cu_bridge.h"

#include <cstring>
#include <new>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "proxy/loader/nvapi_cu_bridge_policy.h"
#include "proxy/loader/log.h"

#ifdef _WIN32

#include <windows.h>
#include <d3d12.h>

namespace dlssg::proxy::nvapi_bridge {
namespace {

using NvApiStatus = int32_t;
using NvU32 = uint32_t;
using NvDxObjectHandle = void*;
using PFN_NvApi_QueryInterface = void* (__stdcall*)(uint32_t);

constexpr NvApiStatus kNvapiOk = 0;
constexpr NvApiStatus kNvapiError = -1;
constexpr NvApiStatus kNvapiNoImplementation = -3;
constexpr NvApiStatus kNvapiInvalidArgument = -5;
constexpr NvApiStatus kNvapiInvalidPointer = -14;

namespace Vkd3d {

enum D3D12_VK_EXTENSION : uint32_t {
    D3D12_VK_OPACITY_MICROMAP = 0x0,
    D3D12_VK_NVX_BINARY_IMPORT = 0x1,
    D3D12_VK_NVX_IMAGE_VIEW_HANDLE = 0x2,
    D3D12_VK_NV_LOW_LATENCY_2 = 0x3,
    D3D12_VK_NV_OPTICAL_FLOW = 0x4
};

struct D3D12_CUBIN_DATA_HANDLE {
    uint64_t vkCuFunction;
    uint64_t vkCuModule;
    UINT32 blockX;
    UINT32 blockY;
    UINT32 blockZ;
};

struct D3D12_UAV_INFO {
    UINT32 version;
    UINT32 surfaceHandle;
    UINT64 gpuVAStart;
    UINT64 gpuVASize;
};

struct ID3D12DeviceExt : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanHandles(void* vk_instance,
                                                       void* vk_physical_device,
                                                       void* vk_device) = 0;
    virtual BOOL STDMETHODCALLTYPE GetExtensionSupport(D3D12_VK_EXTENSION extension) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCubinComputeShaderWithName(
        const void* cubin_data, UINT32 cubin_size, UINT32 block_x, UINT32 block_y,
        UINT32 block_z, const char* shader_name, D3D12_CUBIN_DATA_HANDLE** handle) = 0;
    virtual HRESULT STDMETHODCALLTYPE DestroyCubinComputeShader(
        D3D12_CUBIN_DATA_HANDLE* handle) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCudaTextureObject(
        D3D12_CPU_DESCRIPTOR_HANDLE srv_handle,
        D3D12_CPU_DESCRIPTOR_HANDLE sampler_handle, UINT32* cuda_texture_handle) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCudaSurfaceObject(
        D3D12_CPU_DESCRIPTOR_HANDLE uav_handle, UINT32* cuda_surface_handle) = 0;
    virtual HRESULT STDMETHODCALLTYPE CaptureUAVInfo(D3D12_UAV_INFO* uav_info) = 0;
};

struct ID3D12GraphicsCommandListExt : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanHandle(void* pVkCommandBuffer) = 0;
    virtual HRESULT STDMETHODCALLTYPE LaunchCubinShader(
        D3D12_CUBIN_DATA_HANDLE* handle, UINT32 block_x, UINT32 block_y,
        UINT32 block_z, const void* params, UINT32 param_size) = 0;
};

struct ID3D12GraphicsCommandListExt1 : public ID3D12GraphicsCommandListExt {
    virtual HRESULT STDMETHODCALLTYPE LaunchCubinShaderEx(
        D3D12_CUBIN_DATA_HANDLE* handle, UINT32 block_x, UINT32 block_y,
        UINT32 block_z, UINT32 smem_size, const void* params, UINT32 param_size,
        const void* raw_params, UINT32 raw_params_count) = 0;
};

inline constexpr GUID kIidDeviceExt = {
    0x11ea7a1a, 0x0f6a, 0x49bf, {0xb6, 0x12, 0x3e, 0x30, 0xf8, 0xe2, 0x01, 0xdd}};
inline constexpr GUID kIidCommandListExt = {
    0x77a86b09, 0x2bea, 0x4801, {0xb8, 0x9a, 0x37, 0x64, 0x8e, 0x10, 0x4a, 0xf1}};
inline constexpr GUID kIidCommandListExt1 = {
    0xd53b0028, 0xafb4, 0x4b65, {0xa4, 0xf1, 0x7b, 0x0d, 0xaa, 0xa6, 0x5b, 0x4f}};

} // namespace Vkd3d

struct CuModule {
    std::vector<uint8_t> blob;
};

struct Dim3 {
    NvU32 x;
    NvU32 y;
    NvU32 z;
};

struct CuKernelLaunchParams {
    NvDxObjectHandle hFunction;
    Dim3 gridDim;
    Dim3 blockDim;
    NvU32 dynSharedMemBytes;
    const void* pParams;
    NvU32 paramSize;
};

struct CuKernelLaunchParamsEx {
    NvDxObjectHandle hFunction;
    Dim3 gridDim;
    Dim3 blockDim;
    NvU32 dynSharedMemBytes;
    const void* pParams;
    NvU32 paramSize;
    void** kernelParams;
};

struct CreateCubinShaderParamsV2 {
    size_t structSizeIn;
    size_t structSizeOut;
    ID3D12Device* pDevice;
    const void* pCubin;
    NvU32 size;
    NvU32 blockX;
    NvU32 blockY;
    NvU32 blockZ;
    NvU32 dynSharedMemBytes;
    const char* pShaderName;
    NvU32 flags;
    NvDxObjectHandle hShader;
};

using PFN_CreateCubinWithName = NvApiStatus(__stdcall*)(
    ID3D12Device*, const void*, NvU32, NvU32, NvU32, NvU32, const char*,
    NvDxObjectHandle*);
using PFN_CreateCubinEx = NvApiStatus(__stdcall*)(
    ID3D12Device*, const void*, NvU32, NvU32, NvU32, NvU32, NvU32, const char*,
    NvDxObjectHandle*);
using PFN_CreateCubinExV2 = NvApiStatus(__stdcall*)(CreateCubinShaderParamsV2*);
using PFN_DestroyCubin = NvApiStatus(__stdcall*)(ID3D12Device*, NvDxObjectHandle);

struct BridgeState {
    std::mutex mutex;
    std::mutex retarget_mutex;
    std::mutex twin_mutex;
    std::mutex launch_mutex;
    std::unordered_map<NvDxObjectHandle, std::vector<uint8_t>> retargeted_cubins;
    std::vector<ElfCubin> twins;
    std::unordered_set<HMODULE> indexed_twin_modules;
    int twins_target_sm = 0;
    uint32_t real_arch = 0;
    bool bridge_logged = false;
    bool bridge_enabled = true;
    PFN_CreateCubinWithName original_create_cubin_name = nullptr;
    PFN_CreateCubinEx original_create_cubin_ex = nullptr;
    PFN_CreateCubinExV2 original_create_cubin_ex_v2 = nullptr;
    PFN_DestroyCubin original_destroy_cubin = nullptr;
};

BridgeState& state() {
    static BridgeState instance;
    return instance;
}

bool isWineEnvironment() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll != nullptr &&
           GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

int getEffectiveTargetSm() {
    BridgeState& s = state();
    uint32_t arch = 0;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        arch = s.real_arch;
    }
    char env_buf[64] = {};
    const DWORD env_len = GetEnvironmentVariableA(
        "DXVK_NVAPI_CUBIN_RETARGET_SM", env_buf, sizeof(env_buf));
    const char* env_val =
        (env_len > 0 && env_len < sizeof(env_buf)) ? env_buf : nullptr;
    return resolveTargetSm(arch, env_val);
}

void ensureTwinsLoadedLocked(int target_sm) {
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.twin_mutex);
    if (s.twins_target_sm != target_sm) {
        s.twins.clear();
        s.indexed_twin_modules.clear();
        s.twins_target_sm = target_sm;
    }
    const wchar_t* candidates[] = {L"nvngx_dlssg.dll", L"nvngx_dlss.dll"};
    for (const wchar_t* module_name : candidates) {
        HMODULE module = GetModuleHandleW(module_name);
        if (module == nullptr || s.indexed_twin_modules.contains(module)) {
            continue;
        }
        s.indexed_twin_modules.insert(module);
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) continue;
        HANDLE file = CreateFileW(path, GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE |
                                      FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                                  nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        LARGE_INTEGER size = {};
        if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
            size.QuadPart > (256ll * 1024ll * 1024ll)) {
            CloseHandle(file);
            continue;
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(size.QuadPart));
        DWORD total = 0;
        bool ok = true;
        while (total < bytes.size()) {
            DWORD chunk = 0;
            const DWORD want = static_cast<DWORD>(
                (bytes.size() - total) > 0x7fffffffu ? 0x7fffffffu
                                                     : (bytes.size() - total));
            if (!ReadFile(file, bytes.data() + total, want, &chunk, nullptr) ||
                chunk == 0) {
                ok = false;
                break;
            }
            total += chunk;
        }
        CloseHandle(file);
        if (ok) {
            indexCubinsFromBuffer(bytes.data(), bytes.size(), target_sm, s.twins);
        }
    }
}

bool rewriteCubinIfNeeded(const void* data, size_t size,
                          std::vector<uint8_t>& outBuf) {
    const int target_sm = getEffectiveTargetSm();
    if (target_sm < 10 || target_sm > 99 || data == nullptr || size < 16) {
        return false;
    }
    if (retargetFatbin(data, size, target_sm, outBuf, nullptr)) {
        return true;
    }
    ElfCubin incoming;
    if (!parseElfCubin(static_cast<const uint8_t*>(data), size, incoming) ||
        static_cast<int>(incoming.sm) <= target_sm) {
        return false;
    }
    ensureTwinsLoadedLocked(target_sm);
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.twin_mutex);
    return substituteCubinTwin(data, size, target_sm, s.twins, outBuf, nullptr);
}

void keepRetargeted(NvDxObjectHandle handle, std::vector<uint8_t>&& buf) {
    if (handle == nullptr) return;
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.retarget_mutex);
    s.retargeted_cubins[handle] = std::move(buf);
}

void dropRetargeted(NvDxObjectHandle handle) {
    if (handle == nullptr) return;
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.retarget_mutex);
    s.retargeted_cubins.erase(handle);
}

Vkd3d::ID3D12DeviceExt* queryVkd3dDeviceExt(ID3D12Device* device) {
    if (device == nullptr) return nullptr;
    Vkd3d::ID3D12DeviceExt* ext = nullptr;
    if (FAILED(device->QueryInterface(
            Vkd3d::kIidDeviceExt, reinterpret_cast<void**>(&ext))) ||
        ext == nullptr) {
        return nullptr;
    }
    if (!ext->GetExtensionSupport(Vkd3d::D3D12_VK_NVX_BINARY_IMPORT)) {
        ext->Release();
        return nullptr;
    }
    return ext;
}

NvApiStatus __stdcall hkCreateCuModule(ID3D12Device* device, const void* blob,
                                       NvU32 size,
                                       NvDxObjectHandle* phModule) {
    if (blob == nullptr || phModule == nullptr) return kNvapiInvalidPointer;
    if (device == nullptr || size == 0) return kNvapiInvalidArgument;
    Vkd3d::ID3D12DeviceExt* ext = queryVkd3dDeviceExt(device);
    if (ext == nullptr) return kNvapiNoImplementation;
    ext->Release();
    const auto* bytes = static_cast<const uint8_t*>(blob);
    auto* module = new (std::nothrow) CuModule{std::vector<uint8_t>(bytes, bytes + size)};
    if (module == nullptr) return -130; // NVAPI_OUT_OF_MEMORY
    *phModule = reinterpret_cast<NvDxObjectHandle>(module);
    return kNvapiOk;
}

NvApiStatus __stdcall hkCreateCuFunction(ID3D12Device* device,
                                         NvDxObjectHandle hModule,
                                         const char* pName,
                                         NvDxObjectHandle* phFunction) {
    if (pName == nullptr || phFunction == nullptr) return kNvapiInvalidPointer;
    if (device == nullptr || hModule == nullptr) return kNvapiInvalidArgument;
    Vkd3d::ID3D12DeviceExt* ext = queryVkd3dDeviceExt(device);
    if (ext == nullptr) return kNvapiNoImplementation;
    auto* module = reinterpret_cast<CuModule*>(hModule);
    const void* blob_data = module->blob.data();
    UINT32 blob_size = static_cast<UINT32>(module->blob.size());
    std::vector<uint8_t> rewritten;
    const bool did_rewrite = rewriteCubinIfNeeded(blob_data, blob_size, rewritten);
    if (did_rewrite) {
        blob_data = rewritten.data();
        blob_size = static_cast<UINT32>(rewritten.size());
    }
    Vkd3d::D3D12_CUBIN_DATA_HANDLE* cubin_handle = nullptr;
    const HRESULT hr = ext->CreateCubinComputeShaderWithName(
        blob_data, blob_size, 1, 1, 1, pName, &cubin_handle);
    ext->Release();
    if (FAILED(hr) || cubin_handle == nullptr) {
        return hr == E_NOTIMPL ? kNvapiNoImplementation : kNvapiError;
    }
    auto out_handle = reinterpret_cast<NvDxObjectHandle>(cubin_handle);
    if (did_rewrite) keepRetargeted(out_handle, std::move(rewritten));
    *phFunction = out_handle;
    return kNvapiOk;
}

NvApiStatus __stdcall hkLaunchCuKernelChain(
    ID3D12GraphicsCommandList* command_list,
    const CuKernelLaunchParams* kernels, NvU32 num_kernels) {
    if (kernels == nullptr || num_kernels == 0) return kNvapiInvalidPointer;
    if (command_list == nullptr) return kNvapiInvalidArgument;
    Vkd3d::ID3D12GraphicsCommandListExt1* cmd_ext1 = nullptr;
    Vkd3d::ID3D12GraphicsCommandListExt* cmd_ext = nullptr;
    if (SUCCEEDED(command_list->QueryInterface(
            Vkd3d::kIidCommandListExt1, reinterpret_cast<void**>(&cmd_ext1))) &&
        cmd_ext1 != nullptr) {
        cmd_ext = cmd_ext1;
    } else if (FAILED(command_list->QueryInterface(
                   Vkd3d::kIidCommandListExt,
                   reinterpret_cast<void**>(&cmd_ext))) ||
               cmd_ext == nullptr) {
        return kNvapiNoImplementation;
    }
    NvApiStatus status = kNvapiOk;
    {
        BridgeState& s = state();
        std::lock_guard<std::mutex> lock(s.launch_mutex);
        for (NvU32 i = 0; i < num_kernels; ++i) {
            const auto& k = kernels[i];
            auto* handle = reinterpret_cast<Vkd3d::D3D12_CUBIN_DATA_HANDLE*>(
                k.hFunction);
            if (handle == nullptr) {
                status = kNvapiInvalidArgument;
                break;
            }
            if (cmd_ext1 == nullptr && k.dynSharedMemBytes != 0) {
                status = kNvapiNoImplementation;
                break;
            }
            handle->blockX = k.blockDim.x;
            handle->blockY = k.blockDim.y;
            handle->blockZ = k.blockDim.z;
            HRESULT hr = E_FAIL;
            if (cmd_ext1 != nullptr) {
                hr = cmd_ext1->LaunchCubinShaderEx(
                    handle, k.gridDim.x, k.gridDim.y, k.gridDim.z,
                    k.dynSharedMemBytes, k.pParams, k.paramSize, nullptr, 0);
            } else {
                hr = cmd_ext->LaunchCubinShader(handle, k.gridDim.x, k.gridDim.y,
                                                k.gridDim.z, k.pParams,
                                                k.paramSize);
            }
            if (FAILED(hr)) {
                status = hr == E_NOTIMPL ? kNvapiNoImplementation : kNvapiError;
                break;
            }
        }
    }
    cmd_ext->Release();
    return status;
}

NvApiStatus __stdcall hkLaunchCuKernelChainEx(
    ID3D12GraphicsCommandList* command_list,
    const CuKernelLaunchParamsEx* kernels, NvU32 num_kernels) {
    if (kernels == nullptr || num_kernels == 0) return kNvapiInvalidPointer;
    if (command_list == nullptr) return kNvapiInvalidArgument;
    std::vector<CuKernelLaunchParams> flat(num_kernels);
    for (NvU32 i = 0; i < num_kernels; ++i) {
        if (kernels[i].kernelParams != nullptr) return kNvapiNoImplementation;
        flat[i] = CuKernelLaunchParams{
            kernels[i].hFunction, kernels[i].gridDim, kernels[i].blockDim,
            kernels[i].dynSharedMemBytes, kernels[i].pParams,
            kernels[i].paramSize};
    }
    return hkLaunchCuKernelChain(command_list, flat.data(), num_kernels);
}

NvApiStatus __stdcall hkDestroyCuModule(ID3D12Device* device,
                                        NvDxObjectHandle hModule) {
    (void)device;
    if (hModule == nullptr) return kNvapiInvalidArgument;
    delete reinterpret_cast<CuModule*>(hModule);
    return kNvapiOk;
}

NvApiStatus __stdcall hkDestroyCuFunction(ID3D12Device* device,
                                          NvDxObjectHandle hFunction) {
    if (device == nullptr || hFunction == nullptr) return kNvapiInvalidArgument;
    Vkd3d::ID3D12DeviceExt* ext = queryVkd3dDeviceExt(device);
    if (ext == nullptr) return kNvapiNoImplementation;
    const HRESULT hr = ext->DestroyCubinComputeShader(
        reinterpret_cast<Vkd3d::D3D12_CUBIN_DATA_HANDLE*>(hFunction));
    ext->Release();
    dropRetargeted(hFunction);
    return SUCCEEDED(hr) ? kNvapiOk : kNvapiError;
}

NvApiStatus __stdcall hkCreateCubinComputeShaderWithName(
    ID3D12Device* device, const void* cubin, NvU32 size, NvU32 block_x,
    NvU32 block_y, NvU32 block_z, const char* shader_name,
    NvDxObjectHandle* phShader) {
    BridgeState& s = state();
    PFN_CreateCubinWithName original = nullptr;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_create_cubin_name;
    }
    if (original == nullptr) return kNvapiNoImplementation;
    std::vector<uint8_t> rewritten;
    const bool did_rewrite = rewriteCubinIfNeeded(cubin, size, rewritten);
    const void* data = did_rewrite ? rewritten.data() : cubin;
    const NvU32 data_size = did_rewrite ? static_cast<NvU32>(rewritten.size()) : size;
    const auto status = original(device, data, data_size, block_x, block_y,
                                 block_z, shader_name, phShader);
    if (status == kNvapiOk && did_rewrite && phShader != nullptr && *phShader != nullptr) {
        keepRetargeted(*phShader, std::move(rewritten));
    }
    return status;
}

NvApiStatus __stdcall hkCreateCubinComputeShaderEx(
    ID3D12Device* device, const void* cubin, NvU32 size, NvU32 block_x,
    NvU32 block_y, NvU32 block_z, NvU32 dyn_shared, const char* shader_name,
    NvDxObjectHandle* phShader) {
    BridgeState& s = state();
    PFN_CreateCubinEx original = nullptr;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_create_cubin_ex;
    }
    if (original == nullptr) return kNvapiNoImplementation;
    std::vector<uint8_t> rewritten;
    const bool did_rewrite = rewriteCubinIfNeeded(cubin, size, rewritten);
    const void* data = did_rewrite ? rewritten.data() : cubin;
    const NvU32 data_size = did_rewrite ? static_cast<NvU32>(rewritten.size()) : size;
    const auto status = original(device, data, data_size, block_x, block_y,
                                 block_z, dyn_shared, shader_name, phShader);
    if (status == kNvapiOk && did_rewrite && phShader != nullptr && *phShader != nullptr) {
        keepRetargeted(*phShader, std::move(rewritten));
    }
    return status;
}

NvApiStatus __stdcall hkCreateCubinComputeShaderExV2(
    CreateCubinShaderParamsV2* params) {
    BridgeState& s = state();
    PFN_CreateCubinExV2 original = nullptr;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_create_cubin_ex_v2;
    }
    if (original == nullptr) return kNvapiNoImplementation;
    if (params == nullptr || params->pCubin == nullptr || params->size == 0) {
        return original(params);
    }
    std::vector<uint8_t> rewritten;
    if (!rewriteCubinIfNeeded(params->pCubin, params->size, rewritten)) {
        return original(params);
    }
    CreateCubinShaderParamsV2 local = *params;
    local.pCubin = rewritten.data();
    local.size = static_cast<NvU32>(rewritten.size());
    const auto status = original(&local);
    params->hShader = local.hShader;
    params->structSizeOut = local.structSizeOut;
    if (status == kNvapiOk && local.hShader != nullptr) {
        keepRetargeted(local.hShader, std::move(rewritten));
    }
    return status;
}

NvApiStatus __stdcall hkDestroyCubinComputeShader(ID3D12Device* device,
                                                  NvDxObjectHandle hShader) {
    BridgeState& s = state();
    PFN_DestroyCubin original = nullptr;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        original = s.original_destroy_cubin;
    }
    if (original == nullptr) return kNvapiNoImplementation;
    const auto status = original(device, hShader);
    if (status == kNvapiOk) dropRetargeted(hShader);
    return status;
}

} // namespace

void observeRealArch(uint32_t architecture) noexcept {
    if (architecture == 0) return;
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.real_arch = architecture;
}

void setBridgeEnabled(bool enabled) noexcept {
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.bridge_enabled = enabled;
}

void* resolveInterface(uint32_t id, void* real_function) noexcept {
    const bool cu_module = isCuModuleInterfaceId(id);
    const bool cubin = !cu_module && isCubinShaderInterfaceId(id);
    if (!cu_module && !cubin) return nullptr;
    if (!isWineEnvironment()) return nullptr;
    {
        BridgeState& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!BridgeAllowedByConfig(s.bridge_enabled)) return nullptr;
    }

    if (cu_module) {
        if (real_function != nullptr) return nullptr;
        const int target_sm = getEffectiveTargetSm();
        bool should_log = false;
        {
            BridgeState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            if (!s.bridge_logged && log::initialized()) {
                s.bridge_logged = true;
                should_log = true;
            }
        }
        if (should_log) {
            std::string fields;
            fields += log::jsonStringField("bridge", "vkd3d-proton_cumodule");
            fields += ",";
            fields += log::jsonNumberField("target_sm", target_sm);
            log::write(log::Level::Info, "nvapi_cu_bridge", fields);
        }
        switch (id) {
            case kIdCreateCuModule:
                return reinterpret_cast<void*>(&hkCreateCuModule);
            case kIdCreateCuFunction:
                return reinterpret_cast<void*>(&hkCreateCuFunction);
            case kIdLaunchCuKernelChain:
                return reinterpret_cast<void*>(&hkLaunchCuKernelChain);
            case kIdLaunchCuKernelChainEx:
                return reinterpret_cast<void*>(&hkLaunchCuKernelChainEx);
            case kIdDestroyCuModule:
                return reinterpret_cast<void*>(&hkDestroyCuModule);
            case kIdDestroyCuFunction:
                return reinterpret_cast<void*>(&hkDestroyCuFunction);
            default:
                return nullptr;
        }
    }

    if (real_function == nullptr) return nullptr;
    const int target_sm = getEffectiveTargetSm();
    if (target_sm < 10 || target_sm > 99) return nullptr;
    BridgeState& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    switch (id) {
        case kIdCreateCubinComputeShaderWithName:
            s.original_create_cubin_name =
                reinterpret_cast<PFN_CreateCubinWithName>(real_function);
            return reinterpret_cast<void*>(&hkCreateCubinComputeShaderWithName);
        case kIdCreateCubinComputeShaderEx:
            s.original_create_cubin_ex =
                reinterpret_cast<PFN_CreateCubinEx>(real_function);
            return reinterpret_cast<void*>(&hkCreateCubinComputeShaderEx);
        case kIdCreateCubinComputeShaderExV2:
            s.original_create_cubin_ex_v2 =
                reinterpret_cast<PFN_CreateCubinExV2>(real_function);
            return reinterpret_cast<void*>(&hkCreateCubinComputeShaderExV2);
        case kIdDestroyCubinComputeShader:
            s.original_destroy_cubin =
                reinterpret_cast<PFN_DestroyCubin>(real_function);
            return reinterpret_cast<void*>(&hkDestroyCubinComputeShader);
        default:
            return nullptr;
    }
}

} // namespace dlssg::proxy::nvapi_bridge

#endif // _WIN32
