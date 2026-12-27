"""PC regressions for I/O between discovery and hashing, and a damaged mounted edition."""
import os
from pathlib import Path
import subprocess

from run_tests import android_jar, java_tool
from test_group_ui import method
from test_pinned_version import CHECK, INSPECT

JAVA = Path(__file__).resolve().parents[1] / "android/src/port/launcher"


def test_folder_changes_after_discovery(tmp_path):
    # Rename the DLL when the pin is looked up, after Install.missing checked canRead.
    code = r"""
package port.launcher;
import java.io.*;
import java.util.*;
import static port.launcher.PinnedCheck.*;
class FolderCheck {
    public static void main(String[] args) throws Exception {
        File root = new File(args[0]);
        game(root, BASE, ADDON);
        Spec.Part base = Install.editionPart(part(), "base", false);
        File dll = new File(root, "Binaries/game.dll");
        base.required = new ArrayList<String>(base.required) {
            public boolean contains(Object path) {
                if (dll.exists()) check(dll.renameTo(new File(root, "moving.dll")), "move");
                return super.contains(path);
            }
        };
        Pinned.Selection pick = Pinned.folder(root, base, root);
        check(!dll.exists() && pick.rejected == null && pick.accepted.size() == 1, "defer to game");
    }
}
"""
    (tmp_path / "PinnedCheck.java").write_text(CHECK, encoding="utf-8")
    (tmp_path / "FolderCheck.java").write_text(code, encoding="utf-8")
    jar = str(android_jar())
    subprocess.run([java_tool("javac"), "--release", "8", "-encoding", "UTF-8", "-cp", jar,
                    "-d", str(tmp_path), *map(str, JAVA.glob("*.java")),
                    *map(str, tmp_path.glob("*.java"))], check=True)
    subprocess.run([java_tool("java"), "-ea", "-cp", str(tmp_path) + os.pathsep + jar,
                    "port.launcher.FolderCheck", str(tmp_path)], check=True)


def test_corrupt_mounted_edition_preserves_scan(tmp_path):
    activity = (JAVA / "LauncherActivity.java").read_text(encoding="utf-8")
    scan = method(activity, "private static final class FileStatus") + "\n" + method(activity, "private void inspectFiles(")
    fixture = INSPECT.split("    public static void main(")[0].replace("/* PRODUCTION */", scan)
    fixture = fixture.replace("++asked; return wrong.get(e);", """
        if (d.id.equals("game") && e.equals("base"))
            throw new java.io.UncheckedIOException("CRC: base.dll", new java.io.IOException());
        return null;""").replace("String prefix) { return new ArrayList<>(); }",
                                'String prefix) { return Arrays.asList(new File("game.zip")); }')
    fixture += """
    public static void main(String[] args) {
        InspectCheck c = new InspectCheck();
        Spec.Distribution game = new Spec.Distribution(), other = new Spec.Distribution();
        other.id = "other";
        Spec.Part p = new Spec.Part();
        p.requiredByEdition.put("base", Arrays.asList("base.dll"));
        p.requiredByEdition.put("addon", Arrays.asList("addon.dll"));
        game.parts.add(p); other.parts.add(new Spec.Part());
        c.spec.distributions.add(game); c.spec.distributions.add(other);
        Install.mounted = true;
        FileStatus first = c.look();
        assert !first.ready.contains(game) && first.ready.contains(other);
        assert first.editions.get(p).size() == 2 && first.downloads.size() == 1;
        assert first.wrongVersion.isEmpty() && first.archiveErrors.get(p).equals("CRC: base.dll");
        edition = "addon";
        FileStatus next = c.look();
        assert next.ready.contains(game) && next.archiveErrors.isEmpty();
    }
}
"""
    src = tmp_path / "InspectCheck.java"
    src.write_text(fixture, encoding="utf-8")
    subprocess.run([java_tool("javac"), "--release", "8", "-d", str(tmp_path), str(src)], check=True)
    subprocess.run([java_tool("java"), "-ea", "-cp", str(tmp_path), "InspectCheck"], check=True)
