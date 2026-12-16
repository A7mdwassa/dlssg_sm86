import importlib.util
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "scripts" / "perf" / "frame_timing_report.py"
SPEC = importlib.util.spec_from_file_location("frame_timing_report", MODULE_PATH)
report = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
sys.modules[SPEC.name] = report
SPEC.loader.exec_module(report)

SAMPLE = """# ==== session  pid 22288  exe sm86_scene.exe  started 2026-10-21T18:58:09.203Z  gpu NVIDIA GeForce RTX 3070
# ini D:\\Games\\Example\\dlssg_sm86.ini
#    frame       t_ms     dt_ms    sr_ms    fg_ms  n   fgw_ms    gdt_ms   src_ms   fgc_ms  flags
# context from frame 0: fg x4 1920x1080 route ours tier 1 image cubin_sm86
         0      0.000         -        -    1.247  3   46.473         -        -    4.811  -
         1    123.156   123.156        -    2.957  3   45.715    97.260        -    2.600  -
         2    218.845    95.689    1.700    2.823  3   45.722    95.205    0.500    1.304  -
# second 0  frames 3  fps 9.83  dt 100.000 100.000 120.000 123.156  fg 2.342 2.823 2.957 2.957  n 3  gdt 96.000 95.205 97.260 97.260  gpu 13%  fb 2%
# end  frames 3  late 0  lost 0  capped no  timed_evaluates 9  failed_evaluates 0  vulkan_evaluates 0  untimed 0  fg_launches_in_bracket 10  fg_launches_other_list 0  fg_launches_outside 0
# ==== session  pid 99  exe other.exe  started 2026-10-21T19:00:00.000Z  gpu RTX 4090
         0      0.000         -    1.000        -  0         -         -        -        -  -
"""


class FrameTimingReportTests(unittest.TestCase):
    def test_parse_sessions_and_rows(self):
        sessions = report.parse_sessions(SAMPLE)
        self.assertEqual(len(sessions), 2)
        first = sessions[0]
        self.assertEqual(first.pid, 22288)
        self.assertEqual(first.exe, "sm86_scene.exe")
        self.assertEqual(first.gpu, "NVIDIA GeForce RTX 3070")
        self.assertEqual(first.ini, "D:\\Games\\Example\\dlssg_sm86.ini")
        self.assertEqual(len(first.rows), 3)
        self.assertEqual(first.rows[0].n, 3)
        self.assertIsNone(first.rows[0].dt_ms)
        self.assertEqual(first.rows[1].dt_ms, 123.156)
        self.assertEqual(first.rows[2].sr_ms, 1.700)
        self.assertEqual(first.rows[2].flags, "-")
        self.assertEqual(len(first.contexts), 1)
        self.assertIn("route ours", first.contexts[0]["body"])
        self.assertEqual(len(first.seconds), 1)
        self.assertEqual(first.seconds[0]["frames"], 3)
        self.assertIsNotNone(first.end)
        self.assertEqual(first.end["frames"], 3)
        self.assertEqual(first.end["capped"], "no")

    def test_summary_stats_and_clean_exit(self):
        sessions = report.parse_sessions(SAMPLE)
        s = report.summarize(sessions[0], skip_seconds=0.0)
        self.assertEqual(s["frames"], 3)
        self.assertTrue(s["clean_exit"])
        self.assertAlmostEqual(s["dt"]["avg"], (123.156 + 95.689) / 2.0)
        self.assertAlmostEqual(s["sr"]["avg"], 1.700)
        self.assertAlmostEqual(s["fg"]["avg"], (1.247 + 2.957 + 2.823) / 3.0)
        self.assertIsNotNone(s["real_fps"])

        no_end = report.summarize(sessions[1])
        self.assertFalse(no_end["clean_exit"])
        self.assertIsNone(no_end["dt"]["avg"])

    def test_skip_seconds_and_selection(self):
        sessions = report.parse_sessions(SAMPLE)
        s = report.summarize(sessions[0], skip_seconds=0.1)  # t_ms >= 100
        self.assertEqual(s["frames"], 2)
        self.assertEqual(s["pid"], 22288)
        last = report.select_sessions(sessions)
        self.assertEqual(sorted(x.pid for x in last), [99, 22288])
        all_sessions = report.select_sessions(sessions, all_sessions=True)
        self.assertEqual(len(all_sessions), 2)
        one = report.select_sessions(sessions, pid=99)
        self.assertEqual(len(one), 1)
        self.assertEqual(one[0].pid, 99)

    def test_cli_writes_summary(self):
        with tempfile.TemporaryDirectory() as td:
            path = pathlib.Path(td) / "frame_timing.txt"
            path.write_text(SAMPLE, encoding="utf-8")
            out = report.main([str(path), "--pid", "22288", "--skip-seconds", "0.1"])
            self.assertEqual(out, 0)


if __name__ == "__main__":
    unittest.main()
