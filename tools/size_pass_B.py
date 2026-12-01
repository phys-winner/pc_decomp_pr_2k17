#!/usr/bin/env python3
"""Stamp zero-entry lifted definitions. Usage: size_pass_B.py INPUT OUTPUT UNIT..."""
import filecmp
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

PROFDATA = Path(os.environ.get(
    "PREY_PROFDATA", r"D:\ai_test\static_recompilation\prey_2017\build\pgo\prey.profdata"))
NDK = Path(os.environ.get(
    "ANDROID_NDK", r"C:\Users\Xilonen\AppData\Local\Android\Sdk\ndk\27.2.12479018"))
PROFDATA_BIN = NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-profdata.exe"
PREFIX = b"__attribute__((minsize)) "
NAME = rb"L_[0-9A-Fa-f]+"
SIGNATURE = re.compile(rb"(" + re.escape(PREFIX) + rb")?void (" + NAME + rb")\(CPU \*restrict c\)")
LIFTED = re.compile(rb"\b" + NAME + rb"\b")
EXPECTED_DEFS = 300


def parse_profile(lines):
    counts = {}
    pending = None
    shown = None
    for raw in lines:
        line = raw.rstrip(b"\r\n")
        if line.startswith(b"  ") and not line.startswith(b"   "):
            if pending or not line.endswith(b":") or len(line) <= 3:
                raise ValueError("invalid or incomplete profile record: %r" % line)
            pending = line[2:-1]
        elif line.lstrip().startswith(b"Function count:"):
            value = line.partition(b":")[2].strip()
            if not pending or pending in counts or not value.isdigit():
                raise ValueError("duplicate or invalid profile count: %r" % pending)
            counts[pending] = int(value)
            pending = None
        elif line.startswith(b"Functions shown:"):
            shown = int(line.partition(b":")[2])
    if pending or shown != len(counts) or not any(LIFTED.fullmatch(key) for key in counts):
        raise ValueError("empty, incomplete or unrecognised llvm-profdata listing")
    return counts


def load_profile():
    with subprocess.Popen([str(PROFDATA_BIN), "show", "--all-functions", str(PROFDATA)],
                          stdout=subprocess.PIPE) as proc:
        try:
            counts = parse_profile(proc.stdout)
        finally:
            proc.stdout.close()
        if proc.wait():
            raise ValueError("llvm-profdata show failed")
    return counts


# Splice continued physical lines before recognizing comments, literals or directives.
def logical_lines(source):
    physical = enumerate(source, 1)
    for number, raw in physical:
        if not raw.rstrip(b"\r\n").endswith(b"\\"):
            yield number, raw, raw
            continue
        parts = [raw]
        while parts[-1].rstrip(b"\r\n").endswith(b"\\"):
            continuation = next(physical, None)
            if continuation is None:
                raise ValueError("unterminated line continuation")
            parts.append(continuation[1])
        original = b"".join(parts)
        yield number, original, re.sub(rb"\\\r?\n", b"", original)


TOKENS = re.compile(rb"""/\*.*?(?:\*/|$)|//.*|"(?:\\.|[^"\\])*"| '(?:\\.|[^'\\])*' | ["']""", re.X)


def mask(code, in_comment):
    if in_comment:
        end = code.find(b"*/")
        if end < 0:
            return b"", True
        code = b" " + code[end + 2:]
    in_comment = False

    def replace(match):
        nonlocal in_comment
        token = match[0]
        if token in (b'"', b"'"):
            raise ValueError("unterminated C literal")
        if token.startswith(b"/*"):
            in_comment = not token.endswith(b"*/") or len(token) < 4
        return b" " if token.startswith(b"/") else b"0"

    return TOKENS.sub(replace, code).strip(), in_comment


def transform(src, dst, profile):
    names = set()
    new = existing = missing = depth = 0
    pending = in_comment = False
    with src.open("rb") as source, dst.open("wb") as output:
        for number, raw, logical in logical_lines(source):
            code, in_comment = mask(logical.rstrip(b"\r\n"), in_comment)
            if code.startswith(b"#"):
                if not re.match(rb"#\s*(?:define|include)\b", code) or pending:
                    raise ValueError(f"{src}:{number}: unexpected preprocessor directive")
            elif code:
                if pending:
                    if code != b"{":
                        raise ValueError(f"{src}:{number}: expected opening brace")
                    pending = False
                    depth = 1
                elif depth:
                    depth += code.count(b"{") - code.count(b"}")
                    if depth < 0 or (depth == 0 and code != b"}"):
                        raise ValueError(f"{src}:{number}: unexpected end of function")
                elif SIGNATURE.fullmatch(code):
                    signature = SIGNATURE.fullmatch(raw.rstrip(b"\r\n"))
                    if not signature:
                        raise ValueError(f"{src}:{number}: unexpected signature formatting")
                    prefix, name = signature.groups()
                    if name in names:
                        raise ValueError(f"{src}:{number}: duplicate definition {name!r}")
                    names.add(name)
                    pending = True
                    if name not in profile:
                        missing += 1
                    if prefix:
                        existing += 1
                    elif profile.get(name) == 0:
                        output.write(PREFIX)
                        new += 1
                elif code.endswith(b";") and b"{" not in code and b"}" not in code:
                    pass  # File-scope declarations, including prototypes.
                elif not (code.startswith(b"static inline ") and code.endswith(b"}")
                          and code.count(b"{") == code.count(b"}") == 1
                          and not LIFTED.search(code)):
                    raise ValueError(f"{src}:{number}: unexpected file-scope syntax {code[:100]!r}")
            output.write(raw)
    if in_comment or pending or depth or len(names) != EXPECTED_DEFS:
        raise ValueError(f"{src}: incomplete unit or wrong definition count ({len(names)}/{EXPECTED_DEFS})")
    return new, existing, missing


def main(argv):
    if len(argv) < 4:
        raise ValueError("usage: size_pass_B.py INPUT_DIR OUTPUT_DIR UNIT [UNIT ...]")
    src_dir, dst_dir = map(Path, argv[1:3])
    files = []
    for token in argv[3:]:
        unit = re.fullmatch(r"(?:recomp_funcs_)?([0-9]{4})(?:\.c)?", token)
        if not unit:
            raise ValueError(f"invalid unit: {token}")
        filename = f"recomp_funcs_{unit[1]}.c"
        if filename in files or not (src_dir / filename).is_file():
            raise ValueError(f"duplicate or missing unit: {filename}")
        files.append(filename)
    profile = load_profile()
    dst_dir.mkdir(parents=True, exist_ok=True)
    totals = [0, 0, 0]
    with TemporaryDirectory(dir=dst_dir) as temp:
        stage = Path(temp)
        for filename in files:
            stats = transform(src_dir / filename, stage / filename, profile)
            totals = [a + b for a, b in zip(totals, stats)]
            print(f"{filename} new={stats[0]} existing={stats[1]} missing={stats[2]}")
        for filename in files:
            candidate, target = stage / filename, dst_dir / filename
            if not target.is_file() or not filecmp.cmp(candidate, target, shallow=False):
                candidate.replace(target)
    print(f"SIZE_PASS_B units={len(files)} new={totals[0]} existing={totals[1]} missing={totals[2]}")


if __name__ == "__main__":
    try:
        main(sys.argv)
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
