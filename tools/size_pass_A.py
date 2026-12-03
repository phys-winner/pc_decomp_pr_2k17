"""Size pass for lifted unit set A.

Two independent edits, both limited to functions whose PGO entry count is 0.
A function with a nonzero count, or a name absent from the profile, is copied
unchanged. Hand-patched units 0250, 0291 and 0292 are refused.

  --minsize   prefix __attribute__((minsize)) on each cold definition
  --sse       outline a consecutive run of 2+ guest_addss / guest_mulss calls
              to sizeA_addss / sizeA_mulss (native/runtime64/size_A.h)

minsize turns on the AArch64 machine outliner. Those OUTLINED_FUNCTION
helpers have wrong async CFI, and the game unwinds through them from the
fatal-signal handler. Compile minsize units with -mno-outline
(-mllvm -enable-machine-outliner=never). This pass does not pass that flag.

    python -B tools/size_pass_A.py --minsize INPUT_DIR OUTPUT_DIR UNIT ...
    python -B tools/size_pass_A.py --minsize --sse INPUT_DIR OUTPUT_DIR --units-file SET.txt

The profile is INPUT_DIR/../../pgo/prey.profdata, or PREY_PROFDATA.
Cold names are cached in build/prof-l-counts.txt keyed by profdata mtime and
size. A second run on the pass's own output does not change a byte.
Run it under tools/watchdog.ps1 (10 min, 1.5 GB private).
"""
import argparse
import os
import re
import subprocess
import sys
import ctypes
from pathlib import Path

# A single cold addss/mulss usually compiles to a short test. The NaN-payload
# sequence is large only when several of them sit next to each other, which is
# where one outlined copy wins. Isolated calls stay inlined: outlining them in
# a big function spilled more than it saved (unit 0130, L_00018065C12E).
MIN_RUN = 2
ATTR = "__attribute__((minsize)) "
FUNC_RE = re.compile(
    r"^(?P<prefix>__attribute__\(\(minsize\)\) )?"
    r"void (?P<name>L_[0-9A-Fa-f]+)\("
)
LOOSE_RE = re.compile(
    r"^(?:__attribute__\(\([^)]*\)\) )*void L_[0-9A-Fa-f]+\b"
)
INCLUDE = '#include "size_A.h"'
LOCALFLAGS = '#include "localflags64.h"'
# W124 resolution minima are replayed by prey_resolution_patch.py before localflags.
HAND_PATCHED = frozenset({"0250", "0282", "0285", "0291", "0292"})
ROOT = Path(__file__).resolve().parents[1]
CACHE_PATH = ROOT / "build" / "prof-l-counts.txt"


def private_bytes():
    """Private commit of this process (PowerShell PrivateMemorySize64)."""
    class PMC(ctypes.Structure):
        _fields_ = [
            ("cb", ctypes.c_uint32),
            ("PageFaultCount", ctypes.c_uint32),
            ("PeakWorkingSetSize", ctypes.c_size_t),
            ("WorkingSetSize", ctypes.c_size_t),
            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
            ("PagefileUsage", ctypes.c_size_t),
            ("PeakPagefileUsage", ctypes.c_size_t),
            ("PrivateUsage", ctypes.c_size_t),
        ]

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    psapi.GetProcessMemoryInfo.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(PMC), ctypes.c_uint32,
    ]
    psapi.GetProcessMemoryInfo.restype = ctypes.c_int
    ctr = PMC()
    ctr.cb = ctypes.sizeof(PMC)
    ok = psapi.GetProcessMemoryInfo(kernel.GetCurrentProcess(), ctypes.byref(ctr), ctr.cb)
    if not ok:
        return -1
    return int(ctr.PrivateUsage)


def guard(out_len, in_len):
    if out_len > 2 * in_len + 16:
        raise SystemExit("size_pass_A: output grew past the input, bug")


def profdata_path(input_dir: Path) -> Path:
    env = os.environ.get("PREY_PROFDATA")
    if env:
        return Path(env)
    candidate = input_dir.parents[1] / "pgo" / "prey.profdata"
    if candidate.is_file():
        return candidate
    fallback = Path(r"D:\ai_test\static_recompilation\prey_2017\build\pgo\prey.profdata")
    if fallback.is_file():
        return fallback
    raise SystemExit("size_pass_A: prey.profdata not found (set PREY_PROFDATA)")


