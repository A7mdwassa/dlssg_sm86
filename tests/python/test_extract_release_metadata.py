import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_PATH = REPO_ROOT / "scripts" / "extract_release_metadata.py"


def load_module():
    spec = importlib.util.spec_from_file_location("extract_release_metadata", SCRIPT_PATH)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


EXTRACTOR = load_module()


def resolve_release_root():
    candidates = []
    if os.environ.get("DLSSG_RELEASE_ROOT"):
        candidates.append(Path(os.environ["DLSSG_RELEASE_ROOT"]))
    candidates.append(REPO_ROOT)
    candidates.append(Path("/home/nassar/Downloads/dlssg-release-0.4.3-bugfix2-x64"))
    for candidate in candidates:
        if (candidate / "dlssg_sm86/kernels/fg_kernels.dll").is_file():
            return candidate
    return None


RELEASE_ROOT = resolve_release_root()
PACK_PATHS = [
    "dlssg_sm86/kernels/fg_kernels.dll",
    "dlssg_sm86/sr/sr_kernels.dll",
    "dlssg_sm86/rr/rr_kernels.dll",
    "dlssg_sm86/xefg/xefg_kernels.dll",
]


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def build_synthetic_sr_pack(file_path="set_sm_86/set.json"):
    set_doc = {
        "tool": "dlss sm86 kernel set",
        "schema": 1,
        "id": "int8_mvlo_hdr_set_sm_86",
        "runtime_version": "310_9_16",
        "runtime_sha256": "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2",
        "family": "mvlo_hdr",
        "allowed_device_sm": [86],
        "network_launches": 12,
        "presets": {
            "M": {
                "preset_id": 13,
                "folded": True,
                "kernels": "kernels/M",
                "images": "images/M",
                "auxiliary": ["post_kernel"],
                "native_launches": [0],
            }
        },
    }
    set_bytes = json.dumps(set_doc, indent=1, sort_keys=True).encode() + b"\n"
    compressed = zlib.compress(set_bytes)
    gate = {
        "schema": 1,
        "sets": [
            {
                "directory": "set_sm_86",
                "id": set_doc["id"],
                "family": "mvlo_hdr",
                "network": "lm",
                "feature_id": 1,
                "runtime_sha256": set_doc["runtime_sha256"],
                "allowed_device_sm": [86],
                "native_launches": [],
                "presets": {"M": {"native_launches": [0], "widths_declared": True}},
            }
        ],
    }
    index_doc = {
        "tool": "dlss sm86 kernel set pack",
        "schema": 1,
        "runtime_version": "310_9_16",
        "runtime_sha256": set_doc["runtime_sha256"],
        "sets": ["set_sm_86"],
        "gate_summary": gate,
    }
    index_bytes = json.dumps(index_doc, indent=1, sort_keys=True).encode() + b"\n"
    manifest_doc = {
        "tool": "dlssg sr kernel pack",
        "schema": 2,
        "id": "synthetic-kernels",
        "runtime_version": "310_9_16",
        "runtime_sha256": set_doc["runtime_sha256"],
        "device_sms": [75, 86],
        "sets": ["set_sm_86"],
        "index": {"bytes": len(index_bytes), "sha256": sha256(index_bytes)},
        "resources": [
            {
                "id": 1,
                "bytes": len(set_bytes),
                "sha256": sha256(set_bytes),
                "encoding": "zlib",
                "stored_bytes": len(compressed),
                "stored_sha256": sha256(compressed),
            }
        ],
        "files": [{"path": file_path, "resource": 1}],
    }

    def canonical(doc):
        return json.dumps(doc, indent=1, sort_keys=True).encode() + b"\n"

    manifest_bytes = canonical(manifest_doc)
    named = {"MANIFEST": manifest_bytes, "INDEX": index_bytes}
    numeric = {1: compressed}
    pack = EXTRACTOR.PackResources(
        path=Path("synthetic_sr_kernels.dll"),
        file_bytes=len(manifest_bytes) + len(index_bytes) + len(compressed),
        file_sha256=sha256(manifest_bytes + index_bytes + compressed),
        resources=[],
        named=named,
        numeric=numeric,
    )
    return pack, manifest_doc, set_bytes, index_bytes, compressed, canonical


