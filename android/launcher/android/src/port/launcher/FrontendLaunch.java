package port.launcher;

import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import java.lang.ref.WeakReference;
import java.util.Collections;

/** Public no-Recents frontend entry. It uses the launcher's existing startup transaction. */
public final class FrontendLaunch extends LauncherActivity {
    private static WeakReference<FrontendLaunch> active = new WeakReference<>(null);
    private String edition;
    private boolean pending = true, revealed;
    private View content;

    private String parse(Intent intent) {
        if (intent == null) throw new IllegalArgumentException("Missing intent");
        Bundle extras = intent.getExtras();
        return Frontend.parse(intent.getAction(), Frontend.action(this), extras == null ? Collections.emptySet() : extras.keySet(),
            extras == null ? null : extras.get(Frontend.EXTRA_EDITION),
            intent.getData() != null || intent.getType() != null || intent.getClipData() != null || intent.getSelector() != null);
    }

    @Override protected void onCreate(Bundle state) {
        try { edition = parse(getIntent()); }
        catch (RuntimeException error) { superInvalid(state); return; }
        FrontendLaunch previous = active.get();
        if (previous != null && !previous.isFinishing() && !previous.isDestroyed()) {
            previous.accept(edition); superInvalid(state); return;
        }
        active = new WeakReference<>(this);
        if (state != null) {
            edition = state.getString("frontend.edition", edition);
            pending = state.getBoolean("frontend.pending", true);
            revealed = state.getBoolean("frontend.revealed", false);
        }
        // Never forward the external extras/flags/data into the launcher's internal interface.
        setIntent(new Intent(this, FrontendLaunch.class));
        super.onCreate(state);
    }

    /** Invalid/redundant entries never initialize game or launcher state. */
    private void superInvalid(Bundle state) { super.onCreateRejectedFrontend(state); finish(); }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        try { accept(parse(intent)); } catch (RuntimeException error) { android.util.Log.w("Launcher", "Rejected frontend intent", error); }
    }
    private void accept(String requested) {
        if (!pending) { edition = requested; pending = true; }
        // While the transaction is in progress, repeated requests coalesce into its first target.
        frontendRequestChanged();
    }
    String edition() { return edition.isEmpty() ? Frontend.last(this) : edition; }
    boolean pending() { return pending; }
    void consumed() { pending = false; }
    void reveal() {
        revealed = true;
        if (content != null) content.setVisibility(View.VISIBLE);
    }
    @Override public void setContentView(View view) {
        content = view; view.setVisibility(revealed ? View.VISIBLE : View.INVISIBLE); super.setContentView(view);
    }
    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putString("frontend.edition", edition); state.putBoolean("frontend.pending", pending);
        state.putBoolean("frontend.revealed", revealed);
    }
    @Override protected void onDestroy() {
        if (active.get() == this) active.clear();
        super.onDestroy();
    }
}
