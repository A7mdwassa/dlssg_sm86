#!/usr/bin/env bash
# Build the release tree on Linux using the msvc-wine toolchain.
#
# Output layout:
#   <release_dir>/dlssg_sm86.dll
#   <release_dir>/dlssg_sm86/backend/sm86_backend.dll
#   <release_dir>/dlssg_sm86/rr/nvngx_dlssd.dll
#   <release_dir>/dlssg_sm86/sr/nvngx_dlss.dll
#   <release_dir>/dlssg_sm86/runtime/nvngx_dlssg.dll
#   <release_dir>/proxies/{version,winmm,dbghelp,dinput8,dxgi,d3d12}.dll
#   with ENABLE_KERNELS=1, also:
#   <release_dir>/dlssg_sm86/kernels/fg_kernels.dll
#   <release_dir>/dlssg_sm86/rr/rr_kernels.dll
#   <release_dir>/dlssg_sm86/sr/sr_kernels.dll
#   <release_dir>/dlssg_sm86/xefg/xefg_kernels.dll
#
# By default the three NVIDIA nvngx_* DLLs are fetched from NVIDIA/DLSS main
# and no kernel packs are included.  Set ENABLE_KERNELS=1 to use the pinned
# nvngx_* DLLs that match the backend profiles and copy the four kernel packs
# from the repository's local dlssg_sm86/ directory (override with
# KERNELS_SOURCE).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RELEASE_DIR="${1:-$ROOT/dist/release}"
case "$RELEASE_DIR" in
  /*) ;;
  *) RELEASE_DIR="$PWD/$RELEASE_DIR" ;;
esac

MSVC_ROOT="${MSVC_ROOT:-$HOME/msvc}"
MSVC_BIN="$MSVC_ROOT/bin/x64"
BUILD_CACHE="${BUILD_CACHE:-$ROOT/out/nvngx-cache}"
KERNELS_SOURCE="${KERNELS_SOURCE:-$ROOT/dlssg_sm86}"
export MSVC_ROOT

die() {
  echo "error: $*" >&2
  exit 1
}

sha256_of() {
  sha256sum "$1" | awk '{print $1}'
}

verify_hash() {
  local path="$1" expected="$2" label="$3" actual
  [[ -f "$path" ]] || die "$label not found: $path"
  actual="$(sha256_of "$path")"
  [[ "$actual" == "$expected" ]] ||
    die "$label SHA-256 mismatch: expected $expected, got $actual ($path)"
}

copy_verified() {
  local src="$1" dst="$2" expected="$3" label="$4" tmp
  verify_hash "$src" "$expected" "$label source"
  mkdir -p "$(dirname "$dst")"
  tmp="$dst.part"
  cp -f -- "$src" "$tmp"
  verify_hash "$tmp" "$expected" "$label staged"
  mv -f -- "$tmp" "$dst"
}

fetch_zip() {
  local url="$1" cache="$2" expected="$3" label="$4" tmp
  mkdir -p "$(dirname "$cache")"
  if [[ -f "$cache" ]] && [[ "$(sha256_of "$cache")" == "$expected" ]]; then
    return
  fi
  tmp="$cache.part"
  rm -f -- "$tmp"
  echo "Downloading $label ..."
  curl -fL --retry 3 --retry-delay 2 --connect-timeout 20 -o "$tmp" "$url" ||
    die "failed to download $label from $url"
  verify_hash "$tmp" "$expected" "$label archive"
  mv -f -- "$tmp" "$cache"
}

extract_dll() {
  local zip="$1" member="$2" dest="$3" expected="$4" label="$5" tmp
  mkdir -p "$(dirname "$dest")"
  tmp="$dest.part"
  rm -f -- "$tmp"
  unzip -p "$zip" "$member" >"$tmp" ||
    { rm -f -- "$tmp"; die "could not extract $member from $zip"; }
  verify_hash "$tmp" "$expected" "$label"
  mv -f -- "$tmp" "$dest"
}

install_latest_dll() {
  local url="$1" dest="$2" label="$3" tmp
  mkdir -p "$(dirname "$dest")"
  tmp="$dest.part"
  rm -f -- "$tmp"
  echo "Downloading latest $label from NVIDIA/DLSS main ..."
  curl -fsSL --retry 3 --retry-delay 2 --connect-timeout 20 -o "$tmp" "$url" ||
    { rm -f -- "$tmp"; die "failed to download $label from $url"; }
  [[ -s "$tmp" && "$(head -c 2 "$tmp")" == "MZ" ]] ||
    { rm -f -- "$tmp"; die "$label from $url is not a PE DLL"; }
  mv -f -- "$tmp" "$dest"
}

case "${ENABLE_KERNELS:-0}" in
  0|"") USE_PINNED_KERNELS=0 ;;
  1) USE_PINNED_KERNELS=1 ;;
  *) die "ENABLE_KERNELS must be 0 or 1" ;;
esac

NVIDIA_DLSS_MAIN_BASE="https://raw.githubusercontent.com/NVIDIA/DLSS/main/lib/Windows_x86_64/rel"

# Pinned NVIDIA runtime assets (ENABLE_KERNELS=1).  These are the exact
# versions matching the local kernel packs and backend profiles:
# DLSS-G/SR 310.9.16.0 and RR 310.9.0.0.
DLSSG_ZIP_URL="https://dlss-swapper-downloads.beeradmoore.com/dlss_g/dlss_g_v310.9.16.0_F80D3622BE5AF2DEA01EA7FC4A741520.zip"
DLSSG_ZIP_SHA256="3a249b94bb2961a17a151ad2634eab0d05defda7df5467de85a75ef411261285"
DLSSG_DLL_SHA256="cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72"

DLSS_ZIP_URL="https://dlss-swapper-downloads.beeradmoore.com/dlss/dlss_v310.9.16.0_C77DDAE731F54720DDEEEE06AC356C5A.zip"
DLSS_ZIP_SHA256="6c15c2d5e106379175671a95d8c387eae2d58f322a071b9b2d045eee2f271fc3"
DLSS_DLL_SHA256="858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2"

DLSSD_ZIP_URL="https://dlss-swapper-downloads.beeradmoore.com/dlss_d/dlss_d_v310.9.0.0_C45E1FFE3EC65E02A6466D3780757A6C.zip"
DLSSD_ZIP_SHA256="bea91e63794507c031aa009a59e56a5eeeac6d9819507c53d5dfd75fec6cc88a"
DLSSD_DLL_SHA256="8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf"

FG_KERNELS_SHA256="1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3"
SR_KERNELS_SHA256="da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c"
RR_KERNELS_SHA256="66450c1e516c8341323adb95eb4b872b8165ee6bec0edc0c7919368c94d4cc7a"
XEFG_KERNELS_SHA256="00bf4d9a07ba9e855c9af2cdf76037c55ed14ab42a19e7f78917413ca846e73f"

command -v curl >/dev/null || die "curl is required"
command -v unzip >/dev/null || die "unzip is required"
command -v sha256sum >/dev/null || die "sha256sum is required"
[[ -x "$MSVC_BIN/cl" ]] ||
  die "msvc-wine toolchain not found at $MSVC_BIN (set MSVC_ROOT to override)"

# Validate local kernel packs before building or downloading (pinned mode only).
if [[ "$USE_PINNED_KERNELS" == "1" ]]; then
  verify_hash "$KERNELS_SOURCE/kernels/fg_kernels.dll" "$FG_KERNELS_SHA256" "fg_kernels.dll source"
  verify_hash "$KERNELS_SOURCE/sr/sr_kernels.dll" "$SR_KERNELS_SHA256" "sr_kernels.dll source"
  verify_hash "$KERNELS_SOURCE/rr/rr_kernels.dll" "$RR_KERNELS_SHA256" "rr_kernels.dll source"
  verify_hash "$KERNELS_SOURCE/xefg/xefg_kernels.dll" "$XEFG_KERNELS_SHA256" "xefg_kernels.dll source"
fi

echo "Building sm86_backend.dll and six proxy DLLs with msvc-wine ..."
bash "$ROOT/scripts/build_windows_artifacts_msvc_wine.sh"

mkdir -p "$RELEASE_DIR/dlssg_sm86/backend" "$RELEASE_DIR/proxies"

# Root package DLL is the version-target proxy, matching the shipped
# dlssg_sm86.dll sideload name without changing its forwarding table.
cp -f -- "$ROOT/build-win/proxies/version.dll" "$RELEASE_DIR/dlssg_sm86.dll"
cp -f -- "$ROOT/build-win/backend/sm86_backend.dll" \
  "$RELEASE_DIR/dlssg_sm86/backend/sm86_backend.dll"
for name in version winmm dbghelp dinput8 dxgi d3d12; do
  cp -f -- "$ROOT/build-win/proxies/$name.dll" "$RELEASE_DIR/proxies/$name.dll"
done

if [[ "$USE_PINNED_KERNELS" == "1" ]]; then
  # Kernel packs come from the repository checkout.
  copy_verified "$KERNELS_SOURCE/kernels/fg_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/kernels/fg_kernels.dll" "$FG_KERNELS_SHA256" "fg_kernels.dll"
  copy_verified "$KERNELS_SOURCE/sr/sr_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/sr/sr_kernels.dll" "$SR_KERNELS_SHA256" "sr_kernels.dll"
  copy_verified "$KERNELS_SOURCE/rr/rr_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/rr/rr_kernels.dll" "$RR_KERNELS_SHA256" "rr_kernels.dll"
  copy_verified "$KERNELS_SOURCE/xefg/xefg_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/xefg/xefg_kernels.dll" "$XEFG_KERNELS_SHA256" "xefg_kernels.dll"

  # Pinned NVIDIA runtimes matching the kernel packs.
  fetch_zip "$DLSSG_ZIP_URL" "$BUILD_CACHE/nvngx_dlssg.zip" "$DLSSG_ZIP_SHA256" "nvngx_dlssg archive"
  extract_dll "$BUILD_CACHE/nvngx_dlssg.zip" "nvngx_dlssg.dll" \
    "$RELEASE_DIR/dlssg_sm86/runtime/nvngx_dlssg.dll" "$DLSSG_DLL_SHA256" "nvngx_dlssg.dll"

  fetch_zip "$DLSS_ZIP_URL" "$BUILD_CACHE/nvngx_dlss.zip" "$DLSS_ZIP_SHA256" "nvngx_dlss archive"
  extract_dll "$BUILD_CACHE/nvngx_dlss.zip" "nvngx_dlss.dll" \
    "$RELEASE_DIR/dlssg_sm86/sr/nvngx_dlss.dll" "$DLSS_DLL_SHA256" "nvngx_dlss.dll"

  fetch_zip "$DLSSD_ZIP_URL" "$BUILD_CACHE/nvngx_dlssd.zip" "$DLSSD_ZIP_SHA256" "nvngx_dlssd archive"
  extract_dll "$BUILD_CACHE/nvngx_dlssd.zip" "nvngx_dlssd.dll" \
    "$RELEASE_DIR/dlssg_sm86/rr/nvngx_dlssd.dll" "$DLSSD_DLL_SHA256" "nvngx_dlssd.dll"
else
  # Default: latest NVIDIA/DLSS main runtimes, no kernel packs.
  rm -f -- "$RELEASE_DIR/dlssg_sm86/kernels/fg_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/sr/sr_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/rr/rr_kernels.dll" \
    "$RELEASE_DIR/dlssg_sm86/xefg/xefg_kernels.dll"

  install_latest_dll "$NVIDIA_DLSS_MAIN_BASE/nvngx_dlssg.dll" \
    "$RELEASE_DIR/dlssg_sm86/runtime/nvngx_dlssg.dll" "nvngx_dlssg.dll"
  install_latest_dll "$NVIDIA_DLSS_MAIN_BASE/nvngx_dlss.dll" \
    "$RELEASE_DIR/dlssg_sm86/sr/nvngx_dlss.dll" "nvngx_dlss.dll"
  install_latest_dll "$NVIDIA_DLSS_MAIN_BASE/nvngx_dlssd.dll" \
    "$RELEASE_DIR/dlssg_sm86/rr/nvngx_dlssd.dll" "nvngx_dlssd.dll"
fi

REQUIRED_FILES=(
  "dlssg_sm86.dll"
  "dlssg_sm86/backend/sm86_backend.dll"
  "dlssg_sm86/rr/nvngx_dlssd.dll"
  "dlssg_sm86/sr/nvngx_dlss.dll"
  "dlssg_sm86/runtime/nvngx_dlssg.dll"
  "proxies/version.dll"
  "proxies/winmm.dll"
  "proxies/dbghelp.dll"
  "proxies/dinput8.dll"
  "proxies/dxgi.dll"
  "proxies/d3d12.dll"
)
if [[ "$USE_PINNED_KERNELS" == "1" ]]; then
  REQUIRED_FILES+=(
    "dlssg_sm86/kernels/fg_kernels.dll"
    "dlssg_sm86/rr/rr_kernels.dll"
    "dlssg_sm86/sr/sr_kernels.dll"
    "dlssg_sm86/xefg/xefg_kernels.dll"
  )
fi

for rel in "${REQUIRED_FILES[@]}"; do
  path="$RELEASE_DIR/$rel"
  [[ -s "$path" ]] || die "release is missing expected file: $path"
done

echo "Release tree ready at $RELEASE_DIR"
sha256sum "$RELEASE_DIR/dlssg_sm86.dll" \
  "$RELEASE_DIR/dlssg_sm86/backend/sm86_backend.dll" \
  "$RELEASE_DIR/dlssg_sm86/runtime/nvngx_dlssg.dll" \
  "$RELEASE_DIR/dlssg_sm86/sr/nvngx_dlss.dll" \
  "$RELEASE_DIR/dlssg_sm86/rr/nvngx_dlssd.dll"
