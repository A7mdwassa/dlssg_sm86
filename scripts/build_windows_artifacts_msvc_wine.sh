#!/usr/bin/env bash
# Build sm86_backend.dll and all six proxy DLLs with the msvc-wine toolchain.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MSVC_ROOT="${MSVC_ROOT:-$HOME/msvc}"
MSVC_BIN="$MSVC_ROOT/bin/x64"
OUT="$ROOT/build-win"
cd "$ROOT"

if [[ ! -x "$MSVC_BIN/cl" ]]; then
  echo "msvc-wine cl wrapper not found at $MSVC_BIN/cl" >&2
  exit 2
fi

# shellcheck disable=SC1091
source "$MSVC_BIN/msvcenv.sh"

# --- backend ---------------------------------------------------------------
BACKEND_DIR="$OUT/backend"
mkdir -p "$BACKEND_DIR"
cat > "$BACKEND_DIR/backend.rsp" <<'EOF'
../../src/backend/diag/capture.cpp
../../src/backend/diag/capture_rr.cpp
../../src/backend/diag/capture_sr.cpp
../../src/backend/diag/crash_record.cpp
../../src/backend/diag/debug_hud.cpp
../../src/backend/diag/frame_timing.cpp
../../src/backend/diag/marker.cpp
../../src/backend/fg/jit_cache.cpp
../../src/backend/ngx/fg_gate.cpp
../../src/backend/runtimes/310_9_x/backend.cpp
../../src/backend/runtimes/310_9_x/backend_exports.cpp
../../src/backend/snippet/sr_310_7/sr_route.cpp
../../src/backend/xefg/xefg_descriptors.cpp
../../src/backend/xefg/xefg_engine.cpp
../../src/pack/kernel_set.cpp
../../third_party/Detours/src/detours.cpp
../../third_party/Detours/src/modules.cpp
../../third_party/Detours/src/disasm.cpp
../../third_party/Detours/src/disolx64.cpp
../../third_party/Detours/src/image.cpp
../../third_party/Detours/src/creatwth.cpp
EOF
(
  cd "$BACKEND_DIR"
  "$MSVC_BIN/cl" /nologo /std:c++20 /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS \
    /DDLSSG_BACKEND_EXPORTS /I../../src /I../../third_party/Detours/src @backend.rsp /LD /Fe:sm86_backend.dll \
    /link /SUBSYSTEM:WINDOWS >/dev/null
)
echo "built $BACKEND_DIR/sm86_backend.dll"

# --- proxies ---------------------------------------------------------------
PROXY_DIR="$OUT/proxies"
mkdir -p "$PROXY_DIR"
for name in version winmm dbghelp dinput8 dxgi d3d12; do
  target="$(echo "$name" | tr '[:lower:]' '[:upper:]')"
  work="$OUT/proxy-work/$name"
  rm -rf "$work"
  mkdir -p "$work/asm"
  cp "src/proxy/generated/$name/proxy.asm" "$work/asm/proxy_fwd.asm"
  (
    cd "$work"
    "$MSVC_BIN/ml64" /nologo /c asm/proxy_fwd.asm >/dev/null
    "$MSVC_BIN/cl" /nologo /c /std:c++20 /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS \
      "/DDLSSG_TARGET_$target" /I../../../src /I../../../third_party/Detours/src \
      ../../../src/proxy/loader.cpp \
      ../../../src/proxy/file_hash.cpp \
      ../../../src/proxy/loader/log.cpp \
      ../../../src/proxy/loader/arch_spoof.cpp \
      ../../../src/proxy/loader/nvapi_cu_bridge.cpp \
      "../../../src/proxy/generated/$name/proxy.cpp" \
      ../../../third_party/Detours/src/detours.cpp \
      ../../../third_party/Detours/src/modules.cpp \
      ../../../third_party/Detours/src/disasm.cpp \
      ../../../third_party/Detours/src/disolx64.cpp \
      ../../../third_party/Detours/src/image.cpp \
      ../../../third_party/Detours/src/creatwth.cpp >/dev/null
    "$MSVC_BIN/link" /nologo /DLL \
      "/DEF:../../../src/proxy/generated/$name/proxy.def" \
      "/OUT:$PROXY_DIR/$name.dll" /SUBSYSTEM:WINDOWS *.obj asm/*.obj >/dev/null
  )
  echo "built $PROXY_DIR/$name.dll"
done
