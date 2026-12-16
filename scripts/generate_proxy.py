#!/usr/bin/env python3
"""Generate the six proxy export/forwarder tables from the shipped PE exports.

The release ships six proxies compiled from one loader: version.dll at the
package root and winmm/dbghelp/dinput8/dxgi/d3d12 under alternatives/. Their PE
export tables are the authoritative system-DLL export surface (names and
ordinals) minus the two DlssgProxy_* exports this project adds. This script
parses those export tables and emits deterministic C++/MASM/DEf files under
src/proxy/generated/<name>/:

    proxy.h    metadata and the system/proxy export tables
    proxy.cpp  the mutable forwarding slot table filled by loader.cpp
    proxy.asm  one 6-byte jump stub per forwarded export
    proxy.def  linker export list preserving names and ordinals

Usage:
    python3 scripts/generate_proxy.py --release-root . --out src/proxy/generated
    python3 scripts/generate_proxy.py --release-root . --check
"""

from __future__ import annotations

import argparse
import dataclasses
import pathlib
import re
import struct
import sys
from typing import Optional

PROXY_NAMES = ("version", "winmm", "dbghelp", "dinput8", "dxgi", "d3d12")
PROXY_EXPORTS = ("DlssgProxy_Name", "DlssgProxy_Role")


class PEError(Exception):
    pass


@dataclasses.dataclass(frozen=True)
class Export:
    ordinal: int
    name: Optional[str]
    rva: int
    forward: Optional[str] = None


@dataclasses.dataclass(frozen=True)
class PEExports:
    dll_name: str
    ordinal_base: int
    number_of_functions: int
    number_of_names: int
    exports: tuple[Export, ...]


def _u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def _u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def _i32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<i", data, offset)[0]


def _cstring(data: bytes, offset: int) -> str:
    if offset < 0 or offset >= len(data):
        raise PEError("string offset outside file")
    end = data.find(b"\x00", offset)
    if end < 0:
        raise PEError("unterminated string")
    return data[offset:end].decode("ascii")


def _utf16_string(data: bytes, offset: int, limit: int = 260) -> str:
    raw = data[offset : offset + limit * 2]
    end = 0
    while end + 1 < len(raw) and not (raw[end] == 0 and raw[end + 1] == 0):
        end += 2
    if end + 1 >= len(raw):
        raise PEError("unterminated UTF-16 string")
    return raw[:end].decode("utf-16-le")


