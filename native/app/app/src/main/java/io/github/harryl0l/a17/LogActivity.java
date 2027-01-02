package io.github.harryl0l.a17;

import android.app.Activity;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import java.io.File;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Consumer;

/** The display switches, and Android 17's log, all or problems only, to share or save. */
public final class LogActivity extends Activity {
    private TextView text;
    private ScrollView scroll;
    private boolean problemsOnly = true;
    private static final int SAVE = 1;

    private View busy, lockRight;
    private TextView problems, all;
    private int accent, onAccent, card, tone, words, faint;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        // Material You: the phone's own colours, from Android 12
        boolean you = android.os.Build.VERSION.SDK_INT >= 31;
        accent = you ? getColor(android.R.color.system_accent1_200) : 0xffffb59a;
        onAccent = you ? getColor(android.R.color.system_accent1_800) : 0xff55200a;
        int back = you ? getColor(android.R.color.system_neutral1_900) : 0xff1b1b1f;
        card = you ? getColor(android.R.color.system_neutral1_800) : 0xff303034;
        tone = you ? getColor(android.R.color.system_neutral2_700) : 0xff47464a;
        words = you ? getColor(android.R.color.system_neutral1_100) : 0xffe4e1e6;
        faint = you ? getColor(android.R.color.system_neutral2_300) : 0xffaaa9b1;
        getWindow().setStatusBarColor(back);
        getWindow().setNavigationBarColor(back);

        LinearLayout root = column();
        root.setBackgroundColor(back);
        root.setPadding(dp(16), dp(8), dp(16), dp(12));

        LinearLayout head = new LinearLayout(this);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.setPadding(dp(4), 0, 0, 0);
        LinearLayout names = column();
        names.addView(label("Android 17", 22, words));
        names.addView(label("Version " + version(), 13, faint));
        head.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
        // here too, for a version of the app with which Android 17 doesn't start
        head.addView(button("Update", accent, onAccent,
                v -> startActivity(new Intent(this, UpdateActivity.class))),
                new LinearLayout.LayoutParams(-2, dp(40)));
        root.addView(head, new LinearLayout.LayoutParams(-1, dp(64)));

        LinearLayout switches = column();
        switches.setBackground(shape(card, 24));
        switches.setPadding(0, dp(6), 0, dp(6));
        switches.addView(toggle("Zero copy", "Sends the picture straight to the screen",
                "zero_copy", zeroCopy(this), Native::zeroCopy));
        if (fastMode(this) != null) {
            switches.addView(toggle("120 Hz", "From Android 17's next start",
                    "high_rate", highRate(this), on -> restartNote()));
        }
        switches.addView(toggle("Gesture lock", "The phone's own swipes stay out of Android 17",
                "gesture_lock", gestureLock(this), on -> {
                    if (on) toast("The phone asks to pin the app when you go back to Android 17");
                    else MainActivity.unpin(this);
                }));
        switches.addView(toggle("Double tap to lock", "On an empty part of the home screen",
                "tap_lock", tapLock(this), on -> { }));
        // (gone once it is allowed)
        lockRight = button("Allow Android 17 to turn the screen off", tone, words, v -> {
            toast("Turn on \u201cAndroid 17: screen off\u201d");
            MainActivity.unpin(this);
            startActivity(new Intent(android.provider.Settings.ACTION_ACCESSIBILITY_SETTINGS));
        });
        LinearLayout.LayoutParams lr = height(below(4), 44);
        lr.leftMargin = lr.rightMargin = dp(16);
        lr.bottomMargin = dp(6);
        switches.addView(lockRight, lr);
        switches.addView(toggle("Vulkan UI", "From Android 17's next start",
                "vulkan_ui", vulkan(this), on -> restartNote()));
        switches.addView(toggle("Panfrost OpenGL", "Instead of ANGLE, from Android 17's next start",
                "panfrost_gl", panfrost(this), on -> restartNote()));
        switches.addView(toggle("GPU compression", "May speed up games, from Android 17's next start",
                "gpu_compression", compression(this), on -> restartNote()));
        switches.addView(toggle("Phone's video decoder", "Not Android 17's own on the CPU, from its next start",
                "phone_video", PhoneVideo.on(this), on -> restartNote()));
        switches.addView(toggle("Sandbox all apps", "Keeps apps out of each other's files, from each app's next start",
                "sandbox", Sandbox.on(this), on -> {
                    if (!Sandbox.set(this, on)) toast("Couldn't change this: is Android 17 set up?");
                }));
        // All but the last row scrolls; the log takes the whole of what is visible
        // once it is reached (it scrolls too: first the log, then the page).
        LinearLayout page = column();
        page.addView(switches, below(8));