def llvm_profdata() -> Path:
    env = os.environ.get("LLVM_PROFDATA")
    if env:
        return Path(env)
    ndk = Path(os.environ.get(
        "ANDROID_NDK",
        r"C:\Users\Xilonen\AppData\Local\Android\Sdk\ndk\27.2.12479018",
    ))
    tool = ndk / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin" / "llvm-profdata.exe"
    if not tool.is_file():
        raise SystemExit(f"size_pass_A: llvm-profdata missing: {tool}")
    return tool


def _cache_key(prof: Path) -> str:
    st = prof.stat()
    return f"{st.st_mtime_ns} {st.st_size}"


def _load_cache(prof: Path):
    if not CACHE_PATH.is_file():
        return None
    key = _cache_key(prof)
    counts = {}
    with CACHE_PATH.open("r", encoding="utf-8", newline="\n") as fh:
        header = fh.readline().rstrip("\n")
        if header != "key " + key:
            return None
        for line in fh:
            line = line.rstrip("\n")
            if not line:
                continue
            kind, _, name = line.partition(" ")
            if kind not in ("Z", "H") or not name.startswith("L_") or name in counts:
                return None
            counts[name] = 0 if kind == "Z" else 1
    if len(counts) < 1000:
        return None
    cold = sum(1 for v in counts.values() if v == 0)
    print(
        f"SIZE_PASS profile_cache={CACHE_PATH} L_functions={len(counts)} cold={cold}",
        flush=True,
    )
    return counts


def _store_cache(prof: Path, counts: dict):
    CACHE_PATH.parent.mkdir(parents=True, exist_ok=True)
    tmp = CACHE_PATH.with_suffix(".txt.tmp")
    with tmp.open("w", encoding="utf-8", newline="\n") as fh:
        fh.write("key " + _cache_key(prof) + "\n")
        for name in sorted(counts):
            fh.write(("Z " if counts[name] == 0 else "H ") + name + "\n")
    os.replace(tmp, CACHE_PATH)


def load_counts(prof: Path) -> dict:
    """Map L_* name -> 0 (cold) or 1 (nonzero). Stream llvm-profdata."""
    cached = _load_cache(prof)
    if cached is not None:
        return cached
    tool = llvm_profdata()
    err_path = CACHE_PATH.with_suffix(".err")
    err_path.parent.mkdir(parents=True, exist_ok=True)
    with err_path.open("wb") as err_fh:
        proc = subprocess.Popen(
            [str(tool), "show", "--all-functions", "--counts", str(prof)],
            stdout=subprocess.PIPE,
            stderr=err_fh,
            bufsize=1024 * 1024,
        )
    assert proc.stdout is not None
    counts = {}
    name = None
    seen = 0
    rc = 1
    try:
        for raw in proc.stdout:
            s = raw.decode("utf-8", "replace").strip()
            if s.startswith("L_") and s.endswith(":") and " " not in s:
                if name is not None:
                    raise SystemExit(f"size_pass_A: profile entry {name} has no Function count")
                name = s[:-1]
                continue
            if s.startswith("Function count:") and name is not None:
                count = int(s.split(":", 1)[1].strip().replace(",", ""))
                if name in counts:
                    raise SystemExit(f"size_pass_A: duplicate profile record {name}")
                counts[name] = 0 if count == 0 else 1
                seen += 1
                name = None
                if seen % 50000 == 0:
                    print(f"SIZE_PASS profile_scan n={seen} private={private_bytes()}", flush=True)
        rc = proc.wait()
    finally:
        proc.stdout.close()
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    if name is not None:
        raise SystemExit(f"size_pass_A: profile entry {name} has no Function count")
    if rc:
        tail = err_path.read_text(encoding="utf-8", errors="replace")[-2000:]
        raise SystemExit(f"size_pass_A: llvm-profdata failed\n{tail}")
    if seen < 1000 or not any(v == 0 for v in counts.values()):
        raise SystemExit(f"size_pass_A: profile parse saw only {seen} L_ functions")
    err_path.unlink(missing_ok=True)
    _store_cache(prof, counts)
    cold = sum(1 for v in counts.values() if v == 0)
    print(f"SIZE_PASS profile={prof} L_functions={seen} cold={cold}", flush=True)
    return counts


