package com.prey.staticrecomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.CheckBox;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;

/** UT3's layout editor over an editable preview of the controls. Edits stay in the preview until
 *  Save; then the live overlay reloads them. */
final class TouchLayoutEditor extends Dialog {
    private final TouchControls controls;
    private final Spinner selection;
    private final SeekBar size;
    private final CheckBox visible;
    private final TextView caption;
    private final LinearLayout tools;
    private final int[] ids = {TouchLayout.FIRE, TouchLayout.FIRE2, TouchLayout.ALT, TouchLayout.JUMP, TouchLayout.DUCK,
        TouchLayout.USE, TouchLayout.RELOAD, TouchLayout.SPRINT, TouchLayout.WEAPON, TouchLayout.LEAN_LEFT,
        TouchLayout.LEAN_RIGHT, TouchLayout.MORE, TouchLayout.PAUSE, TouchLayout.TAB, TouchLayout.FLASHLIGHT, TouchLayout.STICK,
        TouchLayout.PREVIOUS_WEAPON, TouchLayout.NEXT_WEAPON, TouchLayout.SPECIAL, TouchLayout.SCREENSHOT};
    private final boolean russian;
    private boolean updating;

    /** scalePercent: the touch scale to preview, also when the settings dialog has not saved it yet. */
    TouchLayoutEditor(Activity activity, TouchControls.Host host, int scalePercent, Runnable saved) {
        super(activity, android.R.style.Theme_Material_NoActionBar_Fullscreen);
        russian = host.russian();
        FrameLayout root = new FrameLayout(activity);
        controls = new TouchControls(activity, host, false);
        controls.previewScale(scalePercent);
        root.addView(controls, new FrameLayout.LayoutParams(-1, -1));

        tools = new LinearLayout(activity);
        tools.setOrientation(LinearLayout.VERTICAL);
        tools.setPadding(dp(12), dp(6), dp(12), dp(6));
        tools.setBackgroundColor(0xED141820);
        caption = new TextView(activity);
        caption.setTextColor(0xFFFFFFFF);
        caption.setTextSize(12);
        tools.addView(caption);
        selection = new Spinner(activity);
        String[] names = new String[ids.length];
        for (int i = 0; i < ids.length; i++) names[i] = controls.editLabel(ids[i]);
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(activity, android.R.layout.simple_spinner_item, names) {
            @Override public View getView(int position, View recycled, ViewGroup parent) {
                TextView row = (TextView)super.getView(position, recycled, parent);
                row.setTextColor(0xFFFFFFFF); row.setBackgroundColor(0xFF252C38); return row;
            }
            @Override public View getDropDownView(int position, View recycled, ViewGroup parent) {
                TextView row = (TextView)super.getDropDownView(position, recycled, parent);
                row.setTextColor(0xFFFFFFFF); row.setBackgroundColor(0xFF252C38); return row;
            }
        };
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        selection.setAdapter(adapter);
        tools.addView(selection, new LinearLayout.LayoutParams(-1, dp(44)));
        selection.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> parent, View view, int index, long id) {
                if (!updating) { controls.editSelect(ids[index]); refresh(); }
            }
            @Override public void onNothingSelected(AdapterView<?> parent) { }
        });
        size = new SeekBar(activity);
        size.setMax(156);
        size.setContentDescription(russian ? "Размер кнопки" : "Control size");
        tools.addView(size, new LinearLayout.LayoutParams(-1, dp(40)));
        size.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int value, boolean user) {
                if (user && !updating) { controls.editSize(value + 44); refresh(); }
            }
            @Override public void onStartTrackingTouch(SeekBar bar) { }
            @Override public void onStopTrackingTouch(SeekBar bar) { }
        });
        visible = new CheckBox(activity);
        visible.setText(russian ? "Отображать элемент" : "Show control");
        visible.setTextColor(0xFFFFFFFF);
        tools.addView(visible, new LinearLayout.LayoutParams(-1, dp(40)));
        visible.setOnCheckedChangeListener((button, checked) -> { if (!updating) controls.editHidden(!checked); });
        LinearLayout actions = new LinearLayout(activity);
        actions.setGravity(Gravity.CENTER);
        tools.addView(actions);
        button(actions, russian ? "Сброс" : "Reset", () -> new AlertDialog.Builder(activity)
            .setMessage(russian ? "Вернуть исходную раскладку?" : "Restore the default layout?")
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(android.R.string.ok, (d, w) -> { controls.resetEditedLayout(); refresh(); }).show());
        button(actions, russian ? "Отмена" : "Cancel", this::dismiss);
        button(actions, russian ? "Сохранить" : "Save", () -> { controls.saveLayout(); saved.run(); dismiss(); });
        // The heading moves the tools out of the way of the controls under them.
        caption.setOnTouchListener(new View.OnTouchListener() {
            float x, y, tx, ty;
            @Override public boolean onTouch(View view, MotionEvent event) {
                if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
                    x = event.getRawX(); y = event.getRawY(); tx = tools.getTranslationX(); ty = tools.getTranslationY();
                } else if (event.getActionMasked() == MotionEvent.ACTION_MOVE) {
                    View parent = (View)tools.getParent();
                    if (parent != null) {
                        tools.setTranslationX(Math.max(-tools.getLeft(), Math.min(parent.getWidth() - tools.getRight(), tx + event.getRawX() - x)));
                        tools.setTranslationY(Math.max(-tools.getTop(), Math.min(parent.getHeight() - tools.getBottom(), ty + event.getRawY() - y)));
                    }
                }
                return true;
            }
        });
        int width = Math.min(activity.getResources().getDisplayMetrics().widthPixels, dp(330));
        root.addView(tools, new FrameLayout.LayoutParams(width, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        setContentView(root);
        controls.startEditing(this::refresh);
        android.view.Window window = getWindow();
        if (window != null) {
            window.setBackgroundDrawableResource(android.R.color.transparent);
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN);
            window.clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            WindowManager.LayoutParams attributes = window.getAttributes();
            attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            window.setAttributes(attributes);
            window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
            window.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        }
        tools.post(this::refresh);
    }

    private int dp(int value) { return Math.round(value * getContext().getResources().getDisplayMetrics().density); }

    private void button(LinearLayout row, String text, Runnable action) {
        TextView button = new TextView(getContext());
        button.setText(text); button.setTextSize(11); button.setTextColor(0xFFFFFFFF);
        button.setGravity(Gravity.CENTER); button.setBackgroundColor(0xFF344355); button.setFocusable(true);
        button.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public void onInitializeAccessibilityNodeInfo(View view, android.view.accessibility.AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(view, info); info.setClassName("android.widget.Button");
            }
        });
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, dp(44), 1);
        params.setMargins(dp(3), 0, dp(3), 0);
        row.addView(button, params);
        button.setOnClickListener(v -> action.run());
    }

    void refresh() {
        updating = true;
        for (int i = 0; i < ids.length; i++) if (ids[i] == controls.editSelection()) selection.setSelection(i);
        int diameter = Math.round(controls.editSize());
        size.setProgress(Math.max(0, diameter - 44));
        visible.setChecked(!controls.editHidden());
        caption.setText((russian ? "Кнопки — перетаскивать, размер — двумя пальцами. Панель — за заголовок. Размер: " :
            "Drag controls; pinch to resize. Drag this heading to move tools. Size: ") + diameter + " dp");
        updating = false;
    }
}
