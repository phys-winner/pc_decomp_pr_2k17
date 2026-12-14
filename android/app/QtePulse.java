package com.prey.staticrecomp;

/** Frame-aware distinct presses: about 9 Hz at 60 FPS, slower when frames stall. */
final class QtePulse {
    interface Sink { void edge(boolean down); }
    private final Sink sink;
    private boolean down, held, running, queued;
    private long changedAt, changedFrame;
    QtePulse(Sink sink) { this.sink = sink; }
    boolean down() { return down; }
    void start(long now, long frame) {
        if (running) { held = queued = true; return; }
        held = running = down = true;
        changedAt = now; changedFrame = frame; sink.edge(true);
    }
    void lift() { held = false; }
    void tick(long now, long frame) {
        if (!running || now - changedAt < 55 || frame - changedFrame < 2) return;
        if (down) { down = false; sink.edge(false); }
        else if (held || queued) { queued = false; down = true; sink.edge(true); }
        else { running = false; return; }
        changedAt = now; changedFrame = frame;
    }
    void cancel() {
        if (down) sink.edge(false);
        down = held = running = queued = false;
    }
}
