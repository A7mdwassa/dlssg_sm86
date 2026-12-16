#!/usr/bin/env python3
"""Extract deterministic pack metadata from the DLSSG SM86 release resources.

The script uses only the Python standard library.  It parses PE32/PE32+
resource directories (including named RCDATA resources), validates the FG,
SR, RR and XeSS pack manifests/indexes strictly, checks stored/decoded
SHA-256 digests and compressed payloads, and emits sorted-key JSON metadata
plus an optional compact C++ descriptor header.

The shipped release DLLs are read-only inputs selected by --release-root or
DLSSG_RELEASE_ROOT.  Raw resource payloads are never written by this tool.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable

FG_TOOL = "dlssg fg kernel pack"
SR_TOOL = "dlssg sr kernel pack"
RR_TOOL = "dlssg rr kernel pack"
SET_TOOL = "dlss sm86 kernel set"
SET_PACK_TOOL = "dlss sm86 kernel set pack"
XEFG_MODEL_TOOL = "dlssg xefg model pack"
XEFG_PERF_TOOL = "dlssg xefg perf pack"

SR_RUNTIME_VERSION = "310_9_16"
SR_RUNTIME_SHA = "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2"
RR_RUNTIME_VERSION = "310.9.0.0"
RR_RUNTIME_SHA = "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf"
FG_MODEL = "310.9.16"

KNOWN_FG_ROLES = {"upscale", "element_wise", "initial_merge", "pooling", "central_block"}

PACK_FILES = {
    "fg_kernels.dll": "dlssg_sm86/kernels/fg_kernels.dll",
    "sr_kernels.dll": "dlssg_sm86/sr/sr_kernels.dll",
    "rr_kernels.dll": "dlssg_sm86/rr/rr_kernels.dll",
    "xefg_kernels.dll": "dlssg_sm86/xefg/xefg_kernels.dll",
}


class PackValidationError(ValueError):
    def __init__(self, reason: str, detail: str = "") -> None:
        self.reason = reason
        self.detail = detail
        message = f"{reason}: {detail}" if detail else reason
        super().__init__(message)


class PEFormatError(ValueError):
    pass


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical_json_bytes(obj: Any) -> bytes:
    text = json.dumps(obj, indent=1, sort_keys=True, ensure_ascii=False)
    return (text + "\n").encode("utf-8")


def is_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def is_sha256(value: Any) -> bool:
    if not isinstance(value, str) or len(value) != 64:
        return False
    return all(("0" <= c <= "9") or ("a" <= c <= "f") for c in value)


def _is_nonempty_str(value: Any) -> bool:
    return isinstance(value, str) and bool(value)


# ---------------------------------------------------------------------------
# Minimal stdlib PE resource parser
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class PEResource:
    type_key: Any
    name_key: Any
    language: Any
    data: bytes


class _PEImage:
    def __init__(self, data: bytes) -> None:
        self.data = data
        if len(data) < 0x40 or data[:2] != b"MZ":
            raise PEFormatError("not a PE image: missing MZ header")
        e_lfanew = self._u32(0x3C)
        if e_lfanew + 24 > len(data) or data[e_lfanew : e_lfanew + 4] != b"PE\0\0":
            raise PEFormatError("not a PE image: missing PE signature")
        coff = e_lfanew + 4
        self.number_of_sections = self._u16(coff + 2)
        size_of_optional = self._u16(coff + 16)
        if size_of_optional < 2 or coff + 20 + size_of_optional > len(data):
            raise PEFormatError("truncated optional header")
        opt = coff + 20
        magic = self._u16(opt)
        if magic == 0x20B:
            self.is_pe32_plus = True
            dd_offset = opt + 112
            num_dd_offset = opt + 108
        elif magic == 0x10B:
            self.is_pe32_plus = False
            dd_offset = opt + 96
            num_dd_offset = opt + 92
        else:
            raise PEFormatError(f"unknown optional header magic 0x{magic:x}")
        if dd_offset + 16 > opt + size_of_optional:
            raise PEFormatError("optional header has no data directories")
        num_dirs = self._u32(num_dd_offset)
        if num_dirs <= 2:
            self.rsrc_rva = 0
            self.rsrc_size = 0
        else:
            self.rsrc_rva = self._u32(dd_offset + 2 * 8)
            self.rsrc_size = self._u32(dd_offset + 2 * 8 + 4)
        sections_offset = opt + size_of_optional
        if sections_offset + self.number_of_sections * 40 > len(data):
            raise PEFormatError("truncated section table")
        self.sections: list[tuple[int, int, int, int, int]] = []
        for index in range(self.number_of_sections):
            off = sections_offset + index * 40
            vsize = self._u32(off + 8)
            vaddr = self._u32(off + 12)
            raw_size = self._u32(off + 16)
            raw_ptr = self._u32(off + 20)
            if raw_size and raw_ptr + raw_size > len(data):
                raise PEFormatError("section raw data extends past end of file")
            self.sections.append((vaddr, vsize, raw_ptr, raw_size, 0))
        if self.rsrc_rva and self.rsrc_size:
            self._check_rva(self.rsrc_rva, self.rsrc_size)

    def _u16(self, offset: int) -> int:
        if offset < 0 or offset + 2 > len(self.data):
            raise PEFormatError("read past end of file")
        return struct.unpack_from("<H", self.data, offset)[0]

    def _u32(self, offset: int) -> int:
        if offset < 0 or offset + 4 > len(self.data):
            raise PEFormatError("read past end of file")
        return struct.unpack_from("<I", self.data, offset)[0]

    def map_rva(self, rva: int, size: int = 0) -> int:
        for vaddr, vsize, raw_ptr, raw_size, _ in self.sections:
            span = max(vsize, raw_size)
            if vaddr <= rva and rva + size <= vaddr + span:
                delta = rva - vaddr
                if delta + size > raw_size:
                    raise PEFormatError("RVA points outside raw section data")
                off = raw_ptr + delta
                if off + size > len(self.data):
                    raise PEFormatError("RVA extends past end of file")
                return off
        raise PEFormatError(f"RVA 0x{rva:x} is not mapped by any section")

    def _check_rva(self, rva: int, size: int) -> int:
        return self.map_rva(rva, size)

    def resources(self) -> list[PEResource]:
        if not self.rsrc_rva or not self.rsrc_size:
            return []
        base = self.map_rva(self.rsrc_rva, 0)
        limit = len(self.data)

        def need(rel: int, size: int) -> int:
            if rel < 0 or rel + size > self.rsrc_size:
                raise PEFormatError("resource directory entry extends past resource section")
            if base + rel + size > limit:
                raise PEFormatError("resource entry extends past end of file")
            return base + rel

        def read_u16(rel: int) -> int:
            off = need(rel, 2)
            return struct.unpack_from("<H", self.data, off)[0]

        def read_u32(rel: int) -> int:
            off = need(rel, 4)
            return struct.unpack_from("<I", self.data, off)[0]

        def read_name(rel: int) -> str:
            off = need(rel, 2)
            length = struct.unpack_from("<H", self.data, off)[0]
            if length == 0:
                raise PEFormatError("empty resource name")
            byte_len = length * 2
            off += 2
            if base + rel + 2 + byte_len > limit or rel + 2 + byte_len > self.rsrc_size:
                raise PEFormatError("truncated resource name")
            try:
                return self.data[off : off + byte_len].decode("utf-16-le")
            except UnicodeDecodeError as exc:
                raise PEFormatError(f"invalid UTF-16 resource name: {exc}") from exc

        resources: list[PEResource] = []
        seen: set[tuple[Any, Any, Any]] = set()

        def walk(dir_rel: int, path: list[Any], depth: int, active: set[int]) -> None:
            if depth > 8:
                raise PEFormatError("resource tree is too deep")
            if dir_rel in active:
                raise PEFormatError("resource directory cycle")
            active.add(dir_rel)
            header = need(dir_rel, 16)
            n_named, n_id = struct.unpack_from("<HH", self.data, header + 12)
            total = n_named + n_id
            entries_rel = dir_rel + 16
            need(entries_rel, total * 8)
            for index in range(total):
                entry_off = base + entries_rel + index * 8
                name_or_id, sub = struct.unpack_from("<II", self.data, entry_off)
                if name_or_id & 0x80000000:
                    key: Any = read_name(name_or_id & 0x7FFFFFFF)
                else:
                    key = name_or_id
                if sub & 0x80000000:
                    walk(sub & 0x7FFFFFFF, path + [key], depth + 1, active)
                    continue
                data_entry = need(sub, 16)
                data_rva, data_size, _codepage, _reserved = struct.unpack_from(
                    "<IIII", self.data, data_entry
                )
                data_off = self.map_rva(data_rva, data_size)
                content = self.data[data_off : data_off + data_size]
                if len(content) != data_size:
                    raise PEFormatError("truncated resource data")
                if len(path) < 2:
                    raise PEFormatError("resource leaf is missing type/name levels")
                type_key = path[0]
                name_key = path[1]
                language = path[2] if len(path) > 2 else None
                identity = (type_key, name_key, language)
                if identity in seen:
                    raise PEFormatError(f"duplicate resource {identity!r}")
                seen.add(identity)
                resources.append(PEResource(type_key, name_key, language, content))
            active.remove(dir_rel)

        walk(0, [], 0, set())
        return resources


def parse_pe_resources_bytes(data: bytes) -> list[PEResource]:
    return _PEImage(data).resources()


def parse_pe_resources(path: str | Path) -> list[PEResource]:
    return parse_pe_resources_bytes(Path(path).read_bytes())


@dataclass
class PackResources:
    path: Path
    file_bytes: int
    file_sha256: str
    resources: list[PEResource]
    named: dict[str, bytes]
    numeric: dict[int, bytes]

    @classmethod
    def load(cls, path: str | Path) -> "PackResources":
        file_path = Path(path)
        data = file_path.read_bytes()
        resources = _PEImage(data).resources()
        named: dict[str, bytes] = {}
        numeric: dict[int, bytes] = {}
        named_upper: set[str] = set()
        for resource in resources:
            type_is_rcdata = resource.type_key == 10 or (
                isinstance(resource.type_key, str)
                and resource.type_key.upper() == "RCDATA"
            )
            if not type_is_rcdata:
                continue
            if isinstance(resource.name_key, str):
                upper = resource.name_key.upper()
                if upper in named_upper:
                    raise PackValidationError(
                        "structure", f"duplicate named resource: {resource.name_key}"
                    )
                named_upper.add(upper)
                named[resource.name_key] = resource.data
            elif is_int(resource.name_key):
                if resource.name_key in numeric:
                    raise PackValidationError(
                        "structure", f"duplicate resource id: {resource.name_key}"
                    )
                numeric[resource.name_key] = resource.data
            else:
                raise PackValidationError("structure", "unsupported resource name type")
        return cls(
            path=file_path,
            file_bytes=len(data),
            file_sha256=sha256_hex(data),
            resources=resources,
            named=named,
            numeric=numeric,
        )

    def named_ci(self, name: str) -> bytes | None:
        for key, value in self.named.items():
            if key.upper() == name.upper():
                return value
        return None

    def named_upper(self) -> dict[str, bytes]:
        return {key.upper(): value for key, value in self.named.items()}


# ---------------------------------------------------------------------------
# Strict JSON and manifest validation
# ---------------------------------------------------------------------------


def _reject_constant(value: str) -> Any:
    raise PackValidationError("manifest_parse", f"non-finite JSON number {value}")


def _unique_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise PackValidationError("manifest_parse", f"duplicate JSON object key: {key}")
        result[key] = value
    return result


def load_json_strict(raw: bytes, label: str = "JSON") -> Any:
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise PackValidationError("manifest_parse", f"{label}: invalid UTF-8: {exc}") from exc
    if text.startswith("\ufeff"):
        raise PackValidationError("manifest_parse", f"{label}: unexpected BOM")
    try:
        return json.loads(
            text, object_pairs_hook=_unique_object, parse_constant=_reject_constant
        )
    except PackValidationError:
        raise
    except json.JSONDecodeError as exc:
        raise PackValidationError("manifest_parse", f"{label}: {exc}") from exc


def fail(reason: str, detail: str) -> None:
    raise PackValidationError(reason, detail)


def need(condition: bool, reason: str, detail: str) -> None:
    if not condition:
        fail(reason, detail)


def require_dict(value: Any, key: str, reason: str = "structure") -> dict[str, Any]:
    need(isinstance(value, dict), reason, f"{key} is not an object")
    return value


def require_list(value: Any, key: str, reason: str = "structure") -> list[Any]:
    need(isinstance(value, list), reason, f"{key} is not a list")
    return value


def require_str(obj: dict[str, Any], key: str, reason: str = "structure") -> str:
    value = obj.get(key)
    need(_is_nonempty_str(value), reason, f"{key} is missing or not a string")
    return value


def require_uint(obj: dict[str, Any], key: str, reason: str = "structure") -> int:
    value = obj.get(key)
    need(is_int(value) and value >= 0, reason, f"{key} is missing or not an integer")
    return value


def require_sha(obj: dict[str, Any], key: str, reason: str = "structure") -> str:
    value = obj.get(key)
    need(is_sha256(value), reason, f"{key} is missing or not a lowercase SHA-256")
    return value


def is_safe_relative_path(path: Any) -> tuple[bool, str]:
    if not isinstance(path, str) or not path:
        return False, "empty path"
    if path.startswith("/") or path.startswith("\\"):
        return False, "absolute path"
    if "\\" in path:
        return False, "backslash in path"
    if len(path) >= 2 and path[1] == ":":
        return False, "drive-qualified path"
    for part in path.split("/"):
        if part == "":
            return False, "empty path component"
        if part in (".", ".."):
            return False, "path traversal component"
        if any(ord(c) < 0x20 or ord(c) == 0x7F for c in part):
            return False, "control character in path"
    return True, ""


def is_safe_set_dir(name: Any) -> bool:
    if not isinstance(name, str) or not name or name in (".", ".."):
        return False
    if ".." in name:
        return False
    return all(c.isascii() and (c.isalnum() or c in "_-.") for c in name)


def is_safe_resource_name(name: Any) -> bool:
    if not isinstance(name, str) or not name or name in (".", "..") or ".." in name:
        return False
    return all(c.isascii() and (c.isalnum() or c in "_-.") for c in name)


def path_inside_set(path: str, set_dir: str) -> bool:
    return path.startswith(set_dir + "/") and len(path) > len(set_dir) + 1


def validate_fg_manifest(manifest: Any, resources: PackResources | None = None) -> None:
    root = require_dict(manifest, "MANIFEST", "manifest_parse")
    need(root.get("tool") == FG_TOOL, "tool", f'the MANIFEST tool is not "{FG_TOOL}"')
    need(root.get("schema") == 1 and is_int(root.get("schema")), "schema", "MANIFEST schema is not 1")
    need(
        root.get("fusion_abi") == 1 and is_int(root.get("fusion_abi")),
        "fusion_abi",
        "MANIFEST fusion_abi is not 1",
    )
    model = require_str(root, "model", "model")
    need(model == FG_MODEL, "model", f"a pack for runtime model {model}")
    require_str(root, "id")

    runtimes = require_list(root.get("runtimes"), "runtimes")
    need(bool(runtimes), "structure", "the MANIFEST lists no runtimes")
    for row in runtimes:
        entry = require_dict(row, "runtime row")
        require_str(entry, "version")
        require_sha(entry, "sha256")

    targets = require_list(root.get("targets"), "targets")
    need(bool(targets), "target", "the MANIFEST lists no targets")
    seen_targets: set[int] = set()
    for target in targets:
        need(is_int(target) and target in (75, 86), "target", "target is not 75 or 86")
        need(target not in seen_targets, "target", "duplicate target")
        seen_targets.add(target)

    images = require_list(root.get("images"), "images")
    need(bool(images), "structure", "the MANIFEST lists no resources")
    image_by_id: dict[int, dict[str, Any]] = {}
    for item in images:
        image = require_dict(item, "image row")
        image_id = require_uint(image, "id")
        need(image_id > 0, "structure", "image id 0")
        need(image.get("kind") in ("cubin", "ptx"), "structure", f"image {image_id} kind")
        need(image.get("sm") in (75, 86) and is_int(image.get("sm")), "structure", f"image {image_id} sm")
        size = require_uint(image, "bytes")
        need(size > 0, "structure", f"image {image_id} size")
        require_sha(image, "sha256")
        need(image_id not in image_by_id, "structure", f"duplicate image id {image_id}")
        image_by_id[image_id] = image

    def validate_family_images(row: dict[str, Any], label: str) -> None:
        images_field = require_dict(row.get("images"), f"{label}.images")
        for sm in (86, 75):
            family = require_dict(images_field.get(str(sm)), f"{label}.images.{sm}")
            for kind in ("cubin", "ptx"):
                image_id = require_uint(family, kind, "structure")
                need(image_id in image_by_id, "structure", f"image {image_id} is not in the image table")
                image = image_by_id[image_id]
                need(
                    image["kind"] == kind and image["sm"] == sm,
                    "structure",
                    f"image {image_id} is not a {kind} for sm {sm}",
                )

    kernels = require_list(root.get("kernels"), "kernels")
    need(bool(kernels), "structure", "the MANIFEST has no kernels")
    blob_sources: set[str] = set()
    identities: set[tuple[str, int]] = set()
    kernel_names: set[str] = set()
    for item in kernels:
        kernel = require_dict(item, "kernel row")
        need("blob_sha256" in kernel and "blob_bytes" in kernel, "structure", "missing blob identity")
        blob_sha = require_sha(kernel, "blob_sha256")
        blob_bytes = require_uint(kernel, "blob_bytes")
        need(blob_bytes > 0, "structure", "malformed blob identity")
        entries = require_list(kernel.get("entries"), "kernel.entries")
        need(bool(entries), "structure", "kernel has no entry names")
        kernel_names: set[str] = set()
        for entry in entries:
            need(_is_nonempty_str(entry) and not any(ord(c) <= 0x20 or ord(c) == 0x7F for c in entry),
                 "structure", "malformed entry name")
            need(entry not in kernel_names, "structure", f"duplicate kernel name: {entry}")
            kernel_names.add(entry)
        roles = kernel.get("roles", [])
        need(isinstance(roles, list), "structure", "kernel roles is not an array")
        for role in roles:
            need(isinstance(role, str) and role in KNOWN_FG_ROLES, "structure", "unknown role")
        validate_family_images(kernel, "kernel")
        identity = (blob_sha, blob_bytes)
        need(identity not in identities, "structure", "two kernels share one blob identity")
        identities.add(identity)
        blob_sources.add(blob_sha)

    def validate_rows(section_name: str, kind_check: Any | None = None) -> list[dict[str, Any]]:
        rows_raw = root.get(section_name, [])
        rows = require_list(rows_raw, section_name)
        rows_out: list[dict[str, Any]] = []
        for item in rows:
            row = require_dict(item, f"{section_name} row")
            source = require_sha(row, "source")
            need(source in blob_sources, "structure", f"{section_name} row has unknown source kernel")
            if kind_check is not None:
                kind_check(row)
            require_str(row, "entry")
            require_str(row, "label")
            validate_family_images(row, section_name)
            rows_out.append(row)
        return rows_out

    variants = validate_rows("variants")
    for row in variants:
        require_uint(row, "kind")
        need(require_uint(row, "block_x") > 0, "structure", "variant block_x")
        tile = require_list(row.get("tile"), "variant.tile")
        need(len(tile) == 2 and all(is_int(v) and v > 0 for v in tile), "structure", "variant tile")
        for key in ("cout", "cpb", "w_offset", "h_offset", "param_bytes", "extra"):
            require_uint(row, key)
        need(row["param_bytes"] > 0, "structure", "variant param_bytes is zero")

    def patch_kind(row: dict[str, Any]) -> None:
        kind = require_uint(row, "kind")
        need(kind == 20, "structure", "an image patch is kind 20")

    patches = validate_rows("patches", patch_kind)
    for row in patches:
        need(require_uint(row, "block_x") > 0, "structure", "patch block_x")
        need(require_uint(row, "param_bytes") > 0, "structure", "patch param_bytes")

    approx = root.get("approx")
    if approx is not None or "approx" in root:
        section = require_dict(approx, "approx", "detail_constants")
        slots = require_uint(section, "slots", "detail_constants")
        known_mask = require_uint(section, "known_mask", "detail_constants")
        default_mask = require_uint(section, "default_mask", "detail_constants")
        need(slots <= 64, "detail_constants", "approx slots outside 0..64")
        rows = require_list(section.get("rows"), "approx.rows", "detail_constants")
        used_slots: set[int] = set()
        row_mask = 0
        for item in rows:
            row = require_dict(item, "approx row", "detail_constants")
            source = require_sha(row, "source", "detail_constants")
            need(source in blob_sources, "detail_constants", "approx row source kernel")
            require_str(row, "entry", "detail_constants")
            require_str(row, "label", "detail_constants")
            slot = require_uint(row, "slot", "detail_constants")
            mask_bit = require_uint(row, "mask_bit", "detail_constants")
            in_default = row.get("in_default_mask")
            need(isinstance(in_default, bool), "detail_constants", "approx in_default_mask")
            require_uint(row, "block_x", "detail_constants")
            require_uint(row, "param_bytes", "detail_constants")
            need(slot < slots, "detail_constants", "approx row slot outside the slot range")
            need(mask_bit == (1 << slot), "detail_constants", "approx row slot / mask bit mismatch")
            need(slot not in used_slots, "detail_constants", "approx row duplicate slot")
            used_slots.add(slot)
            need((known_mask & mask_bit) != 0, "detail_constants", "approx known_mask disagrees")
            need(in_default == bool(default_mask & mask_bit), "detail_constants", "approx default_mask disagrees")
            validate_family_images(row, "approx")
            row_mask |= mask_bit
        need(
            known_mask == row_mask and (default_mask & ~known_mask) == 0,
            "detail_constants",
            "approx known_mask / default_mask disagree with the rows",
        )

    detail = root.get("detail_restore")
    if detail is not None or "detail_restore" in root:
        section = require_dict(detail, "detail_restore", "detail_constants")
        slots = require_uint(section, "slots", "detail_constants")
        weight_probe = require_uint(section, "weight_probe_slot", "detail_constants")
        require_uint(section, "alpha_milli", "detail_constants")
        require_uint(section, "gate_milli", "detail_constants")
        need(slots <= 64, "detail_constants", "detail_restore slots outside 0..64")
        rows = require_list(section.get("rows"), "detail_restore.rows", "detail_constants")
        if rows:
            need(slots > 0 and weight_probe < slots, "detail_constants", "detail_restore weight_probe_slot")
            used: set[int] = set()
            for item in rows:
                row = require_dict(item, "detail row", "detail_constants")
                source = require_sha(row, "source", "detail_constants")
                need(source in blob_sources, "detail_constants", "detail row source kernel")
                require_str(row, "entry", "detail_constants")
                slot = require_uint(row, "slot", "detail_constants")
                require_uint(row, "block_x", "detail_constants")
                require_uint(row, "param_bytes", "detail_constants")
                need(slot < slots and slot not in used, "detail_constants", "detail row slot")
                used.add(slot)
                validate_family_images(row, "detail_restore")

    if resources is not None:
        need(resources.named_ci("MANIFEST") is not None, "manifest_missing", "the pack has no MANIFEST resource")
        for image_id, image in image_by_id.items():
            need(image_id in resources.numeric, "missing_resource",
                 f"resource id {image_id} is not in the pack")
            data = resources.numeric[image_id]
            need(len(data) == image["bytes"], "resource_size",
                 f"resource {image_id}: the MANIFEST says {image['bytes']} bytes")
            need(sha256_hex(data) == image["sha256"], "resource_size",
                 f"resource {image_id}: size or SHA-256 malformed")


def validate_launch_list(
    obj: dict[str, Any], key: str, network_launches: int, required: bool, reason: str
) -> bool:
    if key not in obj:
        need(not required, reason, f"{key} is not a list of launch ordinals")
        return False
    values = require_list(obj[key], key, reason)
    seen: set[int] = set()
    for value in values:
        need(is_int(value) and value >= 0, reason, f"{key} holds something that is not a launch ordinal")
        need(value < network_launches, reason,
             f"{key} names ordinal {value} outside 0..{network_launches - 1}")
        need(value not in seen, reason, f"{key} names ordinal {value} twice")
        seen.add(value)
    need(len(values) != network_launches, reason,
         "native_launches names every launch: a set that replaces nothing is not a kernel set")
    return True


def validate_set_json(
    raw: bytes,
    kind: str,
    directory: str,
    expected_runtime_version: str,
    expected_runtime_sha: str,
) -> dict[str, Any]:
    obj = load_json_strict(raw, f"{directory}/set.json")
    root = require_dict(obj, "set.json", "set")
    need(root.get("tool") == SET_TOOL, "set", "set.json is not a dlss sm86 kernel set")
    need(root.get("schema") == 1 and is_int(root.get("schema")), "set", "set.json schema is not 1")
    set_id = require_str(root, "id", "set")
    runtime_version = require_str(root, "runtime_version", "set")
    runtime_sha = require_sha(root, "runtime_sha256", "set")
    need(runtime_sha == expected_runtime_sha and runtime_version == expected_runtime_version,
         "set", "the set was built for another snippet")
    family = require_str(root, "family", "set")
    sms = require_list(root.get("allowed_device_sm"), "allowed_device_sm", "set")
    need(bool(sms), "set", "the set names no architecture")
    seen_sm: set[int] = set()
    for sm in sms:
        need(is_int(sm) and sm > 0, "set", "device_sms holds something that is not a number")
        need(sm not in seen_sm, "set", "allowed_device_sm names an architecture twice")
        seen_sm.add(sm)
    network_launches = require_uint(root, "network_launches", "set")
    need(network_launches > 0, "set", "set.json declares no network_launches")
    top_present = validate_launch_list(root, "native_launches", network_launches, False, "set")
    top_launches = list(root.get("native_launches", [])) if top_present else []
    network = root.get("network", "lm" if kind == "sr" else "rr2")
    need(_is_nonempty_str(network), "set", "set.json network is not a string")
    feature_id = root.get("feature_id", 1 if kind == "sr" else 13)
    need(is_int(feature_id) and feature_id >= 0, "set", "set.json feature_id is not a number")
    presets_raw = require_dict(root.get("presets"), "presets", "set")
    need(bool(presets_raw), "set", "set.json has no presets object")
    presets_summary: dict[str, Any] = {}
    for name, value in presets_raw.items():
        need(_is_nonempty_str(name), "set", "preset name is empty")
        preset = require_dict(value, f"preset {name}", "set")
        require_uint(preset, "preset_id", "set")
        need(isinstance(preset.get("folded", False), bool), "set", "preset folded is not a bool")
        kernels_path = require_str(preset, "kernels", "set")
        need(is_safe_relative_path(kernels_path)[0], "set", "kernels path escapes the set directory")
        images_path = require_str(preset, "images", "set")
        need(is_safe_relative_path(images_path)[0], "set", "images path escapes the set directory")
        auxiliary = preset.get("auxiliary", [])
        need(isinstance(auxiliary, list) and all(is_safe_resource_name(v) for v in auxiliary),
             "set", f"preset {name} has a malformed auxiliary name")
        present = validate_launch_list(preset, "native_launches", network_launches, False, "set")
        effective = list(preset["native_launches"]) if present else top_launches
        widths = preset.get("widths_declared", True)
        need(isinstance(widths, bool), "set", "preset widths_declared is not a bool")
        presets_summary[name] = {
            "native_launches": effective,
            "widths_declared": widths,
        }
    return {
        "directory": directory,
        "id": set_id,
        "family": family,
        "network": network,
        "feature_id": feature_id,
        "runtime_sha256": runtime_sha,
        "allowed_device_sm": list(sms),
        "native_launches": top_launches,
        "presets": presets_summary,
    }


def validate_index_document(
    index_bytes: bytes, expected_runtime_sha: str, expected_runtime_version: str
) -> tuple[dict[str, Any], dict[str, Any]]:
    obj = load_json_strict(index_bytes, "INDEX")
    root = require_dict(obj, "INDEX", "manifest_parse")
    need(root.get("tool") == SET_PACK_TOOL, "tool", "the MANIFEST's tool is not set pack")
    need(root.get("schema") == 1 and is_int(root.get("schema")), "schema", "INDEX schema is not 1")
    runtime_version = require_str(root, "runtime_version")
    runtime_sha = require_sha(root, "runtime_sha256")
    need(runtime_sha == expected_runtime_sha and runtime_version == expected_runtime_version,
         "runtime", "the pack was built for another snippet")
    sets = require_list(root.get("sets"), "sets")
    need(bool(sets), "structure", "the MANIFEST lists no sets")
    seen: set[str] = set()
    for entry in sets:
        need(isinstance(entry, str), "structure", "a set name is not a string")
        need(is_safe_set_dir(entry), "structure", f'"{entry}" is not a set directory name')
        need(entry not in seen, "structure", f"duplicate set name: {entry}")
        seen.add(entry)
    summary = require_dict(root.get("gate_summary"), "gate_summary")
    need(summary.get("schema") == 1 and is_int(summary.get("schema")), "structure",
         "gate_summary schema is not 1")
    summary_sets = require_list(summary.get("sets"), "gate_summary.sets")
    need(bool(summary_sets), "structure", "the MANIFEST lists no sets")
    directories: set[str] = set()
    for item in summary_sets:
        entry = require_dict(item, "gate_summary set")
        directory = require_str(entry, "directory")
        need(is_safe_set_dir(directory), "structure", f'"{directory}" is not a set directory name')
        need(directory not in directories, "structure", f"duplicate gate_summary set {directory}")
        need(directory in seen, "structure", "the INDEX lists other sets than the MANIFEST")
        directories.add(directory)
        require_str(entry, "id")
        require_str(entry, "family")
        require_str(entry, "network")
        require_uint(entry, "feature_id")
        entry_sha = require_sha(entry, "runtime_sha256")
        need(entry_sha == runtime_sha, "structure",
             "the set was built for another snippet (runtime_sha256 mismatch)")
        sms = require_list(entry.get("allowed_device_sm"), "allowed_device_sm")
        need(bool(sms), "structure", "the set names no architecture")
        if "native_launches" in entry:
            values = require_list(entry["native_launches"], "native_launches")
            need(all(is_int(v) and v >= 0 for v in values), "structure",
                 "native_launches holds something that is not a launch ordinal")
        presets = require_dict(entry.get("presets"), "presets")
        need(bool(presets), "structure", "set.json has no presets object")
        for name, pvalue in presets.items():
            need(_is_nonempty_str(name), "structure", "preset name is empty")
            preset = require_dict(pvalue, f"preset {name}")
            values = require_list(preset.get("native_launches"), "native_launches")
            need(all(is_int(v) and v >= 0 for v in values), "structure",
                 "native_launches holds something that is not a launch ordinal")
            need(isinstance(preset.get("widths_declared"), bool), "structure",
                 "preset has no widths_declared bool")
    need(directories == seen, "structure", "the INDEX lists other sets than the MANIFEST")
    return root, root["gate_summary"]


def decode_and_validate_pack(kind: str, manifest: Any, index_bytes: bytes,
                             resources: PackResources) -> tuple[dict[str, Any], dict[str, Any], dict[int, bytes]]:
    root = require_dict(manifest, "MANIFEST", "manifest_parse")
    expected_tool = SR_TOOL if kind == "sr" else RR_TOOL
    expected_runtime_version = SR_RUNTIME_VERSION if kind == "sr" else RR_RUNTIME_VERSION
    expected_runtime_sha = SR_RUNTIME_SHA if kind == "sr" else RR_RUNTIME_SHA
    need(root.get("tool") == expected_tool, "tool", f"MANIFEST tool is not {expected_tool}")
    need(root.get("schema") == 2 and is_int(root.get("schema")), "schema", "MANIFEST schema is not 2")
    require_str(root, "id")
    runtime_version = require_str(root, "runtime_version")
    runtime_sha = require_sha(root, "runtime_sha256")
    need(runtime_sha == expected_runtime_sha and runtime_version == expected_runtime_version,
         "runtime", "the MANIFEST was built for another snippet")
    device_sms = require_list(root.get("device_sms"), "device_sms")
    need(bool(device_sms), "structure", "device_sms is empty")
    for sm in device_sms:
        need(is_int(sm) and sm > 0, "structure", "device_sms holds something that is not a number")
    sets = require_list(root.get("sets"), "sets")
    need(bool(sets), "structure", "the MANIFEST lists no sets")
    seen_sets: set[str] = set()
    for entry in sets:
        need(isinstance(entry, str), "structure", "a set name is not a string")
        need(is_safe_set_dir(entry), "structure", f'"{entry}" is not a set directory name')
        need(entry not in seen_sets, "structure", f"duplicate set name: {entry}")
        seen_sets.add(entry)

    index_ref = require_dict(root.get("index"), "index")
    need(require_uint(index_ref, "bytes", "index") > 0, "index",
         "the INDEX entry needs bytes and a sha256")
    index_sha = require_sha(index_ref, "sha256", "index")
    need(len(index_bytes) == index_ref["bytes"], "index", "the INDEX entry needs bytes and a sha256")
    need(sha256_hex(index_bytes) == index_sha, "index",
         "the INDEX SHA-256 does not match the MANIFEST")
    index_obj, gate_summary = validate_index_document(index_bytes, runtime_sha, runtime_version)
    manifest_sets = set(sets)
    index_sets = set(index_obj["sets"])
    need(manifest_sets == index_sets, "index", "the INDEX lists other sets than the MANIFEST")

    need(resources.named_ci("MANIFEST") is not None, "manifest_missing",
         "the pack has no MANIFEST resource")
    need(resources.named_ci("INDEX") is not None, "index", "the INDEX resource is not in the pack")

    resource_rows = require_list(root.get("resources"), "resources")
    need(bool(resource_rows), "structure", "the MANIFEST lists no resources")
    resource_by_id: dict[int, dict[str, Any]] = {}
    decoded_values: dict[int, bytes] = {}
    for item in resource_rows:
        row = require_dict(item, "resource row")
        resource_id = require_uint(row, "id")
        need(resource_id > 0, "structure", "a resource row needs id, bytes and a sha256")
        size = require_uint(row, "bytes")
        need(size > 0, "structure", "a resource row needs id, bytes and a sha256")
        digest = require_sha(row, "sha256")
        need(resource_id not in resource_by_id, "structure", f"duplicate resource id {resource_id}")
        encoding = row.get("encoding", "raw")
        need(isinstance(encoding, str), "structure", f"resource {resource_id} encoding is not a string")
        stored_size = size
        stored_digest = digest
        if encoding == "zlib":
            stored_size = require_uint(row, "stored_bytes")
            need(stored_size > 0, "structure", f"compressed resource {resource_id} needs nonzero stored_bytes")
            stored_digest = require_sha(row, "stored_sha256")
        elif encoding in ("raw", "none"):
            if "stored_bytes" in row or "stored_sha256" in row:
                stored_size = require_uint(row, "stored_bytes")
                need(stored_size > 0, "structure", f"uncompressed resource {resource_id} stored_bytes")
                stored_digest = require_sha(row, "stored_sha256")
        else:
            fail("structure", f"resource {resource_id} has unsupported encoding")
        need(resource_id in resources.numeric, "missing_resource",
             f"resource id {resource_id} is not in the pack")
        raw = resources.numeric[resource_id]
        need(len(raw) == stored_size, "resource_size",
             f"resource {resource_id}: stored size differs from the MANIFEST")
        need(sha256_hex(raw) == stored_digest, "resource_size",
             f"resource {resource_id}: stored SHA-256 differs from the MANIFEST")
        if encoding == "zlib":
            try:
                decoded = zlib.decompress(raw)
            except zlib.error as exc:
                fail("resource_size", f"compressed resource {resource_id} is truncated or corrupt: {exc}")
        else:
            decoded = raw
        need(len(decoded) == size, "resource_size",
             f"resource {resource_id}: decoded size differs from the MANIFEST")
        need(sha256_hex(decoded) == digest, "resource_size",
             f"resource {resource_id}: decoded SHA-256 differs from the MANIFEST")
        decoded_values[resource_id] = decoded
        resource_by_id[resource_id] = {
            "id": resource_id,
            "bytes": size,
            "sha256": digest,
            "encoding": encoding,
            "stored_bytes": stored_size,
            "stored_sha256": stored_digest,
            "file_count": 0,
        }

    files = require_list(root.get("files"), "files")
    need(bool(files), "structure", "the MANIFEST lists no files")
    paths: set[str] = set()
    set_file_counts: dict[str, int] = {set_dir: 0 for set_dir in sets}
    file_paths: dict[str, int] = {}
    for item in files:
        row = require_dict(item, "file row")
        path = row.get("path")
        resource_id = row.get("resource")
        need(_is_nonempty_str(path) and is_int(resource_id), "structure",
             "a file row needs a path and a resource")
        safe, why = is_safe_relative_path(path)
        need(safe, "structure", f'"{path}" is not a relative path inside the pack ({why})')
        owning = next((s for s in sets if path_inside_set(path, s)), None)
        need(owning is not None, "structure", f'"{path}" is not inside a listed set')
        need(path not in paths, "structure", f"duplicate file path: {path}")
        need(resource_id in resource_by_id, "structure",
             f"resource id {resource_id} is not in the pack")
        paths.add(path)
        set_file_counts[owning] += 1
        resource_by_id[resource_id]["file_count"] += 1
        file_paths[path] = resource_id
    for set_dir, count in set_file_counts.items():
        need(count > 0, "structure", f"the MANIFEST lists no files for set {set_dir}")

    derived_sets: list[dict[str, Any]] = []
    for set_dir in sets:
        set_path = f"{set_dir}/set.json"
        need(set_path in file_paths, "set", "no set.json here and no subdirectory with one")
        set_raw = decoded_values[file_paths[set_path]]
        derived_sets.append(
            validate_set_json(set_raw, kind, set_dir, runtime_version, runtime_sha)
        )
    derived_summary = {"schema": 1, "sets": derived_sets}
    need(derived_summary == gate_summary, "index", "the gate_summary does not match the sets")
    root["_derived_gate_summary"] = derived_summary
    return root, index_obj, decoded_values


# ---------------------------------------------------------------------------
# Per-pack extraction
# ---------------------------------------------------------------------------


def extract_fg_pack(resources: PackResources) -> dict[str, Any]:
    manifest_raw = resources.named_ci("MANIFEST")
    need(manifest_raw is not None, "manifest_missing", "the pack has no MANIFEST resource")
    manifest = load_json_strict(manifest_raw, "FG MANIFEST")
    validate_fg_manifest(manifest, resources)
    referenced = {int(image["id"]) for image in manifest["images"]}
    catalog_resources = []
    for resource_id in sorted(resources.numeric):
        data = resources.numeric[resource_id]
        catalog_resources.append(
            {
                "id": resource_id,
                "bytes": len(data),
                "sha256": sha256_hex(data),
                "referenced_by_manifest": resource_id in referenced,
            }
        )
    return {
        "manifest": manifest,
        "manifest_resource": {
            "name": "MANIFEST",
            "bytes": len(manifest_raw),
            "sha256": sha256_hex(manifest_raw),
        },
        "catalog": {
            "pack": {
                "file": PACK_FILES["fg_kernels.dll"],
                "bytes": resources.file_bytes,
                "sha256": resources.file_sha256,
            },
            "named": {
                "MANIFEST": {
                    "bytes": len(manifest_raw),
                    "sha256": sha256_hex(manifest_raw),
                }
            },
            "resources": catalog_resources,
            "count": len(catalog_resources),
            "referenced_count": sum(1 for row in catalog_resources if row["referenced_by_manifest"]),
            "unreferenced_count": sum(
                1 for row in catalog_resources if not row["referenced_by_manifest"]
            ),
            "total_bytes": sum(row["bytes"] for row in catalog_resources),
        },
    }


def extract_sr_like_pack(kind: str, resources: PackResources) -> dict[str, Any]:
    manifest_raw = resources.named_ci("MANIFEST")
    need(manifest_raw is not None, "manifest_missing", "the pack has no MANIFEST resource")
    manifest = load_json_strict(manifest_raw, f"{kind.upper()} MANIFEST")
    index_raw = resources.named_ci("INDEX")
    need(index_raw is not None, "index", "the INDEX resource is not in the pack")
    root, index_obj, _decoded = decode_and_validate_pack(kind, manifest, index_raw, resources)
    derived_summary = root.pop("_derived_gate_summary")

    resource_rows = []
    for row in sorted(manifest["resources"], key=lambda item: item["id"]):
        resource_rows.append(
            {
                "id": row["id"],
                "bytes": row["bytes"],
                "sha256": row["sha256"],
                "encoding": row.get("encoding", "raw"),
                "stored_bytes": row.get("stored_bytes", row["bytes"]),
                "stored_sha256": row.get("stored_sha256", row["sha256"]),
                "file_count": sum(1 for f in manifest["files"] if f["resource"] == row["id"]),
            }
        )
    return {
        "manifest": manifest,
        "index": index_obj,
        "derived_gate_summary": derived_summary,
        "catalog": {
            "pack": {
                "file": PACK_FILES[f"{kind}_kernels.dll"],
                "bytes": resources.file_bytes,
                "sha256": resources.file_sha256,
            },
            "named": {
                "MANIFEST": {
                    "bytes": len(manifest_raw),
                    "sha256": sha256_hex(manifest_raw),
                },
                "INDEX": {"bytes": len(index_raw), "sha256": sha256_hex(index_raw)},
            },
            "resources": resource_rows,
            "count": len(resource_rows),
            "set_count": len(manifest["sets"]),
            "file_count": len(manifest["files"]),
            "total_bytes": sum(row["bytes"] for row in resource_rows),
            "total_stored_bytes": sum(row["stored_bytes"] for row in resource_rows),
        },
    }


def validate_xefg_manifest(manifest: Any, kind: str) -> None:
    root = require_dict(manifest, "MANIFEST", "manifest_parse")
    expected_tool = XEFG_PERF_TOOL if kind == "perf" else XEFG_MODEL_TOOL
    need(root.get("tool") == expected_tool, "tool", f"MANIFEST tool is not {expected_tool}")
    need(root.get("schema") == 1 and is_int(root.get("schema")), "schema", "MANIFEST schema is not 1")
    if kind != "perf":
        require_str(root, "model")
        require_str(root, "source")
        require_sha(root, "source_sha256")
    files_count = require_uint(root, "files")
    total_bytes = require_uint(root, "bytes")
    entries = require_list(root.get("entries"), "entries")
    need(bool(entries), "structure", "the MANIFEST lists no entries")
    names: set[str] = set()
    sum_bytes = 0
    for item in entries:
        entry = require_dict(item, "entry")
        name = require_str(entry, "name")
        need(is_safe_resource_name(name), "structure", "entry has a malformed name")
        need(entry.get("kind") in ("shader", "weight", "cuda"), "structure",
             f"entry {name} has an unknown kind")
        size = require_uint(entry, "bytes")
        need(size > 0, "structure", f"entry {name} needs nonzero bytes")
        require_sha(entry, "sha256")
        upper = name.upper()
        need(upper not in names, "structure", f"duplicate entry name: {name}")
        names.add(upper)
        sum_bytes += size
    need(files_count == len(entries), "structure",
         "the MANIFEST files count does not match its entries")
    need(total_bytes == sum_bytes, "structure",
         "the MANIFEST bytes total does not match its entries")


def extract_xefg_pack(resources: PackResources) -> dict[str, Any]:
    manifest_specs = [
        ("MANIFEST", "manifest18", "model18"),
        ("MANIFEST_PERF", "perf", "perf"),
        ("MANIFEST15", "model15", "model15"),
    ]
    manifests: dict[str, Any] = {}
    manifest_info: dict[str, dict[str, Any]] = {}
    named_upper = resources.named_upper()
    referenced_by: dict[str, list[str]] = {name.upper(): [] for name in resources.named}
    for resource_name, key, kind in manifest_specs:
        raw = resources.named_ci(resource_name)
        need(raw is not None, "manifest_missing", f"the pack has no {resource_name} resource")
        parsed = load_json_strict(raw, f"XeSS {resource_name}")
        validate_xefg_manifest(parsed, kind)
        manifests[key] = parsed
        info = {
            "resource": resource_name,
            "bytes": len(raw),
            "sha256": sha256_hex(raw),
        }
        manifest_info[resource_name] = {
            "bytes": len(raw),
            "sha256": sha256_hex(raw),
        }
        for entry in parsed["entries"]:
            upper = entry["name"].upper()
            need(upper in named_upper, "missing_resource",
                 f"{resource_name}: entry {entry['name']} names missing resource {entry['name']}")
            data = named_upper[upper]
            need(len(data) == entry["bytes"], "resource_size",
                 f"{resource_name}: entry {entry['name']} size mismatch")
            need(sha256_hex(data) == entry["sha256"], "resource_size",
                 f"{resource_name}: entry {entry['name']} SHA-256 mismatch")
            referenced_by[upper].append(resource_name)

    catalog_resources = []
    for resource_name in sorted(resources.named):
        data = resources.named[resource_name]
        upper = resource_name.upper()
        references = sorted(set(referenced_by.get(upper, [])))
        catalog_resources.append(
            {
                "name": resource_name,
                "bytes": len(data),
                "sha256": sha256_hex(data),
                "referenced_by": references,
            }
        )
    return {
        "manifests": manifests,
        "manifest_info": manifest_info,
        "catalog": {
            "pack": {
                "file": PACK_FILES["xefg_kernels.dll"],
                "bytes": resources.file_bytes,
                "sha256": resources.file_sha256,
            },
            "named": manifest_info,
            "resources": catalog_resources,
            "count": len(catalog_resources),
            "referenced_count": sum(1 for row in catalog_resources if row["referenced_by"]),
            "unreferenced_count": sum(1 for row in catalog_resources if not row["referenced_by"]),
            "total_bytes": sum(row["bytes"] for row in catalog_resources),
        },
    }


def extract_release(release_root: str | Path) -> dict[str, bytes]:
    root = Path(release_root)
    packs: dict[str, PackResources] = {}
    pack_meta: dict[str, dict[str, Any]] = {}
    for name, relative in PACK_FILES.items():
        path = root / relative
        need(path.is_file(), "unmappable", f"missing release pack: {path}")
        resources = PackResources.load(path)
        packs[name] = resources
        pack_meta[name] = {
            "path": relative,
            "bytes": resources.file_bytes,
            "sha256": resources.file_sha256,
        }

    fg = extract_fg_pack(packs["fg_kernels.dll"])
    sr = extract_sr_like_pack("sr", packs["sr_kernels.dll"])
    rr = extract_sr_like_pack("rr", packs["rr_kernels.dll"])
    xefg = extract_xefg_pack(packs["xefg_kernels.dll"])

    files: dict[str, Any] = {
        "fg_manifest.json": fg["manifest"],
        "fg_catalog.json": fg["catalog"],
        "sr_manifest.json": sr["manifest"],
        "sr_index.json": sr["index"],
        "sr_catalog.json": sr["catalog"],
        "rr_manifest.json": rr["manifest"],
        "rr_index.json": rr["index"],
        "rr_catalog.json": rr["catalog"],
        "xefg_manifest.json": xefg["manifests"]["manifest18"],
        "xefg_manifest_perf.json": xefg["manifests"]["perf"],
        "xefg_manifest15.json": xefg["manifests"]["model15"],
        "xefg_catalog.json": xefg["catalog"],
    }
    encoded = {name: canonical_json_bytes(obj) for name, obj in files.items()}

    summary = {
        "schema": 1,
        "generator": "scripts/extract_release_metadata.py",
        "release_packs": pack_meta,
        "packs": {
            "fg": {
                "manifest_resource_sha256": fg["manifest_resource"]["sha256"],
                "manifest_resource_bytes": fg["manifest_resource"]["bytes"],
                "images": len(fg["manifest"]["images"]),
                "kernels": len(fg["manifest"]["kernels"]),
                "variants": len(fg["manifest"].get("variants", [])),
                "patches": len(fg["manifest"].get("patches", [])),
                "approx_rows": len(fg["manifest"].get("approx", {}).get("rows", [])),
                "detail_rows": len(fg["manifest"].get("detail_restore", {}).get("rows", [])),
                "resources": fg["catalog"]["count"],
                "referenced_resources": fg["catalog"]["referenced_count"],
                "catalog_bytes": len(encoded["fg_catalog.json"]),
            },
            "sr": {
                "manifest_resource_sha256": sr["catalog"]["named"]["MANIFEST"]["sha256"],
                "index_resource_sha256": sr["catalog"]["named"]["INDEX"]["sha256"],
                "manifest_bytes": sr["catalog"]["named"]["MANIFEST"]["bytes"],
                "index_bytes": sr["catalog"]["named"]["INDEX"]["bytes"],
                "sets": sr["catalog"]["set_count"],
                "resources": sr["catalog"]["count"],
                "files": sr["catalog"]["file_count"],
            },
            "rr": {
                "manifest_resource_sha256": rr["catalog"]["named"]["MANIFEST"]["sha256"],
                "index_resource_sha256": rr["catalog"]["named"]["INDEX"]["sha256"],
                "manifest_bytes": rr["catalog"]["named"]["MANIFEST"]["bytes"],
                "index_bytes": rr["catalog"]["named"]["INDEX"]["bytes"],
                "sets": rr["catalog"]["set_count"],
                "resources": rr["catalog"]["count"],
                "files": rr["catalog"]["file_count"],
            },
            "xefg": {
                "named_resources": xefg["catalog"]["count"],
                "referenced_resources": xefg["catalog"]["referenced_count"],
                "manifest18_files": xefg["manifests"]["manifest18"]["files"],
                "manifest18_bytes": xefg["manifests"]["manifest18"]["bytes"],
                "manifest_perf_files": xefg["manifests"]["perf"]["files"],
                "manifest_perf_bytes": xefg["manifests"]["perf"]["bytes"],
                "manifest15_files": xefg["manifests"]["model15"]["files"],
                "manifest15_bytes": xefg["manifests"]["model15"]["bytes"],
                "manifests": xefg["manifest_info"],
            },
        },
        "metadata_files": {
            name: {"bytes": len(data), "sha256": sha256_hex(data)}
            for name, data in sorted(encoded.items())
        },
    }
    encoded["summary.json"] = canonical_json_bytes(summary)
    return dict(sorted(encoded.items()))


# ---------------------------------------------------------------------------
# C++ descriptor header
# ---------------------------------------------------------------------------


def cpp_string(value: str) -> str:
    escaped = (
        value.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
        .replace("\t", "\\t")
    )
    return f'"{escaped}"'


def synthesize_header(metadata: dict[str, bytes]) -> str:
    fg_manifest = json.loads(metadata["fg_manifest.json"])
    sr_manifest = json.loads(metadata["sr_manifest.json"])
    sr_index = json.loads(metadata["sr_index.json"])
    rr_manifest = json.loads(metadata["rr_manifest.json"])
    rr_index = json.loads(metadata["rr_index.json"])
    xefg18 = json.loads(metadata["xefg_manifest.json"])
    xefg_perf = json.loads(metadata["xefg_manifest_perf.json"])
    xefg15 = json.loads(metadata["xefg_manifest15.json"])
    fg_catalog = json.loads(metadata["fg_catalog.json"])
    sr_catalog = json.loads(metadata["sr_catalog.json"])
    rr_catalog = json.loads(metadata["rr_catalog.json"])
    xefg_catalog = json.loads(metadata["xefg_catalog.json"])
    summary = json.loads(metadata["summary.json"])

    lines: list[str] = []
    add = lines.append
    add("#pragma once")
    add("// Generated by scripts/extract_release_metadata.py. Do not edit by hand.")
    add("#include <cstdint>")
    add("")
    add("namespace dlssg::generated::pack_metadata {")
    add("")
    add(f"inline constexpr char kGenerator[] = {cpp_string(summary['generator'])};")
    add("")
    add("struct MetadataFile {")
    add("    const char* name;")
    add("    std::uint64_t bytes;")
    add("    const char* sha256;")
    add("};")
    add("inline constexpr MetadataFile kMetadataFiles[] = {")
    for name, data in sorted(metadata.items()):
        add(f"    {{{cpp_string(name)}, {len(data)}u, {cpp_string(sha256_hex(data))}}},")
    add("};")
    add(f"inline constexpr std::uint32_t kMetadataFileCount = {len(metadata)};")
    add("")
    add("struct ReleasePack {")
    add("    const char* name;")
    add("    const char* path;")
    add("    std::uint64_t bytes;")
    add("    const char* sha256;")
    add("};")
    add("inline constexpr ReleasePack kReleasePacks[] = {")
    for name, meta in sorted(summary["release_packs"].items()):
        add(
            f"    {{{cpp_string(name)}, {cpp_string(meta['path'])}, "
            f"{meta['bytes']}u, {cpp_string(meta['sha256'])}}},"
        )
    add("};")
    add("")
    add("struct FgKernelDescriptor {")
    add("    const char* entries;")
    add("    const char* blob_sha256;")
    add("    std::uint32_t blob_bytes;")
    add("    std::uint32_t cubin86;")
    add("    std::uint32_t ptx86;")
    add("    std::uint32_t cubin75;")
    add("    std::uint32_t ptx75;")
    add("};")
    add("inline constexpr FgKernelDescriptor kFgKernels[] = {")
    for kernel in fg_manifest["kernels"]:
        images = kernel["images"]
        add(
            "    {"
            + cpp_string(",".join(kernel["entries"]))
            + ", "
            + cpp_string(kernel["blob_sha256"])
            + f", {kernel['blob_bytes']}u, {images['86']['cubin']}u, {images['86']['ptx']}u, "
            + f"{images['75']['cubin']}u, {images['75']['ptx']}u"
            + "},"
        )
    add("};")
    add(f"inline constexpr std::uint32_t kFgKernelCount = {len(fg_manifest['kernels'])};")
    add("")
    add("struct KernelSetDescriptor {")
    add("    const char* directory;")
    add("    const char* id;")
    add("    const char* family;")
    add("    const char* network;")
    add("    std::uint32_t feature_id;")
    add("    const char* allowed_device_sm;")
    add("    const char* runtime_sha256;")
    add("};")
    for label, index_obj in (("Sr", sr_index), ("Rr", rr_index)):
        add(f"inline constexpr KernelSetDescriptor k{label}Sets[] = {{")
        for entry in index_obj["gate_summary"]["sets"]:
            sms = ",".join(str(v) for v in entry["allowed_device_sm"])
            add(
                "    {"
                + cpp_string(entry["directory"])
                + ", "
                + cpp_string(entry["id"])
                + ", "
                + cpp_string(entry["family"])
                + ", "
                + cpp_string(entry["network"])
                + f", {entry['feature_id']}u, {cpp_string(sms)}, "
                + cpp_string(entry["runtime_sha256"])
                + "},"
            )
        add("};")
        add(
            f"inline constexpr std::uint32_t k{label}SetCount = "
            f"{len(index_obj['gate_summary']['sets'])};"
        )
    add("")
    add("struct XefgManifestDescriptor {")
    add("    const char* resource;")
    add("    const char* tool;")
    add("    const char* model;")
    add("    std::uint32_t schema;")
    add("    std::uint32_t files;")
    add("    std::uint64_t bytes;")
    add("    const char* sha256;")
    add("};")
    add("inline constexpr XefgManifestDescriptor kXefgManifests[] = {")
    for resource_name, obj in (
        ("MANIFEST", xefg18),
        ("MANIFEST_PERF", xefg_perf),
        ("MANIFEST15", xefg15),
    ):
        info = xefg_catalog["named"][resource_name]
        model = obj.get("model", "")
        add(
            "    {"
            + cpp_string(resource_name)
            + ", "
            + cpp_string(obj["tool"])
            + ", "
            + cpp_string(model)
            + f", {obj['schema']}u, {obj['files']}u, {obj['bytes']}u, "
            + cpp_string(info["sha256"])
            + "},"
        )
    add("};")
    add(f"inline constexpr std::uint32_t kXefgManifestCount = 3;")
    add("")
    add("struct XefgResourceDescriptor {")
    add("    const char* name;")
    add("    std::uint64_t bytes;")
    add("    const char* sha256;")
    add("};")
    add("inline constexpr XefgResourceDescriptor kXefgResources[] = {")
    for row in xefg_catalog["resources"]:
        add(
            f"    {{{cpp_string(row['name'])}, {row['bytes']}u, "
            f"{cpp_string(row['sha256'])}}},"
        )
    add("};")
    add(
        f"inline constexpr std::uint32_t kXefgResourceCount = "
        f"{len(xefg_catalog['resources'])};"
    )
    add("")
    fg_summary = summary["packs"]["fg"]
    sr_summary = summary["packs"]["sr"]
    rr_summary = summary["packs"]["rr"]
    xefg_summary = summary["packs"]["xefg"]
    constants = [
        ("kFgImageCount", len(fg_manifest["images"]), False),
        ("kFgKernelCountValue", len(fg_manifest["kernels"]), True),
        ("kFgVariantCount", len(fg_manifest.get("variants", [])), False),
        ("kFgPatchCount", len(fg_manifest.get("patches", [])), False),
        ("kFgApproxRowCount", len(fg_manifest.get("approx", {}).get("rows", [])), False),
        ("kFgDetailRowCount", len(fg_manifest.get("detail_restore", {}).get("rows", [])), False),
        ("kFgResourceCount", fg_catalog["count"], False),
        ("kFgReferencedResourceCount", fg_catalog["referenced_count"], False),
        ("kSrSetCountValue", len(sr_index["gate_summary"]["sets"]), True),
        ("kSrResourceCount", sr_catalog["count"], False),
        ("kSrFileCount", sr_catalog["file_count"], False),
        ("kRrSetCountValue", len(rr_index["gate_summary"]["sets"]), True),
        ("kRrResourceCount", rr_catalog["count"], False),
        ("kRrFileCount", rr_catalog["file_count"], False),
        ("kXefgManifest18FileCount", xefg18["files"], False),
        ("kXefgManifestPerfFileCount", xefg_perf["files"], False),
        ("kXefgManifest15FileCount", xefg15["files"], False),
        ("kXefgNamedResourceCount", xefg_catalog["count"], False),
    ]
    # Avoid duplicate identifier names with the arrays above.
    rename = {
        "kFgKernelCountValue": "kFgKernelRows",
        "kSrSetCountValue": "kSrSetRows",
        "kRrSetCountValue": "kRrSetRows",
    }
    for name, value, _skip in constants:
        identifier = rename.get(name, name)
        add(f"inline constexpr std::uint32_t {identifier} = {value}u;")
    add("")
    key_hashes = [
        ("kFgManifestResourceSha256", fg_summary["manifest_resource_sha256"]),
        ("kSrManifestResourceSha256", sr_summary["manifest_resource_sha256"]),
        ("kSrIndexResourceSha256", sr_summary["index_resource_sha256"]),
        ("kRrManifestResourceSha256", rr_summary["manifest_resource_sha256"]),
        ("kRrIndexResourceSha256", rr_summary["index_resource_sha256"]),
        ("kXefgManifestSha256", xefg_summary["manifests"]["MANIFEST"]["sha256"]),
        ("kXefgManifestPerfSha256", xefg_summary["manifests"]["MANIFEST_PERF"]["sha256"]),
        ("kXefgManifest15Sha256", xefg_summary["manifests"]["MANIFEST15"]["sha256"]),
        (
            "kFgCatalogFileSha256",
            summary["metadata_files"]["fg_catalog.json"]["sha256"],
        ),
        (
            "kSrCatalogFileSha256",
            summary["metadata_files"]["sr_catalog.json"]["sha256"],
        ),
        (
            "kRrCatalogFileSha256",
            summary["metadata_files"]["rr_catalog.json"]["sha256"],
        ),
        (
            "kXefgCatalogFileSha256",
            summary["metadata_files"]["xefg_catalog.json"]["sha256"],
        ),
    ]
    for name, digest in key_hashes:
        add(f"inline constexpr char {name}[] = {cpp_string(digest)};")
    add("")
    add("} // namespace dlssg::generated::pack_metadata")
    add("")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def default_release_root() -> Path:
    env = os.environ.get("DLSSG_RELEASE_ROOT")
    if env:
        return Path(env)
    return Path.cwd()


def write_outputs(metadata: dict[str, bytes], out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    for name, data in sorted(metadata.items()):
        destination = out_dir / name
        if destination.exists() and destination.read_bytes() == data:
            continue
        destination.write_bytes(data)


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--release-root",
        default=None,
        help="Release package root (default: DLSSG_RELEASE_ROOT or current directory)",
    )
    parser.add_argument("--out", required=True, help="Directory for generated metadata JSON")
    parser.add_argument(
        "--header",
        default=None,
        help="Optional output path for the generated C++ descriptor header",
    )
    args = parser.parse_args(list(argv) if argv is not None else None)
    release_root = Path(args.release_root) if args.release_root else default_release_root()
    try:
        metadata = extract_release(release_root)
    except (PackValidationError, PEFormatError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    write_outputs(metadata, Path(args.out))
    if args.header:
        header_path = Path(args.header)
        header_path.parent.mkdir(parents=True, exist_ok=True)
        header = synthesize_header(metadata).encode("utf-8")
        if not header_path.exists() or header_path.read_bytes() != header:
            header_path.write_bytes(header)
    summary = json.loads(metadata["summary.json"])
    print(
        "extracted "
        f"fg={summary['packs']['fg']['images']} images/{summary['packs']['fg']['kernels']} kernels, "
        f"sr={summary['packs']['sr']['resources']} resources/{summary['packs']['sr']['sets']} sets, "
        f"rr={summary['packs']['rr']['resources']} resources/{summary['packs']['rr']['sets']} sets, "
        f"xefg={summary['packs']['xefg']['named_resources']} named resources"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
