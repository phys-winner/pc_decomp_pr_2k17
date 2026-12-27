"""Additional startup regressions. Run separately with pytest on the PC."""
import os
from pathlib import Path
import shutil
import subprocess

import pytest

from run_tests import android_jar, java_tool
from test_group_ui import method
from test_pinned_version import CHECK

ROOT = Path(__file__).resolve().parents[3]
JAVA = ROOT / "android/launcher/android/src/port/launcher"


def source(name):
    return (JAVA / (name + ".java")).read_text(encoding="utf-8")


START = r"""
package port.launcher;
import java.io.*;
import java.util.*;
import static port.launcher.PinnedCheck.*;

public class StartCheck {
    static void only(Pinned.Selection pick, Spec.Part p, String good, String bad) {
        List<Spec.Part> regs = pick.registrations(p);
        check(bad.equals(pick.rejected), "name the incompatible file");
        check(regs.size() == 1 && good.equals(regs.get(0).importEdition), "register only " + good);
        check(regs.get(0).importSubfolder.isEmpty(), "keep the combined root");
    }

    public static void main(String[] args) throws Exception {
        File dir = new File(args[0]), state = new File(dir, "state");
        state.mkdirs();
        Spec.Part p = part();
        String dll = "Binaries/game.dll", addon = "Addon/" + dll;
        File first = new File(dir, "first"), second = new File(dir, "second");
        game(first, OTHER, ADDON);
        game(second, BASE, OTHER);
        only(Pinned.folder(state, p, first), p, "addon", dll);
        only(Pinned.folder(state, p, second), p, "base", addon);

        Spec.Distribution d = new Spec.Distribution();
        d.id = "game"; d.parts.add(p);
        File half = archive(new File(dir, "half.zip"), true, dll, OTHER, "data/a", BASE,
                            addon, ADDON, "Addon/Engine/a.pak", ADDON);
        try (Zip zip = open(half)) {
            List<Install.ArchivePart> parts = Install.plan(zip, Collections.singletonList(d));
            check(Pinned.pick(zip, parts) == null, "partial import");
            only(parts.get(0).selection, p, "addon", dll);
            File target = Install.distinct(parts, Collections.singletonList(first)).get(0);
            check(!target.exists(), "do not replace mixed import target");
            check("Addon/Engine/a.pak".equals(Pinned.sidecarPath(p, "ADDON/Engine/a.pak")), "no sibling directory");
        }
        check(addon.equals(Pinned.sidecarPath(p, "ADDON/binaries/GAME.dll")), "physical case");
        check(dll.equals(Pinned.sidecarPath(p, "BINARIES/Game.dll")), "base physical case");

        File combined = archive(new File(dir, "both.zip"), false, dll, BASE, "data/a", BASE,
                                addon, ADDON, "Addon/Engine/a.pak", ADDON);
        try (Zip zip = open(combined)) {
            List<Install.ArchivePart> parts = Install.plan(zip, Collections.singletonList(d));
            check(Pinned.pick(zip, parts, "base") == null, "both versions fit");
            check(!Install.distinct(parts, Collections.singletonList(first)).get(0).exists(), "keep installed addon files");
            File index = index(combined, parts.get(0), new File(dir, "both-side"));
            try (RandomAccessFile f = new RandomAccessFile(combined, "rw")) {
                f.seek(StoredArchive.locate(index, addon).offset);
                f.write(ADDON[0] ^ 1);
            }
        }
        try (Zip zip = open(combined)) {
            List<Install.ArchivePart> parts = Install.plan(zip, Collections.singletonList(d));
            check(Pinned.pick(zip, parts, "base") == null, "mount intact edition");
            Pinned.Selection pick = parts.get(0).selection;
            List<Spec.Part> regs = pick.registrations(p);
            check(pick.corrupt.code == Failure.CORRUPT && regs.size() == 1 && regs.get(0).importEdition.equals("base"),
                  "exclude corrupt addon");
            for (String selected : new String[] {"addon", null}) try {
                Pinned.pick(zip, parts, selected);
                throw new AssertionError("corrupt selection or extraction allowed");
            } catch (Failure e) { check(e.code == Failure.CORRUPT, "CRC required"); }
        }

        File stored = archive(new File(dir, "stored.zip"), false, dll, BASE, "data/a", ADDON);
        File side = new File(dir, "side"), idx;
        try (Zip zip = open(stored)) {
            idx = index(stored, Install.plan(zip, Collections.singletonList(d)).get(0), side);
        }
        long offset = StoredArchive.locate(idx, dll).offset;
        try (RandomAccessFile f = new RandomAccessFile(stored, "rw")) {
            f.seek(offset); f.write(BASE[0] ^ 1);
            try (Zip zip = open(stored)) {
                Pinned.pick(zip, Install.plan(zip, Collections.singletonList(d)));
                throw new AssertionError("corrupt pick accepted");
            } catch (Failure e) { check(e.code == Failure.CORRUPT, "CRC before version"); }
            try {
                Pinned.mismatch(state, p, side, idx, source(stored));
                throw new AssertionError("mounted corruption missed");
            } catch (UncheckedIOException e) { check(Failure.of(e).code == Failure.CORRUPT, "mounted CRC"); }
            f.seek(offset); f.write(BASE[0]);
        }
        check(Pinned.mismatch(state, p, side, idx, source(stored)) == null, "repair with identical index");

        String path = "Binaries/Danielle/x64/Release/PreyDll.dll";
        Spec.Part huge = new Spec.Part();
        huge.required.add(path); huge.sha256.put(path, sha(BASE));
        File file = new File(dir, path);
        file.getParentFile().mkdirs();
        try (RandomAccessFile f = new RandomAccessFile(file, "rw")) { f.setLength((64L << 20) + 1); }
        Pinned.forget(state);
        check(path.equals(Pinned.mismatch(state, huge, dir, null, null)), "native DLL limit");
        check(State.read(state, Pinned.CACHE).isEmpty(), "no digest of oversized file");
        Install.ArchivePart plan = new Install.ArchivePart(d, huge, "");
        plan.paths.add(path);
        plan.entries.add(new Zip.Entry(path, 8, 0, 0, 10, file.length(), 0, 0));
        check(path.equals(Pinned.pick(null, Collections.singletonList(plan))), "reject before opening ZIP");
        check(Launch.recordFailure(state, d.id, "reason"), "saved");
        check(!Launch.recordFailure(file, d.id, "reason"), "unwritable launch record needs fallback");
    }
}
"""


