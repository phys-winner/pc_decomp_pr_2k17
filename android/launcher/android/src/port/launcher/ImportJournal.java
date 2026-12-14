package port.launcher;

import java.io.*;
import java.nio.file.*;
import java.util.*;

/** Write-ahead import/move journals live outside the replaceable installation. Backups are retained. */
final class ImportJournal {
    static File folder;
    static volatile String retained;
    static String retainedPath() { return retained == null ? "" : retained; }
    static final ThreadLocal<ImportJournal> current = new ThreadLocal<>();
    final File record; final Properties p;
    private ImportJournal(File record, Properties p) { this.record=record; this.p=p; }
    static void configure(File privateFolder) { folder = new File(privateFolder, "imports"); folder.mkdirs(); }
    static ImportJournal begin(File target, File source) throws IOException {
        ImportJournal existing=current.get();
        if(existing!=null && existing.p.getProperty("target").equals(target.getCanonicalPath()) && !"committed".equals(existing.p.getProperty("phase"))) return existing;
        recoverTarget(target);
        String id=UUID.randomUUID().toString();
        File dir=folder!=null?folder:target.getAbsoluteFile().getParentFile();dir.mkdirs();
        Properties p=new Properties();p.setProperty("target",target.getCanonicalPath());
        p.setProperty("source",source==null?"":source.getCanonicalPath());
        p.setProperty("backup",target.getCanonicalPath()+".old-"+id);
        p.setProperty("phase","staging");
        ImportJournal j=new ImportJournal(new File(dir,"import-"+id+".properties"),p);j.save();current.set(j);return j;
    }
    void phase(String phase) throws IOException { p.setProperty("phase",phase);save(); }
    private void save() throws IOException {
        File tmp=new File(record+".tmp");
        try(FileOutputStream out=new FileOutputStream(tmp)){p.store(out,null);out.getFD().sync();}
        Files.move(tmp.toPath(),record.toPath(),StandardCopyOption.REPLACE_EXISTING);
    }
    File backup(){return new File(p.getProperty("backup"));}
    static void keep(File file) throws IOException {
        if(!file.exists())return;
        File retained=new File(file+".kept-"+UUID.randomUUID());
        if(!file.renameTo(retained))throw new IOException("Cannot retain recovery data: "+file);
        ImportJournal.retained=retained.getAbsolutePath();
        Work.warn("Recovery data retained at "+retained,null);
    }
    void protectIncomingUserdata(File staged) throws IOException {
        File data=new File(staged,"userdata");
        if(!data.exists())return;
        String name="userdata.imported-"+UUID.randomUUID();p.setProperty("incomingUserdata",name);save();
        if(!data.renameTo(new File(staged,name)))throw new IOException("Cannot retain incoming userdata: "+data);
        retained=new File(new File(p.getProperty("target")),name).getAbsolutePath();
    }
    void restoreIncomingUserdata(File source) throws IOException {
        String name=p.getProperty("incomingUserdata","");if(name.isEmpty())return;
        File kept=new File(source,name),data=new File(source,"userdata");
        if(kept.exists()){if(data.exists())keep(data);if(!kept.renameTo(data))throw new IOException("Incoming userdata retained at "+kept);}
    }
    void recover() throws IOException {
        if("committed".equals(p.getProperty("phase"))) {
            if(backup().exists())retained=backup().getAbsolutePath();
            String incoming=p.getProperty("incomingUserdata","");
            if(!incoming.isEmpty()) {File saved=new File(p.getProperty("target"),incoming);if(saved.exists())retained=saved.getAbsolutePath();}
            return;
        }
        if("recovered".equals(p.getProperty("phase")))return;
        File target=new File(p.getProperty("target")),staged=new File(target+".part"),old=backup();
        File parent=target.getAbsoluteFile().getParentFile();
        if(parent.list()==null)throw new IOException("Recovery volume unavailable; journal and data retained: "+parent);
        String sourcePath=p.getProperty("source","");
        if(!sourcePath.isEmpty()) {
            File source=new File(sourcePath);
            if(!source.exists()) {
                File moved=staged.exists()?staged:("promote".equals(p.getProperty("phase"))&&target.exists()?target:null);
                if(moved!=null && !moved.renameTo(source))throw new IOException("Move recovery kept data at "+moved+"; restore to "+source);
            } else if(staged.exists()) keep(staged);
            restoreIncomingUserdata(source);
        } else if(staged.exists()) keep(staged);
        if(old.exists()) {
            if(target.exists())keep(target);
            if(!old.renameTo(target))throw new IOException("Recovery backup kept at "+old);
        }
        phase("recovered");
    }
    static void recoverAll() throws IOException {
        if(folder==null)return;
        File[] files=folder.listFiles((d,n)->n.startsWith("import-")&&n.endsWith(".properties"));
        if(files==null)throw new IOException("Cannot read import journals: "+folder);
        for(File f:files){Properties p=new Properties();try(InputStream in=new FileInputStream(f)){p.load(in);}new ImportJournal(f,p).recover();}
        current.remove();
    }
    static void recoverTarget(File target) throws IOException {
        recoverAll();
        File old=new File(target+".old");
        String[] names=target.list(); boolean placeholder=names!=null;
        if(names!=null)for(String name:names)if(!name.equals("userdata")&&!name.equals(".nomedia"))placeholder=false;
        if(old.exists()&&(!target.exists()||placeholder)) {
            if(target.exists())keep(target);
            if(!old.renameTo(target))throw new IOException("Recovery backup kept at "+old);
        }
        // Pre-journal staging may be a player's only moved copy. Never delete it.
        if(new File(target+".part").exists())keep(new File(target+".part"));
    }
}
