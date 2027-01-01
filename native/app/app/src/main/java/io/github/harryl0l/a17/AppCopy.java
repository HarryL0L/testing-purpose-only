package io.github.harryl0l.a17;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Installs an app of the phone's in Android 17: its APK files, as the phone
 * has them (any app may read those), go to Android 17's own installer. The
 * app's data and logins stay behind. One at a time, going on without a window.
 */
final class AppCopy {
    /** What is happening, or how the last one ended; "" before the first. */
    static volatile String state = "";
    static volatile boolean busy;
    private static volatile File stage;  // what has arrived
    private static volatile long total;
    private static volatile String label = "";

    /** The APK and its splits. */
    static List<File> files(ApplicationInfo a) {
        List<File> f = new ArrayList<>();
        f.add(new File(a.sourceDir));
        if (a.splitSourceDirs != null) for (String s : a.splitSourceDirs) f.add(new File(s));
        return f;
    }

    static long size(ApplicationInfo a) {
        long n = 0;
        for (File f : files(a)) n += f.length();
        return n;
    }

    static String progress() {
        File s = stage;
        if (!busy || s == null) return state;
        long n = 0;
        File[] in = s.listFiles();
        if (in != null) for (File f : in) n += f.length();
        return n >= total ? "Installing " + label + "\u2026 (a big one takes a few minutes)"
                : String.format(Locale.US, "Copying %s: %d%%", label, n * 100 / Math.max(1, total));
    }

    static synchronized void start(Context c, ApplicationInfo a, String name) {
        if (busy) return;
        busy = true;
        label = name;
        stage = null;
        total = size(a);
        state = "Copying " + name + "\u2026";
        File dir = MainActivity.Paths.a17(c);
        File cache = c.getCacheDir();
        new Thread(() -> {
            String end;
            try {
                end = copy(dir, cache, a);
            } catch (Exception e) {
                end = e.toString();
            }
            android.util.Log.i("a17", "app " + a.packageName + " to Android 17: " + (end == null ? "done" : end));
            state = end == null ? name + " is in Android 17" : name + " wasn't added: " + end;
            stage = null;
            busy = false;
        }, "a17-app-copy").start();
    }

    // null, or why not
    private static String copy(File dir, File cache, ApplicationInfo a) throws java.io.IOException {
        if (!Native.running() || !new File(dir, "root/data/local/tmp/nstarted").exists())
            return "start Android 17 first";
        List<File> files = files(a);
        for (File f : files) if (!f.canRead()) return "the phone doesn't let it be read";
        // the copy, and about as much again for what Android makes of it
        long free = dir.getUsableSpace();
        if (free < total + total / 2 + (500L << 20))
            return String.format(Locale.US, "not enough space (%.1f GB free)", free / 1e9);
        File out = new File(cache, "app-copy.txt");
        String said = pm(dir, out, null, "install-create", "-r", "--user", "0");
        Matcher m = Pattern.compile("\\[(\\d+)\\]").matcher(said);
        if (!m.find()) return why(said);
        String session = m.group(1);
        stage = new File(dir, "root/data/app/vmdl" + session + ".tmp");
        boolean committed = false;
        try {
            for (File f : files) {
                said = pm(dir, out, f, "install-write", "-S", Long.toString(f.length()), session, f.getName(), "-");
                if (!said.contains("Success")) return why(said);
            }
            said = pm(dir, out, null, "install-commit", session);
            committed = said.contains("Success");
            return committed ? null : why(said);
        } finally {
            if (!committed) pm(dir, out, null, "install-abandon", session);
        }
    }

    // Android 17's "pm ARGS", reading the phone's file `in` if there is one
    // (opened by the phone's shell: inside Android 17 it has no path).
    private static String pm(File dir, File out, File in, String... args) throws java.io.IOException {
        out.delete();
        List<String> argv = new ArrayList<>(java.util.Arrays.asList("/system/bin/sh", "-c",
                "f=$1; shift; exec /system/bin/sh \"$@\" <\"$f\"", "sh",
                in == null ? "/dev/null" : in.getPath(), dir.getPath() + "/run.sh",
                "/system/bin/cmd", "package"));
        argv.addAll(java.util.Arrays.asList(args));
        Native.run(dir.getPath(), argv.toArray(new String[0]), out.getPath());
        return new String(java.nio.file.Files.readAllBytes(out.toPath())).trim();
    }

    private static String why(String said) {
        if (said.contains("NO_MATCHING_ABIS")) return "it has no 64-bit version";
        if (said.contains("VERSION_DOWNGRADE")) return "Android 17 has a newer version of it";
        if (said.contains("UPDATE_INCOMPATIBLE")) return "Android 17 has it from another maker; remove that first";
        if (said.contains("MISSING_SHARED_LIBRARY")) return "it needs a part Android 17 doesn't have";
        int nl = said.indexOf('\n');
        said = nl > 0 ? said.substring(0, nl) : said;
        return said.isEmpty() ? "Android 17 didn't answer" : said;
    }

    private AppCopy() {}
}
