package com.termux.waycomp;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.View;
import java.nio.charset.StandardCharsets;

public final class MainActivity extends Activity {
    private WaycompSurfaceView surfaceView;
    private String lastSyncedClip = "";

    static {
        System.loadLibrary("waycomp_jni");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        surfaceView = new WaycompSurfaceView(this);
        setContentView(surfaceView);

        nativeRegisterActivity();
        startForegroundService(new Intent(this, WaycompService.class));
        applyImmersiveFullscreen();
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
