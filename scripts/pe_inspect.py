#!/usr/bin/env python3
"""Pure-Python PE32+ (AMD64) header, subsystem, and import/delay-import inspector."""
from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

IMAGE_FILE_MACHINE_AMD64 = 0x8664
IMAGE_NT_OPTIONAL_HDR64_MAGIC = 0x20B
IMAGE_SUBSYSTEM_WINDOWS_GUI = 2
IMAGE_SUBSYSTEM_WINDOWS_CUI = 3
IMAGE_DIRECTORY_ENTRY_IMPORT = 1
IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT = 13


class PEFormatError(ValueError):
    """Raised when a file is not a valid PE binary."""


@dataclass(frozen=True)
class PEInfo:
    path: Path
    machine: int
    subsystem: int
    imports: tuple[str, ...]
    delay_imports: tuple[str, ...]

    @property
    def is_amd64(self) -> bool:
        return self.machine == IMAGE_FILE_MACHINE_AMD64

    @property
    def all_imports(self) -> tuple[str, ...]:
        seen: set[str] = set()
        ordered: list[str] = []
        for name in (*self.imports, *self.delay_imports):
            key = name.lower()
            if key not in seen:
                seen.add(key)
                ordered.append(name)
        return tuple(ordered)


def _rva_to_offset(rva: int, sections: list[tuple[int, int, int, int]]) -> int | None:
    if rva == 0:
        return None
    for vaddr, vsize, raw_ptr, raw_size in sections:
        span = max(vsize, raw_size)
        if vaddr <= rva < vaddr + span:
            offset = raw_ptr + (rva - vaddr)
            if offset < raw_ptr + raw_size:
                return offset
            return None
    return None


def _read_cstr(data: bytes, offset: int | None) -> str:
    if offset is None or offset < 0 or offset >= len(data):
        return ""
    end = data.find(b"\x00", offset)
    if end == -1:
        end = len(data)
    return data[offset:end].decode("ascii", errors="replace")


def inspect_pe(path: Path) -> PEInfo:
    data = path.read_bytes()
    if len(data) < 64 or data[:2] != b"MZ":
        if data[:4] == b"\x7fELF":
            raise PEFormatError(f"{path}: ELF binary is not a Windows PE")
        raise PEFormatError(f"{path}: missing MZ signature")

    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_offset + 24 > len(data) or data[pe_offset : pe_offset + 4] != b"PE\x00\x00":
        raise PEFormatError(f"{path}: invalid PE signature")

    coff_offset = pe_offset + 4
    machine, num_sections, _, _, _, opt_size, _ = struct.unpack_from("<HHIIIHH", data, coff_offset)
    opt_offset = coff_offset + 20
    if opt_offset + opt_size > len(data) or opt_size < 2:
        raise PEFormatError(f"{path}: truncated optional header")

    magic = struct.unpack_from("<H", data, opt_offset)[0]
    if magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC:
        # Still report machine so caller can surface x86 vs AMD64 clearly.
        subsystem = struct.unpack_from("<H", data, opt_offset + 68)[0] if opt_size >= 70 else 0
        return PEInfo(path=path, machine=machine, subsystem=subsystem, imports=(), delay_imports=())

    if opt_size < 112:
        raise PEFormatError(f"{path}: PE32+ optional header too small")

    subsystem = struct.unpack_from("<H", data, opt_offset + 68)[0]
    num_rva_and_sizes = struct.unpack_from("<I", data, opt_offset + 108)[0]
    dd_offset = opt_offset + 112

    sections_offset = opt_offset + opt_size
    sections: list[tuple[int, int, int, int]] = []
    for idx in range(num_sections):
        sec_off = sections_offset + idx * 40
        if sec_off + 40 > len(data):
            raise PEFormatError(f"{path}: truncated section table")
        _, vsize, vaddr, raw_size, raw_ptr = struct.unpack_from("<8sIIII", data, sec_off)
        sections.append((vaddr, vsize, raw_ptr, raw_size))

    def data_dir(index: int) -> tuple[int, int]:
        if index >= num_rva_and_sizes:
            return (0, 0)
        off = dd_offset + index * 8
        if off + 8 > len(data):
            return (0, 0)
        return struct.unpack_from("<II", data, off)

    imports: list[str] = []
    imp_rva, _ = data_dir(IMAGE_DIRECTORY_ENTRY_IMPORT)
    imp_off = _rva_to_offset(imp_rva, sections)
    if imp_off is not None:
        while imp_off + 20 <= len(data):
            ilt_rva, _, _, name_rva, iat_rva = struct.unpack_from("<IIIII", data, imp_off)
            if ilt_rva == 0 and name_rva == 0 and iat_rva == 0:
                break
            name = _read_cstr(data, _rva_to_offset(name_rva, sections))
            if name:
                imports.append(name)
            imp_off += 20

    delay_imports: list[str] = []
    dimp_rva, _ = data_dir(IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT)
    dimp_off = _rva_to_offset(dimp_rva, sections)
    if dimp_off is not None:
        while dimp_off + 32 <= len(data):
            attrs, dll_name_rva, hmod_rva, iat_rva, int_rva, _, _, _ = struct.unpack_from("<IIIIIIII", data, dimp_off)
            if attrs == 0 and dll_name_rva == 0 and hmod_rva == 0 and iat_rva == 0 and int_rva == 0:
                break
            name = _read_cstr(data, _rva_to_offset(dll_name_rva, sections))
            if name:
                delay_imports.append(name)
            dimp_off += 32

    return PEInfo(
        path=path,
        machine=machine,
        subsystem=subsystem,
        imports=tuple(imports),
        delay_imports=tuple(delay_imports),
    )
