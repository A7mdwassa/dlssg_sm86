import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = ROOT / "src" / "backend" / "diag" / "diag_events.h"
BACKEND = ROOT / "dlssg_sm86" / "backend" / "sm86_backend.dll"

REQUIRED = {
    "install", "backend_install", "kernel_pack", "kernel_pack_missing",
    "kernel_pack_rejected", "driver_below_floor", "kernel_image_unavailable",
    "fg_kernel_fatal", "fg_kernels_unavailable", "fg_feature_refused",
    "sr_kernel_fatal", "sr_kernels_unavailable", "sr_feature_refused",
    "rr_gate", "fg_gate_environment", "fg_gate_requirements",
    "fg_gate_capability", "fg_gate_create_feature", "fg_gate_summary",
    "fg_gate_exit", "fg_gate_crash", "foreign_fg_mod",
    "frame_timing_install", "frame_timing_device", "frame_timing_unavailable",
    "frame_timing_exit", "debug_toggle_official", "debug_hud",
    "capture_requested", "capture_done", "capture_sr_done",
    "xefg_requested", "xefg_unavailable", "xefg_feature_refused",
    "drs_dlssg", "mfg_drs_override", "preset_pinned",
}


def parse_events():
    text = HEADER.read_text(encoding="utf-8")
    block = text.split("kDiagEvents[] = {", 1)[1].split("};", 1)[0]
    return re.findall(r'"([^"]+)"', block)


class DiagCatalogTests(unittest.TestCase):
    def test_events_are_unique_and_required_set_present(self):
        events = parse_events()
        self.assertGreater(len(events), 50)
        self.assertEqual(len(events), len(set(events)), "duplicate diagnostic event")
        self.assertTrue(REQUIRED.issubset(set(events)), REQUIRED - set(events))

    def test_events_exist_in_shipped_modules_when_present(self):
        if not BACKEND.exists():
            self.skipTest("reference release backend not present")
        data = BACKEND.read_bytes()
        proxy = ROOT / "version.dll"
        if proxy.exists():
            data += proxy.read_bytes()
        # Loader proxies own the *_requested and rr_gate/sr_gate events; all
        # other events live in the backend. Searching both pins the catalog.
        missing = [e for e in parse_events() if e.encode("ascii") not in data]
        self.assertEqual(missing, [], f"events not found in shipped binaries: {missing}")

    def test_hud_format_examples_present_in_diag_tests(self):
        tests = (ROOT / "tests" / "native" / "diag_test.cpp").read_text(encoding="utf-8")
        for sample in ("RR:PERF 11.7MS", "RR:ORIG 16.6MS", "SR:M-PERF[P] 1.7MS",
                       "SR:L-INT8[UP] 2.9MS", "SR:ORIG M[P] 3.3MS", "SR:NAT K[Q]",
                       "DL  1.7MS [RL] [G1] [G2] [G3]", "XE  2.3MS [RL] [G1] [G2]",
                       "FG 1/3"):
            self.assertIn(sample, tests)


if __name__ == "__main__":
    unittest.main()