def unit_name(arg: str) -> str:
    name = Path(arg).name
    if name.endswith(".c"):
        name = name[:-2]
    if name.startswith("recomp_funcs_"):
        ident = name[len("recomp_funcs_"):]
    elif re.fullmatch(r"\d{4}", name):
        ident = name
        name = "recomp_funcs_" + name
    else:
        raise SystemExit(f"size_pass_A: not a unit id: {arg}")
    if not re.fullmatch(r"\d{4}", ident):
        raise SystemExit(f"size_pass_A: not a unit id: {arg}")
    if ident in HAND_PATCHED:
        raise SystemExit(f"size_pass_A: refusing hand-patched unit {ident}")
    return name


def _is_sse(code: str) -> bool:
    return (
        "guest_addss(" in code or "guest_mulss(" in code
        or "sizeA_addss(" in code or "sizeA_mulss(" in code
    )


def run_keep(func):
    """Line indexes whose SSE call is inside a consecutive run of MIN_RUN or more.

    Blank lines and lone braces do not break a run. Any other statement does.
    """
    tokens = []
    for line_no, fl in enumerate(func):
        code = fl.split("/*", 1)[0].strip()
        if not code or code in ("{", "}"):
            continue
        tokens.append((line_no, _is_sse(code)))
    keep = set()
    run = []

    def flush():
        if len(run) >= MIN_RUN:
            keep.update(run)
        run.clear()

    for line_no, is_sse in tokens:
        if is_sse:
            run.append(line_no)
        else:
            flush()
    flush()
    return keep


def _apply_sse_line(fl: str, in_keep: bool) -> str:
    code, sep, cmt = fl.partition("/*")
    if in_keep:
        nc = code.replace("guest_addss(", "sizeA_addss(").replace("guest_mulss(", "sizeA_mulss(")
    else:
        nc = code.replace("sizeA_addss(", "guest_addss(").replace("sizeA_mulss(", "guest_mulss(")
    if nc == code:
        return fl
    return nc + (sep + cmt if sep else "")


def _add_attr(line: str) -> str:
    end = ""
    body = line
    if body.endswith("\r\n"):
        body, end = body[:-2], "\r\n"
    elif body.endswith("\n"):
        body, end = body[:-1], "\n"
    if body.startswith(ATTR):
        return line
    return ATTR + body + end


def iter_pieces(lines):
    """Yield (None, line) or (name, func_lines). One split of the file."""
    idx = 0
    n = len(lines)
    while idx < n:
        raw = lines[idx].rstrip("\r\n")
        matched = FUNC_RE.match(raw)
        if matched is None:
            if LOOSE_RE.match(raw):
                raise SystemExit(f"size_pass_A: unexpected signature: {raw[:160]}")
            yield None, lines[idx]
            idx += 1
            continue
        name = matched.group("name")
        func = []
        depth = 0
        started = False
        while idx < n:
            func.append(lines[idx])
            code = lines[idx].split("/*", 1)[0]
            if not started and ";" in code and "{" not in code:
                raise SystemExit(f"size_pass_A: prototype, not a definition: {name}")
            depth += code.count("{") - code.count("}")
            if "{" in code:
                started = True
            idx += 1
            if started and depth <= 0:
                break
        if not started or depth != 0:
            raise SystemExit(f"size_pass_A: brace mismatch in {name}")
        yield name, func


def _insert_include(text: str) -> str:
    if INCLUDE in text:
        return text
    for nl in ("\r\n", "\n"):
        needle = LOCALFLAGS + nl
        if needle in text:
            return text.replace(needle, needle + INCLUDE + nl, 1)
    raise SystemExit("size_pass_A: unit has no localflags64.h include")


def _strip_include(text: str) -> str:
    for nl in ("\r\n", "\n"):
        needle = INCLUDE + nl
        if needle in text:
            return text.replace(needle, "", 1)
    return text


