"""Size pass for Prey lifted unit set C.

Reads pristine localflags units and writes an equivalent copy. Only lifted
functions whose PGO entry count is zero (or that the profile does not mention)
are rewritten. A function with a non-zero entry count is copied byte for byte.

Modes:
  minsize  Stamp __attribute__((minsize)) on each cold function. No other edit.
  sites    Merge 2..48 per-function dispatch_site caches into one array
           (native/runtime64/size_C.h). Loaded-section win is about 4.5 KB.
  both     minsize and the site-array rewrite.

Usage:
    python tools/size_pass_C.py --mode minsize INPUT_DIR OUTPUT_DIR 0374 ...

Idempotent: a second run on the same input writes the same bytes. A run whose
input was already transformed does not rewrite it again.
"""
import ctypes
import os
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

LIMIT_RSS = int(1.5 * 1024 * 1024 * 1024)
LIMIT_SEC = 15 * 60

ROOT = Path(__file__).resolve().parents[1]
NDK = Path(os.environ.get(
    "ANDROID_NDK",
    r"C:\Users\Xilonen\AppData\Local\Android\Sdk\ndk\27.2.12479018"))
LLVM_PROFDATA = Path(os.environ.get(
    "SIZE_C_LLVM_PROFDATA",
    str(NDK / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin" / "llvm-profdata.exe")))
PROFDATA = Path(os.environ.get(
    "SIZE_C_PROFDATA",
    r"D:\ai_test\static_recompilation\prey_2017\build\pgo\prey.profdata"))

FUNC_RE = re.compile(r"^void (\w+)\(CPU \*restrict c\)$")
SITE_RE = re.compile(
    r"\{ static uint64_t _site; dispatch_site\(c, ([^,]+), &_site\); \}")
INCLUDE = '#include "size_C.h"\n'
ATTR = "__attribute__((minsize))\n"
# Above this, one pinned base register costs more text than the slots save.
MAX_SITES = 48


class _MemoryCounters(ctypes.Structure):
    _fields_ = [
        ("cb", ctypes.c_ulong),
        ("PageFaultCount", ctypes.c_ulong),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


def _rss_bytes():
    counters = _MemoryCounters()
    counters.cb = ctypes.sizeof(_MemoryCounters)
    handle = ctypes.windll.kernel32.GetCurrentProcess()
    ok = ctypes.windll.psapi.GetProcessMemoryInfo(
        handle, ctypes.byref(counters), counters.cb)
    if not ok:
        return 0
    return int(counters.WorkingSetSize)


def _watchdog():
    started = time.time()
    while True:
        time.sleep(2)
        if time.time() - started > LIMIT_SEC:
            sys.stderr.write("WATCHDOG time\n")
            os._exit(3)
        if _rss_bytes() > LIMIT_RSS:
            sys.stderr.write("WATCHDOG rss\n")
            os._exit(4)


def load_hot(profdata, llvm_profdata):
    """Function names whose profile entry count is non-zero. Streams stdout."""
    proc = subprocess.Popen(
        [str(llvm_profdata), "show", "--all-functions", str(profdata)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding="utf-8", errors="replace")
    err_box = []

    def _drain_err():
        if proc.stderr is not None:
            err_box.append(proc.stderr.read())

    drainer = threading.Thread(target=_drain_err, daemon=True)
    drainer.start()
    hot = set()
    pending = None
    assert proc.stdout is not None
    for line in proc.stdout:
        row = line.rstrip("\n")
        if row.startswith("  ") and row.endswith(":") and not row.startswith("    "):
            pending = row[2:-1]
        elif row.startswith("    Function count:") and pending is not None:
            if int(row.split(":", 1)[1].strip()) > 0:
                hot.add(pending)
            pending = None
    code = proc.wait()
    drainer.join()
    err = err_box[0] if err_box else ""
    if code != 0:
        raise SystemExit("llvm-profdata failed: " + (err or "")[-2000:])
    if not hot:
        raise SystemExit("profile listed no hot functions; refusing to rewrite everything")
    return hot


def unit_names(args):
    names = []
    for arg in args:
        stem = Path(arg).name
        if stem.endswith(".c"):
            stem = stem[:-2]
        if not stem.startswith("recomp_funcs_"):
            stem = "recomp_funcs_" + stem
        names.append(stem)
    return names


def transform_sites(name, body):
    """Return (new_body, changed). body includes its trailing lines, not the brace."""
    if "static uint64_t _site;" not in body:
        return body, False
    matches = list(SITE_RE.finditer(body))
    if len(matches) < 2 or len(matches) > MAX_SITES or body.count("static uint64_t _site;") != len(matches):
        return body, False
    if "_sc_sites" in body or "_sc_base" in body:
        return body, False
    slot = 0

    def repl(match):
        nonlocal slot
        expr = match.group(1)
        text = "dispatch_site(c, %s, _sc_base + %d);" % (expr, slot)
        slot += 1
        return text

    new = SITE_RE.sub(repl, body)
    if slot != len(matches):
        raise SystemExit("site rewrite count mismatch in " + name)
    decl = "    SC_SITE_ARRAY(%d);\n    SC_SITE_BASE;\n" % slot
    return decl + new, True


def transform_source(text, hot, mode):
    lines = text.splitlines(keepends=True)
    out = []
    changed_funcs = 0
    kept_hot = 0
    line_at = 0
    nlines = len(lines)
    touched_sites = False
    while line_at < nlines:
        raw = lines[line_at]
        match = FUNC_RE.match(raw.rstrip("\n"))
        if not match or line_at + 1 >= nlines or lines[line_at + 1].rstrip("\n") != "{":
            out.append(raw)
            line_at += 1
            continue
        name = match.group(1)
        body_end = line_at + 2
        while body_end < nlines and lines[body_end].rstrip("\n") != "}":
            body_end += 1
        if body_end >= nlines:
            raise SystemExit("unclosed function " + name)
        body = "".join(lines[line_at + 2:body_end])
        new_body = body
        if name in hot:
            kept_hot += 1
        elif mode in ("sites", "both"):
            new_body, changed = transform_sites(name, body)
            if changed:
                changed_funcs += 1
                touched_sites = True
        if name not in hot and mode in ("minsize", "both"):
            prev = out[-1].rstrip("\n") if out else ""
            if prev != "__attribute__((minsize))":
                out.append(ATTR)
                changed_funcs += 1
        out.append(raw)
        out.append(lines[line_at + 1])
        out.append(new_body)
        out.append(lines[body_end])
        line_at = body_end + 1
    text_out = "".join(out)
    if touched_sites and INCLUDE not in text_out:
        anchor = '#include "recomp_funcs_ne.h"\n'
        if anchor not in text_out:
            raise SystemExit("no recomp_funcs_ne.h include to anchor size_C.h")
        text_out = text_out.replace(anchor, anchor + INCLUDE, 1)
    return text_out, changed_funcs, kept_hot


def main(argv):
    threading.Thread(target=_watchdog, daemon=True).start()
    mode = "minsize"
    args = argv[1:]
    if args and args[0] == "--mode":
        if len(args) < 2 or args[1] not in ("minsize", "sites", "both"):
            raise SystemExit("mode must be minsize, sites, or both")
        mode = args[1]
        args = args[2:]
    if len(args) < 3:
        raise SystemExit("usage: size_pass_C.py [--mode minsize|sites|both] INPUT_DIR OUTPUT_DIR UNIT...")
    in_dir = Path(args[0])
    out_dir = Path(args[1])
    out_dir.mkdir(parents=True, exist_ok=True)
    if not LLVM_PROFDATA.exists():
        raise SystemExit("llvm-profdata missing: " + str(LLVM_PROFDATA))
    if not PROFDATA.exists():
        raise SystemExit("profdata missing: " + str(PROFDATA))
    hot = load_hot(PROFDATA, LLVM_PROFDATA)
    total_changed = 0
    total_hot = 0
    unit_list = unit_names(args[2:])
    for stem in unit_list:
        src = in_dir / (stem + ".c")
        if not src.exists():
            raise SystemExit("missing " + str(src))
        # One unit at a time. Lifter units are a few MB; the watchdog caps RSS.
        text = src.read_text(encoding="utf-8", newline="\n")
        new, changed, kept = transform_source(text, hot, mode)
        dest = out_dir / (stem + ".c")
        dest.write_text(new, encoding="utf-8", newline="\n")
        total_changed += changed
        total_hot += kept
        print("SIZE_C %s mode=%s functions_rewritten=%d hot_kept=%d" % (stem, mode, changed, kept))
    print("SIZE_C_DONE mode=%s units=%d rewritten=%d hot_kept=%d" % (
        mode, len(unit_list), total_changed, total_hot))


if __name__ == "__main__":
    main(sys.argv)