def parse_pe_exports(path: pathlib.Path) -> PEExports:
    data = path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise PEError(f"{path}: missing DOS header")
    pe = _u32(data, 0x3C)
    if data[pe : pe + 4] != b"PE\x00\x00":
        raise PEError(f"{path}: missing PE signature")
    coff = pe + 4
    machine = _u16(data, coff)
    number_of_sections = _u16(data, coff + 2)
    size_of_optional_header = _u16(data, coff + 16)
    if machine != 0x8664:
        raise PEError(f"{path}: not an x64 PE (machine 0x{machine:x})")
    optional = coff + 20
    magic = _u16(data, optional)
    if magic == 0x20B:
        data_directories = optional + 112
    elif magic == 0x10B:
        data_directories = optional + 96
    else:
        raise PEError(f"{path}: unsupported optional header magic 0x{magic:x}")

    export_rva = _u32(data, data_directories)
    export_size = _u32(data, data_directories + 4)
    if export_rva == 0 or export_size == 0:
        raise PEError(f"{path}: no export directory")

    sections = []
    section_table = optional + size_of_optional_header
    for index in range(number_of_sections):
        entry = section_table + index * 40
        virtual_size = _u32(data, entry + 8)
        virtual_address = _u32(data, entry + 12)
        raw_size = _u32(data, entry + 16)
        raw_pointer = _u32(data, entry + 20)
        sections.append((virtual_address, virtual_size, raw_size, raw_pointer))

    def rva_to_offset(rva: int) -> int:
        for virtual_address, virtual_size, raw_size, raw_pointer in sections:
            span = max(virtual_size, raw_size)
            if virtual_address <= rva < virtual_address + span:
                offset = raw_pointer + (rva - virtual_address)
                if offset >= len(data):
                    raise PEError(f"{path}: RVA 0x{rva:x} outside file")
                return offset
        raise PEError(f"{path}: RVA 0x{rva:x} not in any section")

    export_offset = rva_to_offset(export_rva)
    (
        _characteristics,
        _timestamp,
        _major,
        _minor,
        name_rva,
        ordinal_base,
        number_of_functions,
        number_of_names,
        functions_rva,
        names_rva,
        ordinals_rva,
    ) = struct.unpack_from("<IIHHIIIIIII", data, export_offset)

    dll_name = _cstring(data, rva_to_offset(name_rva))
    functions_offset = rva_to_offset(functions_rva)
    names_offset = rva_to_offset(names_rva)
    ordinals_offset = rva_to_offset(ordinals_rva)

    function_rvas = [
        _u32(data, functions_offset + 4 * i) for i in range(number_of_functions)
    ]
    names_by_index: dict[int, str] = {}
    seen_names: set[str] = set()
    for i in range(number_of_names):
        name_rva_entry = _u32(data, names_offset + 4 * i)
        ordinal_index = _u16(data, ordinals_offset + 2 * i)
        if ordinal_index >= number_of_functions:
            raise PEError(f"{path}: export ordinal index out of range")
        if ordinal_index in names_by_index:
            raise PEError(f"{path}: duplicate ordinal name entry")
        name = _cstring(data, rva_to_offset(name_rva_entry))
        if name in seen_names:
            raise PEError(f"{path}: duplicate export name {name}")
        seen_names.add(name)
        names_by_index[ordinal_index] = name

    exports = []
    for index, rva in enumerate(function_rvas):
        if rva == 0:
            raise PEError(f"{path}: empty export address table slot {index}")
        forward = None
        if export_rva <= rva < export_rva + export_size:
            forward = _cstring(data, rva_to_offset(rva))
        exports.append(
            Export(
                ordinal=ordinal_base + index,
                name=names_by_index.get(index),
                rva=rva,
                forward=forward,
            )
        )

    return PEExports(
        dll_name=dll_name,
        ordinal_base=ordinal_base,
        number_of_functions=number_of_functions,
        number_of_names=number_of_names,
        exports=tuple(exports),
    )


def proxy_path(release_root: pathlib.Path, name: str) -> pathlib.Path:
    if name == "version":
        return release_root / "version.dll"
    return release_root / "alternatives" / f"{name}.dll"


def _proxy_name_from_pe(data: bytes, pe: PEExports, name: str) -> Optional[str]:
    """Read the UTF-16 literal returned by the DlssgProxy_Name stub, if it has
    the expected `lea rax, [rip+disp32]; ret` shape. Used only to cross-check
    the file name; the file name remains authoritative."""
    try:
        export = next(e for e in pe.exports if e.name == "DlssgProxy_Name")
    except StopIteration:
        return None
    offset = _rva_to_offset_simple(data, export.rva)
    if offset is None or offset + 8 > len(data):
        return None
    stub = data[offset : offset + 8]
    if stub[:3] != b"\x48\x8d\x05" or stub[7] != 0xC3:
        return None
    target = export.rva + 7 + _i32(stub, 3)
    target_offset = _rva_to_offset_simple(data, target)
    if target_offset is None:
        return None
    try:
        return _utf16_string(data, target_offset)
    except (PEError, UnicodeDecodeError):
        return None


def _rva_to_offset_simple(data: bytes, rva: int) -> Optional[int]:
    try:
        pe = _u32(data, 0x3C)
        coff = pe + 4
        sections = _u16(data, coff + 2)
        optional_size = _u16(data, coff + 16)
        section_table = coff + 20 + optional_size
        for index in range(sections):
            entry = section_table + index * 40
            virtual_size = _u32(data, entry + 8)
            virtual_address = _u32(data, entry + 12)
            raw_size = _u32(data, entry + 16)
            raw_pointer = _u32(data, entry + 20)
            span = max(virtual_size, raw_size)
            if virtual_address <= rva < virtual_address + span:
                return raw_pointer + (rva - virtual_address)
    except (struct.error, IndexError):
        return None
    return None