def transform(text: str, counts: dict, do_minsize: bool, do_sse: bool):
    """Return (new_text or None, stats). None means the input is already in pass form."""
    lines = text.splitlines(keepends=True)
    out = []
    changed = False
    need_include = False
    stats = {
        "funcs": 0,
        "cold": 0,
        "hot": 0,
        "absent": 0,
        "stamped_new": 0,
        "stamped_already": 0,
        "sse_funcs": 0,
        "sse_sites": 0,
    }
    for name, piece in iter_pieces(lines):
        if name is None:
            out.append(piece)
            guard(len(out), len(lines))
            continue
        stats["funcs"] += 1
        state = counts.get(name)
        if state != 0:
            # Hot, or absent from the profile: exact bytes.
            if state is None:
                stats["absent"] += 1
            else:
                stats["hot"] += 1
            out.extend(piece)
            guard(len(out), len(lines))
            continue
        stats["cold"] += 1
        func = piece
        keep = run_keep(func) if do_sse else set()
        if keep:
            stats["sse_funcs"] += 1
            stats["sse_sites"] += len(keep)
            need_include = True
        sig = FUNC_RE.match(func[0].rstrip("\r\n"))
        if sig is None:
            raise SystemExit(f"size_pass_A: lost signature of {name}")
        prefix_present = sig.group("prefix") is not None
        for line_no, fl in enumerate(func):
            if line_no == 0 and do_minsize:
                if prefix_present:
                    stats["stamped_already"] += 1
                else:
                    fl = _add_attr(fl)
                    changed = True
                    stats["stamped_new"] += 1
            if do_sse:
                edited = _apply_sse_line(fl, line_no in keep)
                if edited != fl:
                    changed = True
                    fl = edited
            out.append(fl)
        guard(len(out), len(lines))
    if stats["funcs"] == 0:
        raise SystemExit("size_pass_A: no function definitions")
    if stats["funcs"] > 0 and stats["cold"] + stats["hot"] == 0:
        raise SystemExit("size_pass_A: none of the functions are in the profile")
    text_out = "".join(out)
    if do_sse:
        has_inc = INCLUDE in text_out
        if need_include and not has_inc:
            text_out = _insert_include(text_out)
            changed = True
        elif not need_include and has_inc:
            text_out = _strip_include(text_out)
            changed = True
    guard(text_out.count("\n") + 1, len(lines) + 1)
    if not changed:
        return None, stats
    return text_out, stats


def _first_diff(got: bytes, exp: bytes) -> str:
    n = min(len(got), len(exp))
    at = 0
    while at < n and got[at] == exp[at]:
        at += 1
    return (
        f"len {len(got)} vs {len(exp)} at {at} "
        f"got={got[max(0, at - 40):at + 80]!r} exp={exp[max(0, at - 40):at + 80]!r}"
    )