        page.addView(button("Apps in the sandbox", tone, words,
                v -> startActivity(new Intent(this, SandboxActivity.class))),
                height(below(12), 48));
        page.addView(button("Add an app from this phone", tone, words,
                v -> startActivity(new Intent(this, AppsActivity.class))),
                height(below(8), 48));
        page.addView(button(new GoogleApps(MainActivity.Paths.a17(this)).installed()
                        ? "Google apps" : "Add Google apps", tone, words,
                v -> startActivity(new Intent(this, GoogleAppsActivity.class))),
                height(below(8), 48));

        LinearLayout which = new LinearLayout(this);
        which.setBackground(shape(card, 20));
        problems = button("Problems", 0, 0, v -> show(true));
        all = button("Full log", 0, 0, v -> show(false));
        which.addView(problems, new LinearLayout.LayoutParams(0, dp(40), 1));
        which.addView(all, new LinearLayout.LayoutParams(0, dp(40), 1));
        page.addView(which, below(16));

        FrameLayout panel = new FrameLayout(this);
        panel.setBackground(shape(Color.BLACK, 16));
        panel.setClipToOutline(true);
        text = new TextView(this);
        text.setTextColor(Color.rgb(220, 220, 220));
        text.setTypeface(Typeface.MONOSPACE);
        text.setTextSize(9);
        text.setTextIsSelectable(true);
        text.setPadding(dp(12), dp(12), dp(12), dp(12));
        HorizontalScrollView h = new HorizontalScrollView(this);
        h.addView(text);
        scroll = new ScrollView(this);
        scroll.addView(h);
        panel.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
        ProgressBar spin = new ProgressBar(this);
        spin.setIndeterminateTintList(ColorStateList.valueOf(accent));
        busy = spin;
        panel.addView(spin, new FrameLayout.LayoutParams(dp(40), dp(40), Gravity.CENTER));
        scroll.setNestedScrollingEnabled(true);
        page.addView(panel, height(below(8), 400));
        ScrollView whole = new ScrollView(this);
        whole.setVerticalScrollBarEnabled(false);
        whole.addView(page);
        // the log's text takes the focus, and the page would go there by itself
        page.setFocusableInTouchMode(true);
        page.setDescendantFocusability(android.view.ViewGroup.FOCUS_BEFORE_DESCENDANTS);
        whole.addOnLayoutChangeListener((v, l, top, right, bottom, ol, ot, or, ob) -> {
            int h2 = Math.max(dp(240), bottom - top - dp(40 + 8));  // less Problems and Full log
            if (panel.getLayoutParams().height == h2) return;
            panel.getLayoutParams().height = h2;
            panel.post(panel::requestLayout);
        });
        root.addView(whole, new LinearLayout.LayoutParams(-1, 0, 1));

