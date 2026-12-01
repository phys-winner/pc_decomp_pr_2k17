"""Compile the Prey host, link libprey_app.so, and pack a NativeActivity APK.

Game paks stay on device storage. This script never talks to adb.
"""
import hashlib
import json
import os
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
LOCAL = Path(os.environ["LOCALAPPDATA"])
SDK = Path(os.environ.get("ANDROID_SDK", LOCAL / "Android" / "Sdk"))
PINNED_NDK = SDK / "ndk" / "27.2.12479018"
LLVM_BIN = Path("toolchains/llvm/prebuilt/windows-x86_64/bin")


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
    if b'"../vulkan/rdvk_memory.h"' in source:
        sha.update((ROOT / "android/vulkan/rdvk_memory.h").read_bytes())
    # The runtime headers too: gate108 linked a prey_switch_blocks.o built against an older cpu64.h.
    for dep in sorted((ROOT / "native" / "runtime64").glob("*.h")):
        sha.update(b"runtime64/" + dep.name.encode("utf-8") + b"\0" + dep.read_bytes())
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
    items = []
    items.append((host_flags, launcher / "native" / "zipmount.c", OUT / "host" / "zipmount.o"))
    for src in sorted((ROOT / "android" / "host").glob("*.c")):
        # prey_switch_blocks.c hosts the occlusion paint repairs (0x18023B510/0x18023C080) and their
        # self-test: it reads the grid through the far-Z guard, like lifted unit 0041.
        flags = host_flags + ["-DPREY_ZBUF_GUARD=1"] if src.name == "prey_switch_blocks.c" else host_flags
        items.append((flags, src, OUT / "host" / (src.stem + ".o")))
    for src in sorted((ROOT / "android" / "steam").glob("*.c")):
        items.append((host_flags, src, OUT / "steam" / (src.stem + ".o")))
    # Runtime side of the native Vulkan renderer (the library itself: tools/build_rdvk.py).
    for src in sorted((ROOT / "android" / "vulkan").glob("*.c")):
        items.append((host_flags + ["-I" + str(ROOT / "android" / "vulkan")], src, OUT / "vulkan" / (src.stem + ".o")))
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
    import texcache_hook
    lifted = sorted(texcache_hook.ensure(OBJECTS).glob("*.o"))
    host_objs = [obj for _, _, obj in items]
    rsp = OUT / "link.rsp"
    rsp.write_text("\n".join(f'"{p.as_posix()}"' for p in lifted + host_objs) + "\n", encoding="utf-8")
    so = OUT / "libprey_app.so"
    relr_flags = ["-Wl,--pack-dyn-relocs=android+relr"] if os.environ.get("PREY_RELR", "1") != "0" else []
    link = [
        str(clangxx), "--target=aarch64-linux-android30", "-shared", "-fPIC", "-static-libstdc++",
        "-Wl,-z,max-page-size=16384", "-Wl,-z,global", "-Wl,--gc-sections",
        "-Wl,--build-id=sha1", "-Wl,-O2", *relr_flags,
        # Calls from the lifted units into dispatch/dispatch_site/the host bind inside the library
        # instead of through the PLT (in-world profile 2026-11-21: @plt ~1% of the main thread).
        "-Wl,-Bsymbolic-functions", "-Wl,--wrap=L_000180E68A40", "-Wl,--wrap=L_0001819E2FC0",
        "-Wl,-u,ANativeActivity_onCreate",
        "-Wl,--no-undefined",
        "@" + str(rsp),
        "-landroid", "-llog", "-lnativewindow", "-laaudio", "-ldl", "-lm", "-lz",
        "-o", str(so),
    ] + os.environ.get("PREY_LINK_EXTRA_FLAGS", "").split()   # PGO: -fprofile-instr-generate
    print("LINK_START", flush=True)
    result = subprocess.run(link, capture_output=True, text=True)
    if result.returncode:
        (OUT / "link-fail.log").write_text((result.stderr or "") + (result.stdout or ""), encoding="utf-8")
        tail = ((result.stderr or "") + (result.stdout or ""))[-5000:]
        print(f"LINK_FAIL\n{tail}", flush=True)
        raise SystemExit(1)
    print(f"LINK_OK bytes={so.stat().st_size}", flush=True)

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
        "bcdec.txt": ROOT / "third_party" / "bcdec" / "LICENSE",
        # astcenc (ARM-software/astc-encoder baff485b, Apache-2.0): the texture cache converter and the
        # renderer's encoder for cache misses.
        "astcenc.Apache-2.0.txt": ROOT / "third_party" / "astcenc" / "LICENSE.txt",
        "meshoptimizer.txt": ROOT / "third_party" / "meshoptimizer" / "LICENSE.md",
        "Mesa-MIT.txt": ROOT / "licenses" / "Mesa-MIT.txt",
        "Turnip-LICENSE-NOTE.txt": turnip_licenses / "Turnip-LICENSE-NOTE.txt",
        "adrenotools.BSD-2-Clause.txt": turnip_licenses / "adrenotools.BSD-2-Clause.txt",
        "linkernsbypass.BSD-2-Clause.txt": turnip_licenses / "linkernsbypass.BSD-2-Clause.txt",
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
        "libprey_app.so": so,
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
    strip = os.environ.get("PREY_STRIP", "1") != "0"
    for name, path in prey_libs.items():
        libs[name] = prepare_apk_library(path, stage, strip)
    print(f"TURNIP_LIBS driver_sha256={purple_sha}", flush=True)
    print(f"PANVK_LIB driver_sha256={panvk_sha}", flush=True)
    with zipfile.ZipFile(unsigned, "a", compression=zipfile.ZIP_DEFLATED) as package:
        for name, path in libs.items():
            package.write(path, f"lib/arm64-v8a/{name}")
        package.write(dex, "classes.dex")
        package.write(shaderlib, "assets/rdvk-shaderlib.bin", compress_type=zipfile.ZIP_STORED)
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
        if os.environ.get("PREY_SHADER_PROFILE", "normal") == "normal":
            renderer = package.read("lib/arm64-v8a/libprey_rdvk.so")
            if any(name in renderer for name in (b"DxbcModule", b"DxbcCompiler")):
                raise SystemExit("DXVK compiler found in packaged normal renderer")
    run([sys.executable, "-B", str(launcher / "tools/shader_apk.py"), str(apk),
         "--asset", "assets/rdvk-shaderlib.bin", str(shaderlib)])
    print(f"APK_OK bytes={apk.stat().st_size} path={apk}", flush=True)


if __name__ == "__main__":
    main()
