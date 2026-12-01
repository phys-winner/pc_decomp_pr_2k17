"""Lift the game's own bink2w64.dll (Bink 2 video) to C, like the msvcp140 dependency.

    python -X utf8 -B tools/lift_bink.py

The original DLL (Binaries/Danielle/x64/Release/bink2w64.dll, SHA-256 pinned) is read from the PC
install for lifting; the APK never contains it. At run time android/host/prey_bink.c reads the
player's copy from the game folder, checks the same SHA-256, rebases it to BINK_BASE (DIR64
relocations, the same transformation as here), maps it and runs the lifted code. Without the file
the port keeps its old Bink stubs (no videos).

Outputs:
  generated/dependencies/bink2w64/recomp/   lifted units, bink2w64_recomp_dispatch_table, imports
  generated/dependencies/bink2w64/bink_image.h   geometry, sections, exports, import count
"""
from __future__ import annotations

import hashlib
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lift_prey  # noqa: E402  (puts pcrecomp's lifter on sys.path)
from lift_prey import PreyLifter, generate64  # noqa: E402
import pefile  # noqa: E402

SOURCE = Path(r"C:\Program Files (x86)\Steam\steamapps\common\Prey\Binaries\Danielle\x64\Release\bink2w64.dll")
SHA256 = "9edfc1c850af7c22d6f3e869c28d4014e84bd3e316d454dc8fd6f82eaddda9f0"
BASE = 0x1B0000000
HLE_BASE = 0xE5F40000
OUT = ROOT / "generated" / "dependencies" / "bink2w64"
WORK = ROOT / "build" / "bink"


def rebase_dir64(original: bytes, new_base: int):
    pe = pefile.PE(data=original)
    delta = new_base - pe.OPTIONAL_HEADER.ImageBase
    result, changed = bytearray(original), []
    for block in pe.DIRECTORY_ENTRY_BASERELOC:
        for item in block.entries:
            if item.type == 0:
                continue
            if item.type != 10:
                raise SystemExit(f"unsupported relocation type {item.type}")
            offset = pe.get_offset_from_rva(item.rva)
            value = struct.unpack_from("<Q", original, offset)[0]
            struct.pack_into("<Q", result, offset, value + delta)
            changed.append(item.rva)
    struct.pack_into("<Q", result, pe.OPTIONAL_HEADER.get_field_absolute_offset("ImageBase"), new_base)
    return bytes(result), changed