def self_test():
    try:
        guard(100, 10)
    except SystemExit as exc:
        if str(exc) != "size_pass_A: output grew past the input, bug":
            raise
    else:
        raise SystemExit("size_pass_A: self-test guard did not trip")
    priv = private_bytes()
    if priv <= 0 or priv > 1610612736:
        raise SystemExit(f"size_pass_A: self-test private bytes {priv}")
    cold_only = {
        "L_A11": 1,
        "L_C33": 0,
        "L_D44": 0,
        "L_E55": 0,
    }
    src = (
        "/* generated */\n"
        "#include \"cpu64.h\"\n"
        "#include \"localflags64.h\"\n"
        "#include \"recomp_funcs_ne.h\"\n"
        "void L_A11(CPU *restrict c)\n"
        "{\n"
        "    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "}\n"
        "void L_B22(CPU *restrict c)\n"
        "{\n"
        "    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[2].f32[0]);\n"
        "}\n"
        "void L_C33(CPU *restrict c)\n"
        "{\n"
        "    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "    c->rip = 1;\n"
        "}\n"
        "void L_D44(CPU *restrict c)\n"
        "{\n"
        "    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[3].f32[0]);\n"
        "    {\n"
        "    }\n"
        "    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[5].f32[0]); /* keep */\n"
        "}\n"
        "void L_E55(CPU *restrict c)\n"
        "{\n"
        "    c->xmm[0].f32[0] = sizeA_addss(c->xmm[0].f32[0], c->xmm[1].f32[0]);\n"
        "    c->rip = 1;\n"
        "    c->xmm[2].f32[0] = sizeA_mulss(c->xmm[2].f32[0], c->xmm[3].f32[0]);\n"
        "    c->xmm[2].f32[0] = sizeA_mulss(c->xmm[2].f32[0], c->xmm[4].f32[0]);\n"
        "}\n"
    )
    new, stats = transform(src, cold_only, True, True)
    if new is None:
        raise SystemExit("size_pass_A: self-test expected a change")
    if len(new.splitlines()) > 2 * len(src.splitlines()) + 16:
        raise SystemExit("size_pass_A: self-test output grew")
    if "void L_A11(CPU *restrict c)\n{\n    c->xmm[0].f32[0] = guest_addss(" not in new:
        raise SystemExit("size_pass_A: self-test rewrote a hot function")
    if "void L_B22(CPU *restrict c)\n{\n    c->xmm[0].f32[0] = guest_addss(" not in new:
        raise SystemExit("size_pass_A: self-test rewrote an absent function")
    if "__attribute__((minsize)) void L_A11" in new or "__attribute__((minsize)) void L_B22" in new:
        raise SystemExit("size_pass_A: self-test stamped a non-cold function")
    if "__attribute__((minsize)) void L_D44(" not in new:
        raise SystemExit("size_pass_A: self-test missed a cold stamp")
    if "__attribute__((minsize)) void L_C33(" not in new:
        raise SystemExit("size_pass_A: self-test missed an isolated cold stamp")
    if "sizeA_addss" not in new or "sizeA_mulss" not in new:
        raise SystemExit("size_pass_A: self-test did not outline a cluster")
    if INCLUDE not in new:
        raise SystemExit("size_pass_A: self-test did not add the helper include")
    iso = new.split("void L_C33", 1)[1].split("void L_D44", 1)[0]
    if "sizeA_" in iso or "guest_addss" not in iso:
        raise SystemExit("size_pass_A: self-test outlined an isolated call")
    undo = new.split("void L_E55", 1)[1]
    if undo.count("sizeA_mulss") != 2 or "sizeA_addss" in undo or "guest_addss" not in undo:
        raise SystemExit("size_pass_A: self-test undo of an isolated outline failed")
    if stats["hot"] != 1 or stats["absent"] != 1 or stats["cold"] != 3:
        raise SystemExit(f"size_pass_A: self-test stats {stats}")
    if stats["stamped_new"] != 3 or stats["sse_sites"] != 5:
        raise SystemExit(f"size_pass_A: self-test stamp/site stats {stats}")
    again, _ = transform(new, cold_only, True, True)
    if again is not None:
        raise SystemExit("size_pass_A: self-test second run was not idempotent")
    only, st2 = transform(new, cold_only, True, False)
    if only is not None:
        raise SystemExit("size_pass_A: minsize-only changed an already stamped file")
    if st2["stamped_already"] != 3:
        raise SystemExit(f"size_pass_A: self-test already-stamped count {st2}")
    try:
        transform("void L_F66\n{\n    c->rip = 1;\n}\n", {"L_F66": 0}, True, False)
    except SystemExit as exc:
        if "unexpected signature" not in str(exc):
            raise
    else:
        raise SystemExit("size_pass_A: self-test accepted a broken signature")
    try:
        transform(
            "void L_F66(CPU *restrict c)\n{\n    c->rip = 1;\n",
            {"L_F66": 0}, True, False,
        )
    except SystemExit as exc:
        if "brace mismatch" not in str(exc):
            raise
    else:
        raise SystemExit("size_pass_A: self-test accepted a broken function")
    print(f"SIZE_PASS_SELF_TEST ok private={priv}", flush=True)


def _read_units(path: Path):
    units = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            units.append(line)
    if not units:
        raise SystemExit(f"size_pass_A: no units in {path}")
    return units


