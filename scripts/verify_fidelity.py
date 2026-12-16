#!/usr/bin/env python3
"""Static fidelity verifier for the reconstructed DLSSG SM86 source tree."""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import sys
from dataclasses import dataclass, field

PROXIES = ("version", "winmm", "dbghelp", "dinput8", "dxgi", "d3d12")
BACKEND_EXPORTS = (
    "DlssgMod_ConfigureCapture", "DlssgMod_ConfigureCaptureSr",
    "DlssgMod_ConfigureCrashRecord", "DlssgMod_ConfigureDebugOverlay",
    "DlssgMod_ConfigureDetailRestore", "DlssgMod_ConfigureImageApprox",
    "DlssgMod_ConfigureProbe", "DlssgMod_ConfigureRr", "DlssgMod_ConfigureSr",
    "DlssgMod_ConfigureSrTiers", "DlssgMod_ConfigureXefg", "DlssgMod_GetInfo",
    "DlssgMod_Install", "DlssgMod_InstallCaptureSr",
    "DlssgMod_InstallDebugOverlay", "DlssgMod_InstallFrameTiming",
    "DlssgMod_InstallRr", "DlssgMod_InstallSr", "DlssgMod_TuringHost",
    "SM86Bridge_GetStats", "SM86Bridge_ProbeRequirements",
    "SM86Bridge_SetObserver",
)
FORBIDDEN_SUFFIXES = (".dll", ".i64", ".cubin", ".fatbin", ".ptx", ".exe")


class PEError(ValueError):
    pass


class PEImage:
    def __init__(self, data: bytes):
        self.data = data
        if len(data) < 0x40 or data[:2] != b"MZ":
            raise PEError("missing MZ header")
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe:pe + 4] != b"PE\0\0":
            raise PEError("missing PE signature")
        self.pe = pe
        machine, nsec = struct.unpack_from("<HH", data, pe + 4)
        if machine != 0x8664:
            raise PEError(f"not x86-64 PE ({machine:#x})")
        opt_size = struct.unpack_from("<H", data, pe + 20)[0]
        self.opt = pe + 24
        self.magic = struct.unpack_from("<H", data, self.opt)[0]
        if self.magic != 0x20B:
            raise PEError("not PE32+")
        self.sections = []
        sec_off = self.opt + opt_size
        for i in range(nsec):
            off = sec_off + i * 40
            vsize, va, rsize, roff = struct.unpack_from("<IIII", data, off + 8)
            self.sections.append((va, vsize, roff, rsize))
        self.data_dirs = [
            struct.unpack_from("<II", data, self.opt + 112 + i * 8)
            for i in range(16)
        ]

    def rva_to_off(self, rva: int) -> int:
        for va, vsize, roff, rsize in self.sections:
            if va <= rva < va + max(vsize, rsize):
                return roff + (rva - va)
        raise PEError(f"RVA {rva:#x} not mapped")

    def cstr(self, rva: int) -> str:
        off = self.rva_to_off(rva)
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("ascii", "replace")


def pe_exports(path: pathlib.Path | str) -> list[str]:
    image = PEImage(pathlib.Path(path).read_bytes())
    exp_rva, exp_size = image.data_dirs[0]
    if not exp_rva or not exp_size:
        return []
    base = image.rva_to_off(exp_rva)
    num_names = struct.unpack_from("<I", image.data, base + 24)[0]
    names_rva = struct.unpack_from("<I", image.data, base + 32)[0]
    names_off = image.rva_to_off(names_rva)
    return sorted(image.cstr(struct.unpack_from("<I", image.data, names_off + 4 * i)[0])
                  for i in range(num_names))


