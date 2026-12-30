package io.github.harryl0l.a17;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.widget.Button;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Android 17's log, all or problems only, with Share and Save buttons. */
public final class LogActivity extends Activity {
    private TextView text;
    private ScrollView scroll;
    private boolean problemsOnly = true;
    private static final int SAVE = 1;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.BLACK);
        root.setPadding(16, 64, 16, 16);
        LinearLayout bar = new LinearLayout(this);
        Button filter = new Button(this);
        Button refresh = new Button(this);
        Button share = new Button(this);
        filter.setText("Show all");
        refresh.setText("Refresh");
        share.setText("Share");
        bar.addView(filter);
        bar.addView(refresh);
        bar.addView(share);
        Button save = new Button(this);
        save.setText("Save .log");
        save.setOnClickListener(v -> save());
        bar.addView(save);
        // here too, for a version of the app with which Android 17 doesn't start
        Button update = new Button(this);
        update.setText("Update");
        update.setOnClickListener(v -> startActivity(new Intent(this, UpdateActivity.class)));
        // the switches: a row of their own (six buttons are wider than a phone)
        LinearLayout switches = new LinearLayout(this);
        Button zero = new Button(this);
        zero.setText(zeroCopy(this) ? "Zero copy: on" : "Zero copy: off");
        zero.setOnClickListener(v -> {
            boolean on = !zeroCopy(this);
            getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean("zero_copy", on).apply();
            Native.zeroCopy(on);
            zero.setText(on ? "Zero copy: on" : "Zero copy: off");
        });
        switches.addView(zero);
        if (fastMode(this) != null) {
            Button rate = new Button(this);
            rate.setText(highRate(this) ? "120 Hz: on" : "120 Hz: off");
            rate.setOnClickListener(v -> {
                boolean on = !highRate(this);
                getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean("high_rate", on).apply();
                rate.setText(on ? "120 Hz: on" : "120 Hz: off");
                android.widget.Toast.makeText(this, "Takes effect when Android 17 starts again",
                        android.widget.Toast.LENGTH_LONG).show();
            });
            switches.addView(rate);
        }
        Button vk = new Button(this);
        vk.setText(vulkan(this) ? "Vulkan UI: on" : "Vulkan UI: off");
        vk.setOnClickListener(v -> {
            boolean on = !vulkan(this);
            getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean("vulkan_ui", on).apply();
            vk.setText(on ? "Vulkan UI: on" : "Vulkan UI: off");
            android.widget.Toast.makeText(this, "Takes effect when Android 17 starts again",
                    android.widget.Toast.LENGTH_LONG).show();
        });
        switches.addView(vk);
        LinearLayout more = new LinearLayout(this);
        more.addView(update);
        root.addView(bar);
        root.addView(switches);
        root.addView(more);
        text = new TextView(this);
        text.setTextColor(Color.rgb(220, 220, 220));
        text.setTypeface(Typeface.MONOSPACE);
        text.setTextSize(9);
        text.setTextIsSelectable(true);
        HorizontalScrollView h = new HorizontalScrollView(this);
        h.addView(text);
        scroll = new ScrollView(this);
        scroll.addView(h);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(root);
        filter.setOnClickListener(v -> {
            problemsOnly = !problemsOnly;
            filter.setText(problemsOnly ? "Show all" : "Problems only");
            load();
        });
        refresh.setOnClickListener(v -> load());
        share.setOnClickListener(v -> share());
        load();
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
        StringBuilder sb = new StringBuilder();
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
        sb.append("== clocks\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/clock.log"), 1024)) {
            sb.append(l).append('\n');
        }
        sb.append("== GPU texture test\n");
        for (String l : LogTail.lines(new File(root, "data/local/tmp/ngltest.log"), 2048)) {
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
        sb.append("== 120 Hz: ").append(highRate(this) ? "on" : "off").append('\n');
        sb.append("== the phone's screen: now ").append(d.getRefreshRate()).append(" Hz; has");
        for (android.view.Display.Mode m : d.getSupportedModes()) sb.append(' ').append(m);
        sb.append('\n');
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
    private void load() {
        text.setText("Loading…");
        boolean p = problemsOnly;
        new Thread(() -> {
            String log = collect(p ? 4 << 20 : 256 << 10);
            if (log.length() > 200_000) log = log.substring(log.length() - 200_000);
            String shown = log;
            runOnUiThread(() -> {
                text.setText(shown);
                scroll.post(() -> scroll.fullScroll(ScrollView.FOCUS_DOWN));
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