def main() -> None:
    original = SOURCE.read_bytes()
    if hashlib.sha256(original).hexdigest() != SHA256:
        raise SystemExit("bink2w64.dll differs from the pinned base-game file")
    relocated, relocations = rebase_dir64(original, BASE)
    WORK.mkdir(parents=True, exist_ok=True)
    private = WORK / "bink2w64.static.dll"
    private.write_bytes(relocated)
    pe = pefile.PE(data=relocated)
    data, base, image_size, entry, sections, import_rva, reloc_rva, reloc_size = generate64.read_pe(str(private))
    assert base == BASE
    catalog = WORK / "functions.txt"
    count = lift_prey.write_catalog(data, base, image_size, sections, catalog)
    exports = []
    extra = []
    starts = {int(line.split()[0], 16) for line in catalog.read_text().splitlines() if line.startswith("0x")}
    for symbol in pe.DIRECTORY_ENTRY_EXPORT.symbols:
        if not symbol.name or symbol.forwarder:
            continue
        exports.append((symbol.name.decode(), BASE + symbol.address))
        if BASE + symbol.address not in starts:
            extra.append(BASE + symbol.address)
    if extra:
        # Export roots outside .pdata (leaf thunks): bounded by the next known start.
        all_starts = sorted(starts | set(extra))
        with catalog.open("a", encoding="utf-8") as f:
            for va in extra:
                nxt = next((s for s in all_starts if s > va), va + 0x100)
                f.write(f"0x{va:X} {min(nxt - va, 0x10000):X} export_{va:X}\n")
    # Code addresses taken with RIP-relative lea (the decoder picks SIMD variants and thread
    # procedures that way; no relocation marks them): a linear sweep of .text.
    from capstone import Cs, CS_ARCH_X86, CS_MODE_64
    from capstone.x86 import X86_OP_MEM, X86_REG_RIP
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    text = [sec for sec in pe.sections if sec.Name.rstrip(b"\x00") == b".text"][0]
    lo, hi = BASE + text.VirtualAddress, BASE + text.VirtualAddress + text.Misc_VirtualSize
    code = text.get_data()[:text.Misc_VirtualSize]
    known = {int(line.split()[0], 16) for line in catalog.read_text().splitlines() if line.startswith("0x")}
    taken = set()
    offset = 0
    while offset < len(code):
        progressed = False
        for insn in md.disasm(code[offset:], lo + offset):
            progressed = True
            offset = insn.address + insn.size - lo
            if insn.mnemonic == "lea":
                for op in insn.operands:
                    if op.type == X86_OP_MEM and op.mem.base == X86_REG_RIP:
                        target = insn.address + insn.size + op.mem.disp
                        if lo <= target < hi and target not in known:
                            taken.add(target)
        if not progressed:
            offset += 1
    if taken:
        all_starts = sorted(known | taken)
        with catalog.open("a", encoding="utf-8") as f:
            for va in sorted(taken):
                nxt = next((x for x in all_starts if x > va), hi)
                f.write(f"0x{va:X} {min(nxt - va, 0x10000):X} lea_{va:X}" + chr(10))
    print(f"[*] bink2w64: pdata {count}, export roots {len(extra)}, lea targets {len(taken)}, relocations {len(relocations)}")
    generated = OUT / "recomp"
    generated.mkdir(parents=True, exist_ok=True)
    for stale in generated.glob("recomp_*"):
        stale.unlink()
    generate64.Lifter = PreyLifter
    generate64.HLE_BASE = HLE_BASE
    saved = sys.argv
    sys.argv = ["generate64", str(private), str(catalog), str(generated), "--split", "200"]
    try:
        generate64.main()
    finally:
        sys.argv = saved
    for name in ("recomp_dispatch.c", "recomp_dispatch.h", "recomp_imports.c"):
        path = generated / name
        text = path.read_text(encoding="utf-8")
        for symbol in ("recomp_dispatch_table", "recomp_dispatch_count", "recomp_imports", "recomp_entry_t", "hle_import_t"):
            text = re.sub(r"\b%s\b" % symbol, "bink2w64_" + symbol, text)
        text = text.replace('#include "recomp_dispatch.h"', '#include "bink_dispatch.h"')
        if name == "recomp_dispatch.h":
            text = re.sub(r"#define HLE_\w+.*\n", "", text)
            (generated / "bink_dispatch.h").write_text(text, encoding="utf-8")
            path.unlink()
            continue
        path.write_text(text, encoding="utf-8")
    # The lifted units include "recomp_funcs.h"; keep their own copy under a distinct name.
    funcs = generated / "recomp_funcs.h"
    (generated / "bink_funcs.h").write_text(funcs.read_text(encoding="utf-8"), encoding="utf-8")
    funcs.unlink()
    for unit in generated.glob("recomp_*.c"):
        text = unit.read_text(encoding="utf-8").replace('#include "recomp_funcs.h"', '#include "bink_funcs.h"')
        unit.write_text(text, encoding="utf-8")
    imports = len(re.findall(r"^\s*\{ 0x", (generated / "recomp_imports.c").read_text(encoding="utf-8"), re.M))
    rows = ["/* generated by tools/lift_bink.py - do not edit */", "#pragma once", "#include <stdint.h>",
            f"#define BINK_BASE UINT64_C(0x{BASE:X})",
            f"#define BINK_ORIGINAL_BASE UINT64_C(0x{pefile.PE(data=original).OPTIONAL_HEADER.ImageBase:X})",
            f"#define BINK_SIZE 0x{pe.OPTIONAL_HEADER.SizeOfImage:X}u",
            f"#define BINK_HEADERS 0x{pe.OPTIONAL_HEADER.SizeOfHeaders:X}u",
            f"#define BINK_ENTRY UINT64_C(0x{BASE + pe.OPTIONAL_HEADER.AddressOfEntryPoint:X})",
            f"#define BINK_HLE_BASE UINT64_C(0x{HLE_BASE:X})",
            f"#define BINK_IMPORTS {imports}u",
            f"#define BINK_FILE_BYTES {len(original)}u",
            f'#define BINK_FILE_SHA256 "{SHA256}"',
            "typedef struct { const char *name; uint64_t va; } bink_export;",
            "static const bink_export bink_exports[] = {"]
    rows += [f'    {{"{n}", UINT64_C(0x{va:X})}},' for n, va in sorted(exports)]
    rows += ["};", ""]
    (OUT / "bink_image.h").write_text("\n".join(rows), encoding="utf-8")
    print(f"[*] wrote {OUT}")


if __name__ == "__main__":
    main()