        LinearLayout bar = new LinearLayout(this);
        String[] does = {"Refresh", "Share", "Save"};
        View.OnClickListener[] then = {v -> load(), v -> share(), v -> save()};
        for (int i = 0; i < does.length; i++) {
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, dp(48), 1);
            if (i > 0) at.leftMargin = dp(8);
            bar.addView(button(does[i], tone, words, then[i]), at);
        }
        root.addView(bar, below(12));
        setContentView(root);
        show(true);
    }

    @Override
    protected void onResume() {
        super.onResume();
        ui.removeCallbacks(lockRightSeen);
        ui.post(lockRightSeen);
    }

    @Override
    protected void onPause() {
        ui.removeCallbacks(lockRightSeen);
        super.onPause();
    }

    // the phone connects the service a moment after it is allowed
    private final android.os.Handler ui = new android.os.Handler(android.os.Looper.getMainLooper());
    private final Runnable lockRightSeen = new Runnable() {
        @Override public void run() {
            showLockRight();
            ui.postDelayed(this, 1000);
        }
    };

    private void showLockRight() {
        lockRight.setVisibility(!LockService.allowed() ? View.VISIBLE : View.GONE);
    }

    private void show(boolean p) {
        problemsOnly = p;
        for (TextView t : new TextView[] {problems, all}) {
            boolean on = (t == problems) == p;
            t.setBackground(pressable(on ? accent : Color.TRANSPARENT));
            t.setTextColor(on ? onAccent : words);
            t.setSelected(on);
        }
        load();
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "?";
        }
    }

    static boolean gestureLock(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("gesture_lock", false);
    }

    static boolean tapLock(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("tap_lock", true);
    }

    private void restartNote() {
        toast("Takes effect when Android 17 starts again");
    }

    // A row with a switch; the whole row turns it.
    private View toggle(String name, String about, String key, boolean now, Consumer<Boolean> then) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(20), dp(8), dp(16), dp(8));
        row.setMinimumHeight(dp(56));
        LinearLayout names = column();
        names.addView(label(name, 16, words));
        names.addView(label(about, 13, faint));
        row.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
        Switch s = new MaterialSwitch(this, accent, onAccent, tone, faint);
        s.setContentDescription(name);
        s.setChecked(now);
        s.setOnCheckedChangeListener((v, on) -> {
            getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean(key, on).apply();
            then.accept(on);
        });
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-2, -2);
        at.leftMargin = dp(12);
        row.addView(s, at);
        row.setOnClickListener(v -> s.toggle());
        return row;
    }

    private LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    private TextView label(String s, int sp, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(sp);
        t.setTextColor(color);
        return t;
    }

    private TextView button(String s, int fill, int color, View.OnClickListener then) {
        Button b = new Button(this);
        b.setText(s);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setTextSize(14);
        b.setTextColor(color);
        b.setBackground(pressable(fill));
        b.setStateListAnimator(null);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setPadding(dp(20), 0, dp(20), 0);
        b.setOnClickListener(then);
        return b;
    }

    private GradientDrawable shape(int color, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radius));
        return d;
    }

    private RippleDrawable pressable(int fill) {
        return new RippleDrawable(ColorStateList.valueOf(0x33ffffff), shape(fill, 24), shape(Color.WHITE, 24));
    }

    private LinearLayout.LayoutParams below(int gap) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(gap);
        return p;
    }

    private LinearLayout.LayoutParams height(LinearLayout.LayoutParams p, int h) {
        p.height = dp(h);
        return p;
    }

    private int dp(int n) {
        return Math.round(n * getResources().getDisplayMetrics().density);
    }

    /** The switch: the picture straight to the phone's screen, if it can. */
    static boolean zeroCopy(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("zero_copy", true);
    }

    /** The switch: Android 17 at 120 Hz on a phone whose screen can. */
    static boolean highRate(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("high_rate", true);
    }

    /** The switch: Android 17's apps draw with Vulkan, not OpenGL ES through ANGLE. */
    static boolean vulkan(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("vulkan_ui", false);
    }

    /** The switch: OpenGL ES by Panfrost, not by ANGLE on Vulkan. */
    static boolean panfrost(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("panfrost_gl", false);
    }

    /** The switch: PanVK keeps its pictures compressed (AFBC), less memory traffic. */
    static boolean compression(android.content.Context c) {
        return c.getSharedPreferences("display", MODE_PRIVATE).getBoolean("gpu_compression", false);
    }

    /** Android 17 couldn't start with it: off. */
    static void panfrostFailed(android.content.Context c) {
        c.getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean("panfrost_gl", false).commit();
    }

    /** The phone's 120 Hz mode at its present resolution, or null. */
    static android.view.Display.Mode fastMode(android.content.Context c) {
        android.view.Display d = c.getSystemService(android.hardware.display.DisplayManager.class)
                .getDisplay(android.view.Display.DEFAULT_DISPLAY);
        android.view.Display.Mode now = d.getMode();
        for (android.view.Display.Mode m : d.getSupportedModes()) {
            if (m.getPhysicalWidth() == now.getPhysicalWidth()
                    && m.getPhysicalHeight() == now.getPhysicalHeight()
                    && Math.abs(m.getRefreshRate() - 120) < 1) return m;
        }
        return null;
    }

    private String collect(int bytes) {
        StringBuilder sb = new StringBuilder("== this app: version ").append(version()).append('\n');
        // The screen Android 17 was given (MainActivity: size, cutout, status bar)
        for (String l : LogTail.lines(new File(MainActivity.Paths.a17(this), "screen.txt"), 1024)) {
            sb.append("== screen: ").append(l).append('\n');
        }
        // The app's own setup (SetupService), while there is one to show
        File setup = SetupService.logFile(this);
        if (setup.exists()) {
            sb.append("== a17-setup.log (end)\n");
            for (String l : LogTail.lines(setup, 16384)) sb.append(l).append('\n');
        }
        List<String> boot = LogTail.lines(LogTail.bootLog(this), 4096);
        sb.append("== nboot.log (end)\n");
        for (String l : boot) if (!l.contains("ctl.interface_start")) sb.append(l).append('\n');
        // The BPF loader's own output and the pins it made: system_server
        // stops at once when a networking map is missing.
        File root = new File(MainActivity.Paths.a17(this), "root");
        sb.append("== bpfloader.log (end)\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/bpfloader.log"), 8192)) {
            sb.append(l).append('\n');
        }
        // The kernel log from boot: netbpfload and init-style programs write
        // there (servicemanager's SELinux noise left out).
        // The binder stand-in's own complaints (bad replies, full buffers).
        // Its routine lines (nodes made and freed) bury the few that matter:
        // those are picked out of the whole file.
        sb.append("== nbinder.log (problems)\n");
        List<String> nb = new java.util.ArrayList<>();
        for (String l : LogTail.lines(new File(root, "data/local/tmp/nbinder.log"), 16 << 20)) {
            if (l.contains("freed") || l.contains("new node") || l.contains("released")) continue;
            nb.add(l);
        }
        for (String l : nb.subList(Math.max(0, nb.size() - 80), nb.size())) sb.append(l).append('\n');
        sb.append("== kmsg (start)\n");
        int kept = 0;
        for (String l : LogTail.lines(new File(root, "dev/kmsg"), 4 << 20)) {
            if (l.contains("Unknown class") || l.contains("servicemanager: Caller")) continue;
            sb.append(l).append('\n');
            if (++kept >= 300) break;
        }
        sb.append("== /sys/fs/bpf\n");
        listPins(new File(root, "sys/fs/bpf"), "", sb, new int[] {0});
        sb.append("== log.txt (").append(problemsOnly ? "problems" : "end").append(")\n");
        // The same error repeated (a stack trace per retry): shown twice at most.
        Map<String, Integer> seen = new HashMap<>();
        for (String l : LogTail.lines(LogTail.file(this), bytes)) {
            if (problemsOnly && !LogTail.problem(l)) continue;
            // The Vulkan driver's buffer tracing: thousands of lines, never the problem.
            if (problemsOnly && l.contains("PANVKANB")) continue;
            String key = l.length() > 33 ? l.substring(33) : l;
            int n = seen.merge(key, 1, Integer::sum);
            if (problemsOnly && n > 2) continue;
            sb.append(l).append('\n');
        }
        // Shared storage last: a paste of the end of this screen carries it.
        sb.append("== vold.log (end)\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/vold.log"), 8192)) {
            sb.append(l).append('\n');
        }
        // Shared storage: MediaProvider's FUSE thread, if it never answered
        // the stand-in's FUSE_INIT (saved by the vold stand-in), and the
        // storage lines of the log at every level.
        sb.append("== FUSE stacks\n");
        appendFuseThreads(new File(root, "data/local/tmp/fuse-stacks.txt"), sb);
        // libfuse reports why a FUSE session ends only on stderr, which
        // MediaProvider's isn't kept: the same library, run at start.
        // When system_server hangs its watchdog dumps every thread's stack
        // here (kept near the end, where a paste carries it) before killing it: the threads stuck in binder or on a lock.
        sb.append("== watchdog stacks\n");
        appendStuckThreads(new File(root, "data/anr"), sb);
        sb.append("== fusetest\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/fusetest.log"), 16384)) {
            sb.append(l).append('\n');
        }
        sb.append("== storage lines\n");
        List<String> st = new java.util.ArrayList<>();
        for (String l : LogTail.lines(LogTail.file(this), 8 << 20)) {
            if (l.contains("FuseDaemon") || l.contains("fuse") || l.contains("FUSE")
                    || l.contains("ExternalStorageService") || l.contains("StorageSession")) {
                if (!l.contains("\tat ")) st.add(l);
            }
        }
        for (String l : st.subList(Math.max(0, st.size() - 60), st.size())) sb.append(l).append('\n');
        // Last, so the end of a paste carries it: why apps stopped (crashes,
        // native aborts, ANRs, process deaths) and browser (Gecko) lines.
        // The display's frame rate (ncomposer logs it every 10 s)
        sb.append("== app compiling (end)\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/dexopt.log"), 4096)) {
            sb.append(l).append('\n');
        }
        sb.append("== app starts\n");
        List<String> starts = new java.util.ArrayList<>();
        for (String l : LogTail.lines(LogTail.file(this), 16 << 20)) {
            if (l.contains("ActivityTaskManager: Displayed")) starts.add(l);
        }
        for (String l : starts.subList(Math.max(0, starts.size() - 15), starts.size())) sb.append(l).append('\n');
        // What HWUI kept of its shaders: an app without draws its first frames slowly
        sb.append("== shader caches\n");
        File[] apps = new File(root, "data/user_de/0").listFiles();
        for (File a : apps == null ? new File[0] : apps) {
            File f = new File(a, "cache/com.android.skia.shaders_cache");
            if (!f.exists()) f = new File(a, "code_cache/com.android.skia.shaders_cache");
            if (f.exists()) sb.append(a.getName()).append(' ').append(f.length()).append('\n');
        }
        sb.append("== clocks\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/clock.log"), 1024)) {
            sb.append(l).append('\n');
        }
        sb.append("== the GPU's speed as things start to move\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/gpustart.log"), 12288)) {
            sb.append(l).append('\n');
        }
        sb.append("== GPU texture test\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/ngltest.log"), 2048)) {
            sb.append(l).append('\n');
        }
        for (String l : LogTail.lines(new File(root, "data/local/tmp/nglms.log"), 2048)) {
            sb.append(l).append('\n');
        }
        sb.append("== Panfrost OpenGL: ").append(panfrost(this) ? "on" : "off").append(", its last check\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/panfrost.log"), 2048)) {
            sb.append(l).append('\n');
        }
        sb.append("== the apps' own frames, since they started\n");
        for (String l : drawing()) sb.append(l).append('\n');
        sb.append("== busiest programs (% of one CPU core)\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/cpu.log"), 6144)) {
            sb.append(l).append('\n');
        }
        sb.append("== smoothness (the viewer)\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/viewer.log"), 3072)) {
            sb.append(l).append('\n');
        }
        sb.append("== zero copy: ").append(zeroCopy(this) ? "on" : "off").append('\n');
        for (String l : LogTail.lines(LogTail.file(this), 16 << 20)) {
            if (l.contains("nalloc") && l.contains("screen buffer")) sb.append(l).append('\n');
        }
        // Why the phone ended this app before, if it did (memory, battery saving)
        sb.append("== this app's last ends\n");
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            for (android.app.ApplicationExitInfo x : getSystemService(android.app.ActivityManager.class)
                    .getHistoricalProcessExitReasons(null, 0, 6)) {
                sb.append(new java.util.Date(x.getTimestamp())).append(" reason ").append(x.getReason())
                        .append(" status ").append(x.getStatus()).append(" importance ")
                        .append(x.getImportance()).append(' ').append(x.getDescription()).append('\n');
            }
        }
        android.view.Display d = getWindowManager().getDefaultDisplay();
        sb.append("== Vulkan UI: ").append(vulkan(this) ? "on" : "off").append('\n');
        sb.append("== GPU compression: ").append(compression(this) ? "on" : "off").append('\n');
        sb.append("== the phone's video decoders: ").append(PhoneVideo.status).append('\n');
        Sandbox.describe(this, sb);
        sb.append("== Android 17's keys: ").append(KeyVault.status).append('\n');
        sb.append("== 120 Hz: ").append(highRate(this) ? "on" : "off").append('\n');
        sb.append("== the phone's screen: now ").append(d.getRefreshRate()).append(" Hz; has");
        for (android.view.Display.Mode m : d.getSupportedModes()) sb.append(' ').append(m);
        sb.append('\n');
        // What may keep it on after two taps
        sb.append("== double tap to lock: ").append(tapLock(this) ? "on" : "off")
                .append(", right to lock ").append(LockService.allowed())
                .append(", the phone's timeout ").append(android.provider.Settings.System.getInt(
                        getContentResolver(), android.provider.Settings.System.SCREEN_OFF_TIMEOUT, -1))
                .append(" ms, stay on while charging ").append(android.provider.Settings.Global.getInt(
                        getContentResolver(), android.provider.Settings.Global.STAY_ON_WHILE_PLUGGED_IN, -1))
                .append('\n');
        // What may hold it at 60: the phone's own setting, power saving, heat
        sb.append("== the phone's limits:");
        for (String k : new String[] {"peak_refresh_rate", "min_refresh_rate", "user_refresh_rate",
                "coloros_screen_refresh_rate", "oplus_customize_screen_refresh_rate"}) {
            try {
                String v = android.provider.Settings.System.getString(getContentResolver(), k);
                if (v == null) v = android.provider.Settings.Secure.getString(getContentResolver(), k);
                if (v != null) sb.append(' ').append(k).append('=').append(v);
            } catch (RuntimeException e) {
                sb.append(' ').append(k).append("=(hidden)");
            }
        }
        android.os.PowerManager pm = getSystemService(android.os.PowerManager.class);
        sb.append(" power saving=").append(pm.isPowerSaveMode()).append(" heat=")
                .append(pm.getCurrentThermalStatus()).append('\n');
        sb.append("== frame rate\n");
        List<String> fr = new java.util.ArrayList<>();
        for (String l : LogTail.lines(LogTail.file(this), 16 << 20)) {
            if (l.contains("fps over")) fr.add(l);
        }
        for (String l : fr.subList(Math.max(0, fr.size() - 12), fr.size())) sb.append(l).append('\n');
        sb.append("== app crashes\n");
        List<String> cr = new java.util.ArrayList<>();
        for (String l : LogTail.lines(LogTail.file(this), 16 << 20)) {
            if (l.contains("PANVKANB") || l.contains("Fence: merge")) continue;
            if (l.contains("AndroidRuntime") || l.contains("FATAL") || l.contains(" F DEBUG")
                    || l.contains(" F libc") || l.contains("has died") || l.contains("ANR in")
                    || l.contains("Gecko") || l.contains("mozilla") || l.contains("crash_dump")
                    || l.contains("Fatal signal") || l.contains("SIGSYS") || l.contains("seccomp")
                    || (l.length() > 31 && l.charAt(31) == 'F')) {
                cr.add(l);
            }
        }
        for (String l : cr.subList(Math.max(0, cr.size() - 200), cr.size())) sb.append(l).append('\n');
        sb.append("== the code at the last crash of an app\n").append(CrashCode.of(cr));
        return sb.toString();
    }

    // HWUI's own count of an app's frames, and what the slow ones waited for.
    private List<String> drawing() {
        List<String> out = new java.util.ArrayList<>();
        if (!Native.running()) return out;
        String dir = MainActivity.Paths.a17(this).getPath();
        File f = new File(dir, "root/data/local/tmp/gfxinfo.log");
        for (String app : new String[] {"com.android.launcher3", "com.android.systemui", "com.android.settings"}) {
            f.delete();
            Native.run(dir, new String[] {"/system/bin/sh", dir + "/run.sh", "/system/bin/timeout", "5",
                    "/system/bin/dumpsys", "gfxinfo", app}, f.getPath());
            StringBuilder l = new StringBuilder();
            for (String s : LogTail.lines(f, 1 << 20)) {
                s = s.trim();
                if (s.startsWith("Profile data in ms")) break;  // then one block per window
                if (s.startsWith("Total frames") || s.startsWith("Janky frames:") || s.startsWith("Number ")
                        || s.matches("(50|90|95|99)th (gpu )?percentile.*") || s.startsWith("Pipeline=")) {
                    l.append(l.length() == 0 ? "" : "; ").append(s);
                }
            }
            if (l.length() > 0) out.add(app + ": " + l);
        }
        return out;
    }

    // The newest stack dump in /data/anr: the threads blocked on a lock or
    // waiting in a binder call (the cause of a watchdog kill).
    private static void appendStuckThreads(File dir, StringBuilder sb) {
        File[] files = dir.listFiles();
        if (files == null || files.length == 0) {
            sb.append("(none)\n");
            return;
        }
        File newest = files[0];
        for (File f : files) if (f.lastModified() > newest.lastModified()) newest = f;
        sb.append(newest.getName()).append('\n');
        StringBuilder block = new StringBuilder();
        int total = 0;
        for (String l : LogTail.lines(newest, 8 << 20)) {
            if (!l.isEmpty()) {
                block.append(l).append('\n');
                continue;
            }
            String b = block.toString();
            block.setLength(0);
            boolean stuck = b.contains("state=S") && (b.contains("IPCThreadState::transact")
                    || b.contains("BinderProxy.transact")) || b.contains("waiting to lock")
                    || b.contains("Blocked") || b.startsWith("\"main\"");
            if (!stuck || b.startsWith("----")) continue;
            if (total + b.length() > 60000) break;
            sb.append(b).append('\n');
            total += b.length();
        }
    }

    // The threads of a MediaProvider stack dump that serve FUSE.
    private static void appendFuseThreads(File f, StringBuilder sb) {
        if (!f.exists()) {
            sb.append("(none)\n");
            return;
        }
        StringBuilder block = new StringBuilder();
        int total = 0;
        for (String l : LogTail.lines(f, 4 << 20)) {
            if (!l.isEmpty()) {
                block.append(l).append('\n');
                continue;
            }
            String b = block.toString();
            block.setLength(0);
            // ART puts "DALVIK THREADS (n):" right above "main", in its block
            boolean main = b.startsWith("\"main\"") || b.contains("\n\"main\" ");
            boolean fuse = b.contains("Fuse") || b.contains("fuse");
            if (!main && !fuse) continue;
            // the dump's header (class loaders, GC) names libfuse_jni: not a thread
            if (!main && !b.contains(" tid=")) continue;
            if (total + b.length() > 30000) break;
            sb.append(b).append('\n');
            total += b.length();
        }
    }

    private static void listPins(File dir, String prefix, StringBuilder sb, int[] count) {
        File[] files = dir.listFiles();
        if (files == null) {
            sb.append(prefix.isEmpty() ? "(missing)\n" : "");
            return;
        }
        for (File f : files) {
            if (count[0]++ > 300) return;
            sb.append(prefix).append(f.getName()).append(f.isDirectory() ? "/" : "")
                    .append(f.isDirectory() ? "" : " " + f.length()).append('\n');
            if (f.isDirectory()) listPins(f, prefix + f.getName() + "/", sb, count);
        }
    }

    // Reading megabytes of log: off the UI thread (it froze the app).
    private int loads;

    private void load() {
        text.setText("");
        busy.setVisibility(View.VISIBLE);
        boolean p = problemsOnly;
        int mine = ++loads;
        new Thread(() -> {
            String log = collect(p ? 4 << 20 : 256 << 10);
            if (log.length() > 200_000) log = log.substring(log.length() - 200_000);
            String shown = log;
            runOnUiThread(() -> {
                if (mine != loads) return;  // the other log was asked for meanwhile
                busy.setVisibility(View.GONE);
                text.setText(shown);
                scroll.post(() -> scroll.scrollTo(0, text.getHeight()));
            });
        }, "log-load").start();
    }

    private void share() {
        boolean p = problemsOnly;
        new Thread(() -> {
            String log = collect(p ? 4 << 20 : 512 << 10);
            if (log.length() > 400_000) log = log.substring(log.length() - 400_000);
            Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain")
                    .putExtra(Intent.EXTRA_SUBJECT, "Android 17 log")
                    .putExtra(Intent.EXTRA_TEXT, log);
            runOnUiThread(() -> startActivity(Intent.createChooser(send, "Share the log")));
        }, "log-share").start();
    }

    // Everything, uncut, to the phone's Download folder.
    private void save() {
        toast("Saving the log…");
        new Thread(() -> {
            String msg;
            try {
                // log.txt itself follows whole: no part of it in the report
                msg = "Saved in Download: " + LogSaver.save(this, collect(0));
            } catch (SecurityException e) {
                runOnUiThread(() -> requestPermissions(
                        new String[] {android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, SAVE));
                return;
            } catch (Exception e) {
                msg = "Not saved: " + e.getMessage();
            }
            String m = msg;
            runOnUiThread(() -> toast(m));
        }, "log-save").start();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        if (request != SAVE || results.length == 0) return;
        if (results[0] == android.content.pm.PackageManager.PERMISSION_GRANTED) save();
        else toast("Not saved: the app may not write to Download");
    }

    private void toast(String s) {
        android.widget.Toast.makeText(this, s, android.widget.Toast.LENGTH_LONG).show();
    }
}
