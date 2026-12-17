#!/usr/bin/env python3
"""Convert XO-safe cave binary + ELF into a C header and verify ZERO (%rip) data reads."""

import struct
import subprocess
import sys

SENTINEL = struct.pack("<Q", 0x534D415254475244)  # "SMARTGRD"


def find_symbol(nm_bin: str, elf_path: str, symbol: str) -> int:
    out = subprocess.check_output([nm_bin, "--defined-only", elf_path], text=True)
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2] == symbol:
            return int(parts[0], 16)
    raise RuntimeError(f"Symbol '{symbol}' not found in {elf_path}")


def verify_no_rip_reads(objdump_bin: str, elf_path: str) -> None:
    dis = subprocess.check_output([objdump_bin, "-d", elf_path], text=True)
    bad = [line.strip() for line in dis.splitlines() if "(%rip)" in line]
    if bad:
        raise RuntimeError(
            "XO_VIOLATION risk! Found RIP-relative data access in cave:\n" + "\n".join(bad)
        )


def main() -> int:
    if len(sys.argv) != 6:
        print(f"usage: {sys.argv[0]} <cave.bin> <cave.elf> <nm> <objdump> <out.h>", file=sys.stderr)
        return 2
    bin_path, elf_path, nm_bin, objdump_bin, out_path = sys.argv[1:]
    verify_no_rip_reads(objdump_bin, elf_path)

    with open(bin_path, "rb") as f:
        data = f.read()

    hook_off = find_symbol(nm_bin, elf_path, "PadReadStateHook")
    if hook_off != 0:
        raise RuntimeError(f"Expected PadReadStateHook at offset 0, got 0x{hook_off:x}")

    imm_off = data.find(SENTINEL)
    if imm_off < 0:
        raise RuntimeError("GUARD_SHARED_SENTINEL immediate not found in cave binary")
    if data.find(SENTINEL, imm_off + 1) >= 0:
        raise RuntimeError("Duplicate GUARD_SHARED_SENTINEL found in cave binary")

    lines = [
        "#ifndef GUARD_CAVE_BLOB_H",
        "#define GUARD_CAVE_BLOB_H",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f"#define GUARD_CAVE_BLOB_SIZE {len(data)}u",
        f"#define GUARD_CAVE_PAD_HOOK_OFF UINT64_C(0x{hook_off:x})",
        f"#define GUARD_CAVE_SHARED_IMM_OFF {imm_off}u",
        "",
        f"static const uint8_t kGuardCaveBlob[{len(data)}] = {{",
    ]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in data[i : i + 16])
        lines.append(f"    {chunk},")
    lines.extend(["};", "", "#endif", ""])

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print(
        f"Generated XO-safe {out_path}: {len(data)} bytes, "
        f"PadReadStateHook @ +0x{hook_off:x}, shared_imm @ +0x{imm_off:x}, 0 RIP reads"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
