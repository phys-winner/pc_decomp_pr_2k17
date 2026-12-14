"""Exercise the actual custom-target confirmation before a ZIP job can own the archive."""
from pathlib import Path
import subprocess
from test_group_ui import method


def check(root, folder):
    from run_tests import java_tool
    source = (root / "android/src/port/launcher/LauncherActivity.java").read_text(encoding="utf-8")
    program = r"""
import java.io.*;
import java.util.*;
class Spec {String storage="game";static class Part {boolean fixed;String id="game",importSubfolder="Addon";}}
class Install {
    static File next;
    static class ArchivePart {Spec.Part part=new Spec.Part();}
    static File standaloneTarget(File chosen,Spec.Part part){assert chosen.isDirectory();return next;}
    static File target(File chosen,String name){return new File(chosen,name);}
    static List<File> distinct(List<ArchivePart> plan,List<File> targets){return targets;}
}
class Texts {static final int E_NO_PATH=1,REPLACE=2,IMPORT_TITLE=3,UNPACK=4,CANCEL=5;static String t(Object c,int id){return "text"+id;}}
interface Click {void run(Object dialog,int which);}
class Dialog {
    String body;Click positive,negative;java.util.function.Consumer<Object> cancel;
    Dialog setTitle(String s){return this;}Dialog setMessage(String s){body=s;return this;}
    Dialog setPositiveButton(String s,Click c){positive=c;return this;}
    Dialog setNegativeButton(String s,Click c){negative=c;return this;}
    Dialog setOnCancelListener(java.util.function.Consumer<Object> c){cancel=c;return this;}
}
class Ui {Dialog shown;Dialog dialog(){return new Dialog();}void show(Dialog d){shown=d;}}
public class EditionImportCheck {
    Spec spec=new Spec();Ui ui=new Ui();List<Install.ArchivePart> pendingPlan=new ArrayList<>();
    List<File> unpacked;boolean dropped;
    void error(String s){throw new AssertionError(s);}
    void dropPending(){dropped=true;}
    File defaultTarget(Install.ArchivePart p){throw new AssertionError("custom parent must determine target");}
    void unpack(List<File> targets){unpacked=targets;}
    /* PRODUCTION */
    public static void main(String[] args)throws Exception {
        File chosen=new File(args[0]);chosen.mkdirs();
        File exact=new File(chosen,"whiplash");exact.mkdirs();
        EditionImportCheck c=new EditionImportCheck();c.pendingPlan.add(new Install.ArchivePart());Install.next=exact;
        c.unpackInto(chosen);
        assert c.unpacked==null&&c.ui.shown.body.contains(exact.getAbsolutePath());
        assert c.ui.shown.body.contains(Texts.t(c,Texts.REPLACE));
        c.ui.shown.positive.run(null,0);assert c.unpacked.equals(Collections.singletonList(exact));
        EditionImportCheck cancelled=new EditionImportCheck();cancelled.pendingPlan.add(new Install.ArchivePart());
        cancelled.unpackInto(chosen);cancelled.ui.shown.negative.run(null,0);
        assert cancelled.dropped&&cancelled.unpacked==null;
        EditionImportCheck back=new EditionImportCheck();back.pendingPlan.add(new Install.ArchivePart());
        back.unpackInto(chosen);back.ui.shown.cancel.accept(null);assert back.dropped&&back.unpacked==null;
        System.out.println("PASS custom ZIP destination: exact path confirmation, replacement warning, cancel and Back");
    }
}
""".replace("/* PRODUCTION */", method(source, "private void unpackInto("))
    path = folder / "EditionImportCheck.java"
    path.write_text(program, encoding="utf-8")
    subprocess.run([java_tool("javac"), "--release", "8", "-Xlint:-options", "-d", str(folder), str(path)], check=True)
    subprocess.run([java_tool("java"), "-ea", "-cp", str(folder), "EditionImportCheck", str(folder / "custom-import-parent")], check=True)
    return True
