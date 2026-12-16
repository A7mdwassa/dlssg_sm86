#pragma once

// Minimal Detours C API declarations used by the Win32 proxy loader. The
// Windows build links the upstream Detours library; this header only avoids
// pulling third_party headers into the portable tree.

#ifdef _WIN32
extern "C" {
long DetourTransactionBegin(void);
long DetourUpdateThread(void* thread);
long DetourAttach(void** pointer_to_pointer, void* detour);
long DetourDetach(void** pointer_to_pointer, void* detour);
long DetourTransactionCommit(void);
long DetourTransactionAbort(void);
}
#endif