def split_exports(pe: PEExports, name: str, path: pathlib.Path) -> tuple[list[Export], list[Export]]:
    proxy = [e for e in pe.exports if e.name in PROXY_EXPORTS]
    system = [e for e in pe.exports if e.name not in PROXY_EXPORTS]
    if sorted(e.name for e in proxy) != sorted(PROXY_EXPORTS):
        raise PEError(f"{path}: missing DlssgProxy_Name/DlssgProxy_Role exports")
    if any(e.name is None for e in proxy):
        raise PEError(f"{path}: malformed proxy export table")
    expected = {pe.ordinal_base + i for i in range(pe.number_of_functions)}
    actual = {e.ordinal for e in pe.exports}
    if expected != actual:
        raise PEError(f"{path}: non-contiguous export ordinal range")
    if any(e.ordinal == 0 for e in system):
        raise PEError(f"{path}: invalid ordinal zero")
    if not system:
        raise PEError(f"{path}: no system exports to forward")
    return sorted(system, key=lambda e: e.ordinal), sorted(proxy, key=lambda e: e.ordinal)


def _symbol(index: int) -> str:
    return f"proxy_fwd_{index}"


def render_proxy_h(name: str, pe: PEExports, system: list[Export],
                   proxy_exports: list[Export]) -> str:
    lines = [
        f"// Generated by scripts/generate_proxy.py from {name}.dll PE exports.",
        "// Do not edit by hand; run: python3 scripts/generate_proxy.py --update",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "#include \"proxy/proxy_forward.h\"",
        "",
        f"namespace dlssg::proxy::generated::{name} {{",
        "",
        f'inline constexpr const char* kProxyFile = "{name}.dll";',
        f'inline constexpr const wchar_t* kProxyFileWide = L"{name}.dll";',
        f"inline constexpr uint32_t kOrdinalBase = {pe.ordinal_base}u;",
        f"inline constexpr uint32_t kFunctionCount = {pe.number_of_functions}u;",
        f"inline constexpr uint32_t kNamedCount = {pe.number_of_names}u;",
        "",
        "using ExportSpec = dlssg::proxy::ExportSpec;",
        "",
        "inline constexpr ExportSpec kSystemExports[] = {",
    ]
    for export in system:
        if export.name is None:
            lines.append(f"    {{{export.ordinal}u, nullptr}},")
        else:
            lines.append(f'    {{{export.ordinal}u, "{export.name}"}},')
    lines.extend(
        [
            "};",
            "inline constexpr uint32_t kSystemExportCount =",
            "    sizeof(kSystemExports) / sizeof(kSystemExports[0]);",
            "",
            "inline constexpr ExportSpec kProxyExports[] = {",
        ]
    )
    for export in proxy_exports:
        lines.append(f'    {{{export.ordinal}u, "{export.name}"}},')
    lines.extend(
        [
            "};",
            "inline constexpr uint32_t kProxyExportCount =",
            "    sizeof(kProxyExports) / sizeof(kProxyExports[0]);",
            "",
            "inline constexpr uint32_t kTotalExportCount =",
            "    kSystemExportCount + kProxyExportCount;",
            "",
            "} // namespace dlssg::proxy::generated::" + name,
            "",
        ]
    )
    return "\n".join(lines)


def render_proxy_cpp(name: str, system: list[Export]) -> str:
    lines = [
        f"// Generated by scripts/generate_proxy.py from {name}.dll PE exports.",
        "// Do not edit by hand; run: python3 scripts/generate_proxy.py --update",
        "#include \"proxy.h\"",
        "",
        "// Filled by loader.cpp with the System32 DLL's exported addresses.",
        "// Ordinal-only exports use the same slot as named exports.",
        "extern \"C\" {",
        "void* g_proxy_forward_table[",
        f"    dlssg::proxy::generated::{name}::kSystemExportCount] = {{}};",
        "}",
        "",
    ]
    return "\n".join(lines)


