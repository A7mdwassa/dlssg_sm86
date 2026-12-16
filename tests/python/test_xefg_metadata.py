import collections
import json
import pathlib
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
META = ROOT / "generated" / "metadata"
XEFG = ROOT / "src" / "backend" / "xefg"
SCRIPT = ROOT / "scripts" / "generate_xefg_tables.py"


def load(name):
    return json.loads((META / name).read_text(encoding="utf-8"))


class XefgMetadataTests(unittest.TestCase):
    def test_generated_tables_are_in_sync(self):
        result = subprocess.run([sys.executable, str(SCRIPT), "--check"],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_manifest_counts_and_kinds(self):
        expected = {
            "xefg_manifest.json": (18, 361, {"shader": 61, "cuda": 204, "weight": 96}),
            "xefg_manifest15.json": (15, 230, {"shader": 53, "cuda": 69, "weight": 108}),
            "xefg_manifest_perf.json": (0, 54, {"cuda": 50, "weight": 4}),
        }
        for filename, (model, files, kinds) in expected.items():
            doc = load(filename)
            self.assertEqual(doc["files"], files)
            self.assertEqual(doc["schema"], 1)
            self.assertEqual(len(doc["entries"]), files)
            self.assertEqual(collections.Counter(e["kind"] for e in doc["entries"]), kinds)
            if model:
                self.assertIn(f"model {model}", doc["model"])

    def test_bw_counts_and_tables(self):
        m18 = load("xefg_manifest.json")["entries"]
        m15 = load("xefg_manifest15.json")["entries"]
        bw18 = [e for e in m18 if e["kind"] == "cuda" and e["name"].lower().endswith("_bw")]
        bw15 = [e for e in m15 if e["kind"] == "cuda" and e["name"].lower().endswith("_bw")]
        self.assertEqual(len(bw18), 21)
        self.assertEqual(len(bw15), 9)

        assets = (XEFG / "xe_assets.inc").read_text(encoding="utf-8").splitlines()
        cuda = (XEFG / "xe_cuda.inc").read_text(encoding="utf-8").splitlines()
        graph = (XEFG / "xe_graph.inc").read_text(encoding="utf-8").splitlines()
        self.assertEqual(sum("DLSSG_XEFG_ASSET(" in l for l in assets), 208)
        self.assertEqual(sum("DLSSG_XEFG_CUDA(" in l for l in cuda), 323)
        self.assertGreater(sum("DLSSG_XEFG_DISPATCH(" in l for l in graph), 90)

    def test_shader_header_and_sha_consistency(self):
        header = (XEFG / "xefg_dxil_shaders.h").read_text(encoding="utf-8")
        self.assertIn("kModel18ShadersCount = 61u;", header)
        self.assertIn("kModel15ShadersCount = 53u;", header)
        m18 = {e["name"]: e for e in load("xefg_manifest.json")["entries"]}
        self.assertIn("cs_08D9E47C405F0516", header)
        self.assertEqual(m18["cs_08D9E47C405F0516"]["sha256"],
                         "5e3fd6118507b8d82a096cb42d856d9854a1724f3d2955fe577a53d4463acc13")
        self.assertIn("5e3fd6118507b8d82a096cb42d856d9854a1724f3d2955fe577a53d4463acc13", header)


if __name__ == "__main__":
    unittest.main()
