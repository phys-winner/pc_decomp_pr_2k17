"""Compile the Prey host and edition libraries, and pack a NativeActivity APK.

Game paks stay on device storage. This script never talks to adb.
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GPU_RUNTIME = Path(os.environ.get("PREY_GPU_RUNTIME", str(ROOT / "build/gpu-runtime/runtime")))
OUT = ROOT / "build" / "android"
# The lifted objects of tools/compile_lifted.py (default: the localflags --restrict shape).
OBJECTS = Path(os.environ.get("PREY_LIFTED_OBJECTS", str(ROOT / "build" / "arm64" / "objects-lfr")))
WHIPLASH_OBJECTS = Path(os.environ.get("PREY_WHIPLASH_OBJECTS", str(ROOT / "build/arm64/objects-whiplash")))
LOCAL = Path(os.environ["LOCALAPPDATA"])
SDK = Path(os.environ.get("ANDROID_SDK", LOCAL / "Android" / "Sdk"))
PINNED_NDK = SDK / "ndk" / "27.2.12479018"
LLVM_BIN = Path("toolchains/llvm/prebuilt/windows-x86_64/bin")
# Shipped as xz in assets/native unless PREY_GAME_XZ=0 (tools/native_xz.py, GameLibrary.java).
GAME_LIBRARIES = ("libprey_game_base.so", "libprey_game_whiplash.so")


def newest(directory: Path) -> Path:
    kids = [p for p in directory.iterdir() if p.is_dir()]
    if not kids:
        raise SystemExit(f"empty directory: {directory}")
    return sorted(kids, key=lambda p: p.name)[-1]


def clang_bin() -> Path:
    ndk = PINNED_NDK if PINNED_NDK.is_dir() else newest(PINNED_NDK.parent)
    return ndk / LLVM_BIN


def run(cmd, cwd=None):
    result = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        tail = ((result.stdout or "") + (result.stderr or ""))[-6000:]
        raise SystemExit(f"FAIL {' '.join(map(str, cmd[:6]))}\n{tail}")
    return result


def prepare_qa_manifest(manifest):
    if os.environ.get("PREY_QA_GWP_ASAN", "0") == "1":
        manifest = Path(manifest)
        text = manifest.read_text(encoding="utf-8")
        if 'android:gwpAsanMode=' in text:
            import re
            text = re.sub(r'android:gwpAsanMode="[^"]*"', 'android:gwpAsanMode="always"', text)
        else:
            text = text.replace("<application", '<application android:gwpAsanMode="always"', 1)
        manifest.write_text(text, encoding="utf-8")
        print("PREY_QA_GWP_ASAN always (host heap only; guest arena uninstrumented)", flush=True)


def project_dlsym_names():
    names = set()
    for path in (ROOT / "android").rglob("*"):
        if path.suffix in {".c", ".cpp", ".h", ".inc"}:
            names.update(re.findall(r'\bdlsym\s*\(\s*[^,]+,\s*"([^"]+)"',
                                    path.read_text(encoding="utf-8")))
    return names


def require_exports(library, defined, exported, references):
    missing = (defined & references) - exported
    if missing:
        raise SystemExit(f"Hidden project ABI in {library}: " + ", ".join(sorted(missing)))


def prepare_apk_library(source: Path, stage: Path, strip: bool) -> Path:
    symbols = OUT / "symbols" / source.name
    symbols.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, symbols)

    llvm = PINNED_NDK / LLVM_BIN
    notes = run([str(llvm / "llvm-readelf.exe"), "-n", str(symbols)]).stdout
    build_id = next((line.split("Build ID:", 1)[1].strip()
                     for line in notes.splitlines() if "Build ID:" in line), "missing")
    with symbols.open("rb") as elf:
        sha256 = hashlib.file_digest(elf, "sha256").hexdigest()

    packaged = symbols
    if strip:
        packaged = stage / source.name
        run([str(llvm / "llvm-strip.exe"), "--strip-all", "-o", str(packaged), str(symbols)])
    print(f"APK_LIB {source.name} build_id={build_id} sha256={sha256} "
          f"unstripped_bytes={symbols.stat().st_size} packaged_bytes={packaged.stat().st_size}", flush=True)
    return packaged


def stamp_ok(obj: Path, digest: str) -> bool:
    stamp = obj.with_suffix(".stamp")
    return obj.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest


def compile_one(clang: Path, clangxx: Path, flags, src: Path, obj: Path):
    compiler = clangxx if src.suffix == ".cpp" else clang
    obj.parent.mkdir(parents=True, exist_ok=True)
    # Sibling .inc/.h files are part of the unit: bridge.cpp includes bridge_dispatch.inc, and a
    # stamp over the .cpp alone kept a stale bridge.o after an .inc-only edit (gate105).
    source = src.read_bytes()
    sha = hashlib.sha256(source + "\0".join(flags).encode("utf-8"))
    for dep in sorted(list(src.parent.glob("*.inc")) + list(src.parent.glob("*.h"))):
        sha.update(dep.name.encode("utf-8") + b"\0" + dep.read_bytes())
    if src.parent == ROOT / "android/editions" and src.name in ("base.c", "whiplash.c"):
        generated = ROOT / "generated" / ("preydll" if src.stem == "base" else "whiplash")
        for name in ("recomp_hosted.h", "recomp_dispatch.h"):
            sha.update(name.encode("utf-8") + b"\0" + (generated / name).read_bytes())
    if src.name == "win64.c":
        sha.update((ROOT / "android/editions/base_addresses.inc").read_bytes())
        sha.update((ROOT / "android/editions/base_offsets.inc").read_bytes())
    if src.name == "base_native.c":
        sha.update((ROOT / "android/host/prey_native.c").read_bytes())
        sha.update((ROOT / "android/host/prey_edition.h").read_bytes())
        for dep in sorted((ROOT / "android/host").glob("*.inc")):
            sha.update(dep.name.encode() + dep.read_bytes())
    if b'"prey_edition.h"' in source and src.parent != ROOT / "android/host":
        sha.update((ROOT / "android/host/prey_edition.h").read_bytes())
    if b'"../vulkan/rdvk_memory.h"' in source:
        sha.update((ROOT / "android/vulkan/rdvk_memory.h").read_bytes())
    if b'"../vulkan/ui_scale.h"' in source or src.name == "prey_ui_glyph.c":
        sha.update((ROOT / "android/vulkan/ui_scale.h").read_bytes())
    # The runtime headers too: gate108 linked a prey_switch_blocks.o built against an older cpu64.h.
    for dep in sorted((ROOT / "native" / "runtime64").glob("*.h")):
        sha.update(b"runtime64/" + dep.name.encode("utf-8") + b"\0" + dep.read_bytes())
    for name in ('cpu64_instructions.h','cpu64_avx.h','cpu64_sse_arith.h','cpu64_control.h'):
        if ('instructions/'+name).encode() in source or (name=='cpu64_instructions.h' and b'instructions/cpu64_sse_arith.h' in source):
            sha.update(name.encode()+b'\0'+(ROOT/'native/runtime64/instructions'/name).read_bytes())
    digest = sha.hexdigest()
    if stamp_ok(obj, digest):
        return src.name, "reused", ""
    tmp = obj.with_suffix(".tmp.o")
    result = subprocess.run([str(compiler), *flags, "-c", str(src), "-o", str(tmp)], capture_output=True, text=True)
    if result.returncode:
        tmp.unlink(missing_ok=True)
        return src.name, "failed", ((result.stderr or "") + (result.stdout or ""))[-4000:]
    tmp.replace(obj)
    obj.with_suffix(".stamp").write_text(digest + "\n", encoding="utf-8")
    return src.name, "compiled", ""


def compile_all(clang, clangxx, jobs, items):
    failed = 0
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(compile_one, clang, clangxx, flags, src, obj) for flags, src, obj in items]
        for future in as_completed(futures):
            name, status, diagnostic = future.result()
            if status == "failed":
                failed += 1
                print(f"COMPILE_FAIL {name}\n{diagnostic}", flush=True)
    if failed:
        raise SystemExit(f"COMPILE_FAIL count={failed}")
    print(f"COMPILE_OK units={len(items)}", flush=True)


def hook_environment(name, objects):
    from prey_editions import edition
    selected = edition(name)
    env = {k: v for k, v in os.environ.items() if not k.startswith("PREY_LIFTED_")}
    env.update(PREY_EDITION=name, PREY_LIFTED_SOURCES=str(selected["restricted"]),
               PREY_LIFTED_OBJECTS=str(objects), PREY_LIFTED_EXTRA_FLAGS="")
    return env


def find_java() -> Path:
    names = []
    for env in ("JAVA_HOME",):
        if os.environ.get(env):
            names.append(Path(os.environ[env]) / "bin" / "java.exe")
    names.append(Path(r"c:\Portable\jdk-24.0.1") / "bin" / "java.exe")
    for candidate in names:
        if candidate.is_file():
            return candidate
    found = shutil.which("java")
    if found:
        return Path(found)
    raise SystemExit("java not found")


def launcher_root() -> Path:
    """The shared launcher base: PORT_LAUNCHER, android/launcher, ../launcher, then the series folder."""
    for candidate in (os.environ.get("PORT_LAUNCHER"), ROOT / "android" / "launcher"):
        if candidate and (Path(candidate) / "tools" / "launcher.py").is_file():
            return Path(candidate)
    raise SystemExit("launcher base not found (set PORT_LAUNCHER)")


def pack_dex(java: Path, platform: Path, build_tools: Path, sources) -> Path:
    """GameActivity, Pointer and the launcher base's Java sources (rendered into this package)."""
    classes = OUT / "java-classes"
    dex_dir = OUT / "java-dex"
    for folder in (classes, dex_dir):
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir(parents=True)
    argfile = OUT / "javac-sources.txt"
    argfile.write_text("\n".join('"%s"' % Path(s).as_posix() for s in sources) + "\n", encoding="utf-8")
    run([str(java.parent / "javac.exe"), "--release", "8", "-encoding", "UTF-8", "-nowarn",
         "-classpath", str(platform), "-d", str(classes), "@" + str(argfile)])
    class_files = sorted(str(path) for path in classes.rglob("*.class"))
    d8_args = OUT / "d8-classes.txt"
    # d8 reads one argument per line and does not strip quotes.
    if any(" " in p for p in class_files):
        raise SystemExit("d8 argument file: class paths must not contain spaces")
    d8_args.write_text("\n".join(Path(p).as_posix() for p in class_files) + "\n", encoding="utf-8")
    run([str(java), "-cp", str(build_tools / "lib" / "d8.jar"), "com.android.tools.r8.D8",
         "--min-api", "30", "--lib", str(platform), "--output", str(dex_dir), "@" + str(d8_args)])
    dex = dex_dir / "classes.dex"
    if not dex.is_file():
        raise SystemExit("classes.dex missing")
    print(f"DEX_OK bytes={dex.stat().st_size} classes={len(class_files)}", flush=True)
    return dex


