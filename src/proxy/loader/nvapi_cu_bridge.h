#pragma once

#include <cstdint>

// NVAPI D3D12 CUDA-module bridge for Wine/Proton + vkd3d-proton.
// DXVK-NVAPI does not expose NvAPI_D3D12_CreateCuModule / CreateCuFunction /
// LaunchCuKernelChain, which DLSS-G 310.x uses for its kernels. This bridge
// implements those interface IDs on top of vkd3d-proton's ID3D12DeviceExt /
// ID3D12GraphicsCommandListExt COM extensions (same approach as OptiScaler
// PR #45). Portable policy/ELF helpers live in nvapi_cu_bridge_policy.h.

namespace dlssg::proxy::nvapi_bridge {

// Called from arch_spoof's NvAPI_GPU_GetArchInfo wrapper with the physical
// architecture before any spoofing is applied.
void observeRealArch(uint32_t architecture) noexcept;

// Enables/disables the CuModule and Cubin retarget bridge. Default true; false makes
// resolveInterface ignore the bridge IDs and return plain dxvk-nvapi results
// (companion INI [DLSSG] LinuxCuModuleBridge=false, for one-to-one baseline comparisons).
void setBridgeEnabled(bool enabled) noexcept;

// Called after nvapi_QueryInterface(id) returned `real_function`.
// Returns a bridge/wrapper pointer when this interface should be handled by
// the bridge, or nullptr to keep the original NVAPI result.
void* resolveInterface(uint32_t id, void* real_function) noexcept;

} // namespace dlssg::proxy::nvapi_bridge
