package com.termux.waycomp;

import android.view.KeyEvent;

/**
 * Translates Android KeyEvent keycodes and committed IME ASCII characters
 * into Linux input-event-codes (evdev KEY_*).
 */
public final class InputDispatcher {
    public static final int EVDEV_KEY_LEFTSHIFT = 42;
    public static final int EVDEV_KEY_BACKSPACE = 14;
    public static final int EVDEV_KEY_TAB = 15;
    public static final int EVDEV_KEY_ENTER = 28;
    public static final int EVDEV_KEY_SPACE = 57;

    private InputDispatcher() {}

    public static int toEvdevKeycode(KeyEvent event) {
        int scan = event.getScanCode();
        if (scan > 0) {
            return scan;
        }
        switch (event.getKeyCode()) {
            case KeyEvent.KEYCODE_ESCAPE: return 1;
            case KeyEvent.KEYCODE_1: return 2;
            case KeyEvent.KEYCODE_2: return 3;
            case KeyEvent.KEYCODE_3: return 4;
            case KeyEvent.KEYCODE_4: return 5;
            case KeyEvent.KEYCODE_5: return 6;
            case KeyEvent.KEYCODE_6: return 7;
            case KeyEvent.KEYCODE_7: return 8;
            case KeyEvent.KEYCODE_8: return 9;
            case KeyEvent.KEYCODE_9: return 10;
            case KeyEvent.KEYCODE_0: return 11;
            case KeyEvent.KEYCODE_MINUS: return 12;
            case KeyEvent.KEYCODE_EQUALS: return 13;
            case KeyEvent.KEYCODE_DEL: return 14;
            case KeyEvent.KEYCODE_TAB: return 15;
            case KeyEvent.KEYCODE_Q: return 16;
            case KeyEvent.KEYCODE_W: return 17;
            case KeyEvent.KEYCODE_E: return 18;
            case KeyEvent.KEYCODE_R: return 19;
            case KeyEvent.KEYCODE_T: return 20;
            case KeyEvent.KEYCODE_Y: return 21;
            case KeyEvent.KEYCODE_U: return 22;
            case KeyEvent.KEYCODE_I: return 23;
            case KeyEvent.KEYCODE_O: return 24;
            case KeyEvent.KEYCODE_P: return 25;
            case KeyEvent.KEYCODE_LEFT_BRACKET: return 26;
            case KeyEvent.KEYCODE_RIGHT_BRACKET: return 27;
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_NUMPAD_ENTER: return 28;
            case KeyEvent.KEYCODE_CTRL_LEFT: return 29;
            case KeyEvent.KEYCODE_A: return 30;
            case KeyEvent.KEYCODE_S: return 31;
            case KeyEvent.KEYCODE_D: return 32;
            case KeyEvent.KEYCODE_F: return 33;
            case KeyEvent.KEYCODE_G: return 34;
            case KeyEvent.KEYCODE_H: return 35;
            case KeyEvent.KEYCODE_J: return 36;
            case KeyEvent.KEYCODE_K: return 37;
            case KeyEvent.KEYCODE_L: return 38;
            case KeyEvent.KEYCODE_SEMICOLON: return 39;
            case KeyEvent.KEYCODE_APOSTROPHE: return 40;
            case KeyEvent.KEYCODE_GRAVE: return 41;
            case KeyEvent.KEYCODE_SHIFT_LEFT: return 42;
            case KeyEvent.KEYCODE_BACKSLASH: return 43;
            case KeyEvent.KEYCODE_Z: return 44;
            case KeyEvent.KEYCODE_X: return 45;
            case KeyEvent.KEYCODE_C: return 46;
            case KeyEvent.KEYCODE_V: return 47;
            case KeyEvent.KEYCODE_B: return 48;
            case KeyEvent.KEYCODE_N: return 49;
            case KeyEvent.KEYCODE_M: return 50;
            case KeyEvent.KEYCODE_COMMA: return 51;
            case KeyEvent.KEYCODE_PERIOD: return 52;
            case KeyEvent.KEYCODE_SLASH: return 53;
            case KeyEvent.KEYCODE_SHIFT_RIGHT: return 54;
            case KeyEvent.KEYCODE_ALT_LEFT: return 56;
            case KeyEvent.KEYCODE_SPACE: return 57;
            case KeyEvent.KEYCODE_CAPS_LOCK: return 58;
            case KeyEvent.KEYCODE_F1: return 59;
            case KeyEvent.KEYCODE_F2: return 60;
            case KeyEvent.KEYCODE_F3: return 61;
            case KeyEvent.KEYCODE_F4: return 62;
            case KeyEvent.KEYCODE_F5: return 63;
            case KeyEvent.KEYCODE_F6: return 64;
            case KeyEvent.KEYCODE_F7: return 65;
            case KeyEvent.KEYCODE_F8: return 66;
            case KeyEvent.KEYCODE_F9: return 67;
            case KeyEvent.KEYCODE_F10: return 68;
            case KeyEvent.KEYCODE_F11: return 87;
            case KeyEvent.KEYCODE_F12: return 88;
            case KeyEvent.KEYCODE_CTRL_RIGHT: return 97;
            case KeyEvent.KEYCODE_SYSRQ: return 99;
            case KeyEvent.KEYCODE_ALT_RIGHT: return 100;
            case KeyEvent.KEYCODE_MOVE_HOME: return 102;
            case KeyEvent.KEYCODE_DPAD_UP: return 103;
            case KeyEvent.KEYCODE_PAGE_UP: return 104;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 105;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 106;
            case KeyEvent.KEYCODE_MOVE_END: return 107;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 108;
            case KeyEvent.KEYCODE_PAGE_DOWN: return 109;
            case KeyEvent.KEYCODE_INSERT: return 110;
            case KeyEvent.KEYCODE_FORWARD_DEL: return 111;
            case KeyEvent.KEYCODE_META_LEFT: return 125;
            case KeyEvent.KEYCODE_META_RIGHT: return 126;
            case KeyEvent.KEYCODE_MENU: return 139;
            default: return 0;
        }
    }