def main(argv):
    if "--self-test" in argv[1:]:
        self_test()
        return
    parser = argparse.ArgumentParser(description="Size pass for lifted unit set A")
    parser.add_argument("--minsize", action="store_true")
    parser.add_argument("--sse", action="store_true")
    parser.add_argument("--units-file")
    parser.add_argument("--compare-to")
    parser.add_argument("--compare-only", action="store_true")
    parser.add_argument("input_dir")
    parser.add_argument("output_dir")
    parser.add_argument("units", nargs="*")
    args = parser.parse_args(argv[1:])
    if not args.minsize and not args.sse:
        raise SystemExit("size_pass_A: pass --minsize, --sse, or both")
    units = list(args.units)
    if args.units_file:
        units.extend(_read_units(Path(args.units_file)))
    if not units:
        raise SystemExit("usage: size_pass_A.py [--minsize] [--sse] INPUT_DIR OUTPUT_DIR UNIT...")
    input_dir = Path(args.input_dir)
    output_dir = Path(args.output_dir)
    compare_to = Path(args.compare_to) if args.compare_to else None
    if not input_dir.is_dir():
        raise SystemExit(f"size_pass_A: input dir missing: {input_dir}")
    names = [unit_name(arg) for arg in units]
    missing = [input_dir / (name + ".c") for name in names if not (input_dir / (name + ".c")).is_file()]
    if missing:
        raise SystemExit(f"size_pass_A: missing {missing[0]}")
    if compare_to is not None:
        missing_cmp = [compare_to / (name + ".c") for name in names if not (compare_to / (name + ".c")).is_file()]
        if missing_cmp:
            raise SystemExit(f"size_pass_A: compare target missing {missing_cmp[0]}")
    output_dir.mkdir(parents=True, exist_ok=True)
    counts = load_counts(profdata_path(input_dir))
    if args.minsize:
        print(
            "SIZE_PASS_NOTE compile minsize objects with -mno-outline "
            "(-mllvm -enable-machine-outliner=never)",
            flush=True,
        )
    totals = {k: 0 for k in (
        "changed", "funcs", "cold", "hot", "absent",
        "stamped_new", "stamped_already", "sse_funcs", "sse_sites",
    )}
    pending = []
    peak = private_bytes()
    try:
        for name in names:
            src = input_dir / (name + ".c")
            raw = src.read_bytes()
            text = raw.decode("utf-8")
            new, stats = transform(text, counts, args.minsize, args.sse)
            encoded = raw if new is None else new.encode("utf-8")
            if len(encoded) > 2 * len(raw) + 65536:
                raise SystemExit("size_pass_A: output grew past the input, bug")
            if compare_to is not None:
                exp = (compare_to / (name + ".c")).read_bytes()
                if encoded != exp:
                    raise SystemExit(
                        f"size_pass_A: {name} does not match {compare_to}: {_first_diff(encoded, exp)}"
                    )
            if args.compare_only:
                print(
                    f"SIZE_PASS {name} match funcs={stats['funcs']} cold={stats['cold']} "
                    f"hot={stats['hot']} absent={stats['absent']} "
                    f"sse_funcs={stats['sse_funcs']} sse_sites={stats['sse_sites']}",
                    flush=True,
                )
                for key in (
                    "funcs", "cold", "hot", "absent",
                    "stamped_new", "stamped_already", "sse_funcs", "sse_sites",
                ):
                    totals[key] += stats[key]
                now = private_bytes()
                if now > peak:
                    peak = now
                continue
            dst = output_dir / (name + ".c")
            same_file = dst.resolve() == src.resolve()
            if new is None and (same_file or (dst.is_file() and dst.read_bytes() == raw)):
                print(
                    f"SIZE_PASS {name} unchanged funcs={stats['funcs']} "
                    f"cold={stats['cold']} hot={stats['hot']} absent={stats['absent']}",
                    flush=True,
                )
            else:
                tmp = dst.with_name(dst.name + ".sizepass-tmp")
                tmp.write_bytes(encoded)
                pending.append((dst, tmp))
                if new is not None:
                    totals["changed"] += 1
                print(
                    f"SIZE_PASS {name} functions={stats['funcs']} cold={stats['cold']} "
                    f"hot={stats['hot']} absent={stats['absent']} "
                    f"stamped_new={stats['stamped_new']} stamped_already={stats['stamped_already']} "
                    f"sse_funcs={stats['sse_funcs']} sse_sites={stats['sse_sites']}",
                    flush=True,
                )
            for key in (
                "funcs", "cold", "hot", "absent",
                "stamped_new", "stamped_already", "sse_funcs", "sse_sites",
            ):
                totals[key] += stats[key]
            now = private_bytes()
            if now > peak:
                peak = now
        for dst, tmp in pending:
            os.replace(tmp, dst)
        pending.clear()
    finally:
        for dst, tmp in pending:
            tmp.unlink(missing_ok=True)
    now = private_bytes()
    if now > peak:
        peak = now
    print(
        f"SIZE_PASS_DONE units={len(names)} changed={totals['changed']} "
        f"funcs={totals['funcs']} cold={totals['cold']} hot={totals['hot']} "
        f"absent={totals['absent']} stamped_new={totals['stamped_new']} "
        f"stamped_already={totals['stamped_already']} "
        f"sse_funcs={totals['sse_funcs']} sse_sites={totals['sse_sites']} "
        f"peak_private={peak}",
        flush=True,
    )


if __name__ == "__main__":
    main(sys.argv)
