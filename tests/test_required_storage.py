"""Run the launcher's actual storage gate for private folders and content archives."""
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_required_all_files_access(tmp_path):
    app = json.loads((ROOT / 'android/port.json').read_text(encoding='utf-8'))['app']
    assert app['allFilesAccess'] and app['allFilesAccessRequired']
    source = (ROOT / 'android/launcher/android/src/port/launcher/LauncherActivity.java').read_text(encoding='utf-8')
    gate = source.split('    private boolean needsAllFiles(Spec.Distribution distribution) {', 1)[1].split('    private void refreshPermissions()', 1)[0]
    program = '''
import java.io.File;
import java.util.*;
public class StorageGateCheck {
    static class Spec {
        boolean allFilesAccess=true, allFilesAccessRequired;
        static class Part {}
        static class Distribution { List<Part> parts=Arrays.asList(new Part()); }
    }
    static class Install {
        static String archive="";
        static String mount(Object c, Spec.Distribution d, Spec.Part p) { return archive; }
        static File folder(Object c, Spec s, Spec.Distribution d, Spec.Part p) { return new File("private"); }
    }
    static class Storage {
        static boolean own=true;
        static boolean own(Object c, File f) { return own; }
    }
    Spec spec=new Spec();
    private boolean needsAllFiles(Spec.Distribution distribution) {
''' + gate + '''
    public static void main(String[] args) {
        StorageGateCheck c=new StorageGateCheck();
        Spec.Distribution d=new Spec.Distribution();
        assert !c.needsAllFiles(d);
        c.spec.allFilesAccessRequired=true;
        assert c.needsAllFiles(d);
        Install.archive="content://game";
        assert c.needsAllFiles(d);
        d.parts=Collections.emptyList();
        assert c.needsAllFiles(d);
        c.spec.allFilesAccessRequired=false;
        assert !c.needsAllFiles(d);
        d.parts=Arrays.asList(new Spec.Part()); Install.archive=""; Storage.own=false;
        assert c.needsAllFiles(d);
        c.spec.allFilesAccess=false;
        assert !c.needsAllFiles(d);
    }
}
'''
    fixture=tmp_path / 'StorageGateCheck.java'
    fixture.write_text(program, encoding='utf-8')
    java=Path('C:/Portable/jdk-24.0.1/bin')
    subprocess.run([str(java/'javac.exe'), '-d', str(tmp_path), str(fixture)], check=True)
    subprocess.run([str(java/'java.exe'), '-ea', '-cp', str(tmp_path), 'StorageGateCheck'], check=True)