def pe_ordinal_imports(path: pathlib.Path | str) -> list[str]:
    image = PEImage(pathlib.Path(path).read_bytes())
    imp_rva, imp_size = image.data_dirs[1]
    if not imp_rva or not imp_size:
        return []
    off = image.rva_to_off(imp_rva)
    result: list[str] = []
    while True:
        orig_first, timestamp, forwarder, name_rva, first_thunk = struct.unpack_from(
            "<IIIII", image.data, off)
        if not (orig_first or name_rva or first_thunk):
            break
        dll = image.cstr(name_rva) if name_rva else "?"
        thunk_rva = orig_first or first_thunk
        thunk_off = image.rva_to_off(thunk_rva)
        idx = 0
        while True:
            entry = struct.unpack_from("<Q", image.data, thunk_off + idx * 8)[0]
            if entry == 0:
                break
            if entry & (1 << 63):
                result.append(f"{dll}!#{entry & 0xffff}")
            idx += 1
        off += 20
    return result


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def source_backend_exports(root: pathlib.Path) -> set[str]:
    text = ""
    for rel in ("src/common/mod_api.h", "src/backend/runtimes/310_9_x/backend_exports.cpp",
                "src/backend/runtimes/310_9_x/backend.cpp"):
        text += (root / rel).read_text(encoding="utf-8")
    found = set()
    for name in BACKEND_EXPORTS:
        if re.search(rf"\b{re.escape(name)}\s*\(", text):
            found.add(name)
    return found


def parse_diag_events(root: pathlib.Path) -> list[str]:
    text = (root / "src/backend/diag/diag_events.h").read_text(encoding="utf-8")
    block = text.split("kDiagEvents[] = {", 1)[1].split("};", 1)[0]
    return re.findall(r'"([^"]+)"', block)


def tracked_files(root: pathlib.Path) -> list[str]:
    res = subprocess.run(["git", "ls-files"], cwd=root, capture_output=True, text=True)
    if res.returncode != 0:
        return []
    return [line for line in res.stdout.splitlines() if line]


@dataclass
class Report:
    checks: list[tuple[str, bool, str]] = field(default_factory=list)

    def add(self, name: str, ok: bool, detail: str = "") -> None:
        self.checks.append((name, ok, detail))

    @property
    def ok(self) -> bool:
        return all(c[1] for c in self.checks)

    def to_dict(self) -> dict:
        return {
            "ok": self.ok,
            "passed": sum(1 for c in self.checks if c[1]),
            "failed": sum(1 for c in self.checks if not c[1]),
            "checks": [{"name": n, "ok": ok, "detail": d} for n, ok, d in self.checks],
        }


