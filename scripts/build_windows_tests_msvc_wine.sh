#!/usr/bin/env bash
# Build and run the reconstructed native test suite as a real Windows x64 PE
# using the msvc-wine toolchain at $HOME/msvc and Wine.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MSVC_ROOT="${MSVC_ROOT:-$HOME/msvc}"
MSVC_BIN="$MSVC_ROOT/bin/x64"
OUT_DIR="$ROOT/build-win"

if [[ ! -x "$MSVC_BIN/cl" ]]; then
  echo "msvc-wine cl wrapper not found at $MSVC_BIN/cl" >&2
  exit 2
fi

mkdir -p "$OUT_DIR"
cd "$OUT_DIR"

python3 - "$ROOT" <<'PY'
import pathlib, sys
root = pathlib.Path(sys.argv[1])
sources = []
for p in sorted((root / "src").rglob("*.cpp")):
    rel = p.relative_to(root).as_posix()
    if rel.startswith("src/proxy/generated/") and not rel.startswith("src/proxy/generated/version/"):
        continue
    if rel == "src/backend/xefg/xefg_absent.cpp":
        continue
    sources.append("../" + rel)
sources.append("../tests/native/test_main.cpp")
for p in sorted((root / "tests" / "native").glob("*_test.cpp")):
    sources.append("../" + p.relative_to(root).as_posix())
for name in ("detours.cpp", "modules.cpp", "disasm.cpp", "disolx64.cpp", "image.cpp", "creatwth.cpp"):
    sources.append("../third_party/Detours/src/" + name)
pathlib.Path("all.rsp").write_text("\n".join(sources) + "\n", encoding="utf-8")
print(f"windows test build: {len(sources)} translation units")
PY

# shellcheck disable=SC1091
source "$MSVC_BIN/msvcenv.sh"
"$MSVC_BIN/cl" /nologo /std:c++20 /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS \
  /I../src /I../tests/native /I../third_party/Detours/src @all.rsp \
  /Fe:sm86_tests_win.exe /link /SUBSYSTEM:CONSOLE

WINEDEBUG=-all wine sm86_tests_win.exe 2>&1 | grep -E '^(FAIL|[0-9]+ passed)'
exit "${PIPESTATUS[0]}"
