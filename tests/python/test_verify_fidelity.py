import json
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import verify_fidelity as vf  # noqa: E402


class VerifyFidelityTests(unittest.TestCase):
    def test_golden_surface_shape(self):
        golden = json.loads((ROOT / "tests" / "golden" / "surface.json").read_text())
        self.assertEqual(golden["version"], "0.4.3-bugfix2")
        self.assertEqual(golden["runtime_model"], "310.9.16")
        self.assertEqual(golden["backend_id"], "dlssg-310.9.16-d3d12-sm86")
        self.assertEqual(len(golden["backend_exports"]), 22)
        self.assertEqual(set(golden["proxies"]), set(vf.PROXIES))
        self.assertEqual(len(golden["proxies"]["version"]), 19)
        self.assertIn("DlssgProxy_Name", golden["proxies"]["version"])
        self.assertIn("VerQueryValueW", golden["proxies"]["version"])
        self.assertEqual(golden["binary_defaults"]["marker_scale"], 3)

    def test_pe_export_parser_matches_shipped_proxies(self):
        golden = json.loads((ROOT / "tests" / "golden" / "surface.json").read_text())
        for name in vf.PROXIES:
            path = ROOT / ("version.dll" if name == "version" else f"alternatives/{name}.dll")
            if not path.exists():
                self.skipTest("reference release not present")
            self.assertEqual(vf.pe_exports(path), sorted(golden["proxies"][name]))

    def test_reference_and_built_binaries_have_zero_ordinal_imports(self):
        backend = ROOT / "dlssg_sm86" / "backend" / "sm86_backend.dll"
        if backend.exists():
            self.assertEqual(vf.pe_ordinal_imports(backend), [])
        for rel in ("build-win/backend/sm86_backend.dll", "build-win/proxies/version.dll"):
            p = ROOT / rel
            if p.exists():
                self.assertEqual(vf.pe_ordinal_imports(p), [], rel)

    def test_backend_export_surface_is_in_source(self):
        exported = vf.source_backend_exports(ROOT)
        self.assertEqual(exported, set(vf.BACKEND_EXPORTS))

    def test_tracked_tree_contains_no_binaries(self):
        for path in vf.tracked_files(ROOT):
            self.assertFalse(path.lower().endswith(vf.FORBIDDEN_SUFFIXES), path)

    def test_full_static_report_passes(self):
        if not (ROOT / "dlssg_sm86" / "backend" / "sm86_backend.dll").exists():
            self.skipTest("reference release not present")
        report = vf.verify(ROOT, ROOT)
        failed = [(n, d) for n, ok, d in report.checks if not ok]
        self.assertEqual(failed, [], f"fidelity failures: {failed}")
        self.assertGreaterEqual(len(report.checks), 20)


if __name__ == "__main__":
    unittest.main()
