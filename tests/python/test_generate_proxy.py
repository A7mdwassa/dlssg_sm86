#!/usr/bin/env python3
"""Tests for scripts/generate_proxy.py and the checked-in proxy forwarders."""

from __future__ import annotations

import importlib.util
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts" / "generate_proxy.py"
GENERATED = ROOT / "src" / "proxy" / "generated"

EXPECTED_COUNTS = {
    "version": {"system": 17, "named": 17, "ordinal_only": 0, "proxy": 2, "total": 19, "base": 1},
    "winmm": {"system": 181, "named": 180, "ordinal_only": 1, "proxy": 2, "total": 183, "base": 2},
    "dbghelp": {"system": 268, "named": 252, "ordinal_only": 16, "proxy": 2, "total": 270, "base": 1101},
    "dinput8": {"system": 6, "named": 6, "ordinal_only": 0, "proxy": 2, "total": 8, "base": 1},
    "dxgi": {"system": 20, "named": 20, "ordinal_only": 0, "proxy": 2, "total": 22, "base": 1},
    "d3d12": {"system": 19, "named": 18, "ordinal_only": 1, "proxy": 2, "total": 21, "base": 99},
}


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
    spec = importlib.util.spec_from_file_location("generate_proxy", SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


class GenerateProxyTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.release_root = find_release_root()
        cls.generator = load_generator()

    def require_release(self):
        if self.release_root is None:
            self.skipTest("release reference binaries not available")

    def test_checked_in_tables_match_shipped_pe_exports(self):
        self.require_release()
        for name in self.generator.PROXY_NAMES:
            with self.subTest(proxy=name):
                dll = self.generator.proxy_path(self.release_root, name)
                pe = self.generator.parse_pe_exports(dll)
                self.assertEqual(pe.dll_name, f"{name}.dll")
                counts = EXPECTED_COUNTS[name]
                self.assertEqual(pe.ordinal_base, counts["base"])
                self.assertEqual(pe.number_of_functions, counts["total"])

                system, proxy_exports = self.generator.split_exports(
                    pe, name, dll
                )
                self.assertEqual(len(system), counts["system"])
                self.assertEqual(
                    sum(1 for e in system if e.name is not None), counts["named"]
                )
                self.assertEqual(
                    sum(1 for e in system if e.name is None),
                    counts["ordinal_only"],
                )
                self.assertEqual(len(proxy_exports), counts["proxy"])
                self.assertEqual(
                    [e.name for e in proxy_exports],
                    ["DlssgProxy_Name", "DlssgProxy_Role"],
                )

                # The checked-in .def + header must cover exactly the shipped
                # export names and ordinals, including ordinal-only exports.
                def_text = (GENERATED / name / "proxy.def").read_text(
                    encoding="utf-8"
                )
                defined = self.generator.parse_generated_def(def_text)
                shipped = {(e.ordinal, e.name) for e in pe.exports}
                self.assertEqual(defined, shipped)

                header = (GENERATED / name / "proxy.h").read_text(
                    encoding="utf-8"
                )
                self.assertIn(f"kProxyFile = \"{name}.dll\"", header)
                self.assertIn(f"kOrdinalBase = {pe.ordinal_base}u", header)
                self.assertIn(
                    f"kFunctionCount = {pe.number_of_functions}u", header
                )
                # Count system export rows in the header (name or nullptr).
                system_rows = header.split(
                    "kSystemExports[] = {", 1
                )[1].split("};", 1)[0]
                self.assertEqual(
                    system_rows.count("{"), counts["system"]
                )
                asm = (GENERATED / name / "proxy.asm").read_text(
                    encoding="utf-8"
                )
                self.assertEqual(
                    asm.count(" ENDP\n"), counts["system"]
                )
                self.assertEqual(
                    asm.count("jmp qword ptr [g_proxy_forward_table + "),
                    counts["system"],
                )
                cpp = (GENERATED / name / "proxy.cpp").read_text(
                    encoding="utf-8"
                )
                self.assertIn(f"generated::{name}::kSystemExportCount", cpp)

                # DlssgProxy_Name's literal must be the matching file name.
                self.assertEqual(
                    self.generator._proxy_name_from_pe(
                        dll.read_bytes(), pe, name
                    ),
                    f"{name}.dll",
                )

    def test_generate_into_temp_and_check_are_deterministic(self):
        self.require_release()
        with tempfile.TemporaryDirectory() as tmp:
            out = pathlib.Path(tmp) / "generated"
            first = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT),
                    "--release-root",
                    str(self.release_root),
                    "--out",
                    str(out),
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(first.returncode, 0, first.stderr)
            self.assertIn("version.dll: 17 forwarded", first.stdout)
            self.assertIn("dbghelp.dll: 268 forwarded", first.stdout)
            for name in self.generator.PROXY_NAMES:
                for filename in ("proxy.h", "proxy.cpp", "proxy.asm", "proxy.def"):
                    generated = (out / name / filename).read_bytes()
                    checked_in = (GENERATED / name / filename).read_bytes()
                    self.assertEqual(generated, checked_in, f"{name}/{filename}")

            snapshot = {
                str(path.relative_to(out)): path.read_bytes()
                for path in sorted(out.rglob("*"))
                if path.is_file()
            }
            second = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT),
                    "--release-root",
                    str(self.release_root),
                    "--out",
                    str(out),
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(second.returncode, 0, second.stderr)
            after = {
                str(path.relative_to(out)): path.read_bytes()
                for path in sorted(out.rglob("*"))
                if path.is_file()
            }
            self.assertEqual(snapshot, after)

            check = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT),
                    "--release-root",
                    str(self.release_root),
                    "--out",
                    str(out),
                    "--check",
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(check.returncode, 0, check.stderr)
            self.assertIn("all six proxy forward tables match", check.stdout)

    def test_check_accepts_checked_in_tables(self):
        self.require_release()
        result = subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--release-root",
                str(self.release_root),
                "--out",
                str(GENERATED),
                "--check",
            ],
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_check_detects_name_or_ordinal_mismatch(self):
        self.require_release()
        with tempfile.TemporaryDirectory() as tmp:
            out = pathlib.Path(tmp) / "generated"
            shutil.copytree(GENERATED, out)
            version_def = out / "version" / "proxy.def"
            text = version_def.read_text(encoding="utf-8")
            # Swap an ordinal in one export and remove a proxy export: both
            # must fail the name+ordinal verification.
            mutated = text.replace("GetFileVersionInfoA=proxy_fwd_0 @1",
                                   "GetFileVersionInfoA=proxy_fwd_0 @2", 1)
            mutated = mutated.replace("    DlssgProxy_Role @19\n", "")
            version_def.write_text(mutated, encoding="utf-8")
            result = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT),
                    "--release-root",
                    str(self.release_root),
                    "--out",
                    str(out),
                    "--check",
                ],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("version", result.stderr)
            self.assertIn("do not match shipped PE exports", result.stderr)

            # A missing file is also reported, not silently ignored.
            (out / "version" / "proxy.def").unlink()
            result = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT),
                    "--release-root",
                    str(self.release_root),
                    "--out",
                    str(out),
                    "--check",
                ],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("missing generated file", result.stderr)

    def test_pe_parser_rejects_non_pe_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            bogus = pathlib.Path(tmp) / "version.dll"
            bogus.write_bytes(b"not a PE file")
            with self.assertRaises(self.generator.PEError):
                self.generator.parse_pe_exports(bogus)


if __name__ == "__main__":
    unittest.main()
