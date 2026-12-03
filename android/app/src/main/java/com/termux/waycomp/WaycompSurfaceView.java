package com.termux.waycomp;

import android.content.Context;
import android.os.SystemClock;
import android.text.InputType;
import android.util.DisplayMetrics;
import android.view.Choreographer;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

public final class WaycompSurfaceView extends SurfaceView
        implements SurfaceHolder.Callback, Choreographer.FrameCallback {

    private static final int PTR_MOTION = 1;
    private static final int PTR_RELATIVE = 2;
    private static final int PTR_BUTTON = 3;
    private static final int PTR_AXIS = 4;
    private static final int TOUCH_DOWN = 1;
    private static final int TOUCH_UP = 2;
    private static final int TOUCH_MOTION = 3;
    private static final int TOUCH_FRAME = 4;
    private static final int TOUCH_CANCEL = 5;

    private static final int EVDEV_BTN_LEFT = 0x110;
    private static final int EVDEV_BTN_RIGHT = 0x111;
    private static final int EVDEV_BTN_MIDDLE = 0x112;

    private boolean surfaceActive = false;
    private long vsyncSeq = 0;
    private int lastButtonState = 0;
    private long threeFingerDownMs = 0;
    private int maxPointersInGesture = 0;

    public WaycompSurfaceView(Context context) {
        super(context);
        setFocusable(true);
        setFocusableInTouchMode(true);
        getHolder().addCallback(this);
    }

    @Override
    public boolean onCheckIsTextEditor() {
        return true;
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        outAttrs.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        return new BaseInputConnection(this, false) {
            @Override
            public boolean commitText(CharSequence text, int newCursorPosition) {
                if (text != null) {
                    sendSyntheticText(text);
                }
                return true;
            }

            @Override
            public boolean setComposingText(CharSequence text, int newCursorPosition) {
                return true;
            }

            @Override
            public boolean finishComposingText() {
                return true;
            }

            @Override
            public boolean deleteSurroundingText(int beforeLength, int afterLength) {
                int timeMs = (int) SystemClock.uptimeMillis();
                for (int i = 0; i < beforeLength; i++) {
                    nativeSendKeyEvent(timeMs, InputDispatcher.EVDEV_KEY_BACKSPACE, 1, 0);
                    nativeSendKeyEvent(timeMs, InputDispatcher.EVDEV_KEY_BACKSPACE, 0, 0);
                }
                return true;
            }
        };
    }

    private void sendSyntheticText(CharSequence text) {
        int timeMs = (int) SystemClock.uptimeMillis();
        for (int i = 0; i < text.length(); i++) {
            int packed = InputDispatcher.charToPackedEvdev(text.charAt(i));
            if (packed == 0) continue;
            int evdev = packed & 0xFFFF;
            boolean needShift = (packed & (1 << 16)) != 0;
            int mods = needShift ? KeyEvent.META_SHIFT_ON : 0;
            if (needShift) {
                nativeSendKeyEvent(timeMs, InputDispatcher.EVDEV_KEY_LEFTSHIFT, 1, mods);
            }
            nativeSendKeyEvent(timeMs, evdev, 1, mods);
            nativeSendKeyEvent(timeMs, evdev, 0, mods);
            if (needShift) {
                nativeSendKeyEvent(timeMs, InputDispatcher.EVDEV_KEY_LEFTSHIFT, 0, 0);
            }
        }
    }

    private void toggleSoftKeyboard() {
        requestFocus();
        InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.toggleSoftInput(InputMethodManager.SHOW_IMPLICIT, 0);
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        surfaceActive = nativeInitSurfaceControl(holder.getSurface());
        if (surfaceActive) {
            Choreographer.getInstance().postFrameCallback(this);
        }
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        notifyDisplayMetrics(width, height);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        surfaceActive = false;
        Choreographer.getInstance().removeFrameCallback(this);
        nativeDestroySurfaceControl();
    }

    public void notifyDisplayMetrics() {
        notifyDisplayMetrics(getWidth(), getHeight());
    }

    private void notifyDisplayMetrics(int widthPx, int heightPx) {
        if (widthPx <= 0 || heightPx <= 0) return;
        DisplayMetrics dm = getResources().getDisplayMetrics();
        float xdpi = dm.xdpi > 10.0f ? dm.xdpi : 360.0f;
        float ydpi = dm.ydpi > 10.0f ? dm.ydpi : 360.0f;
        int physWmm = Math.max(1, Math.round((widthPx / xdpi) * 25.4f));
        int physHmm = Math.max(1, Math.round((heightPx / ydpi) * 25.4f));
        int scale120 = Math.max(60, Math.round(dm.density * 120.0f));
        float hz = getDisplay() != null ? getDisplay().getRefreshRate() : 60.0f;
        nativeSendOutputConfig(widthPx, heightPx, physWmm, physHmm, Math.round(hz * 1000.0f), scale120, 0);
    }

    @Override
    public void doFrame(long frameTimeNanos) {
        if (!surfaceActive) return;
        float hz = getDisplay() != null ? getDisplay().getRefreshRate() : 60.0f;
        long periodNs = (long) (1_000_000_000.0 / Math.max(hz, 30.0f));
        nativeSendVsyncTick(frameTimeNanos, periodNs, ++vsyncSeq);
        Choreographer.getInstance().postFrameCallback(this);
    }

    private void dispatchMouseButtons(int timeMs, int newState) {
        int changed = newState ^ lastButtonState;
        if ((changed & MotionEvent.BUTTON_PRIMARY) != 0) {
            nativeSendPointerEvent(timeMs, PTR_BUTTON, 0, 0, EVDEV_BTN_LEFT,
                    (newState & MotionEvent.BUTTON_PRIMARY) != 0 ? 1 : 0);
        }
        if ((changed & MotionEvent.BUTTON_SECONDARY) != 0) {
            nativeSendPointerEvent(timeMs, PTR_BUTTON, 0, 0, EVDEV_BTN_RIGHT,
                    (newState & MotionEvent.BUTTON_SECONDARY) != 0 ? 1 : 0);
        }
        if ((changed & MotionEvent.BUTTON_TERTIARY) != 0) {
            nativeSendPointerEvent(timeMs, PTR_BUTTON, 0, 0, EVDEV_BTN_MIDDLE,
                    (newState & MotionEvent.BUTTON_TERTIARY) != 0 ? 1 : 0);
        }
        lastButtonState = newState;
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_MOUSE) != InputDevice.SOURCE_MOUSE) {
            return super.onGenericMotionEvent(event);
        }
        int timeMs = (int) event.getEventTime();
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_HOVER_MOVE) {
            nativeSendPointerEvent(timeMs, PTR_MOTION, event.getX(), event.getY(), 0, 0);
            return true;
        } else if (action == MotionEvent.ACTION_SCROLL) {
            float vscroll = event.getAxisValue(MotionEvent.AXIS_VSCROLL);
            float hscroll = event.getAxisValue(MotionEvent.AXIS_HSCROLL);
            if (vscroll != 0f) {
                nativeSendPointerEvent(timeMs, PTR_AXIS, 0, -vscroll * 15.0, 0, 0);
            }
            if (hscroll != 0f) {
                nativeSendPointerEvent(timeMs, PTR_AXIS, hscroll * 15.0, 0, 1, 0);
            }
            return true;
        } else if (action == MotionEvent.ACTION_BUTTON_PRESS || action == MotionEvent.ACTION_BUTTON_RELEASE) {
            dispatchMouseButtons(timeMs, event.getButtonState());
            return true;
        }
        return super.onGenericMotionEvent(event);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        int timeMs = (int) event.getEventTime();

        if ((event.getSource() & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE) {
            nativeSendPointerEvent(timeMs, PTR_MOTION, event.getX(), event.getY(), 0, 0);
            if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_UP) {
                int mask = event.getButtonState();
                if (action == MotionEvent.ACTION_DOWN && mask == 0) {
                    mask = MotionEvent.BUTTON_PRIMARY;
                }
                dispatchMouseButtons(timeMs, mask);
            }
            return true;
        }

        if (action == MotionEvent.ACTION_DOWN) {
            maxPointersInGesture = 1;
            threeFingerDownMs = 0;
        } else if (action == MotionEvent.ACTION_POINTER_DOWN) {
            if (event.getPointerCount() > maxPointersInGesture) {
                maxPointersInGesture = event.getPointerCount();
            }
            if (event.getPointerCount() == 3) {
                threeFingerDownMs = event.getEventTime();
            }
        } else if (action == MotionEvent.ACTION_UP) {
            if (maxPointersInGesture == 3 && threeFingerDownMs > 0 &&
                    (event.getEventTime() - threeFingerDownMs) < 350) {
                toggleSoftKeyboard();
            }
            maxPointersInGesture = 0;
            threeFingerDownMs = 0;
        } else if (action == MotionEvent.ACTION_CANCEL) {
            maxPointersInGesture = 0;
            threeFingerDownMs = 0;
        }

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int idx = event.getActionIndex();
                nativeSendTouchEvent(timeMs, TOUCH_DOWN, event.getPointerId(idx),
                        event.getX(idx), event.getY(idx), event.getPressure(idx));
                nativeSendTouchEvent(timeMs, TOUCH_FRAME, 0, 0, 0, 0);
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                for (int i = 0; i < event.getPointerCount(); i++) {
                    nativeSendTouchEvent(timeMs, TOUCH_MOTION, event.getPointerId(i),
                            event.getX(i), event.getY(i), event.getPressure(i));
                }
                nativeSendTouchEvent(timeMs, TOUCH_FRAME, 0, 0, 0, 0);
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int idx = event.getActionIndex();
                nativeSendTouchEvent(timeMs, TOUCH_UP, event.getPointerId(idx),
                        event.getX(idx), event.getY(idx), 0f);
                nativeSendTouchEvent(timeMs, TOUCH_FRAME, 0, 0, 0, 0);
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                nativeSendTouchEvent(timeMs, TOUCH_CANCEL, 0, 0, 0, 0);
                break;
            default:
                return super.onTouchEvent(event);
        }
        return true;
    }

    @Override
    public boolean onCapturedPointerEvent(MotionEvent event) {
        nativeSendPointerEvent((int) event.getEventTime(), PTR_RELATIVE,
                event.getX(), event.getY(), 0, 0);
        return true;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int action = event.getAction();
        if (action == KeyEvent.ACTION_MULTIPLE && event.getKeyCode() == KeyEvent.KEYCODE_UNKNOWN) {
            String chars = event.getCharacters();
            if (chars != null) {
                sendSyntheticText(chars);
                return true;
            }
        }
        if (action != KeyEvent.ACTION_DOWN && action != KeyEvent.ACTION_UP) {
            return super.dispatchKeyEvent(event);
        }
        int evdev = InputDispatcher.toEvdevKeycode(event);
        if (evdev <= 0) {
            return super.dispatchKeyEvent(event);
        }
        int state = (action == KeyEvent.ACTION_DOWN) ? 1 : 0;
        nativeSendKeyEvent((int) event.getEventTime(), evdev, state, event.getMetaState());
        return true;
    }

    /**
     * Sends a key transition from on-screen controls (the extra-keys bar) through the same
     * native path as hardware keys. {@code state} is 1 for press and 0 for release.
     */
    public void sendKey(int evdevKeycode, int state, int metaState) {
        nativeSendKeyEvent((int) SystemClock.uptimeMillis(), evdevKeycode, state, metaState);
    }

    private native boolean nativeInitSurfaceControl(Surface surface);
    private native void nativeDestroySurfaceControl();
    private native void nativeSendOutputConfig(
            int widthPx, int heightPx, int physWmm, int physHmm,
            int refreshMhz, int scale120, int transform);
    private native void nativeSendTouchEvent(
            int timeMs, int op, int slotId, double x, double y, float pressure);
    private native void nativeSendPointerEvent(
            int timeMs, int op, double xOrDx, double yOrDy, int buttonOrAxis, int state);
    private native void nativeSendKeyEvent(int timeMs, int evdevKeycode, int state, int modifiers);
    private native void nativeSendVsyncTick(long vsyncTimeNs, long periodNs, long frameSeq);
}
