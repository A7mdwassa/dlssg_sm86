// Kernel-set reading logic lives in kernel_set.h as portable header-only C++20
// so the Linux CTest target can exercise it without extra CMake source entries.
// This translation unit exists for the Windows backend build, which compiles
// src/pack/kernel_set.cpp alongside the headers.
#include "kernel_set.h"
