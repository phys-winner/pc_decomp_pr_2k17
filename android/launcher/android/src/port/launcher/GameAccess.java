package port.launcher;

import android.content.Context;
import android.app.Application;
import java.io.*;
import java.nio.channels.*;
import java.util.*;

/** One cross-process lock serializes start reservations, recovery and installation replacement. */
final class GameAccess {
    static final String SESSION="game-session", EXTRA="launcher.session", EDITION="launcher.edition";
    static volatile Properties active;
    static final class Guard implements AutoCloseable {
        final RandomAccessFile file; final FileLock lock;
        Guard(File path) throws IOException {
            file=new RandomAccessFile(path,"rw");
            try{lock=file.getChannel().tryLock();if(lock==null)throw new IOException("Game files are in use");}
            catch(IOException|RuntimeException e){file.close();throw new IOException("Game files are in use",e);}
        }
        public void close() throws IOException {lock.release();file.close();}
    }
    static Guard lock(Context c) throws IOException {return new Guard(new File(State.privateFolder(c),"game-access.lock"));}
    static boolean busy(Context c) {
        Properties p=State.read(State.privateFolder(c),SESSION);
        if(State.getLong(p,"pid",0)>0)return EditionSwitch.live(p);
        long age=android.os.SystemClock.elapsedRealtime()-State.getLong(p,"created",-60000);
        return !p.getProperty("token","").isEmpty()&&age>=0&&age<60000;
    }
    static Guard replacing(Context c) throws IOException {
        Guard guard=lock(c);
        try{
            if(busy(c)||EditionSwitch.live(EditionSwitch.read(c)))throw new IOException("The game is running or starting; close it before replacing files");
            for(Spec.Distribution d:Spec.get(c).distributions)if(Launch.gameAlive(c,d))throw new IOException("The game is running; close it before replacing files");
            ImportJournal.configure(State.privateFolder(c));ImportJournal.recoverAll();return guard;
        }catch(IOException|RuntimeException e){guard.close();throw e;}
    }
    static void recoverBeforeStorage(Context c) {
        ImportJournal.configure(State.privateFolder(c));
        try(Guard guard=lock(c)) {
            if(busy(c))return; // A reserved start recovered before taking the reservation.
            ImportJournal.recoverAll();
            ImportJournal.recoverTarget(Spec.get(c).storageRoot());
            File locator=new File(c.getFilesDir(),"port-storage.path");
            if(locator.isFile()) {
                File previous=new File(new String(java.nio.file.Files.readAllBytes(locator.toPath()),java.nio.charset.StandardCharsets.UTF_8));
                if(previous.getName().equals("userdata"))ImportJournal.recoverTarget(previous.getParentFile());
            }
        }catch(IOException e){throw new IllegalStateException("Recovery data was kept; storage initialization stopped",e);}
    }
    static Properties snapshot(Context c) {
        if(active!=null)return active;
        if(Application.getProcessName().equals(c.getPackageName()))return State.read(State.privateFolder(c),SESSION);
        return new Properties();
    }
    static String boundEdition(Context c){return snapshot(c).getProperty("edition");}
    static String boundRoot(Context c,String part){return snapshot(c).getProperty("part."+part+".root");}
    static String reserve(Context c, Properties snapshot) throws IOException {
        snapshot.setProperty("token",UUID.randomUUID().toString());
        snapshot.setProperty("created",Long.toString(android.os.SystemClock.elapsedRealtime()));
        if(!State.update(State.privateFolder(c),SESSION,p->{p.clear();p.putAll(snapshot);}))throw new IOException("Cannot reserve game start");
        return snapshot.getProperty("token");
    }
    static Properties attach(android.app.Activity activity) {
        try(Guard guard=lock(activity)) {
            Properties p=State.read(State.privateFolder(activity),SESSION);
            String token=activity.getIntent().getStringExtra(EXTRA),edition=activity.getIntent().getStringExtra(EDITION);
            if(token==null||!token.equals(p.getProperty("token"))||!Objects.equals(edition,p.getProperty("edition")))throw new IOException("Invalid game start reservation");
            int pid=android.os.Process.myPid();long owner=State.getLong(p,"pid",0);
            if(owner!=0&&owner!=pid)throw new IOException("Game start is owned by another process");
            p.setProperty("pid",Integer.toString(pid));p.setProperty("identity",EditionSwitch.identity(pid));
            if(!State.update(State.privateFolder(activity),SESSION,v->{v.clear();v.putAll(p);}))throw new IOException("Cannot attach game start");
            active=p;return p;
        }catch(IOException e){throw new IllegalStateException(e);}
    }
    static void abandon(Context c,String token) {State.update(State.privateFolder(c),SESSION,p->{if(token.equals(p.getProperty("token")))p.clear();});}
}