    /**
     * Maps a printable US ASCII character (or \n/\t) to packed [evdevKeycode | (shiftFlag << 16)].
     * Returns 0 if unmapped.
     */
    public static int charToPackedEvdev(char c) {
        int code = 0;
        boolean shift = false;
        switch (c) {
            case '\n': code = 28; break;
            case '\t': code = 15; break;
            case ' ': code = 57; break;
            case 'a': code = 30; break; case 'A': code = 30; shift = true; break;
            case 'b': code = 48; break; case 'B': code = 48; shift = true; break;
            case 'c': code = 46; break; case 'C': code = 46; shift = true; break;
            case 'd': code = 32; break; case 'D': code = 32; shift = true; break;
            case 'e': code = 18; break; case 'E': code = 18; shift = true; break;
            case 'f': code = 33; break; case 'F': code = 33; shift = true; break;
            case 'g': code = 34; break; case 'G': code = 34; shift = true; break;
            case 'h': code = 35; break; case 'H': code = 35; shift = true; break;
            case 'i': code = 23; break; case 'I': code = 23; shift = true; break;
            case 'j': code = 36; break; case 'J': code = 36; shift = true; break;
            case 'k': code = 37; break; case 'K': code = 37; shift = true; break;
            case 'l': code = 38; break; case 'L': code = 38; shift = true; break;
            case 'm': code = 50; break; case 'M': code = 50; shift = true; break;
            case 'n': code = 49; break; case 'N': code = 49; shift = true; break;
            case 'o': code = 24; break; case 'O': code = 24; shift = true; break;
            case 'p': code = 25; break; case 'P': code = 25; shift = true; break;
            case 'q': code = 16; break; case 'Q': code = 16; shift = true; break;
            case 'r': code = 19; break; case 'R': code = 19; shift = true; break;
            case 's': code = 31; break; case 'S': code = 31; shift = true; break;
            case 't': code = 20; break; case 'T': code = 20; shift = true; break;
            case 'u': code = 22; break; case 'U': code = 22; shift = true; break;
            case 'v': code = 47; break; case 'V': code = 47; shift = true; break;
            case 'w': code = 17; break; case 'W': code = 17; shift = true; break;
            case 'x': code = 45; break; case 'X': code = 45; shift = true; break;
            case 'y': code = 21; break; case 'Y': code = 21; shift = true; break;
            case 'z': code = 44; break; case 'Z': code = 44; shift = true; break;
            case '1': code = 2; break; case '!': code = 2; shift = true; break;
            case '2': code = 3; break; case '@': code = 3; shift = true; break;
            case '3': code = 4; break; case '#': code = 4; shift = true; break;
            case '4': code = 5; break; case '$': code = 5; shift = true; break;
            case '5': code = 6; break; case '%': code = 6; shift = true; break;
            case '6': code = 7; break; case '^': code = 7; shift = true; break;
            case '7': code = 8; break; case '&': code = 8; shift = true; break;
            case '8': code = 9; break; case '*': code = 9; shift = true; break;
            case '9': code = 10; break; case '(': code = 10; shift = true; break;
            case '0': code = 11; break; case ')': code = 11; shift = true; break;
            case '-': code = 12; break; case '_': code = 12; shift = true; break;
            case '=': code = 13; break; case '+': code = 13; shift = true; break;
            case '[': code = 26; break; case '{': code = 26; shift = true; break;
            case ']': code = 27; break; case '}': code = 27; shift = true; break;
            case ';': code = 39; break; case ':': code = 39; shift = true; break;
            case '\'': code = 40; break; case '"': code = 40; shift = true; break;
            case '`': code = 41; break; case '~': code = 41; shift = true; break;
            case '\\': code = 43; break; case '|': code = 43; shift = true; break;
            case ',': code = 51; break; case '<': code = 51; shift = true; break;
            case '.': code = 52; break; case '>': code = 52; shift = true; break;
            case '/': code = 53; break; case '?': code = 53; shift = true; break;
            default: return 0;
        }
        return code | (shift ? (1 << 16) : 0);
    }
}
