# Android app: settings and extra keys

This document covers the user-facing controls in the `Termux:Waycomp` APK. For the
display pipeline and the daemon, see [`ARCHITECTURE.md`](ARCHITECTURE.md).

## Opening settings

- **Settings button (⚙)**: the rightmost button on the bottom bar. It is always visible,
  even when the extra keys row is hidden, so the settings screen stays reachable.

## Settings

Settings are saved to the app's private preferences file (`waycomp_settings`) and survive
app restarts. The desktop re-reads them every time it resumes, so a change takes effect as
soon as you return from the settings screen.

| Setting | Default | Effect |
| --- | --- | --- |
| Fullscreen | On | Hides the Android status and navigation bars. Off keeps them visible. |
| Screen orientation | Follow device rotation | Locks the activity to portrait or landscape, or follows the sensor. |
| Keep screen on | Off | Prevents the screen from sleeping while the app is in the foreground. |
| Show extra keys bar | On | Shows or hides the key row. The settings button stays visible. |
| Extra keys layout | `ESC,TAB,CTRL,ALT,SHIFT,HOME,UP,END,PGUP,LEFT,DOWN,RIGHT,PGDN,INS,DEL` | Comma-separated key names, in order. |
| Restore defaults | - | Resets every setting above. |

### Extra keys layout

Names are case-insensitive. Supported names:

- Modifiers: `CTRL`, `ALT`, `SHIFT`
- Navigation: `ESC`, `TAB`, `HOME`, `END`, `INS`, `DEL`, `PGUP`, `PGDN`
- Arrows: `UP`, `DOWN`, `LEFT`, `RIGHT`
- Function keys: `F1` through `F12`

Behaviour when the layout is edited:

- If the text yields no valid keys, the change is rejected and a message is shown.
- Unknown names are ignored, and the message lists them. The valid keys still apply.
- If a saved layout somehow yields no valid keys at runtime, the default bar is used.

## Using the extra keys bar

- Tap a normal key (for example `TAB` or `UP`) to send it as a press and release.
- Ctrl, Alt and Shift **latch**: one tap holds the modifier down and the button is highlighted.
  The modifier is released after the next key you tap on this bar. Tap a latched modifier
  again to release it without sending anything else.
- Latched modifiers are also released when the app is paused, or when the key row is hidden.
- Hardware keyboard keys are unaffected by the bar. A latched modifier is only passed along
  with bar keys.

## Limitations

- The bar sends keys through the same native path as hardware keys. Whether a given
  compositor reacts to every combination depends on the compositor and its keymap.
- The virtual mouse cursor and touch modes are **not** implemented in this version. Those
  are the next milestone.

## Verification status

- The key-layout parser (`ExtraKeySpec`) is covered by JVM unit tests in
  `android/app/src/test/java/com/termux/waycomp/extrakeys/`. CI runs them with
  `gradle testDebugUnitTest`.
- The Android UI (settings screen, bar, lifecycle handling) is **not** covered by automated
  tests yet. It has been syntax-checked, but it has not been compiled against the Android SDK
  in the development environment, and it has not been run on a device. The CI APK build is the
  first full compile check. Device-side checks: install the APK, open settings, change each
  option, restart the app and confirm the change persists, and type with the bar keys in a
  compositor.