def verify(root: pathlib.Path, release_root: pathlib.Path) -> Report:
    report = Report()
    golden_path = root / "tests" / "golden" / "surface.json"
    golden = json.loads(golden_path.read_text(encoding="utf-8")) if golden_path.exists() else {}

    for name in PROXIES:
        rel = "version.dll" if name == "version" else f"alternatives/{name}.dll"
        shipped = release_root / rel
        if not shipped.exists():
            report.add(f"proxy_surface:{name}", False, f"missing reference {rel}")
            continue
        exports = pe_exports(shipped)
        expected = golden.get("proxies", {}).get(name)
        if expected is None:
            report.add(f"proxy_surface:{name}", False, "missing golden entry")
        elif exports != sorted(expected):
            report.add(f"proxy_surface:{name}", False,
                       f"export mismatch: {set(exports) ^ set(expected)}")
        else:
            report.add(f"proxy_surface:{name}", True, f"{len(exports)} exports")

    gen = subprocess.run(
        [sys.executable, str(root / "scripts" / "generate_proxy.py"),
         "--release-root", str(release_root), "--check"],
        capture_output=True, text=True)
    report.add("proxy_forwarders_generated", gen.returncode == 0,
               (gen.stdout + gen.stderr).strip()[-400:])

    backend_src = source_backend_exports(root)
    missing_src = sorted(set(BACKEND_EXPORTS) - backend_src)
    report.add("backend_export_surface_source", not missing_src,
               "all 22 exports declared" if not missing_src else f"missing {missing_src}")

    shipped_backend = release_root / "dlssg_sm86/backend/sm86_backend.dll"
    if shipped_backend.exists():
        actual = pe_exports(shipped_backend)
        if set(actual) != set(BACKEND_EXPORTS):
            report.add("backend_export_surface_reference", False,
                       f"unexpected shipped exports {set(actual) ^ set(BACKEND_EXPORTS)}")
        else:
            report.add("backend_export_surface_reference", True, "22 exports")
        report.add("reference_backend_zero_ordinal_imports",
                   not pe_ordinal_imports(shipped_backend), "ordinal imports checked")

    # Built Windows artifacts are optional, but when present must match.
    built_backend = root / "build-win" / "backend" / "sm86_backend.dll"
    if built_backend.exists():
        exports = pe_exports(built_backend)
        report.add("backend_built_exports", set(exports) == set(BACKEND_EXPORTS),
                   f"{len(exports)} exports")
        report.add("backend_built_zero_ordinal_imports", not pe_ordinal_imports(built_backend),
                   "ordinal imports checked")
    for name in PROXIES:
        built = root / "build-win" / "proxies" / f"{name}.dll"
        if built.exists():
            exports = set(pe_exports(built))
            needed = set(golden.get("proxies", {}).get(name, []))
            report.add(f"proxy_built_exports:{name}", needed.issubset(exports),
                       f"{len(exports)} exports")
            report.add(f"proxy_built_zero_ordinal_imports:{name}",
                       not pe_ordinal_imports(built), "ordinal imports checked")

    # Generated metadata hashes against summary.
    summary_path = root / "generated" / "metadata" / "summary.json"
    if summary_path.exists():
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
        bad = []
        files = summary.get("metadata_files", summary.get("files", {}))
        if isinstance(files, list):
            entries = [(e.get("name"), e.get("sha256")) for e in files
                       if isinstance(e, dict) and e.get("name") and e.get("sha256")]
        elif isinstance(files, dict):
            entries = [(k, v.get("sha256") if isinstance(v, dict) else v)
                       for k, v in files.items()
                       if isinstance(v, (dict, str))]
        else:
            entries = []
        for name, digest in entries:
            p = root / "generated" / "metadata" / name
            if not p.exists() or sha256_file(p) != digest:
                bad.append(name)
        report.add("generated_metadata_hashes", not bad,
                   "all metadata digests match" if not bad else f"mismatch {bad}")
    else:
        report.add("generated_metadata_hashes", False, "summary.json missing")

    xefg_gen = subprocess.run(
        [sys.executable, str(root / "scripts" / "generate_xefg_tables.py"), "--check"],
        capture_output=True, text=True)
    report.add("xefg_generated_tables", xefg_gen.returncode == 0,
               (xefg_gen.stdout + xefg_gen.stderr).strip()[-300:])

    config_ok = (root / "dlssg_sm86.ini").exists() and (
        (root / "dlssg_sm86.ini").read_bytes() == (root / "config" / "dlssg_sm86.ini").read_bytes())
    report.add("factory_ini_matches_config", config_ok,
               "config/dlssg_sm86.ini equals shipped factory INI")

    events = parse_diag_events(root)
    release_blob = b""
    for rel in ("dlssg_sm86/backend/sm86_backend.dll", "version.dll"):
        p = release_root / rel
        if p.exists():
            release_blob += p.read_bytes()
    missing_events = [e for e in events if e.encode("ascii") not in release_blob]
    report.add("event_catalog_in_release", not missing_events,
               f"{len(events)} events" if not missing_events else f"missing {missing_events}")

    forbidden = [p for p in tracked_files(root)
                 if p.lower().endswith(FORBIDDEN_SUFFIXES)]
    report.add("no_tracked_binaries", not forbidden,
               "clean" if not forbidden else f"tracked: {forbidden[:10]}")
    return report


def write_markdown(report: Report, path: pathlib.Path) -> None:
    lines = ["# Static Fidelity Report", "",
             f"Overall: **{'PASS' if report.ok else 'FAIL'}** "
             f"({sum(1 for c in report.checks if c[1])}/{len(report.checks)} checks)", "",
             "| Check | Result | Detail |", "|---|---|---|"]
    for name, ok, detail in report.checks:
        detail = detail.replace("|", "\\|").replace("\n", " ")
        lines.append(f"| `{name}` | {'PASS' if ok else 'FAIL'} | {detail} |")
    lines += ["", "GPU/hooking/capture execution is not covered by this static report; "
              "see `PORTABILITY.md` for the residual runtime gaps.", ""]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines), encoding="utf-8")


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parents[1])
    parser.add_argument("--release-root", type=pathlib.Path, default=None)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--write-doc", type=pathlib.Path, default=None)
    args = parser.parse_args(argv)
    root = args.root.resolve()
    release_root = (args.release_root or root).resolve()
    report = verify(root, release_root)
    if args.write_doc:
        write_markdown(report, args.write_doc)
    if args.json:
        print(json.dumps(report.to_dict(), indent=2))
    else:
        for name, ok, detail in report.checks:
            print(f"{'PASS' if ok else 'FAIL'} {name}: {detail}")
        print(f"{sum(1 for c in report.checks if c[1])}/{len(report.checks)} checks passed")
    return 0 if report.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