@unittest.skipUnless(RELEASE_ROOT is not None, "release packs are not available")
class ExtractReleaseMetadataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = RELEASE_ROOT
        cls.tmp = Path(tempfile.mkdtemp(prefix="dlssg_metadata_test_"))
        cls.out = cls.tmp / "out"
        cls.header = cls.tmp / "pack_metadata.h"
        cls.pack_stats_before = {
            rel: (
                (cls.root / rel).stat().st_size,
                (cls.root / rel).stat().st_mtime_ns,
                sha256((cls.root / rel).read_bytes()),
            )
            for rel in PACK_PATHS
        }
        cls.metadata = EXTRACTOR.extract_release(cls.root)
        EXTRACTOR.write_outputs(cls.metadata, cls.out)
        cls.header.write_bytes(EXTRACTOR.synthesize_header(cls.metadata).encode("utf-8"))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def load_json(self, name):
        return json.loads((self.out / name).read_text(encoding="utf-8"))

    def test_fg_manifest_rows_counts_and_hashes(self):
        manifest = self.load_json("fg_manifest.json")
        catalog = self.load_json("fg_catalog.json")
        self.assertEqual(manifest["tool"], "dlssg fg kernel pack")
        self.assertEqual(manifest["schema"], 1)
        self.assertEqual(manifest["fusion_abi"], 1)
        self.assertEqual(manifest["model"], "310.9.16")
        self.assertEqual(len(manifest["images"]), 460)
        self.assertEqual(len(manifest["kernels"]), 71)
        self.assertEqual(len(manifest["variants"]), 34)
        self.assertEqual(len(manifest["patches"]), 7)
        self.assertEqual(len(manifest["approx"]["rows"]), 3)
        self.assertEqual(len(manifest["detail_restore"]["rows"]), 0)
        self.assertEqual(manifest["approx"]["known_mask"], 49)
        self.assertEqual(manifest["approx"]["default_mask"], 32)
        self.assertEqual(len({row["id"] for row in manifest["images"]}), 460)

        self.assertEqual(catalog["count"], 567)
        self.assertEqual(catalog["referenced_count"], 460)
        self.assertEqual(catalog["unreferenced_count"], 107)
        self.assertEqual(catalog["named"]["MANIFEST"]["sha256"],
                         "327a4619aefbe7f3e061f2b84d6662058d95c1e4780591b9866c96f9e1877bee")
        self.assertEqual(catalog["named"]["MANIFEST"]["bytes"], 113773)
        self.assertEqual(
            catalog["pack"]["sha256"],
            "1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3",
        )
        catalog_by_id = {row["id"]: row for row in catalog["resources"]}
        for image in manifest["images"]:
            row = catalog_by_id[image["id"]]
            self.assertEqual(row["bytes"], image["bytes"])
            self.assertEqual(row["sha256"], image["sha256"])
            self.assertTrue(row["referenced_by_manifest"])
        # Known first and last kernel images in the shipped 310.9.16 pack.
        first = manifest["images"][0]
        self.assertEqual(first["id"], 1000)
        self.assertEqual(first["bytes"], 18464)
        self.assertEqual(
            first["sha256"],
            "f764756293d1de1286cd2c13e1186686e37f4eae67ae25c96b16bc6c5570a77c",
        )
        self.assertIn(1000, catalog_by_id)

    def test_sr_rr_manifest_and_index_consistency(self):
        expected = {
            "sr": {
                "manifest_sha": "bd1130a9c94086452d2e362d0932d5c627a9fce5455166e1cd960b5f780cefa4",
                "index_sha": "0f48c50722b13be42a0835bd90c30bcb5ec31fd41009e9056e63b55ae090fece",
                "runtime_sha": "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2",
                "runtime_version": "310_9_16",
                "sets": 8,
                "resources": 636,
                "files": 864,
            },
            "rr": {
                "manifest_sha": "9bfb9581618cfea918fa57876549a55a69b9bc378f7d10c4ae7226deb90a3753",
                "index_sha": "ff6040bcee09fbdd792f4a57b0ccab410f1b073d07a60b422ab0994889004eee",
                "runtime_sha": "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf",
                "runtime_version": "310.9.0.0",
                "sets": 4,
                "resources": 139,
                "files": 284,
            },
        }
        for kind, exp in expected.items():
            with self.subTest(kind=kind):
                manifest = self.load_json(f"{kind}_manifest.json")
                index = self.load_json(f"{kind}_index.json")
                catalog = self.load_json(f"{kind}_catalog.json")
                self.assertEqual(manifest["schema"], 2)
                self.assertEqual(manifest["runtime_sha256"], exp["runtime_sha"])
                self.assertEqual(manifest["runtime_version"], exp["runtime_version"])
                self.assertEqual(index["runtime_sha256"], exp["runtime_sha"])
                self.assertEqual(index["runtime_version"], exp["runtime_version"])
                self.assertEqual(set(manifest["sets"]), set(index["sets"]))
                self.assertEqual(len(manifest["sets"]), exp["sets"])
                summary_sets = {row["directory"] for row in index["gate_summary"]["sets"]}
                self.assertEqual(summary_sets, set(manifest["sets"]))
                self.assertEqual(manifest["index"]["bytes"], catalog["named"]["INDEX"]["bytes"])
                self.assertEqual(manifest["index"]["sha256"], catalog["named"]["INDEX"]["sha256"])
                self.assertEqual(catalog["named"]["MANIFEST"]["sha256"], exp["manifest_sha"])
                self.assertEqual(catalog["named"]["INDEX"]["sha256"], exp["index_sha"])
                self.assertEqual(catalog["count"], exp["resources"])
                self.assertEqual(catalog["file_count"], exp["files"])
                self.assertEqual(len(manifest["resources"]), exp["resources"])
                self.assertEqual(len(manifest["files"]), exp["files"])
                self.assertEqual(sum(row["file_count"] for row in catalog["resources"]),
                                 exp["files"])
                for row in catalog["resources"]:
                    self.assertEqual(row["encoding"], "zlib")
                    self.assertGreater(row["stored_bytes"], 0)
                    self.assertGreater(row["bytes"], 0)
                    self.assertEqual(len(row["sha256"]), 64)
                    self.assertEqual(len(row["stored_sha256"]), 64)
                # Sample row and known source file layout.
                sample = next(row for row in manifest["resources"] if row["id"] == 1)
                self.assertEqual(sample["encoding"], "zlib")
                self.assertEqual(
                    catalog["pack"]["sha256"],
                    "da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c"
                    if kind == "sr"
                    else "66450c1e516c8341323adb95eb4b872b8165ee6bec0edc0c7919368c94d4cc7a",
                )

    def test_xefg_manifests_and_named_resources(self):
        manifest18 = self.load_json("xefg_manifest.json")
        manifest_perf = self.load_json("xefg_manifest_perf.json")
        manifest15 = self.load_json("xefg_manifest15.json")
        catalog = self.load_json("xefg_catalog.json")
        self.assertEqual(manifest18["files"], 361)
        self.assertEqual(manifest18["bytes"], 10207136)
        self.assertEqual(manifest_perf["files"], 54)
        self.assertEqual(manifest_perf["bytes"], 8122336)
        self.assertEqual(manifest15["files"], 230)
        self.assertEqual(manifest15["bytes"], 6419256)
        self.assertEqual(manifest18["tool"], "dlssg xefg model pack")
        self.assertEqual(manifest_perf["tool"], "dlssg xefg perf pack")
        self.assertIn("model 18", manifest18["model"])
        self.assertIn("model 15", manifest15["model"])
        self.assertEqual(catalog["count"], 627)
        self.assertEqual(catalog["referenced_count"], 624)
        self.assertEqual(catalog["unreferenced_count"], 3)
        self.assertEqual(catalog["named"]["MANIFEST"]["sha256"],
                         "91dba35ba42972200b5f9585266ac1118b193a0c55b1f5ab8396a1181f21cda2")
        self.assertEqual(catalog["named"]["MANIFEST_PERF"]["sha256"],
                         "f893ff9b31c58ca1e3335ac3d34219a94479abb9eacf77faa5eb209615da8337")
        self.assertEqual(catalog["named"]["MANIFEST15"]["sha256"],
                         "2d2360a3f7e3504041c15cd66ef50210bc7815d211232d301bd14296b909282f")
        resources = {row["name"].upper(): row for row in catalog["resources"]}
        self.assertEqual(len(resources), 627)
        self.assertIn("C3D_S1A_75", resources)
        self.assertIn("MANIFEST", resources)
        for manifest_key, manifest in (
            ("MANIFEST", manifest18),
            ("MANIFEST_PERF", manifest_perf),
            ("MANIFEST15", manifest15),
        ):
            for entry in manifest["entries"]:
                row = resources[entry["name"].upper()]
                self.assertEqual(row["bytes"], entry["bytes"])
                self.assertEqual(row["sha256"], entry["sha256"])
                self.assertIn(manifest_key, row["referenced_by"])
        self.assertEqual(resources["MANIFEST"]["referenced_by"], [])

    def test_summary_hashes_and_idempotence_and_checked_in(self):
        summary = self.load_json("summary.json")
        for name, info in summary["metadata_files"].items():
            data = (self.out / name).read_bytes()
            self.assertEqual(info["bytes"], len(data))
            self.assertEqual(info["sha256"], sha256(data))
        self.assertEqual(summary["release_packs"]["fg_kernels.dll"]["sha256"],
                         "1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3")

        second_out = self.tmp / "second"
        second_header = self.tmp / "second_pack_metadata.h"
        result = subprocess.run(
            [
                sys.executable,
                str(SCRIPT_PATH),
                "--release-root",
                str(self.root),
                "--out",
                str(second_out),
                "--header",
                str(second_header),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        for name, data in self.metadata.items():
            self.assertEqual((second_out / name).read_bytes(), data, name)
            self.assertEqual((self.out / name).read_bytes(), data, name)
        self.assertEqual(second_header.read_bytes(), self.header.read_bytes())

        checked_in = REPO_ROOT / "generated" / "metadata"
        checked_header = REPO_ROOT / "src" / "backend" / "generated" / "pack_metadata.h"
        self.assertTrue(checked_header.is_file())
        for name, data in self.metadata.items():
            self.assertEqual((checked_in / name).read_bytes(), data, f"stale {name}")
        self.assertEqual(checked_header.read_bytes(), self.header.read_bytes())
        self.assertTrue((checked_in / "README.md").is_file())

        # Inputs remain untouched (size, mtime and digest).
        for rel in PACK_PATHS:
            stat = (self.root / rel).stat()
            before_size, before_mtime, before_hash = self.pack_stats_before[rel]
            self.assertEqual(stat.st_size, before_size)
            self.assertEqual(stat.st_mtime_ns, before_mtime)
            self.assertEqual(sha256((self.root / rel).read_bytes()), before_hash)

    def test_synthetic_path_traversal_and_truncated_compressed_resource(self):
        pack, manifest, set_bytes, index_bytes, compressed, canonical = build_synthetic_sr_pack()
        # Sanity: the valid synthetic pack is accepted.
        extracted = EXTRACTOR.extract_sr_like_pack("sr", pack)
        self.assertEqual(extracted["catalog"]["count"], 1)
        self.assertEqual(extracted["index"]["sets"], ["set_sm_86"])
        self.assertEqual(
            extracted["derived_gate_summary"],
            json.loads(index_bytes)["gate_summary"],
        )

        # Path traversal is rejected whole.
        bad_pack, bad_manifest, _, _, _, _ = build_synthetic_sr_pack(
            file_path="set_sm_86/../../escape.txt"
        )
        with self.assertRaises(EXTRACTOR.PackValidationError) as ctx:
            EXTRACTOR.extract_sr_like_pack("sr", bad_pack)
        self.assertEqual(ctx.exception.reason, "structure")
        self.assertIn("relative path", ctx.exception.detail)
        self.assertFalse(EXTRACTOR.is_safe_relative_path("../escape.txt")[0])
        self.assertFalse(EXTRACTOR.is_safe_relative_path("/absolute/path")[0])
        self.assertFalse(EXTRACTOR.is_safe_relative_path("set_sm_86\\..\\escape")[0])

        # Truncated zlib stored data fails cleanly (even when stored fields match).
        truncated = compressed[: max(1, len(compressed) // 2)]
        manifest["resources"][0]["stored_bytes"] = len(truncated)
        manifest["resources"][0]["stored_sha256"] = sha256(truncated)
        truncated_pack = EXTRACTOR.PackResources(
            path=Path("synthetic_truncated.dll"),
            file_bytes=0,
            file_sha256="",
            resources=[],
            named={"MANIFEST": canonical(manifest), "INDEX": index_bytes},
            numeric={1: truncated},
        )
        with self.assertRaises(EXTRACTOR.PackValidationError) as ctx:
            EXTRACTOR.extract_sr_like_pack("sr", truncated_pack)
        self.assertEqual(ctx.exception.reason, "resource_size")
        self.assertIn("compressed resource 1", ctx.exception.detail)

    def test_pe_parser_rejects_bad_and_reads_named_resources(self):
        with self.assertRaises(EXTRACTOR.PEFormatError):
            EXTRACTOR.parse_pe_resources_bytes(b"MZ")
        with self.assertRaises(EXTRACTOR.PEFormatError):
            EXTRACTOR.parse_pe_resources_bytes(b"not a pe file")
        xefg = self.root / "dlssg_sm86/xefg/xefg_kernels.dll"
        with xefg.open("rb") as stream:
            truncated = stream.read(200)
        with self.assertRaises(EXTRACTOR.PEFormatError):
            EXTRACTOR._PEImage(truncated).resources()
        resources = EXTRACTOR.parse_pe_resources(xefg)
        named_rcdata = [
            r for r in resources
            if r.type_key == 10 and isinstance(r.name_key, str)
        ]
        self.assertEqual(len(named_rcdata), 627)
        names = {r.name_key for r in named_rcdata}
        self.assertIn("MANIFEST", names)
        self.assertIn("MANIFEST_PERF", names)
        self.assertIn("MANIFEST15", names)


if __name__ == "__main__":
    unittest.main()
