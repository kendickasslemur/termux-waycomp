package com.termux.waycomp.settings;

import android.app.Activity;
import android.os.Bundle;
import android.preference.EditTextPreference;
import android.preference.Preference;
import android.preference.PreferenceFragment;
import android.widget.Toast;

import com.termux.waycomp.R;
import com.termux.waycomp.extrakeys.ExtraKeySpec;

/**
 * Preferences screen. Values are written straight to SharedPreferences; the display activity
 * re-reads them in onResume, so changes apply as soon as the user returns to the desktop.
 */
public final class SettingsActivity extends Activity {

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getFragmentManager().beginTransaction()
                .replace(android.R.id.content, new SettingsFragment())
                .commit();
    }

    public static final class SettingsFragment extends PreferenceFragment {

        @Override
        public void onCreate(Bundle savedInstanceState) {
            super.onCreate(savedInstanceState);
            getPreferenceManager().setSharedPreferencesName(WaycompSettings.PREFS_NAME);
            addPreferencesFromResource(R.xml.waycomp_preferences);
            wireExtraKeysValidation();
            wireResetDefaults();
        }

        private void wireExtraKeysValidation() {
            EditTextPreference keys = (EditTextPreference) findPreference(WaycompSettings.KEY_EXTRA_KEYS_CONFIG);
            if (keys == null) return;
            keys.setOnPreferenceChangeListener((preference, newValue) -> {
                String text = newValue == null ? "" : newValue.toString();
                ExtraKeySpec.ParseResult parsed = ExtraKeySpec.parse(text);
                if (parsed.keys.isEmpty()) {
                    Toast.makeText(getActivity(),
                            "No valid keys. Use names such as ESC, TAB, CTRL, UP.",
                            Toast.LENGTH_LONG).show();
                    return false;
                }
                if (!parsed.unknownNames.isEmpty()) {
                    Toast.makeText(getActivity(),
                            "Ignored unknown keys: " + String.join(", ", parsed.unknownNames),
                            Toast.LENGTH_LONG).show();
                }
                return true;
            });
        }

        private void wireResetDefaults() {
            Preference reset = findPreference("reset_defaults");
            if (reset == null) return;
            reset.setOnPreferenceClickListener(p -> {
                new WaycompSettings(getActivity()).resetToDefaults();
                getPreferenceScreen().removeAll();
                addPreferencesFromResource(R.xml.waycomp_preferences);
                wireExtraKeysValidation();
                wireResetDefaults();
                Toast.makeText(getActivity(), "Defaults restored", Toast.LENGTH_SHORT).show();
                return true;
            });
        }
    }
}
