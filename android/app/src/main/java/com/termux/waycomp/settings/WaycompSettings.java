package com.termux.waycomp.settings;

import android.content.Context;
import android.content.SharedPreferences;

import com.termux.waycomp.extrakeys.ExtraKeySpec;

/**
 * Typed access to the persisted app preferences.
 *
 * <p>All keys live in one SharedPreferences file. Defaults are defined here once, so the
 * settings screen, the activity and the tests cannot disagree about them.
 */
public final class WaycompSettings {

    public static final String PREFS_NAME = "waycomp_settings";

    public static final String KEY_FULLSCREEN = "fullscreen";
    public static final String KEY_ORIENTATION = "orientation";
    public static final String KEY_KEEP_SCREEN_ON = "keep_screen_on";
    public static final String KEY_EXTRA_KEYS_VISIBLE = "extra_keys_visible";
    public static final String KEY_EXTRA_KEYS_CONFIG = "extra_keys_config";

    public static final String ORIENTATION_AUTO = "auto";
    public static final String ORIENTATION_PORTRAIT = "portrait";
    public static final String ORIENTATION_LANDSCAPE = "landscape";

    public static final boolean DEFAULT_FULLSCREEN = true;
    public static final String DEFAULT_ORIENTATION = ORIENTATION_AUTO;
    public static final boolean DEFAULT_KEEP_SCREEN_ON = false;
    public static final boolean DEFAULT_EXTRA_KEYS_VISIBLE = true;
    public static final String DEFAULT_EXTRA_KEYS_CONFIG = ExtraKeySpec.DEFAULT_CONFIG;

    private final SharedPreferences prefs;

    public WaycompSettings(Context context) {
        this.prefs = context.getApplicationContext()
                .getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    }

    public boolean isFullscreen() {
        return prefs.getBoolean(KEY_FULLSCREEN, DEFAULT_FULLSCREEN);
    }

    /** Returns one of the ORIENTATION_* constants. Unknown stored values fall back to auto. */
    public String getOrientation() {
        String value = prefs.getString(KEY_ORIENTATION, DEFAULT_ORIENTATION);
        if (ORIENTATION_PORTRAIT.equals(value) || ORIENTATION_LANDSCAPE.equals(value)) {
            return value;
        }
        return ORIENTATION_AUTO;
    }

    public boolean isKeepScreenOn() {
        return prefs.getBoolean(KEY_KEEP_SCREEN_ON, DEFAULT_KEEP_SCREEN_ON);
    }

    public boolean isExtraKeysVisible() {
        return prefs.getBoolean(KEY_EXTRA_KEYS_VISIBLE, DEFAULT_EXTRA_KEYS_VISIBLE);
    }

    public String getExtraKeysConfig() {
        return prefs.getString(KEY_EXTRA_KEYS_CONFIG, DEFAULT_EXTRA_KEYS_CONFIG);
    }

    /**
     * Returns the configured extra keys, or the default bar if the stored string yields no
     * valid keys. Stops an empty or fully-invalid setting from leaving the user with no way
     * to send Esc, Tab or the arrows.
     */
    public ExtraKeySpec.ParseResult getExtraKeys() {
        ExtraKeySpec.ParseResult parsed = ExtraKeySpec.parse(getExtraKeysConfig());
        if (parsed.keys.isEmpty()) {
            return ExtraKeySpec.parse(DEFAULT_EXTRA_KEYS_CONFIG);
        }
        return parsed;
    }

    public void setExtraKeysConfig(String config) {
        prefs.edit().putString(KEY_EXTRA_KEYS_CONFIG, config).apply();
    }

    public void resetToDefaults() {
        prefs.edit().clear().apply();
    }

    public SharedPreferences raw() {
        return prefs;
    }
}
