package com.termux.waycomp;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;
import android.widget.LinearLayout;

import com.termux.waycomp.extrakeys.ExtraKeysBar;
import com.termux.waycomp.settings.SettingsActivity;
import com.termux.waycomp.settings.WaycompSettings;

import java.nio.charset.StandardCharsets;

public final class MainActivity extends Activity {
    private WaycompSurfaceView surfaceView;
    private ExtraKeysBar extraKeysBar;
    private WaycompSettings settings;
    private String lastSyncedClip = "";

    static {
        System.loadLibrary("waycomp_jni");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        settings = new WaycompSettings(this);

        surfaceView = new WaycompSurfaceView(this);
        extraKeysBar = new ExtraKeysBar(this,
                (evdev, state, meta) -> surfaceView.sendKey(evdev, state, meta),
                () -> startActivity(new Intent(this, SettingsActivity.class)));

        // The desktop takes all remaining height; the bar sits below it and never overlays it.
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.addView(surfaceView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        root.addView(extraKeysBar, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        setContentView(root);

        nativeRegisterActivity();
        startForegroundService(new Intent(this, WaycompService.class));
    }

    @Override
    protected void onResume() {
        super.onResume();
        applySettings();
    }

    @Override
    protected void onPause() {
        // Modifiers latched on the bar must not stay held down while the app is in the background.
        extraKeysBar.releaseLatched();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        nativeUnregisterActivity();
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveFullscreen();
            String clip = readClipboardText();
            if (!clip.isEmpty() && !clip.equals(lastSyncedClip)) {
                lastSyncedClip = clip;
                nativeSendClipboardText(clip);
            }
        }
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        if (surfaceView != null) {
            surfaceView.notifyDisplayMetrics();
        }
    }

    /** Re-reads persisted settings and applies each one to the running window. */
    private void applySettings() {
        if (settings.isFullscreen()) {
            applyImmersiveFullscreen();
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_VISIBLE);
        }

        switch (settings.getOrientation()) {
            case WaycompSettings.ORIENTATION_PORTRAIT:
                setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
                break;
            case WaycompSettings.ORIENTATION_LANDSCAPE:
                setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
                break;
            default:
                setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
                break;
        }

        if (settings.isKeepScreenOn()) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } else {
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }

        extraKeysBar.setKeys(settings.getExtraKeys().keys);
        extraKeysBar.setKeysVisible(settings.isExtraKeysVisible());
    }

    private void applyImmersiveFullscreen() {
        View decor = getWindow().getDecorView();
        decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
        );
    }

    public String readClipboardText() {
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm == null || !cm.hasPrimaryClip()) return "";
        ClipData clip = cm.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) return "";
        CharSequence text = clip.getItemAt(0).coerceToText(this);
        return text != null ? text.toString() : "";
    }

    public void writeClipboardText(String text) {
        if (text == null) return;
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm != null) {
            lastSyncedClip = text;
            cm.setPrimaryClip(ClipData.newPlainText("Termux:Waycomp", text));
        }
    }

    public void writeClipboardTextFromNative(final byte[] utf8Bytes) {
        if (utf8Bytes == null) return;
        final String text = new String(utf8Bytes, StandardCharsets.UTF_8);
        runOnUiThread(() -> writeClipboardText(text));
    }

    private native void nativeRegisterActivity();
    private native void nativeUnregisterActivity();
    private native void nativeSendClipboardText(String text);
}
