package port.launcher;

import android.content.Context;
import java.io.*;
import java.util.Properties;

/** Durable, one-shot handoff. Its private storage survives shared-folder changes and new tasks. */
final class EditionSwitch {
    static final String FILE = "edition-switch";
    static final long WAIT_MS = 20000, TTL_MS = 600000;
    static Properties read(Context c) { return State.read(State.privateFolder(c), FILE); }
    static long now() { return android.os.SystemClock.elapsedRealtime(); }
    static String startTime(String stat) {
        int end = stat.lastIndexOf(')');
        if (end < 0) return "?";
        String[] fields = stat.substring(end + 1).trim().split("\\s+");
        return fields.length > 19 ? fields[19] : "?";
    }
    static String identity(int pid) {
        try (BufferedReader in = new BufferedReader(new FileReader("/proc/" + pid + "/stat"))) {
            return startTime(in.readLine());
        } catch (IOException | RuntimeException error) {
            try { android.system.Os.kill(pid, 0); return "?"; }
            catch (android.system.ErrnoException e) { return e.errno == android.system.OsConstants.ESRCH ? "" : "?"; }
        }
    }
    static boolean live(Properties p) {
        int pid = (int)State.getLong(p, "pid", 0);
        if (pid <= 0) return false;
        String actual = identity(pid);
        return actual.equals("?") || (!actual.isEmpty() && actual.equals(p.getProperty("identity")));
    }
    static boolean automatic(Properties p) {
        long created = State.getLong(p, "created", -1), age = now() - created;
        return created >= 0 && age >= 0 && age < TTL_MS && !"1".equals(p.getProperty("cancelled")) && !"1".equals(p.getProperty("consumed"));
    }
    static boolean prepare(Context c, String target) {
        Properties previous = read(c);
        if (live(previous) && !("1".equals(previous.getProperty("cancelled")) && !"1".equals(previous.getProperty("quit"))
            && State.getLong(previous, "pid", 0) == android.os.Process.myPid())) return false;
        int pid = android.os.Process.myPid(); String identity = identity(pid);
        if (identity.isEmpty() || identity.equals("?")) return false;
        return State.update(State.privateFolder(c), FILE, p -> {
            p.clear(); p.setProperty("session", java.util.UUID.randomUUID().toString());
            p.setProperty("pid", Integer.toString(pid)); p.setProperty("identity", identity);
            p.setProperty("created", Long.toString(now())); p.setProperty("deadline", Long.toString(now() + WAIT_MS));
            p.setProperty("target", target);
        });
    }
    static void acknowledge(Context c) {
        State.update(State.privateFolder(c), FILE, p -> {
            if (automatic(p) && live(p)) p.setProperty("ack", "1");
        });
    }
    static boolean authorizeQuit(Context c) {
        final boolean[] ok = {false};
        boolean saved = State.update(State.privateFolder(c), FILE, p -> {
            if (automatic(p) && "1".equals(p.getProperty("ack")) &&
                State.getLong(p,"pid",0) == android.os.Process.myPid() && identity(android.os.Process.myPid()).equals(p.getProperty("identity"))) {
                p.setProperty("requested", "1"); ok[0] = true;
            }
        });
        return saved && ok[0];
    }
    static void quitResult(Context c, boolean accepted) {
        State.update(State.privateFolder(c),FILE,p->{
            if(State.getLong(p,"pid",0)!=android.os.Process.myPid() || !identity(android.os.Process.myPid()).equals(p.getProperty("identity")))return;
            if(accepted)p.setProperty("quit","1");
            else if (!"1".equals(p.getProperty("quit"))) {p.remove("quit");p.remove("requested");p.remove("ack");p.setProperty("cancelled","1");}
        });
    }
    /** Called only by the native clean-exit callback after renderer/file flushing. */
    static void cleanExit(Context c, int code) {
        State.update(State.privateFolder(c), FILE, p -> {
            if (code == 0 && "1".equals(p.getProperty("quit")) && State.getLong(p,"pid",0) == android.os.Process.myPid()
                && identity(android.os.Process.myPid()).equals(p.getProperty("identity"))) p.setProperty("clean", p.getProperty("session"));
        });
    }
    static boolean clean(Properties p) { return !p.getProperty("session", "").isEmpty() && p.getProperty("session").equals(p.getProperty("clean")); }
    static boolean timedOut(Properties p) { return now() >= State.getLong(p, "deadline", 0); }
    static void waitAgain(Context c) { State.update(State.privateFolder(c), FILE, p -> p.setProperty("deadline", Long.toString(now() + WAIT_MS))); }
    static void cancel(Context c) { State.update(State.privateFolder(c), FILE, p -> p.setProperty("cancelled", "1")); }
    static String consume(Context c) {
        final String[] target = {null};
        boolean saved = State.update(State.privateFolder(c), FILE, p -> {
            if (automatic(p) && !live(p) && clean(p)) { target[0] = p.getProperty("target"); p.setProperty("consumed", "1"); }
        });
        return saved ? target[0] : null;
    }
}