def main():
    llvm = clang_bin()
    clang = llvm / "clang.exe"
    clangxx = llvm / "clang++.exe"
    if not clang.is_file():
        raise SystemExit(f"clang missing: {clang}")
    if not any(OBJECTS.glob("*.o")):
        raise SystemExit(f"lifted objects missing: {OBJECTS}")
    checksum = ROOT / "android" / "host" / "dxbc_checksum.inc"
    if not checksum.exists():
        raise SystemExit(f"Required host source missing: {checksum}")
    ndk = llvm.parents[4]
    glue_src = ndk / "sources" / "android" / "native_app_glue" / "android_native_app_glue.c"
    # The launcher base: bootstrap.c loads Turnip/PanVK with its probe's loader and identity checks.
    launcher = launcher_root()
    base_c = [
        "--target=aarch64-linux-android30", "-O2", "-std=c11", "-fPIC",
        "-ffunction-sections", "-fdata-sections", "-fno-strict-aliasing", "-fwrapv",
        "-ffp-contract=off", "-fno-math-errno", "-D_GNU_SOURCE", "-w",
    ]
    host_flags = base_c + [
        "-I" + str(ROOT / "generated" / "preydll"),
        "-I" + str(ROOT / "android" / "host"),
        "-I" + str(ROOT / "android" / "app"),
        "-I" + str(ROOT / "android" / "steam"),
        "-I" + str(ROOT / "native" / "runtime64"),
        "-I" + str(launcher / "native" / "replacements"),
        "-I" + str(launcher / "native"),
    ]
    msvcp_flags = base_c + [
        "-fvisibility=hidden",
        "-I" + str(ROOT / "generated" / "dependencies" / "msvcp140" / "recomp"),
        "-I" + str(ROOT / "native" / "runtime64"),
    ]
    app_flags = base_c + [
        "-I" + str(glue_src.parent),
        "-I" + str(ROOT / "android" / "app"),
        "-I" + str(ROOT / "android" / "host"),
        "-I" + str(ROOT / "native" / "runtime64"),
    ]
    edition_sources = {
        "base_native.c", "prey_extra_lifted.c", "prey_key_cases.c", "prey_switch_blocks.c",
        "prey_char_case.c", "prey_menu_jump.c", "prey_aea_table.c", "prey_bb0f.c",
        "prey_c88cb.c", "prey_de257.c", "prey_de748.c",
        "prey_kind_tails.c", "prey_variant_tails.c", "prey_render_tails.c", "prey_search_tails.c",
    }
    # Reviewed generated android/editions/whiplash*.c/.inc are packaging inputs.
    # Regeneration is a separate, explicit tools/whiplash_descriptor.py operation.
    expected_whiplash = len(list((ROOT / "generated/whiplash").glob("recomp_funcs_*.c")))
    found_whiplash = len(list(WHIPLASH_OBJECTS.glob("recomp_funcs_*.o")))
    if found_whiplash != expected_whiplash:
        raise SystemExit(
            "Whiplash objects incomplete: %d objects, %d units; compile PREY_EDITION=whiplash first"
            % (found_whiplash, expected_whiplash))
    items = []
    items.append((host_flags, launcher / "native" / "zipmount.c", OUT / "host" / "zipmount.o"))
    # Orphan callbacks lifted from the player's base PreyDll.dll. Not a published source.
    sys.path.insert(0, str(ROOT / "tools"))
    from lift_extras import ensure as ensure_extra_lifted
    extra_lifted = ensure_extra_lifted()
    items.append((host_flags + ["-fvisibility=hidden"], extra_lifted, OUT / "host" / "prey_extra_lifted.o"))
    for src in sorted((ROOT / "android" / "host").glob("*.c")):
        # prey_switch_blocks.c hosts the occlusion paint repairs (0x18023B510/0x18023C080) and their
        # self-test: it reads the grid through the far-Z guard, like lifted unit 0041.
        flags = host_flags + ["-DPREY_ZBUF_GUARD=1"] if src.name == "prey_switch_blocks.c" else host_flags
        if src.name in edition_sources:
            flags = flags + ["-fvisibility=hidden"]
        items.append((flags, src, OUT / "host" / (src.stem + ".o")))
    for src in sorted((ROOT / "android" / "steam").glob("*.c")):
        items.append((host_flags, src, OUT / "steam" / (src.stem + ".o")))
    # Runtime side of the native Vulkan renderer (the library itself: tools/build_rdvk.py).
    for src in sorted((ROOT / "android" / "vulkan").glob("*.c")):
        items.append((host_flags + ["-I" + str(ROOT / "android" / "vulkan")], src, OUT / "vulkan" / (src.stem + ".o")))
    items.append((host_flags, ROOT / "native/runtime64/eh64.c", OUT / "runtime/eh64.o"))
    items.append((host_flags, ROOT / "native/runtime64/instructions/cpu64_avx.c", OUT / "runtime/cpu64_avx.o"))
    items.append((host_flags + ["-fvisibility=hidden"], ROOT / "android/editions/base.c", OUT / "editions/base.o"))
    items.append((host_flags + ["-fvisibility=hidden"], ROOT / "android/editions/base_native.c", OUT / "editions/base_native.o"))
    whiplash_flags = [f for f in host_flags if f != "-I" + str(ROOT / "generated/preydll")]
    whiplash_flags += ["-I" + str(ROOT / "generated/whiplash"), "-fvisibility=hidden"]
    whiplash_item = (whiplash_flags, ROOT / "android/editions/whiplash.c", OUT / "editions/whiplash.o")
    items.append(whiplash_item)
    # The PGO writer belongs to each library with lifted counters (inert without instrumentation).
    profile_item = (host_flags + ["-fvisibility=hidden"], ROOT / "android/editions/profile.c", OUT / "editions/profile.o")
    items.append(profile_item)
    msvcp = ROOT / "generated" / "dependencies" / "msvcp140" / "recomp"
    for src in sorted(msvcp.glob("*.c")):
        items.append((msvcp_flags, src, OUT / "msvcp" / (src.stem + ".o")))
    # The game's bink2w64.dll lifted by tools/lift_bink.py (android/host/prey_bink.c maps the player's copy).
    bink = ROOT / "generated" / "dependencies" / "bink2w64" / "recomp"
    bink_flags = base_c + ["-I" + str(bink), "-I" + str(ROOT / "native" / "runtime64")]
    from optimize_bink import prepare_bink
    bink_flags += ["-O3", "-mno-outline", "-mllvm", "-capture-tracking-max-uses-to-explore=1000000"]
    for src in prepare_bink(bink, OUT / "bink-src"):
        items.append((bink_flags, src, OUT / "bink" / (src.stem + ".o")))
    items.append((app_flags, ROOT / "android" / "app" / "app.c", OUT / "app.o"))
    # Publish the activity's AAssetManager to the dynamically loaded shader library.
    items.append((app_flags, ROOT / "android/vulkan/lib/shader_assets.c", OUT / "shader_assets.o"))
    items.append((app_flags + ["-Dandroid_main=prey_shader_app_main"], glue_src, OUT / "glue.o"))
    # PREY_BUILD_JOBS limits the compile jobs (the PC is shared during the port sync sessions).
    jobs = int(os.environ.get("PREY_BUILD_JOBS", "0")) or max(1, (os.cpu_count() or 4) - 2)
    print(run([sys.executable, "-X", "utf8", "-B", str(ROOT / "tools" / "build_rdvk.py"), "lib", "--jobs", str(jobs)]).stdout.strip(), flush=True)
    # The launcher's texture cache converter (android/texcache; PreyTextures.java loads it).
    print(run([sys.executable, "-X", "utf8", "-B", str(ROOT / "tools" / "build_texconv.py"), "android", "--jobs", str(jobs)]).stdout.strip(), flush=True)
    compile_all(clang, clangxx, jobs, items)

    # The texture cache's mip limit lives in one lifted unit (tools/texcache_hook.py): link <objects>-tex.
    # This hook belongs to the base edition even if the caller just compiled
    # Whiplash in the same shell and still has PREY_EDITION=whiplash set.
    subprocess.run([sys.executable, "-X", "utf8", "-B", str(ROOT / "tools/texcache_hook.py"),
                    "--base", str(OBJECTS)], env=hook_environment("base", OBJECTS), check=True)
    lifted = sorted((OBJECTS.parent / (OBJECTS.name if OBJECTS.name.endswith("-tex") else OBJECTS.name + "-tex")).glob("*.o"))
    # eh64 is common runtime support, not an edition-specific generated object.
    game_objs = [p for p in lifted if p.name != "eh64.o"]
    hook_env = hook_environment("whiplash", WHIPLASH_OBJECTS)
    subprocess.run([sys.executable, "-X", "utf8", "-B", str(ROOT / "tools/texcache_hook.py"),
                    "--base", str(WHIPLASH_OBJECTS)], env=hook_env, check=True)
    whiplash_hooked = WHIPLASH_OBJECTS.parent / (WHIPLASH_OBJECTS.name + "-tex")
    whiplash_objs = [p for p in sorted(whiplash_hooked.glob("*.o")) if p.name != "eh64.o"]
    common_objs = []
    for _, src, obj in items:
        if src == profile_item[1]:
            game_objs.append(obj)
            whiplash_objs.append(obj)
        elif src == whiplash_item[1]:
            whiplash_objs.append(obj)
        elif src.name in edition_sources or src == ROOT / "android/editions/base.c":
            game_objs.append(obj)
        else:
            common_objs.append(obj)
    so = OUT / "libprey_common.so"
    game_so = OUT / "libprey_game_base.so"
    relr_flags = ["-Wl,--pack-dyn-relocs=android+relr"] if os.environ.get("PREY_RELR", "1") != "0" else []
    # One drain for all native STOPs, including aborts in the two edition DSOs.
    log_exits = ("_Exit", "_exit", "exit", "abort")
    link_flags = [
        str(clangxx), "--target=aarch64-linux-android30", "-shared", "-fPIC", "-static-libstdc++",
        *("-Wl,--wrap=" + name for name in log_exits),
        "-Wl,-z,max-page-size=16384", "-Wl,--gc-sections", "-Wl,--build-id=sha1",
        "-Wl,-O2", "-Wl,-Bsymbolic-functions", "-Wl,--no-undefined", *relr_flags,
    ] + os.environ.get("PREY_LINK_EXTRA_FLAGS", "").split()
    system_libs = ["-landroid", "-llog", "-lnativewindow", "-laaudio", "-ldl", "-lm", "-lz"]

    def symbol_names(objects, option):
        # Response files avoid the Windows command-line length limit.
        args = OUT / ("nm-" + option.strip("-") + ".rsp")
        args.write_text("\n".join('"%s"' % p.as_posix() for p in objects), encoding="utf-8")
        output = run([str(llvm / "llvm-nm.exe"), "--extern-only", option, "--format=posix", "@" + str(args)]).stdout
        return {parts[0] for line in output.splitlines()
                if len(parts := line.split()) >= 2 and len(parts[1]) == 1}

    # Export the actual lifted->host ABI plus Android/JNI and renderer dlsym hooks.
    # All other common definitions are local, while -Bsymbolic binds internal calls.
    common_defined = symbol_names(common_objs, "--defined-only")
    peer_libraries = [OUT / "rdvk/libprey_rdvk.so", OUT / "texconv/libprey_texconv.so"]
    game_undefined = symbol_names(game_objs + whiplash_objs + peer_libraries, "--undefined-only")
    dlsym_names = project_dlsym_names()
    common_exports = common_defined & game_undefined
    common_exports |= {"__wrap_" + name for name in log_exits} | {"prey_log_drain"}
    common_exports |= {s for s in common_defined if s.startswith("Java_")}
    common_exports |= {"ANativeActivity_onCreate", "prey_shader_asset_manager",
                       "frostpunk_dxvk_upscaler", "fp_data_stat", "prey_android_screenshot",
                       "prey_sched_native_worker", "prey_sched_frame_target"}
    common_exports |= common_defined & dlsym_names
    if missing := common_exports - common_defined:
        raise SystemExit("Missing common ABI definitions: " + ", ".join(sorted(missing)))
    common_map = OUT / "common.exports"
    common_map.write_text("{ global:\n" + "".join("  " + s + ";\n" for s in sorted(common_exports)) +
                          "local: *; };\n", encoding="utf-8")
    game_map = OUT / "game-base.exports"
    game_map.write_text("{ global: prey_edition_get; local: *; };\n", encoding="utf-8")

    def link_library(objects, output, extra):
        rsp = OUT / (output.stem + ".rsp")
        rsp.write_text("\n".join(f'"{p.as_posix()}"' for p in objects) + "\n", encoding="utf-8")
        cmd = link_flags + ["-Wl,-soname," + output.name, "@" + str(rsp)] + extra + system_libs + ["-o", str(output)]
        print("LINK_START " + output.name, flush=True)
        result = subprocess.run(cmd, capture_output=True, text=True)
        if result.returncode:
            diagnostic = (result.stderr or "") + (result.stdout or "")
            (OUT / (output.stem + "-link-fail.log")).write_text(diagnostic, encoding="utf-8")
            raise SystemExit("LINK_FAIL " + output.name + "\n" + diagnostic[-6000:])
        print(f"LINK_OK {output.name} bytes={output.stat().st_size}", flush=True)

    link_library(common_objs, so, ["-Wl,-z,global", "-Wl,-u,ANativeActivity_onCreate",
                                  "-Wl,--version-script=" + str(common_map)])
    # The wrappers live in the edition; the common fallback gets the unwrapped body
    # from the descriptor. Existing PGO lifted objects are preserved byte-for-byte.
    # android/editions/native_hot_addresses.inc: (slot, base address, whiplash address).
    hot_entries = re.findall(r"^PREY_HOT_ENTRY\(\d+, ([0-9A-F]{12}), ([0-9A-F]{12})\)",
                             (ROOT / "android/editions/native_hot_addresses.inc").read_text(), re.M)
    if not hot_entries:
        raise SystemExit("native_hot_addresses.inc has no PREY_HOT_ENTRY rows")
    base_hot, whiplash_hot = (["-Wl,--wrap=L_" + row[i] for row in hot_entries] for i in (0, 1))
    link_library(game_objs, game_so, base_hot + ["-Wl,--wrap=L_0001818F95E0", "-Wl,--wrap=L_0001818482E0", "-Wl,--wrap=L_000181848140", "-Wl,--wrap=L_000180DBD830", "-Wl,--wrap=L_000180E8C770", "-Wl,--wrap=L_0001818AB710", "-Wl,--wrap=L_000180E68A40", "-Wl,--wrap=L_0001819E2FC0",
                                     "-Wl,--version-script=" + str(game_map), str(so)])
    whiplash_so = OUT / "libprey_game_whiplash.so"
    link_library(whiplash_objs, whiplash_so, whiplash_hot + ["-Wl,--wrap=L_000181A28B80", "-Wl,--wrap=L_0001819775A0", "-Wl,--wrap=L_000181977400", "-Wl,--wrap=L_000180DDC550", "-Wl,--wrap=L_000180EAA7F0", "-Wl,--wrap=L_0001819DAD10", "-Wl,--wrap=L_0001810A5E00", "-Wl,--wrap=L_000181B81520",
                                             "-Wl,--wrap=L_000181B12030", "-Wl,--wrap=L_000181B51FF0", "-Wl,--wrap=L_000180E86800", "-Wl,--version-script=" + str(game_map), str(so)])
    for library in (so, game_so, whiplash_so):
        dyn = run([str(llvm / "llvm-nm.exe"), "--dynamic", "--defined-only", "--format=posix", str(library)]).stdout
        count = sum(len(line.split()) >= 2 for line in dyn.splitlines())
        print(f"LIB_EXPORTS {library.name} count={count}", flush=True)
        names = {line.split()[0] for line in dyn.splitlines() if len(line.split()) >= 2}
        if library == so:
            require_exports(library.name, common_defined, names, game_undefined | dlsym_names | common_exports)
        if library in (game_so, whiplash_so) and names != {"prey_edition_get"}:
            raise SystemExit("unexpected edition library exports")
        dynamic = run([str(llvm / "llvm-readelf.exe"), "-d", str(library)]).stdout
        if library in (game_so, whiplash_so) and "[libprey_common.so]" not in dynamic:
            raise SystemExit("edition library must depend on libprey_common.so")
        if library == so and "libprey_game_" in dynamic:
            raise SystemExit("common library must not depend on an edition")
    # Inspect the full symbol table, not just exports: hidden lifted bodies must
    # never accidentally become part of the shared common library.
    if any(s.startswith(("L_00018", "R_00018")) for s in symbol_names([so], "--defined-only")):
        raise SystemExit("PreyDll lifted body found in common library")
    print("EDITION_LINK_OK common_has_no_game_bodies=1 game_needs_common=1", flush=True)

    build_tools = newest(SDK / "build-tools")
    platform = newest(SDK / "platforms") / "android.jar"
    java = find_java()
    keytool = java.parent / "keytool.exe"
    unsigned = OUT / "unsigned.apk"
    aligned = OUT / "aligned.apk"
    apk = OUT / "prey.apk"
    if unsigned.exists():
        unsigned.unlink()
    # The launcher base: the home-screen entry with game files, renderer choice and the probe.
    sys.path.insert(0, str(launcher / "tools"))
    import launcher as port_launcher
    stage = OUT / "launcher-stage"
    prepared = port_launcher.prepare(ROOT / "android" / "port.json", ROOT / "android" / "app" / "AndroidManifest.xml", stage)
    print(f"LAUNCHER_OK base={launcher} package={prepared['package']} sources={len(prepared['sources'])}", flush=True)
    # License texts of what the APK carries; the launcher lists assets/licenses on its own.
    purple_runtime = GPU_RUNTIME
    purple_driver = purple_runtime / "vulkan.ad07xx.so"
    purple_sha = "1d80dfa019659b008e4669311db5b1e4a02af59ff1d5458a98e2f5fe18ed013b"
    if not purple_driver.is_file() or hashlib.sha256(purple_driver.read_bytes()).hexdigest() != purple_sha:
        raise SystemExit("Pinned Mr.Purple Turnip missing or changed; supply PREY_GPU_RUNTIME (see readme.md)")
    turnip_licenses = purple_runtime / "licenses"
    notices = {
        "Prey-port.GPL-3.0.txt": ROOT / "LICENSE",
        "Prey-port.NOTICE.txt": ROOT / "NOTICE",
        "Prey-port.THIRD_PARTY_NOTICES.md": ROOT / "THIRD_PARTY_NOTICES.md",
        "pcrecomp-runtime.MIT.txt": ROOT / "native" / "runtime64" / "LICENSE",
        "FSR1.MIT.txt": ROOT / "licenses" / "FSR1.txt",
        "SGSR1.BSD-3-Clause.txt": ROOT / "licenses" / "SGSR1.BSD-3-Clause.txt",
        "bcdec.txt": ROOT / "third_party" / "bcdec" / "LICENSE",
        # astcenc (ARM-software/astc-encoder baff485b, Apache-2.0): the texture cache converter and the
        # renderer's encoder for cache misses.
        "astcenc.Apache-2.0.txt": ROOT / "third_party" / "astcenc" / "LICENSE.txt",
        "meshoptimizer.txt": ROOT / "third_party" / "meshoptimizer" / "LICENSE.md",
        "Mesa-MIT.txt": ROOT / "licenses" / "Mesa-MIT.txt",
        "Turnip-LICENSE-NOTE.txt": turnip_licenses / "Turnip-LICENSE-NOTE.txt",
        "adrenotools.BSD-2-Clause.txt": turnip_licenses / "adrenotools.BSD-2-Clause.txt",
        "linkernsbypass.BSD-2-Clause.txt": turnip_licenses / "linkernsbypass.BSD-2-Clause.txt",
        # XZ Embedded (0BSD): libpreyxz.so, the unpacker of the xz edition libraries.
        "xz-embedded.0BSD.txt": ROOT / "third_party" / "xz-embedded" / "COPYING",
    }
    # Mesa PanVK for Mali (mode vulkan-panvk): the one shared reference build of the launcher base,
    # pinned by its MANIFEST.json (owner's decision of 24 Nov 2026).
    panvk_dir = launcher / "drivers" / "panvk"
    panvk_manifest = json.loads((panvk_dir / "MANIFEST.json").read_text(encoding="utf-8"))
    panvk_driver = panvk_dir / panvk_manifest["library"]["file"]
    panvk_sha = panvk_manifest["library"]["sha256"]
    if not panvk_driver.is_file() or hashlib.sha256(panvk_driver.read_bytes()).hexdigest() != panvk_sha:
        raise SystemExit(f"PanVK reference missing or not the manifest's {panvk_sha}: {panvk_driver}")
    panvk_notice = panvk_dir / panvk_manifest["licence"]["file"]
    if hashlib.sha256(panvk_notice.read_bytes()).hexdigest() != panvk_manifest["licence"]["sha256"]:
        raise SystemExit("PanVK NOTICE.txt differs from its manifest")
    notices["Mesa-PanVK-NOTICE.txt"] = panvk_notice
    if os.environ.get("PREY_SHADER_PROFILE") == "mods":
        notices["DXVK.txt"] = ROOT / "third_party" / "dxvk" / "LICENSE"
    shaderlib = ROOT / "build/shader-offline/rdvk-shaderlib.bin"
    # Only driver pipeline cache and pipeline warm list are copied into private files.
    for seed in ("rdvk-pipeline-cache.bin", "rdvk-pipeline-warm.bin"):
        source = ROOT / "build" / "shader-seed" / seed
        if source.is_file():
            shutil.copyfile(source, Path(prepared["assets"]) / seed)
            print(f"SHADER_SEED {seed} bytes={source.stat().st_size}", flush=True)
    from shader_seed import priority_assets
    priority_assets(Path(prepared["assets"]))
    notice_dir = Path(prepared["assets"]) / "licenses"
    notice_dir.mkdir(parents=True, exist_ok=True)
    for name, source in notices.items():
        if not source.is_file():
            raise SystemExit(f"license text missing: {source}")
        shutil.copyfile(source, notice_dir / name)
    print(f"LICENSES_OK n={len(notices)}", flush=True)
    prepare_qa_manifest(prepared["manifest"])
    app_dir = ROOT / "android" / "app"
    dex = pack_dex(java, platform, build_tools,
                   sorted(app_dir.glob("*.java")) + [Path(p) for p in prepared["sources"]])
    resources = stage / "resources.zip"
    if resources.exists():
        resources.unlink()
    run([str(build_tools / "aapt2.exe"), "compile", "--dir", str(app_dir / "res"), "-o", str(resources)])
    run([str(build_tools / "aapt2.exe"), "link", "-I", str(platform),
         "--manifest", str(prepared["manifest"]), "-A", str(prepared["assets"]),
         str(resources), "-o", str(unsigned)])
    # The environment's ANDROID_NDK_HOME points at an old NDK 16; the probe uses the port's NDK.
    probe = port_launcher.build_probe(stage / "probe", prepared["package"], ndk=clang_bin().parents[4]) \
        if prepared["probe"] else None
    prey_libs = {
        "libprey_common.so": so,
        "libprey_game_base.so": game_so,
        "libprey_game_whiplash.so": whiplash_so,
        "libprey_rdvk.so": OUT / "rdvk" / "libprey_rdvk.so",
        "libprey_texconv.so": OUT / "texconv" / "libprey_texconv.so",
    }
    libs = {
        **prey_libs,
        # adrenotools (not the renderer) depends on the NDK C++ runtime.
        "libc++_shared.so": llvm.parent / "sysroot/usr/lib/aarch64-linux-android/libc++_shared.so",
    }
    if probe:
        libs["libportprobe.so"] = Path(probe)
    libs["libpurple_turnip.so"] = purple_driver
    libs["libvulkan_panfrost.so"] = panvk_driver
    for name in ("libadrenotools.so", "libhook_impl.so", "libmain_hook.so", "libfile_redirect_hook.so", "libgsl_alloc_hook.so"):
        libs[name] = purple_runtime / name
    for name, path in libs.items():
        if not path.is_file():
            raise SystemExit(f"missing library {name}: {path}")
    # Validate providers across all our libraries before packaging. Source dlsym
    # strings catch optional callbacks; ELF undefineds catch direct library calls.
    project_libraries = list(prey_libs.values()) + ([Path(probe)] if probe else [])
    project_defined = symbol_names(project_libraries, "--defined-only")
    project_referenced = symbol_names(project_libraries, "--undefined-only") | dlsym_names
    project_exported = set()
    for path in project_libraries:
        dyn = run([str(llvm / "llvm-nm.exe"), "--dynamic", "--defined-only", "--format=posix", str(path)]).stdout
        project_exported.update(line.split()[0] for line in dyn.splitlines() if len(line.split()) >= 2)
    require_exports("project libraries", project_defined, project_exported, project_referenced)
    own_lookups = {s for s in dlsym_names if s.startswith(("prey_", "rdvk_", "frostpunk_", "fp_data_"))}
    if missing := own_lookups - project_exported:
        raise SystemExit("Unresolved project dlsym ABI: " + ", ".join(sorted(missing)))
    strip = os.environ.get("PREY_STRIP", "1") != "0"
    for name, path in prey_libs.items():
        libs[name] = prepare_apk_library(path, stage, strip)
    # The edition libraries travel as chunked xz in assets/native (tools/native_xz.py), unpacked by
    # lib/libpreyxz.so on the first start of an edition (GameLibrary.java). PREY_GAME_XZ=0 keeps
    # them in lib/ (prey_edition.c then dlopens the bare names).
    packed_games = {}
    if os.environ.get("PREY_GAME_XZ", "1") != "0":
        import native_xz
        for name in GAME_LIBRARIES:
            library = libs.pop(name)
            xz, digest, sizes = native_xz.compress_library(library, ROOT / "build" / "native-xz")
            packed_games[name] = (xz, native_xz.index_line(name, library.stat().st_size, digest,
                                                           native_xz.CHUNK, sizes))
            print(f"APK_XZ {name} bytes={library.stat().st_size} xz_bytes={xz.stat().st_size} "
                  f"chunks={len(sizes)} sha256={digest}", flush=True)
        libs["libpreyxz.so"] = native_xz.build_unpacker(clang, OUT / "unpack" / "libpreyxz.so")
        # The same unpacker as an adb-shell command (xzunpack IN.xz OUT TOTAL CHUNK SIZES) for on-device checks.
        native_xz.build_unpacker(clang, OUT / "unpack" / "xzunpack", main=True)
    print(f"TURNIP_LIBS driver_sha256={purple_sha}", flush=True)
    print(f"PANVK_LIB driver_sha256={panvk_sha}", flush=True)
    with zipfile.ZipFile(unsigned, "a", compression=zipfile.ZIP_DEFLATED) as package:
        for name, path in libs.items():
            package.write(path, f"lib/arm64-v8a/{name}")
        package.write(dex, "classes.dex")
        package.write(shaderlib, "assets/rdvk-shaderlib.bin", compress_type=zipfile.ZIP_STORED)
        for name, (xz, _line) in packed_games.items():
            package.write(xz, f"assets/native/{name}.xz", compress_type=zipfile.ZIP_STORED)
        if packed_games:
            package.writestr("assets/native/index.txt", "".join(line for _xz, line in packed_games.values()))
    keystore = OUT / "debug.keystore"
    if not keystore.exists():
        run([str(keytool), "-genkeypair", "-keystore", str(keystore), "-storepass", "android",
             "-keypass", "android", "-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize", "2048",
             "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US"])
    if aligned.exists():
        aligned.unlink()
    run([str(build_tools / "zipalign.exe"), "-P", "16", "-f", "4", str(unsigned), str(aligned)])
    if apk.exists():
        apk.unlink()
    apksigner = build_tools / "lib" / "apksigner.jar"
    run([str(java), "-jar", str(apksigner), "sign", "--ks", str(keystore),
         "--ks-pass", "pass:android", "--key-pass", "pass:android",
         "--out", str(apk), str(aligned)])
    run([str(java), "-jar", str(apksigner), "verify", "--verbose", str(apk)])
    with zipfile.ZipFile(apk) as package:
        if package.getinfo("assets/rdvk-shaderlib.bin").compress_type != zipfile.ZIP_STORED:
            raise SystemExit("Shader library must be stored for mmap")
        names = set(package.namelist())
        for name in packed_games:
            if f"lib/arm64-v8a/{name}" in names:
                raise SystemExit(f"{name} is both in lib/ and assets/native")
            if package.getinfo(f"assets/native/{name}.xz").compress_type != zipfile.ZIP_STORED:
                raise SystemExit(f"assets/native/{name}.xz must be stored for mmap")
        if packed_games and "lib/arm64-v8a/libpreyxz.so" not in names:
            raise SystemExit("libpreyxz.so missing")
        if os.environ.get("PREY_SHADER_PROFILE", "normal") == "normal":
            renderer = package.read("lib/arm64-v8a/libprey_rdvk.so")
            if any(name in renderer for name in (b"DxbcModule", b"DxbcCompiler")):
                raise SystemExit("DXVK compiler found in packaged normal renderer")
    run([sys.executable, "-B", str(launcher / "tools/shader_apk.py"), str(apk),
         "--asset", "assets/rdvk-shaderlib.bin", str(shaderlib)])
    print(f"APK_OK bytes={apk.stat().st_size} path={apk}", flush=True)


if __name__ == "__main__":
    main()
