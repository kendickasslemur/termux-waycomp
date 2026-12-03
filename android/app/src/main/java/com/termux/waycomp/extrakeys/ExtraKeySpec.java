package com.termux.waycomp.extrakeys;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * One key shown on the extra-keys bar, plus the Linux evdev keycode it sends.
 *
 * <p>This class has no Android dependencies so the configuration parser can be
 * covered by plain JVM unit tests.
 */
public final class ExtraKeySpec {

    /** Evdev keycodes (linux/input-event-codes.h) for keys the bar can send. */
    public static final int KEY_ESC = 1;
    public static final int KEY_TAB = 15;
    public static final int KEY_LEFTCTRL = 29;
    public static final int KEY_LEFTSHIFT = 42;
    public static final int KEY_LEFTALT = 56;
    public static final int KEY_HOME = 102;
    public static final int KEY_UP = 103;
    public static final int KEY_PAGEUP = 104;
    public static final int KEY_LEFT = 105;
    public static final int KEY_RIGHT = 106;
    public static final int KEY_END = 107;
    public static final int KEY_DOWN = 108;
    public static final int KEY_PAGEDOWN = 109;
    public static final int KEY_INSERT = 110;
    public static final int KEY_DELETE = 111;

    /** Bar contents used when the user has not configured anything. */
    public static final String DEFAULT_CONFIG =
            "ESC,TAB,CTRL,ALT,SHIFT,HOME,UP,END,PGUP,LEFT,DOWN,RIGHT,PGDN,INS,DEL";

    private static final Map<String, ExtraKeySpec> TABLE = buildTable();

    public final String label;
    public final int evdev;
    public final boolean modifier;

    private ExtraKeySpec(String label, int evdev, boolean modifier) {
        this.label = label;
        this.evdev = evdev;
        this.modifier = modifier;
    }

    private static Map<String, ExtraKeySpec> buildTable() {
        Map<String, ExtraKeySpec> t = new HashMap<>();
        put(t, "ESC", KEY_ESC, false);
        put(t, "TAB", KEY_TAB, false);
        put(t, "CTRL", KEY_LEFTCTRL, true);
        put(t, "ALT", KEY_LEFTALT, true);
        put(t, "SHIFT", KEY_LEFTSHIFT, true);
        put(t, "HOME", KEY_HOME, false);
        put(t, "END", KEY_END, false);
        put(t, "INS", KEY_INSERT, false);
        put(t, "DEL", KEY_DELETE, false);
        put(t, "PGUP", KEY_PAGEUP, false);
        put(t, "PGDN", KEY_PAGEDOWN, false);
        put(t, "UP", KEY_UP, false);
        put(t, "DOWN", KEY_DOWN, false);
        put(t, "LEFT", KEY_LEFT, false);
        put(t, "RIGHT", KEY_RIGHT, false);
        // F1..F10 are evdev 59..68, F11 is 87, F12 is 88.
        for (int i = 1; i <= 10; i++) {
            put(t, "F" + i, 58 + i, false);
        }
        put(t, "F11", 87, false);
        put(t, "F12", 88, false);
        return Collections.unmodifiableMap(t);
    }

    private static void put(Map<String, ExtraKeySpec> t, String label, int evdev, boolean modifier) {
        t.put(label, new ExtraKeySpec(label, evdev, modifier));
    }

    /** Names accepted in the configuration string, in a stable order for the settings UI. */
    public static List<String> supportedNames() {
        List<String> names = new ArrayList<>(TABLE.keySet());
        Collections.sort(names);
        return names;
    }

    /** Returns the spec for a name such as {@code "ctrl"} or {@code "PgUp"}, or {@code null}. */
    public static ExtraKeySpec lookup(String name) {
        if (name == null) return null;
        return TABLE.get(name.trim().toUpperCase(Locale.ROOT));
    }

    /** Result of parsing a configuration string. */
    public static final class ParseResult {
        public final List<ExtraKeySpec> keys;
        public final List<String> unknownNames;

        ParseResult(List<ExtraKeySpec> keys, List<String> unknownNames) {
            this.keys = Collections.unmodifiableList(keys);
            this.unknownNames = Collections.unmodifiableList(unknownNames);
        }
    }

    /**
     * Parses a comma-separated list such as {@code "ESC,TAB,CTRL"}. Blank entries are skipped.
     * Unknown names are reported in {@link ParseResult#unknownNames} rather than failing the
     * whole configuration, so one typo does not hide the rest of the bar.
     */
    public static ParseResult parse(String config) {
        List<ExtraKeySpec> keys = new ArrayList<>();
        List<String> unknown = new ArrayList<>();
        if (config != null) {
            for (String raw : config.split(",")) {
                String name = raw.trim();
                if (name.isEmpty()) continue;
                ExtraKeySpec spec = lookup(name);
                if (spec == null) {
                    unknown.add(name);
                } else {
                    keys.add(spec);
                }
            }
        }
        return new ParseResult(keys, unknown);
    }
}
