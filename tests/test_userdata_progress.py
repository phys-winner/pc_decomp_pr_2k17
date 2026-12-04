"""Exercise production migration copies, progress and interrupted-copy cleanup."""
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[1]


def test_userdata_copy_progress(tmp_path):
    source=(ROOT/'android/app/PreyStorage.java').read_text(encoding='utf-8')
    def method(name):
        start=source.index('    private static void '+name+'(')
        body=source.index('{',start)
        depth=1
        end=body+1
        while depth:
            depth += (source[end]=='{')-(source[end]=='}')
            end+=1
        return source[start:end]
    program='''
import java.io.*;
import java.nio.file.*;
import java.util.*;
public class CopyProgressCheck {
    interface Progress { void update(String name,long copied,long total,int files); }
    static Progress progress;
    static int migratedFiles;
    static class Log { static void w(String tag,String message) {} }
''' + method('ensureDirectory') + method('copyMissing') + '''
    public static void main(String[] args) throws Exception {
        File root=new File(args[0]), source=new File(root,"source"), target=new File(root,"out/save");
        byte[] bytes=new byte[32769]; new Random(1).nextBytes(bytes); Files.write(source.toPath(),bytes);
        List<long[]> updates=new ArrayList<>();
        progress=(name,copied,total,files)->{ assert name.equals("source"); updates.add(new long[]{copied,total,files}); };
        copyMissing(source,target);
        assert Arrays.equals(bytes,Files.readAllBytes(target.toPath()));
        assert updates.get(0)[0]==0 && updates.get(0)[1]==bytes.length;
        long previous=-1;
        for(long[] update:updates) { assert update[0]>=previous; previous=update[0]; }
        long[] last=updates.get(updates.size()-1);
        assert last[0]==bytes.length && last[2]==1 && migratedFiles==1;
        updates.clear(); Files.write(source.toPath(),new byte[]{7}); copyMissing(source,target);
        assert updates.isEmpty() && Arrays.equals(bytes,Files.readAllBytes(target.toPath()));
        File interrupted=new File(root,"out/interrupted");
        progress=(name,copied,total,files)->{ if(copied>0)throw new IllegalStateException("test interruption"); };
        try { copyMissing(source,interrupted); throw new AssertionError("did not interrupt"); }
        catch(IllegalStateException expected) {}
        assert !interrupted.exists() && target.getParentFile().list().length==1;
        progress=(name,copied,total,files)->updates.add(new long[]{copied,total,files});
        copyMissing(source,interrupted);
        assert Files.readAllBytes(interrupted.toPath())[0]==7 && migratedFiles==2;
        Files.write(source.toPath(),new byte[0]);
        copyMissing(source,new File(root,"out/empty"));
        last=updates.get(updates.size()-1);
        assert last[0]==0 && last[1]==0 && last[2]==3;
    }
}
'''
    fixture=tmp_path/'CopyProgressCheck.java'
    fixture.write_text(program,encoding='utf-8')
    java=Path('C:/Portable/jdk-24.0.1/bin')
    subprocess.run([str(java/'javac.exe'),'-d',str(tmp_path),str(fixture)],check=True)
    subprocess.run([str(java/'java.exe'),'-ea','-cp',str(tmp_path),'CopyProgressCheck',str(tmp_path)],check=True)