def test_picks_crc_repair_size_and_failed_write(tmp_path):
    for name, code in (("PinnedCheck", CHECK), ("StartCheck", START)):
        (tmp_path / (name + ".java")).write_text(code, encoding="utf-8")
    jar = str(android_jar())
    subprocess.run([java_tool("javac"), "--release", "8", "-Xlint:-options", "-encoding", "UTF-8",
                    "-cp", jar, "-d", str(tmp_path), *map(str, JAVA.glob("*.java")),
                    *map(str, tmp_path.glob("*.java"))], check=True)
    subprocess.run([java_tool("java"), "-ea", "-cp", str(tmp_path) + os.pathsep + jar,
                    "port.launcher.StartCheck", str(tmp_path)], check=True)
    choose = method(source("LauncherActivity"), "private void chooseFolder(")
    assert "f.selection.registrations(f.part)" in choose and "Texts.WRONG_VERSION" in choose
    assert "Pinned.sidecarPath(" in source("StoredArchive")
    assert "Install.mountPrefix(part.part), part.part)" in source("LauncherActivity")


def test_foreground_and_surface_epochs(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig unavailable")
    cpp = tmp_path / "epoch.cpp"
    cpp.write_text(r"""
#include "android/vulkan/lib/start_watch.h"
#include <cassert>
int main() {
    rdvk::StartWatch watch;
    constexpr uint64_t sec = 1000000000;
    for (int i = 1; i <= 19; ++i) assert(!watch.step(i * sec, true, 1));
    assert(!watch.step(49 * sec, true, 3));  // HOME and resume, no presents
    assert(!watch.step(79 * sec, true, 5));  // surface removed and replaced
    assert(watch.without_picture == 18 * sec);
    assert(!watch.step(80 * sec, false, 5));
    assert(!watch.step(90 * sec, true, 5));
    assert(!watch.step(92 * sec, true, 5));
    assert(watch.step(93 * sec, true, 5));
}
""", encoding="utf-8")
    exe = tmp_path / "epoch.exe"
    subprocess.run([zig, "c++", "-std=c++20", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    assert app.count("__atomic_add_fetch(&start_epoch") == 2


def test_worker_and_failure_handoff():
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    game = (ROOT / "android/app/GameActivity.java").read_text(encoding="utf-8")
    launch = source("Launch")
    worker = app.split("static void *game_worker(", 1)[1].split("\n}", 1)[0]
    assert worker.index('"prepareGameArchive"') < worker.index("prey_android_main(")
    assert "ArchiveWorker" in game and "launch.prepareArchives()" in game
    assert "Install.openArchive(" not in method(launch, "private void environment(")
    assert "Install.editionAvailable(" not in method(launch, "static void start(")
    prepare = method(launch, "public boolean prepareArchives(")
    assert prepare.index("Install.archiveMatches(") < prepare.index("fd.detachFd()")
    assert "launch.archiveProblem()" in method(game, "public void onStartFailed(")
    unpack = app.split("const char *prey_android_game_library(", 1)[1].split("\n}", 1)[0]
    assert unpack.index("ExceptionClear") < unpack.index("prey_start_stopped(") < unpack.index("abort()", unpack.index("ExceptionClear"))
    assert "unpackFailure" in method(game, "public void onStartFailed(")
    assert "saved ? null : reason" in method(launch, "public void refused(")
    assert "EXTRA_FAILURE" in method(launch, "static String refusal(Context")


def test_advice_requires_supported_default_and_no_memory_kill():
    failed = method(source("Renderers"), "static String failed(Context")
    assert "Launch.lowMemory(" in failed and "canRecommendDefault" in failed
    assert "REASON_LOW_MEMORY" in method(source("Launch"), "static boolean lowMemory(")
    assert "Launch.lowMemory(" in method(source("RendererFailure"), "static RendererFailure last(Context")
    assert "s.available && s.verified" in method(source("Renderers"), "static Status next(")
    fallback = method(source("LauncherActivity"), "boolean canRecommendDefault(")
    assert "fallback.available && fallback.verified" in fallback
