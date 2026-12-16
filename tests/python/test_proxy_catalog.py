#!/usr/bin/env python3
"""Static invariants and catalog coverage checks for the proxy adapters."""

from __future__ import annotations

import importlib.util
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GENERATOR = ROOT / "scripts" / "generate_proxy.py"
GENERATED = ROOT / "src" / "proxy" / "generated"
LOADER_DIR = ROOT / "src" / "proxy" / "loader"
STUB_INCLUDE = ROOT / "tests" / "fixtures" / "proxy" / "win32_stubs"
CATALOG_FIXTURE = ROOT / "tests" / "fixtures" / "proxy" / "version_catalog.json"


def find_release_root() -> pathlib.Path | None:
    candidates = []
    env = os.environ.get("DLSSG_RELEASE_ROOT")
    if env:
        candidates.append(pathlib.Path(env))
    candidates.extend(
        [
            ROOT,
            pathlib.Path("/home/nassar/Downloads/dlssg-release-0.4.3-bugfix2-x64"),
        ]
    )
    for candidate in candidates:
        if (candidate / "version.dll").is_file() and (
            candidate / "alternatives" / "winmm.dll"
        ).is_file():
            return candidate
    return None


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_proxy_catalog", GENERATOR)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def strip_cpp_noise(source: str) -> str:
    """Remove // and /* */ comments and string/char/raw literals while keeping
    newlines and punctuation for the lightweight static scans below."""
    out = []
    i = 0
    n = len(source)
    while i < n:
        c = source[i]
        nxt = source[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            i += 2
            while i < n and source[i] != "\n":
                i += 1
            continue
        if c == "/" and nxt == "*":
            i += 2
            while i + 1 < n and not (source[i] == "*" and source[i + 1] == "/"):
                if source[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            continue
        # Raw string literal R"(...)" or with prefix u8R"(...)".
        if c == "R" and nxt == '"' and i + 2 < n and source[i + 2] == "(":
            end = source.find(")", i + 3)
            while end != -1 and end + 1 < n and source[end + 1] != '"':
                end = source.find(")", end + 1)
            if end == -1:
                break
            out.append('""')
            out.append("\n" * source.count("\n", i, end + 2))
            i = end + 2
            continue
        if c == '"' or c == "'":
            quote = c
            i += 1
            while i < n:
                if source[i] == "\\":
                    i += 2
                    continue
                if source[i] == quote:
                    i += 1
                    break
                if source[i] == "\n":
                    out.append("\n")
                i += 1
            out.append('""')
            continue
        out.append(c)
        i += 1
    return "".join(out)


def find_function_body(cleaned: str, marker: str) -> str:
    start = cleaned.find(marker)
    if start < 0:
        raise AssertionError(f"marker not found: {marker}")
    brace = cleaned.find("{", start)
    if brace < 0:
        raise AssertionError(f"no body for {marker}")
    depth = 0
    for index in range(brace, len(cleaned)):
        if cleaned[index] == "{":
            depth += 1
        elif cleaned[index] == "}":
            depth -= 1
            if depth == 0:
                return cleaned[brace + 1 : index]
    raise AssertionError(f"unbalanced braces for {marker}")


class ProxyCatalogTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.release_root = find_release_root()
        cls.generator = load_generator()

    def require_release(self):
        if self.release_root is None:
            self.skipTest("release reference binaries not available")

    def test_catalog_fixture_matches_version_dll_and_reconstructed_source(self):
        self.require_release()
        fixture = json.loads(CATALOG_FIXTURE.read_text(encoding="utf-8"))
        dll = (self.release_root / "version.dll").read_bytes()
        catalog_header = (LOADER_DIR / "catalog.h").read_text(encoding="utf-8")
        for category in ("events", "fields", "strings"):
            values = fixture[category]
            self.assertGreater(len(values), 0)
            for value in values:
                with self.subTest(category=category, value=value):
                    self.assertTrue(
                        value.encode("utf-8") in dll
                        or value.encode("utf-16le") in dll,
                        f"{value!r} is not present in version.dll",
                    )
                    self.assertIn(value, catalog_header)
        # Check the catalog arrays themselves contain each category.
        self.assertIn("kEventCatalog", catalog_header)
        self.assertIn("kFieldCatalog", catalog_header)
        self.assertIn("kStringCatalog", catalog_header)
        for key_event in (
            "log_session",
            "proxy_multiple",
            "proxy_forward_incomplete",
            "runtime_redirect",
            "arch_spoof_installed",
            "spoof_policy_mismatch",
        ):
            self.assertIn(key_event, catalog_header)
        self.assertIn("Local\\DlssgSm86.Proxy.", catalog_header)
        self.assertIn("GetPrivateProfileStringW", catalog_header)

    def test_generated_forward_tables_cover_every_system_export(self):
        self.require_release()
        for name in self.generator.PROXY_NAMES:
            with self.subTest(proxy=name):
                dll = self.generator.proxy_path(self.release_root, name)
                pe = self.generator.parse_pe_exports(dll)
                system, proxy_exports = self.generator.split_exports(pe, name, dll)
                def_text = (GENERATED / name / "proxy.def").read_text(
                    encoding="utf-8"
                )
                defined = self.generator.parse_generated_def(def_text)
                expected = {(e.ordinal, e.name) for e in pe.exports}
                self.assertEqual(defined, expected)
                # Every forwarded system export has exactly one def row.
                self.assertEqual(
                    len(system), sum(1 for _, n in defined if n not in self.generator.PROXY_EXPORTS)
                )
                asm = (GENERATED / name / "proxy.asm").read_text(encoding="utf-8")
                for index in range(len(system)):
                    self.assertIn(f"proxy_fwd_{index} PROC", asm)
                    self.assertIn(
                        f"jmp qword ptr [g_proxy_forward_table + {index * 8}]",
                        asm,
                    )
                self.assertNotIn(f"proxy_fwd_{len(system)} PROC", asm)
                header = (GENERATED / name / "proxy.h").read_text(encoding="utf-8")
                rows = header.split("kSystemExports[] = {", 1)[1].split("};", 1)[0]
                self.assertEqual(rows.count("{"), len(system))
                for name_value in self.generator.PROXY_EXPORTS:
                    self.assertIn(name_value, def_text)
                self.assertEqual(
                    {e.name for e in proxy_exports},
                    set(self.generator.PROXY_EXPORTS),
                )

    def test_loader_units_only_constant_or_function_local_static_init(self):
        for path in sorted(LOADER_DIR.rglob("*")):
            if path.suffix not in (".h", ".hpp", ".cpp"):
                continue
            with self.subTest(file=str(path.relative_to(ROOT))):
                cleaned = strip_cpp_noise(path.read_text(encoding="utf-8"))
                lines = cleaned.splitlines()
                # Track brace-scoped blocks; namespace scope is outside any
                # function/type/other block. Dynamic objects may only be
                # function-local static (inside a function block) or constexpr.
                stack: list[str] = []
                statement = []
                for line in lines:
                    stripped = line.strip()
                    if not stripped or stripped.startswith("#"):
                        continue
                    # Classify opening scopes on this line (headers are short
                    # one-line declarations in this codebase).
                    for ch in line:
                        if ch == "{":
                            header = " ".join(statement).strip()
                            if not header:
                                header = stripped.split("{", 1)[0].strip()
                            if (
                                "namespace" in header
                                and "(" not in header
                            ):
                                kind = "namespace"
                            elif re.search(r"\b(struct|class|union|enum)\b", header) and "(" not in header.split("{")[0]:
                                kind = "type"
                            elif ")" in header or "=" in header and "[" in header:
                                kind = "function" if ")" in header else "other"
                            elif header.endswith("]"):
                                kind = "other"
                            else:
                                kind = "other"
                            stack.append(kind)
                            statement = []
                        elif ch == "}":
                            if stack:
                                stack.pop()
                            statement = []
                        elif ch == ";":
                            statement = []
                        else:
                            statement.append(ch)
                    # Inspect this source line at namespace scope (outside any
                    # function/type/other body: only namespace scopes open).
                    if all(kind == "namespace" for kind in stack):
                        decl = stripped
                        if (
                            decl.startswith(("using ", "typedef ", "template"))
                            or decl.startswith(("struct ", "class ", "enum ", "union "))
                            or decl.startswith(("inline constexpr", "constexpr", "constinit"))
                            or decl.startswith(("namespace ", "extern \"C\""))
                            or decl.startswith(("static_assert", "#"))
                            or re.match(r"^[A-Za-z_][\w:<>,\s*&]*\b\w+\s*\(", decl)
                        ):
                            continue
                        # Reject namespace-scope dynamic objects. A function
                        # prototype is allowed if '(' comes before any '='.
                        first_paren = decl.find("(")
                        first_eq = decl.find("=")
                        if first_paren != -1 and (first_eq == -1 or first_paren < first_eq):
                            continue
                        if re.search(
                            r"\b(std::(?:string|wstring|vector|map|unordered_map|mutex|once_flag|atomic|thread|ofstream|ifstream|fstream)|State|Settings|LoaderState)\b",
                            decl,
                        ):
                            self.fail(
                                f"namespace-scope dynamic declaration in {path}: {decl}"
                            )
                # The logger and arch spoof state are function-local statics.
                if path.name in ("log.cpp", "arch_spoof.cpp"):
                    self.assertRegex(
                        path.read_text(encoding="utf-8"),
                        r"static\s+\w+\s+instance;",
                    )

    def test_early_spoof_peek_has_no_banned_file_io(self):
        source = (LOADER_DIR / "arch_spoof.cpp").read_text(encoding="utf-8")
        cleaned = strip_cpp_noise(source)
        body = find_function_body(cleaned, "spoof::Peek peekSpoofPolicy(")
        self.assertIn("GetPrivateProfileStringW", body)
        self.assertGreaterEqual(body.count("GetPrivateProfileStringW"), 3)
        self.assertIn("noexcept", source[source.find("peekSpoofPolicy") : source.find("{", source.find("peekSpoofPolicy"))])
        banned = re.compile(
            r"\b(CreateFileW?|ReadFile|WriteFile|fopen|freopen|ifstream|ofstream|"
            r"filesystem|std::string|std::vector|std::array|new|malloc|calloc|realloc|"
            r"log::|log\s*\(|RegQueryValue\w*|GetPrivateProfileStringA|"
            r"CreateFileMapping\w*|MapViewOfFile)\b"
        )
        matches = banned.findall(body)
        self.assertEqual(
            matches, [], f"banned loader-lock operations in early spoof peek: {matches}"
        )
        self.assertRegex(body, r"wchar_t\s+\w+\[64\]")
        self.assertIn('GetPrivateProfileStringW(L"General", L"Enabled"', source)
        self.assertIn(
            'GetPrivateProfileStringW(L"Compatibility", L"SpoofArchToGame"',
            source,
        )
        self.assertIn(
            'GetPrivateProfileStringW(L"Compatibility", L"SpoofArchValue"',
            source,
        )

    def test_dllmain_and_loader_lock_file_io_surface(self):
        source = (ROOT / "src" / "proxy" / "loader.cpp").read_text(encoding="utf-8")
        cleaned = strip_cpp_noise(source)
        dllmain = find_function_body(cleaned, "BOOL WINAPI DllMain(")
        for banned in (
            "log::",
            "CreateFile",
            "ReadFile",
            "WriteFile",
            "ifstream",
            "ofstream",
            "filesystem",
            "hashFile",
            "initializeSettings",
        ):
            self.assertNotIn(banned, dllmain)
        # Early peak decision still happens in DllMain before full INI parse.
        self.assertIn("peekSpoofPolicy", dllmain)
        self.assertIn("electRole", dllmain)
        self.assertIn("resolveForwardersFromSystem", dllmain)
        self.assertIn("installLoadLibraryHooks", dllmain)

    def test_windows_adapters_syntax_check_with_stub_headers(self):
        clang = shutil.which("clang++")
        if clang is None:
            self.skipTest("clang++ not available")
        commands = [
            [
                clang,
                "-std=c++20",
                "-fsyntax-only",
                "-fms-extensions",
                "-fdeclspec",
                "-Wno-ignored-attributes",
                "-D_WIN32",
                "-D_WIN64",
                f"-I{ROOT / 'src'}",
                f"-I{STUB_INCLUDE}",
                str(ROOT / "src" / "proxy" / "loader.cpp"),
            ],
            [
                clang,
                "-std=c++20",
                "-fsyntax-only",
                "-fms-extensions",
                "-fdeclspec",
                "-Wno-ignored-attributes",
                "-D_WIN32",
                "-D_WIN64",
                f"-I{ROOT / 'src'}",
                f"-I{STUB_INCLUDE}",
                str(ROOT / "src" / "proxy" / "loader" / "arch_spoof.cpp"),
            ],
            [
                clang,
                "-std=c++20",
                "-fsyntax-only",
                "-fms-extensions",
                "-fdeclspec",
                "-Wno-ignored-attributes",
                "-D_WIN32",
                "-D_WIN64",
                f"-I{ROOT / 'src'}",
                f"-I{STUB_INCLUDE}",
                str(ROOT / "src" / "proxy" / "loader" / "log.cpp"),
            ],
            # Compile-time selection of an alternative proxy table.
            [
                clang,
                "-std=c++20",
                "-fsyntax-only",
                "-fms-extensions",
                "-fdeclspec",
                "-Wno-ignored-attributes",
                "-D_WIN32",
                "-D_WIN64",
                "-DDLSSG_TARGET_D3D12",
                f"-I{ROOT / 'src'}",
                f"-I{STUB_INCLUDE}",
                str(ROOT / "src" / "proxy" / "loader.cpp"),
            ],
        ]
        for command in commands:
            with self.subTest(command=command[-1]):
                result = subprocess.run(command, capture_output=True, text=True)
                self.assertEqual(
                    result.returncode,
                    0,
                    f"clang syntax check failed:\n{result.stdout}\n{result.stderr}",
                )

        # Generated proxy.cpp files must compile cleanly on Linux too.
        for name in self.generator.PROXY_NAMES:
            with self.subTest(generated=name):
                result = subprocess.run(
                    [
                        clang,
                        "-std=c++20",
                        "-fsyntax-only",
                        "-Wall",
                        "-Wextra",
                        "-Wpedantic",
                        "-Werror",
                        f"-I{ROOT / 'src'}",
                        str(GENERATED / name / "proxy.cpp"),
                    ],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(
                    result.returncode,
                    0,
                    f"generated proxy.cpp compile failed:\n{result.stdout}\n{result.stderr}",
                )


if __name__ == "__main__":
    unittest.main()