def render_proxy_asm(name: str, system: list[Export]) -> str:
    lines = [
        f"; Generated by scripts/generate_proxy.py from {name}.dll PE exports.",
        "; Do not edit by hand; run: python3 scripts/generate_proxy.py --update",
        "; Each stub is six bytes and jumps through the slot loader.cpp fills",
        "; with the real System32 export address (no argument registers touched).",
        "EXTERN g_proxy_forward_table:QWORD",
        "",
    ]
    for index, _export in enumerate(system):
        lines.append(f"PUBLIC {_symbol(index)}")
    lines.extend(["", ".CODE", ""])
    for index, _export in enumerate(system):
        symbol = _symbol(index)
        lines.extend(
            [
                f"{symbol} PROC",
                f"    jmp qword ptr [g_proxy_forward_table + {index * 8}]",
                f"{symbol} ENDP",
                "",
            ]
        )
    lines.append("END")
    lines.append("")
    return "\n".join(lines)


def render_proxy_def(name: str, system: list[Export],
                     proxy_exports: list[Export]) -> str:
    lines = [
        f"; Generated by scripts/generate_proxy.py from {name}.dll PE exports.",
        "; Do not edit by hand; run: python3 scripts/generate_proxy.py --update",
        f"LIBRARY {name}",
        "EXPORTS",
    ]
    for index, export in enumerate(system):
        symbol = _symbol(index)
        if export.name is None:
            lines.append(f"    {symbol} @{export.ordinal} NONAME")
        else:
            lines.append(f"    {export.name}={symbol} @{export.ordinal}")
    for export in proxy_exports:
        assert export.name is not None
        lines.append(f"    {export.name} @{export.ordinal}")
    lines.append("")
    return "\n".join(lines)


def generated_files(release_root: pathlib.Path, name: str) -> dict[str, str]:
    path = proxy_path(release_root, name)
    pe = parse_pe_exports(path)
    system, proxy_exports = split_exports(pe, name, path)
    data = path.read_bytes()
    literal = _proxy_name_from_pe(data, pe, name)
    if literal is not None and literal.lower() != f"{name}.dll":
        raise PEError(
            f"{path}: DlssgProxy_Name literal {literal!r} does not match {name}.dll"
        )
    return {
        "proxy.h": render_proxy_h(name, pe, system, proxy_exports),
        "proxy.cpp": render_proxy_cpp(name, system),
        "proxy.asm": render_proxy_asm(name, system),
        "proxy.def": render_proxy_def(name, system, proxy_exports),
    }


_DEF_LINE = re.compile(
    r"^\s*(?:(?P<name>[A-Za-z_][A-Za-z0-9_?@$]*)=(?P<symbol>[A-Za-z_][A-Za-z0-9_]*)|"
    r"(?P<single>[A-Za-z_][A-Za-z0-9_?@$]*)|(?P<noname>[A-Za-z_][A-Za-z0-9_]*)\s+@(?P<ordinal2>\d+)\s+NONAME)\s*(?:@(?P<ordinal>\d+))?\s*$"
)


def parse_generated_def(text: str) -> set[tuple[int, Optional[str]]]:
    """Parse the generated .def export list back into (ordinal, name) pairs."""
    out: set[tuple[int, Optional[str]]] = set()
    in_exports = False
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        if line.upper() == "EXPORTS":
            in_exports = True
            continue
        if not in_exports:
            continue
        if "=" in line and "NONAME" not in line.upper():
            left, right = line.split("=", 1)
            name = left.strip()
            rest = right.strip().split()
            symbol = rest[0]
            ordinal = None
            for token in rest[1:]:
                if token.startswith("@"):
                    ordinal = int(token[1:])
            if ordinal is None:
                raise ValueError(f"missing ordinal in def line: {raw}")
            out.add((ordinal, name))
            _ = symbol
        else:
            parts = line.split()
            if len(parts) >= 3 and parts[2].upper() == "NONAME":
                ordinal = int(parts[1].lstrip("@"))
                out.add((ordinal, None))
            elif parts and parts[0].startswith("@"):
                raise ValueError(f"malformed def line: {raw}")
            elif len(parts) >= 2 and parts[1].startswith("@"):
                name = parts[0]
                ordinal = int(parts[1][1:])
                out.add((ordinal, name))
            else:
                raise ValueError(f"unrecognized def line: {raw}")
    return out


