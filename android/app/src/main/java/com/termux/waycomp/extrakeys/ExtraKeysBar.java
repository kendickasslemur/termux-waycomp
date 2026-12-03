package com.termux.waycomp.extrakeys;

import android.content.Context;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * A row of configurable extra keys below the desktop surface.
 *
 * <p>Ctrl, Alt and Shift latch: a tap holds the modifier down, and it is released after the
 * next non-modifier key from this bar. Keys are delivered through {@link KeySink}, which the
 * surface view implements, so they travel the same input path as hardware keyboard events.
 *
 * <p>The row always ends with a settings button, so the preferences screen stays reachable
 * even when the keys themselves are hidden.
 */
public final class ExtraKeysBar extends LinearLayout {

    /** Receives evdev key transitions. {@code state} is 1 for press and 0 for release. */
    public interface KeySink {
        void sendKey(int evdevKeycode, int state, int metaState);
    }

    /** Opens the settings screen. */
    public interface SettingsOpener {
        void openSettings();
    }

    private final KeySink sink;
    private final SettingsOpener settingsOpener;
    private final HorizontalScrollView keyScroll;
    private final LinearLayout keyRow;
    /** Latched modifiers, keyed by evdev code, in press order. */
    private final Map<Integer, Button> latched = new LinkedHashMap<>();
    private final Map<Integer, Button> modifierButtons = new LinkedHashMap<>();

    public ExtraKeysBar(Context context, KeySink sink, SettingsOpener settingsOpener) {
        super(context);
        this.sink = sink;
        this.settingsOpener = settingsOpener;
        setOrientation(HORIZONTAL);
        setGravity(Gravity.CENTER_VERTICAL);
        setFocusable(false);

        keyScroll = new HorizontalScrollView(context);
        keyScroll.setFocusable(false);
        keyScroll.setHorizontalScrollBarEnabled(false);
        keyRow = new LinearLayout(context);
        keyRow.setOrientation(HORIZONTAL);
        keyRow.setFocusable(false);
        keyScroll.addView(keyRow);
        addView(keyScroll, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f));

        Button settings = makeButton(context, "⚙");
        settings.setOnClickListener(v -> settingsOpener.openSettings());
        addView(settings, new LayoutParams(dp(context, 48), LayoutParams.WRAP_CONTENT));
    }

    /** Replaces the bar contents. Any latched modifiers are released first. */
    public void setKeys(List<ExtraKeySpec> keys) {
        releaseLatched();
        keyRow.removeAllViews();
        modifierButtons.clear();
        for (ExtraKeySpec key : keys) {
            Button b = makeButton(getContext(), key.label);
            b.setOnClickListener(v -> onKeyTapped(key));
            keyRow.addView(b, new LinearLayout.LayoutParams(
                    LayoutParams.WRAP_CONTENT, LayoutParams.MATCH_PARENT));
            if (key.modifier) {
                modifierButtons.put(key.evdev, b);
            }
        }
    }

    /**
     * Shows or hides the key row. The settings button stays visible either way. Hiding the
     * row also releases any latched modifiers so none stay held with no visible way to clear them.
     */
    public void setKeysVisible(boolean visible) {
        if (!visible) {
            releaseLatched();
        }
        keyScroll.setVisibility(visible ? VISIBLE : GONE);
    }

    /** Releases latched modifiers without sending anything else. Call when the app pauses. */
    public void releaseLatched() {
        if (latched.isEmpty()) return;
        for (Integer evdev : latched.keySet()) {
            sink.sendKey(evdev, 0, 0);
        }
        latched.clear();
        refreshModifierButtons();
    }

    private void onKeyTapped(ExtraKeySpec key) {
        if (key.modifier) {
            if (latched.containsKey(key.evdev)) {
                latched.remove(key.evdev);
                sink.sendKey(key.evdev, 0, currentMeta());
            } else {
                latched.put(key.evdev, modifierButtons.get(key.evdev));
                sink.sendKey(key.evdev, 1, currentMeta());
            }
            refreshModifierButtons();
            return;
        }

        int meta = currentMeta();
        sink.sendKey(key.evdev, 1, meta);
        sink.sendKey(key.evdev, 0, meta);
        releaseLatched();
    }

    private int currentMeta() {
        int meta = 0;
        for (Integer evdev : latched.keySet()) {
            meta |= metaBitFor(evdev);
        }
        return meta;
    }

    private void refreshModifierButtons() {
        for (Map.Entry<Integer, Button> e : modifierButtons.entrySet()) {
            boolean on = latched.containsKey(e.getKey());
            e.getValue().setSelected(on);
            e.getValue().setAlpha(on ? 1f : 0.75f);
        }
    }

    static int metaBitFor(int evdev) {
        switch (evdev) {
            case ExtraKeySpec.KEY_LEFTCTRL: return KeyEvent.META_CTRL_ON;
            case ExtraKeySpec.KEY_LEFTALT: return KeyEvent.META_ALT_ON;
            case ExtraKeySpec.KEY_LEFTSHIFT: return KeyEvent.META_SHIFT_ON;
            default: return 0;
        }
    }

    private static Button makeButton(Context context, String text) {
        Button b = new Button(context);
        b.setText(text);
        b.setAllCaps(false);
        b.setFocusable(false);
        b.setFocusableInTouchMode(false);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        int pad = dp(context, 6);
        b.setPadding(pad, 0, pad, 0);
        b.setBackgroundColor(0xFF2B2B2B);
        b.setTextColor(0xFFEFEFEF);
        return b;
    }

    private static int dp(Context context, int value) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, value, context.getResources().getDisplayMetrics()));
    }
}
