package io.github.harryl0l.a17;

import android.accessibilityservice.AccessibilityService;
import android.content.Intent;
import android.view.accessibility.AccessibilityEvent;

/**
 * For two taps on Android 17's home screen and for its screen timeout.
 * Locks the phone as its power button does, so the fingerprint still opens it
 * (after a device admin's lock only the PIN does). Android gives that right to
 * accessibility services alone; this one asks for no events and no content.
 */
public final class LockService extends AccessibilityService {
    private static volatile LockService on;

    static boolean allowed() { return on != null; }

    static boolean lock() {
        LockService s = on;
        return s != null && s.performGlobalAction(GLOBAL_ACTION_LOCK_SCREEN);
    }

    @Override protected void onServiceConnected() { on = this; }

    @Override public boolean onUnbind(Intent i) {
        on = null;
        return false;
    }

    @Override public void onDestroy() {
        on = null;
        super.onDestroy();
    }

    @Override public void onAccessibilityEvent(AccessibilityEvent e) {}
    @Override public void onInterrupt() {}
}
