"""Lift the code entries the main lift never got: callbacks taken by address with lea/mov that lie
in the 0xCC padding outside every .pdata range (config/PreyDll.orphan_entries.txt), plus every
target their bodies reach that has no lifted entry yet (closure).

Each such address used to end the session with `STOP missing static target=<va>` the first time
the game called it (0x1802213C0: opening the inventory in the Lobby, 2026-11-21; earlier
0x18067C680, 0x1805E7100, 0x181554570 were restored by hand in prey_switch_blocks.c).

Output: android/host/prey_extra_lifted.c (canonical lifted C, flags in CPU, calls through
dispatch) with prey_extra_block(va); bootstrap.c image_lookup asks it after the main table.

    python -X utf8 -B tools/lift_extras.py
"""
from __future__ import annotations

import bisect
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lift_prey  # noqa: E402
from lift_prey import PreyLifter, generate64  # noqa: E402

OUT = ROOT / "android" / "host" / "prey_extra_lifted.c"
DISPATCH_RE = re.compile(r"dispatch(?:_jmp)?\(c, 0x([0-9A-Fa-f]+)ull\)")


def main() -> None:
    dll = lift_prey.DEFAULT_DLL
    if lift_prey.digest(dll) != lift_prey.PREYDLL_SHA256:
        raise SystemExit("unexpected PreyDll.dll")
    data, base, image_size, entry, sections, import_rva, reloc_rva, reloc_size = generate64.read_pe(dll)
    read_va = generate64.make_reader(data, base, sections)
    lifter = PreyLifter(image_size=image_size, read_va=read_va, image_base=base)
    text = [s for s in sections if s[0] == ".text"][0]
    text_lo, text_hi = base + text[1], base + text[1] + text[2]

    lifted_text = (ROOT / "generated" / "preydll" / "recomp_dispatch.c").read_text(encoding="utf-8")
    lifted = {int(x, 16) for x in re.findall(r"\{ 0x([0-9A-Fa-f]+)ull, L_", lifted_text)}
    catalog = generate64.load_bounds(ROOT / "config" / "PreyDll.pdata.functions.txt")
    pdata_ranges = sorted((va, va + size) for va, (size, _name) in catalog.items())
    pdata_starts = [r[0] for r in pdata_ranges]

    wanted = []
    for line in (ROOT / "config" / "PreyDll.orphan_entries.txt").read_text().splitlines():
        if line and not line.startswith("#"):
            wanted.append(int(line.split()[0], 16))

    known = set(lifted)
    # Every address the host sources name (tools/direct_calls.py's recomp_hosted.h): hosted
    # replacements, thunks resolved by bootstrap.c and their self-tests expect no lifted entry.
    hosted_text = (ROOT / "generated" / "preydll" / "recomp_hosted.h").read_text(encoding="utf-8")
    known.update(int(x, 16) for x in re.findall(r"UINT64_C\(0x([0-9A-Fa-f]+)\)", hosted_text))
    # Entries the host already defines or replaces (prey_switch_blocks.c, *_tails.c, ...).
    for src in (ROOT / "android" / "host").glob("*.c"):
        if src == OUT:
            continue
        text_src = src.read_text(encoding="utf-8", errors="replace")
        known.update(int(x, 16) for x in re.findall(r"void L_([0-9A-F]{12})\(CPU \*c\)\s*\{", text_src))
        # Any image address a host source names (self-tests, hosted blocks, dispatch shortcuts).
        known.update(int(x, 16) for x in re.findall(r"0x(18[0-9A-Fa-f]{7})(?![0-9A-Fa-f])", text_src))
    bodies: dict[int, str] = {}
    def thunk_next(va: int):
        """The jmp target of a thunk shape bootstrap.c resolves itself without a lifted entry (and
        self-tests as such): jmp rel32; add rcx,imm; jmp; mov rcx,[rcx+d]; jmp. None otherwise."""
        code = bytes(read_va(va, 12))
        for prefix, length in ((b"", 5), (bytes([0x48, 0x83, 0xC1]), 9), (bytes([0x48, 0x81, 0xC1]), 12),
                               (bytes([0x48, 0x8B, 0x09]), 8), (bytes([0x48, 0x8B, 0x49]), 9), (bytes([0x48, 0x8B, 0x89]), 12)):
            if code.startswith(prefix) and code[length - 5] == 0xE9:
                return va + length + int.from_bytes(code[length - 4:length], "little", signed=True)
        return None

    def dec_ret(va: int) -> bool:
        code = bytes(read_va(va, 7))
        return code[:2] == bytes([0xFF, 0x89]) and code[6] == 0xC3

    skipped, chased = [], set()
    for va in wanted:
        target = thunk_next(va)
        if target is None and not dec_ret(va):
            continue
        skipped.append(va)
        # Follow a thunk chain to its body: that body must be lifted.
        hops = 0
        while target is not None and hops < 4 and text_lo <= target < text_hi:
            nxt = thunk_next(target)
            if nxt is None:
                if target not in known:
                    chased.add(target)
                break
            target, hops = nxt, hops + 1
    print(f"[*] host-resolved thunks skipped: {len(skipped)}, their unlifted bodies: {len(chased)}", flush=True)
    wanted = [va for va in wanted if va not in set(skipped)] + sorted(chased)
    pending = sorted(set(wanted) - known)
    rounds = 0
    while pending and rounds < 16:
        rounds += 1
        known.update(pending)
        starts = sorted(known | set(pdata_starts))
        new = set()
        for va in pending:
            index = bisect.bisect_right(starts, va)
            end = starts[index] if index < len(starts) else text_hi
            # Inside a .pdata function (a tail jump into another body): end at that function's end.
            p = bisect.bisect_right(pdata_starts, va) - 1
            if p >= 0 and pdata_ranges[p][0] < va < pdata_ranges[p][1]:
                end = min(end, pdata_ranges[p][1])
            size = min(end - va, 0x10000)
            fname = "L_%012X" % va
            try:
                body = lifter.lift_function(read_va(va, size), va, name=fname)
            except Exception as error:  # keep the build going; the entry stops loudly if reached
                body = ('/* ERROR at %#x: %s */\nvoid %s(CPU *c) { (void)c; RECOMP_TODO(%#x, "lift error"); }'
                        % (va, error, fname, va))
            bodies[va] = body
            for m in DISPATCH_RE.finditer(body):
                target = int(m.group(1), 16)
                if text_lo <= target < text_hi and target not in known:
                    new.add(target)
        print(f"[*] round {rounds}: lifted {len(pending)}, new targets {len(new)}", flush=True)
        pending = sorted(new)

    entries = sorted(bodies)
    todos = sum(b.count("RECOMP_TODO(") for b in bodies.values())
    errors = sum(b.startswith("/* ERROR") for b in bodies.values())
    out = ["/* generated by tools/lift_extras.py - do not edit.\n"
           " * Lifted entries outside the main lift: address-taken callbacks in .pdata padding\n"
           " * (config/PreyDll.orphan_entries.txt) and the targets they reach. */\n",
           "#include \"cpu64.h\"\n#include \"recomp_funcs.h\"\n\n"]
    out.extend(f"void L_{va:012X}(CPU *c);\n" for va in entries)
    out.append("\n")
    out.append("\n\n".join(bodies[va] for va in entries))
    out.append("\n\ntypedef struct { uint64_t va; void (*fn)(CPU *); } prey_extra_entry;\n")
    out.append("static const prey_extra_entry prey_extra_table[] = {\n")
    out.extend(f"    {{ 0x{va:X}ull, L_{va:012X} }},\n" for va in entries)
    out.append("};\n\n")
    out.append("/* The lifted body of an entry the main table lacks, or NULL. */\n"
               "void (*prey_extra_block(uint64_t va))(CPU *) {\n"
               "    uint32_t lo = 0, hi = sizeof prey_extra_table / sizeof *prey_extra_table;\n"
               "    while (lo < hi) {\n"
               "        uint32_t mid = lo + (hi - lo) / 2;\n"
               "        if (prey_extra_table[mid].va < va) lo = mid + 1; else hi = mid;\n"
               "    }\n"
               "    return lo < sizeof prey_extra_table / sizeof *prey_extra_table && prey_extra_table[lo].va == va ?\n"
               "        prey_extra_table[lo].fn : NULL;\n"
               "}\n")
    OUT.write_text("".join(out), encoding="utf-8", newline="\n")
    print(f"[*] EXTRAS entries={len(entries)} todos={todos} errors={errors} -> {OUT}")


if __name__ == "__main__":
    main()