def check_release(release_root: pathlib.Path, out_root: pathlib.Path) -> list[str]:
    errors: list[str] = []
    for name in PROXY_NAMES:
        try:
            files = generated_files(release_root, name)
        except (OSError, PEError, UnicodeDecodeError) as exc:
            errors.append(f"{name}: cannot generate expected output: {exc}")
            continue
        directory = out_root / name
        for filename, expected in files.items():
            path = directory / filename
            if not path.is_file():
                errors.append(f"{name}: missing generated file {path}")
                continue
            actual = path.read_text(encoding="utf-8")
            if actual != expected:
                errors.append(f"{name}: generated file differs: {path}")
        def_path = directory / "proxy.def"
        header_path = directory / "proxy.h"
        if not def_path.is_file() or not header_path.is_file():
            continue
        try:
            generated = parse_generated_def(def_path.read_text(encoding="utf-8"))
            shipped_pe = parse_pe_exports(proxy_path(release_root, name))
            shipped = {(e.ordinal, e.name) for e in shipped_pe.exports}
            if generated != shipped:
                missing = sorted(shipped - generated)[:5]
                extra = sorted(generated - shipped)[:5]
                errors.append(
                    f"{name}: generated forwarders do not match shipped PE exports "
                    f"(missing {missing}, extra {extra})"
                )
            # Header must name the same system surface.
            header = header_path.read_text(encoding="utf-8")
            header_count = re.search(r"kSystemExportCount\s*=\s*sizeof\(kSystemExports\)", header)
            if header_count is None:
                errors.append(f"{name}: proxy.h missing kSystemExports table")
        except (OSError, PEError, ValueError) as exc:
            errors.append(f"{name}: {exc}")
    return errors


def generate(release_root: pathlib.Path, out_root: pathlib.Path) -> dict[str, dict[str, int]]:
    summary: dict[str, dict[str, int]] = {}
    for name in PROXY_NAMES:
        files = generated_files(release_root, name)
        directory = out_root / name
        directory.mkdir(parents=True, exist_ok=True)
        for filename, content in files.items():
            path = directory / filename
            if not path.exists() or path.read_text(encoding="utf-8") != content:
                path.write_text(content, encoding="utf-8", newline="\n")
        pe = parse_pe_exports(proxy_path(release_root, name))
        system, proxy_exports = split_exports(pe, name, proxy_path(release_root, name))
        summary[name] = {
            "system_exports": len(system),
            "named_system_exports": sum(1 for e in system if e.name is not None),
            "ordinal_only_exports": sum(1 for e in system if e.name is None),
            "proxy_exports": len(proxy_exports),
            "total_exports": len(system) + len(proxy_exports),
        }
    return summary


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-root", type=pathlib.Path, default=pathlib.Path("."))
    parser.add_argument(
        "--out",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1]
        / "src"
        / "proxy"
        / "generated",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify checked-in generated files against shipped PE exports",
    )
    parser.add_argument(
        "--update",
        action="store_true",
        help="write generated files (the default when --check is not given)",
    )
    args = parser.parse_args(argv)

    if args.check:
        errors = check_release(args.release_root, args.out)
        if errors:
            for error in errors:
                print(f"error: {error}", file=sys.stderr)
            return 1
        print("generate_proxy: all six proxy forward tables match shipped PE exports")
        return 0

    try:
        summary = generate(args.release_root, args.out)
    except (OSError, PEError, UnicodeDecodeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    for name in PROXY_NAMES:
        counts = summary[name]
        print(
            f"{name}.dll: {counts['system_exports']} forwarded "
            f"({counts['named_system_exports']} named, "
            f"{counts['ordinal_only_exports']} ordinal-only), "
            f"{counts['proxy_exports']} proxy exports"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
