package io.github.harryl0l.a17;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.Gravity;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.io.File;
import java.util.List;

/**
 * Android 17's screen, full screen, with touch and keys going back to it.
 * Without an installed root it offers to set one up (SetupService) or to
 * import one from Termux.
 */
public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    private FrameLayout root;
    private SurfaceView surface;
    private View dark;         // over the picture once two taps locked the phone
    private boolean wakeTouch; // the touch that took it away: not for Android 17
    private TextView status;
    private Button logButton;
    private Button installButton;
    private boolean started;  // startRuntime has run: checkScreen looks for the screen
    private String importStatus;  // the Termux import's progress, once one has begun
    private final Handler ui = new Handler(Looper.getMainLooper());

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        registerReceiver(powerOff, new android.content.IntentFilter(RuntimeService.ACTION_POWER_OFF),
                android.content.Context.RECEIVER_NOT_EXPORTED);
        // The whole screen, the notch's strip included (black: the notch is there).
        android.view.WindowManager.LayoutParams wlp = getWindow().getAttributes();
        wlp.layoutInDisplayCutoutMode =
                android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setAttributes(wlp);
        // Content under the (hidden) bars too, so its size doesn't depend on them.
        getWindow().setDecorFitsSystemWindows(false);
        root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        surface = new SurfaceView(this);
        status = new TextView(this);
        status.setTextColor(Color.WHITE);
        status.setPadding(48, 96, 48, 48);
        status.setTextSize(11);
        // Android 17's display is the screen below the notch, at full size.
        root.addView(surface, new FrameLayout.LayoutParams(-1, -1));
        root.addView(status);
        logButton = new Button(this);
        logButton.setText("Log");
        logButton.setOnClickListener(v -> startActivity(new Intent(this, LogActivity.class)));
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.END);
        lp.setMargins(0, 0, 48, 96);
        root.addView(logButton, lp);
        installButton = new Button(this);
        installButton.setText("Install Android 17");
        installButton.setVisibility(View.GONE);
        installButton.setOnClickListener(v -> {
            installButton.setVisibility(View.GONE);
            startForegroundService(new Intent(this, SetupService.class));
        });
        FrameLayout.LayoutParams ip = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.START);
        ip.setMargins(48, 0, 0, 96);
        root.addView(installButton, ip);
        dark = new View(this);
        dark.setBackgroundColor(Color.BLACK);
        dark.setVisibility(View.GONE);
        root.addView(dark, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
        surface.getHolder().addCallback(this);
        hideSystemBars();
        // Measured once the window is laid out: its real size and where the
        // notch is in it (phones differ in what they allow apps).
        root.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
            @Override
            public void onLayoutChange(View v, int l, int t, int r, int b, int ol, int ot, int or, int ob) {
                if (r - l <= 0 || b - t <= 0) return;
                root.removeOnLayoutChangeListener(this);
                // The whole window is Android 17's display; a camera cutout at
                // the top goes to it as its own (CutoutOverlay), so its status bar
                // keeps clear of the hole as on a phone.
                android.graphics.Rect hole = null;
                WindowInsets in = root.getRootWindowInsets();
                if (in != null && in.getDisplayCutout() != null) {
                    hole = in.getDisplayCutout().getBoundingRectTop();
                }
                // The phone's status bar (hidden here, so regardless of visibility).
                // Its inset, and the height the phone's own status bar uses (which
                // some, realme's, make taller than the inset it reports).
                int inset = in != null
                        ? in.getInsetsIgnoringVisibility(WindowInsets.Type.statusBars()).top : 0;
                int res = getResources().getIdentifier("status_bar_height", "dimen", "android");
                int own = res != 0 ? getResources().getDimensionPixelSize(res) : 0;
                final int statusBar = Math.max(inset, own);
                final String screenInfo = "window " + (r - l) + "x" + (b - t) + ", cutout " + hole
                        + ", status bar inset " + inset + ", status_bar_height " + own;
                Paths.saveScreen(MainActivity.this, r - l, b - t);
                final android.graphics.Rect cutout = hole;
                File a17 = Paths.a17(MainActivity.this);
                new Thread(() -> {
                    if (Paths.installed(MainActivity.this)) {
                        CutoutOverlay.write(MainActivity.this, a17, cutout, statusBar);
                        try (java.io.FileWriter w = new java.io.FileWriter(new File(a17, "screen.txt"))) {
                            w.write(screenInfo + "\n");
                        } catch (java.io.IOException e) {
                            // only for the log screen
                        }
                    }
                    ui.post(MainActivity.this::begin);
                }, "a17-cutout").start();
            }
        });
    }

    private void begin() {
        if (!Paths.installed(this) || SetupService.running) {
            Importer.start(this, msg -> ui.post(() -> importStatus = msg));
            checkSetup();
        } else {
            startRuntime();
        }
    }

    // The activity on the phone's screen, for what comes from elsewhere.
    private static MainActivity shown;

    /** The backlight Android 17's slider asked for, or the phone's own. */
    static void showLight() {
        PhoneLink link = PhoneLink.current();
        if (shown == null) return;
        android.view.WindowManager.LayoutParams p = shown.getWindow().getAttributes();
        boolean off = shown.dark.getVisibility() == View.VISIBLE;
        p.screenBrightness = off ? 0 : link != null ? link.light() : -1;
        screenTimeout(p, off ? 0 : -1);
        shown.getWindow().setAttributes(p);
    }

    /**
     * Two taps on Android 17's home screen: the phone locks, if the user allowed
     * that (LockService). Else the screen is black, and the phone is asked for its
     * shortest timeout (about 10 s), which realme's doesn't follow. A touch
     * before it locks brings the picture back.
     */
    static void lockPhone() {
        if (shown == null || !LogActivity.tapLock(shown)) return;
        Native.input(9, 0, 0, 0);  // Android 17 too: it wakes with its lock screen
        asleep();
    }

    /** Android 17 went to sleep (its screen timeout, its power menu, the above): the phone too. */
    static void asleep() {
        if (shown == null || shown.dark.getVisibility() == View.VISIBLE) return;
        shown.setDark(true);
        android.util.Log.i("a17", "asleep: " + (LockService.lock() ? "locked"
                : LockService.allowed() ? "the phone refused to lock" : "black, no right to lock"));
    }

    private void setDark(boolean on) {
        if (on == (dark.getVisibility() == View.VISIBLE)) return;
        dark.setVisibility(on ? View.VISIBLE : View.GONE);
        PhoneLink link = PhoneLink.current();
        if (link != null) link.dimmed(on);
        showLight();
    }

    /** When the last touch was (SystemClock.uptimeMillis). */
    static volatile long touched;

    // LayoutParams.userActivityTimeout (ms; 0: the phone's shortest, -1: its own)
    private static void screenTimeout(android.view.WindowManager.LayoutParams p, long ms) {
        try {
            android.view.WindowManager.LayoutParams.class.getField("userActivityTimeout").setLong(p, ms);
        } catch (ReflectiveOperationException e) {
            android.util.Log.w("a17", "the phone's own screen timeout: " + e);
        }
    }

    // --------------------------------------------------------- gesture lock

    private boolean asking;  // to pin, since this screen was opened

    /**
     * The phone's swipes, with the Log screen's switch on and Android 17 on the
     * screen: back from the edges goes to Android 17 as a touch (the whole
     * screen may, as the navigation bar is hidden), and a pinned app keeps home,
     * recents and the notifications away. The phone asks before it pins, and
     * says how to leave.
     */
    private void lockGestures() {
        boolean on = started && LogActivity.gestureLock(this);
        root.setSystemGestureExclusionRects(on
                ? java.util.Collections.singletonList(
                        new android.graphics.Rect(0, 0, root.getWidth(), root.getHeight()))
                : java.util.Collections.emptyList());
        if (!on || Native.displaySize() == null || asking || pinned(this)) return;
        asking = true;
        try {
            startLockTask();
        } catch (RuntimeException e) {
            android.util.Log.w("a17", "pin: " + e);
        }
    }

    private static boolean pinned(android.content.Context c) {
        return c.getSystemService(android.app.ActivityManager.class).getLockTaskModeState()
                != android.app.ActivityManager.LOCK_TASK_MODE_NONE;
    }

    /** What needs the phone's other screens, or closes this one. */
    static void unpin(Activity a) {
        if (!pinned(a)) return;
        try {
            a.stopLockTask();
        } catch (RuntimeException e) {
            android.util.Log.w("a17", "unpin: " + e);
        }
    }

    /** An app in Android 17 records, or counts steps, and this one may not yet: ask, once a run. */
    static void ask(String permission) {
        ASK.post(() -> {
            if (shown == null || shown.checkSelfPermission(permission)
                    == android.content.pm.PackageManager.PERMISSION_GRANTED || !asked.add(permission)) return;
            shown.requestPermissions(new String[] {permission}, 2);
        });
    }

    private static String closed;  // not told yet

    /** Android 17 wasn't started: the phone's chip doesn't open its keys (KeyVault). */
    static void keysClosed(String why) {
        ASK.post(() -> {
            closed = why;
            if (shown != null) shown.tellClosed();
        });
    }

    private void tellClosed() {
        if (closed == null) return;
        String why = closed;
        closed = null;
        new android.app.AlertDialog.Builder(this)
                .setTitle("Android 17 can't start")
                .setMessage("This phone's security chip didn't open the keys of Android 17's screen lock and"
                        + " apps. Nothing was deleted. Try again, and restart the phone if that doesn't"
                        + " help.\n\n" + why)
                .setCancelable(false)
                .setPositiveButton("Try again",
                        (d, w) -> startForegroundService(new Intent(this, RuntimeService.class)))
                .setNegativeButton("Close", (d, w) -> finish())
                .show();
    }

    private static final Handler ASK = new Handler(Looper.getMainLooper());
    private static final java.util.Set<String> asked = new java.util.HashSet<>();

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        PhoneSensors.shown(shown != null);  // steps, now that it may
    }

    @Override
    protected void onStart() {
        super.onStart();
        shown = this;
        tellClosed();
        showLight();
        asking = false;
        lockGestures();
        PhoneSensors.shown(true);
    }

    @Override
    protected void onStop() {
        setDark(false);  // it did lock, or was left
        if (shown == this) {
            shown = null;
            PhoneSensors.shown(false);
        }
        if (PhoneLink.current() != null) PhoneLink.current().left();
        super.onStop();
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus && PhoneLink.current() != null) PhoneLink.current().entered();
    }

    // Until Android 17 is installed: the setup's progress, or how to get it.
    private void checkSetup() {
        boolean setup = SetupService.running;
        if (!setup && Paths.installed(this)) {
            installButton.setVisibility(View.GONE);
            startRuntime();
            return;
        }
        // An import from Termux under way rules out a setup (a failed one doesn't).
        boolean importing = importStatus != null && importStatus.startsWith("Import")
                && !importStatus.startsWith("Import failed");
        installButton.setVisibility(setup || importing ? View.GONE : View.VISIBLE);
        String err = SetupService.error;
        if (setup) {
            status.setText("Setting up Android 17…\n\n" + SetupService.status + "\n\nThis takes half an "
                    + "hour or more. The app may be left meanwhile: the setup carries on (see its "
                    + "notification), and Android 17 starts when it's done.");
        } else if (err != null) {
            status.setText("Setup failed: " + err + "\n\n" + Importer.INSTRUCTIONS);
        } else if (importStatus != null) {
            status.setText(importStatus);
        } else {
            status.setText(Importer.INSTRUCTIONS);
        }
        ui.postDelayed(this::checkSetup, 1000);
    }

    private void startRuntime() {
        started = true;
        status.setText("Starting Android 17…");
        startForegroundService(new Intent(this, RuntimeService.class));
        ui.postDelayed(checkScreen, 1000);
    }

    // The phone's screen at Android 17's 120 Hz; else as the phone likes.
    private void matchRate() {
        android.view.Display.Mode m = RuntimeService.rate == 120 ? LogActivity.fastMode(this) : null;
        android.view.WindowManager.LayoutParams p = getWindow().getAttributes();
        int id = m != null ? m.getModeId() : 0;
        if (p.preferredDisplayModeId == id) return;
        p.preferredDisplayModeId = id;
        getWindow().setAttributes(p);
    }

    private final Runnable checkScreen = this::checkConnected;

    // Until Android 17's screen arrives: the end of its log, live.
    private void checkConnected() {
        if (Native.displaySize() != null) {
            matchRate();
            lockGestures();
            status.setText("");
            status.setVisibility(View.GONE);
            logButton.setVisibility(View.GONE);
            return;
        }
        status.setVisibility(View.VISIBLE);
        logButton.setVisibility(View.VISIBLE);
        StringBuilder sb = new StringBuilder("Starting Android 17…\n\n");
        List<String> lines = LogTail.lines(LogTail.file(this), 16 << 10);
        lines.removeIf(l -> l.contains("Fence: merge"));
        for (int i = Math.max(0, lines.size() - 14); i < lines.size(); i++) {
            String l = lines.get(i);
            sb.append(l.length() > 120 ? l.substring(0, 120) : l).append('\n');
        }
        status.setText(sb);
        ui.postDelayed(checkScreen, 1000);
    }

    // Android 17's "Power off": RuntimeService stopped it; close the screen too.
    private final android.content.BroadcastReceiver powerOff = new android.content.BroadcastReceiver() {
        @Override public void onReceive(android.content.Context c, Intent i) {
            unpin(MainActivity.this);
            finishAndRemoveTask();
        }
    };

    @Override
    protected void onDestroy() {
        try {
            unregisterReceiver(powerOff);
        } catch (IllegalArgumentException ignored) {
        }
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private void hideSystemBars() {
        WindowInsetsController c = getWindow().getInsetsController();
        if (c != null) {
            c.hide(WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }

    @Override public void surfaceCreated(SurfaceHolder h) {
        Native.viewerStart(h.getSurface());
        // Android 17 may have gone to sleep meanwhile (NInput.Awake wakes it)
        Native.input(5, 0, 0, 0);
        // Back from the background: if Android 17 isn't there any more, say so
        // (checkConnected) rather than show a black screen.
        ui.removeCallbacks(checkScreen);
        if (started) ui.postDelayed(checkScreen, 3000);
    }
    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) {}
    @Override public void surfaceDestroyed(SurfaceHolder h) {
        ui.removeCallbacks(checkScreen);
        Native.input(10, 0, 0, 0);
        Native.viewerStop();
    }

    // The frame is drawn scaled to fit the view, centred: map a touch back.
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        touched = e.getEventTime();
        if (a == MotionEvent.ACTION_DOWN) wakeTouch = dark.getVisibility() == View.VISIBLE;
        if (wakeTouch) {
            if (a == MotionEvent.ACTION_DOWN) {
                setDark(false);
                Native.input(5, 0, 0, 0);
            }
            return true;
        }
        int[] d = Native.displaySize();
        if (d == null) return false;
        float vw = surface.getWidth(), vh = surface.getHeight();
        float scale = Math.min(vw / d[0], vh / d[1]);
        float ox = (vw - d[0] * scale) / 2, oy = (vh - d[1] * scale) / 2;
        int kind;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: kind = 0; break;
            case MotionEvent.ACTION_UP: kind = 1; break;
            case MotionEvent.ACTION_MOVE: kind = 2; break;
            case MotionEvent.ACTION_CANCEL: kind = 3; break;
            case MotionEvent.ACTION_POINTER_DOWN: kind = 7; break;
            case MotionEvent.ACTION_POINTER_UP: kind = 8; break;
            default: return true;
        }
        // Where the other fingers are (kind 6), then the event with its own
        int own = e.getActionIndex(), n = e.getPointerCount();
        for (int k = 1; k <= n; k++) {
            int i = (own + k) % n;
            float ex = e.getX(i) - surface.getLeft(), ey = e.getY(i) - surface.getTop();
            Native.input(i == own ? kind : 6, e.getPointerId(i),
                    Math.round((ex - ox) / scale), Math.round((ey - oy) / scale));
        }
        return true;
    }

    // Back, volume and the rest go to Android 17 as its own keys.
    @Override
    public boolean onKeyDown(int code, KeyEvent e) {
        if (Native.displaySize() == null) return super.onKeyDown(code, e);
        Native.input(4, 0, code, 1);
        return true;
    }

    @Override
    public boolean onKeyUp(int code, KeyEvent e) {
        if (Native.displaySize() == null) return super.onKeyUp(code, e);
        Native.input(4, 0, code, 0);
        return true;
    }

    static final class Paths {
        static File a17(android.content.Context c) { return new File(c.getFilesDir(), "a17"); }
        static boolean installed(android.content.Context c) { return new File(a17(c), "run.sh").exists(); }

        /**
         * Android 17's display: the window's area clear of the notch, at the
         * phone's density. Kept for RuntimeService, which starts Android 17 with it.
         */
        static void saveScreen(Activity a, int width, int height) {
            int dpi = a.getResources().getDisplayMetrics().densityDpi;
            a.getSharedPreferences("screen", MODE_PRIVATE).edit()
                    .putInt("w", width & ~1).putInt("h", height & ~1).putInt("dpi", dpi).commit();
        }

        /** Android 17's display properties from saveScreen, or none (its defaults). */
        static List<String> screenProps(android.content.Context c) {
            android.content.SharedPreferences p = c.getSharedPreferences("screen", MODE_PRIVATE);
            List<String> props = new java.util.ArrayList<>();
            if (p.getInt("w", 0) > 0) {
                props.add("native.display.width=" + p.getInt("w", 0));
                props.add("native.display.height=" + p.getInt("h", 0));
                props.add("native.display.dpi=" + p.getInt("dpi", 0));
            }
            return props;
        }
    }
}
