package io.github.harryl0l.a17;

import android.content.Context;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.TreeSet;

/**
 * The switch for the sandbox of Android 17's apps, and the apps left out of it. Both are
 * files in the root that libc reads as an app starts (native/bionic-paths/native_nbox.h).
 */
final class Sandbox {
    /** Stands for the processes of web pages, which have no app's rights. */
    static final String PAGES = "(isolated)";

    private static File dir(Context c) {
        return new File(MainActivity.Paths.a17(c), "root/data/misc/nbox");
    }

    static boolean on(Context c) {
        return new File(dir(c), "on").exists();
    }

    /** False: it couldn't be changed. */
    static boolean set(Context c, boolean on) {
        File f = new File(dir(c), "on");
        try {
            if (on) {
                Files.createDirectories(f.getParentFile().toPath());
                f.createNewFile();
            } else {
                Files.deleteIfExists(f.toPath());
            }
        } catch (IOException e) {
            android.util.Log.w("a17-sandbox", e);
        }
        return f.exists() == on;
    }

    static TreeSet<String> exceptions(Context c) {
        TreeSet<String> out = new TreeSet<>();
        try {
            for (String l : Files.readAllLines(new File(dir(c), "except").toPath()))
                if (!l.isEmpty()) out.add(l);
        } catch (IOException e) {
            // none yet
        }
        return out;
    }

    static boolean setException(Context c, String name, boolean outside) {
        TreeSet<String> all = exceptions(c);
        if (outside) all.add(name); else all.remove(name);
        File f = new File(dir(c), "except"), next = new File(dir(c), "except.new");
        try {
            Files.createDirectories(dir(c).toPath());
            Files.write(next.toPath(), all);
            return next.renameTo(f);
        } catch (IOException e) {
            android.util.Log.w("a17-sandbox", e);
            return false;
        }
    }

    /** Android 17's apps that the switch is for (as native_nbox.cpp's who_is() has it). */
    static List<String> apps(Context c) {
        List<String> out = new ArrayList<>();
        try {
            for (String l : Files.readAllLines(
                    new File(MainActivity.Paths.a17(c), "root/data/system/packages.list").toPath())) {
                // PACKAGE UID DEBUGGABLE FOLDER SEINFO ...
                String[] f = l.split(" ");
                if (f.length < 5 || !f[4].startsWith("default:") || f[4].contains(":privapp")) continue;
                int uid = Integer.parseInt(f[1]);
                if (uid >= 10000 && uid < 20000) out.add(f[0]);
            }
        } catch (IOException | NumberFormatException e) {
            android.util.Log.w("a17-sandbox", e);
        }
        return out;
    }

    /** Before a start: what the last one's sandboxes refused goes. */
    static void begin(Context c) {
        new File(dir(c), "refused").delete();
    }

    /** For the log. */
    static void describe(Context c, StringBuilder sb) {
        sb.append("== sandbox: ").append(on(c) ? "on" : "off").append("; outside it: ").append(exceptions(c))
                .append("\n== what it refused\n");
        File refused = new File(dir(c), "refused");
        for (String l : LogTail.lines(refused, 12288)) if (!l.contains(" service ")) sb.append(l).append('\n');
        // (libnpolicy.so's: at most 512 lines)
        File policy = new File(dir(c), "policy");
        sb.append("== by Android's own policy (").append(policy.exists() ? policy.length() + " bytes" : "missing").append(")\n");
        for (String l : LogTail.lines(refused, 1 << 20)) if (l.contains(" service ")) sb.append(l).append('\n');
    }

    private Sandbox() {}
}
