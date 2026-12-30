package io.github.harryl0l.a17;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * What Android 17 spends CPU time on: every 10 s, a line with its busiest
 * programs, for the Log screen (to go with ncomposer's frame rates).
 */
final class CpuLog {
    private static final int PERIOD_MS = 10000;
    private static final int KEEP = 120;  // lines: 20 minutes
    private final File out;
    private final Map<Integer, Long> last = new HashMap<>();
    private final Map<Integer, String> names = new HashMap<>();
    private final ArrayList<String> lines = new ArrayList<>();

    CpuLog(String dir) {
        out = new File(dir, "root/data/local/tmp/cpu.log");
    }

    void run(java.util.function.BooleanSupplier running) {
        long hz = android.system.Os.sysconf(android.system.OsConstants._SC_CLK_TCK);
        java.text.SimpleDateFormat time = new java.text.SimpleDateFormat("HH:mm:ss", java.util.Locale.US);
        long t0 = android.os.SystemClock.elapsedRealtime();
        while (running.getAsBoolean()) {
            try {
                Thread.sleep(PERIOD_MS);
            } catch (InterruptedException e) {
                return;
            }
            long now = android.os.SystemClock.elapsedRealtime();
            String l = sample(hz * (now - t0) / 1000.0);
            t0 = now;
            if (l.isEmpty()) continue;
            if (lines.isEmpty() || lines.size() % 30 == 0) lines.add(machine());
            l += clocks();
            lines.add(time.format(new java.util.Date()) + l);
            if (lines.size() > KEEP) lines.remove(0);
            try (FileOutputStream f = new FileOutputStream(out)) {
                f.write((String.join("\n", lines) + "\n").getBytes(StandardCharsets.UTF_8));
            } catch (IOException e) {
                // no root (yet)
            }
        }
    }

    /** The busiest programs since the last sample, period ticks ago. */
    private String sample(double period) {
        String[] pids = new File("/proc").list();
        if (pids == null) return "";
        Map<Integer, Long> all = new HashMap<>();
        List<long[]> top = new ArrayList<>();  // {ticks, pid}
        long sum = 0;
        for (String p : pids) {
            if (!Character.isDigit(p.charAt(0))) continue;
            int pid = Integer.parseInt(p);
            String s = read("/proc/" + p + "/stat");  // other apps' are hidden
            int e = s.lastIndexOf(')');
            if (e < 0) continue;
            String[] f = s.substring(e + 2).split(" ");
            if (f.length < 13) continue;
            long ticks = Long.parseLong(f[11]) + Long.parseLong(f[12]);
            all.put(pid, ticks);
            Long was = last.get(pid);
            long used = was == null || was > ticks ? 0 : ticks - was;
            sum += used;
            if (used > 0) top.add(new long[] {used, pid});
        }
        boolean first = last.isEmpty();
        last.clear();
        last.putAll(all);
        names.keySet().retainAll(all.keySet());
        if (first) return "";
        top.sort((a, b) -> Long.compare(b[0], a[0]));
        StringBuilder sb = new StringBuilder(String.format(java.util.Locale.US, " all %.0f%%:", sum * 100 / period));
        for (long[] t : top.subList(0, Math.min(8, top.size()))) {
            double pct = t[0] * 100 / period;
            if (pct < 1) break;
            sb.append(String.format(java.util.Locale.US, " %s %.0f%%,", name((int) t[1]), pct));
        }
        return sb.toString();
    }

    /** What draws, and where the phone lets Android 17 run. */
    private String machine() {
        StringBuilder sb = new StringBuilder("-- ");
        for (Integer pid : last.keySet()) {
            String n = name(pid);
            if (!n.equals("surfaceflinger") && !n.equals("com.android.systemui") && !n.equals("nbinder")) continue;
            sb.append(n).append(':');
            for (String l : read("/proc/" + pid + "/maps").split("\n")) {
                int i = l.indexOf("/vulkan.");
                if (i < 0 || !l.endsWith(".so")) continue;
                sb.append(' ').append(l.substring(i + 1));
                break;
            }
            for (String l : read("/proc/" + pid + "/status").split("\n")) {
                if (l.startsWith("Cpus_allowed_list:")) sb.append(" cores ").append(l.substring(18).trim());
            }
            sb.append(" cpuset ").append(read("/proc/" + pid + "/cpuset").trim());
            String s = read("/proc/" + pid + "/stat");
            String[] f = s.substring(s.lastIndexOf(')') + 1).trim().split(" ");
            if (f.length > 16) sb.append(" nice ").append(f[16]);
            sb.append("; ");
        }
        return sb.toString();
    }

    /** The cores' clocks now, of their highest, in MHz (one per cluster). */
    private static String clocks() {
        StringBuilder sb = new StringBuilder(" clocks");
        for (int c : new int[] {0, 4, 7}) {
            String d = "/sys/devices/system/cpu/cpu" + c + "/cpufreq/";
            String now = read(d + "scaling_cur_freq").trim(), max = read(d + "scaling_max_freq").trim();
            if (now.isEmpty() || max.isEmpty()) continue;
            sb.append(' ').append(Integer.parseInt(now) / 1000).append('/').append(Integer.parseInt(max) / 1000);
        }
        return sb.toString();
    }

    private String name(int pid) {
        String n = names.get(pid);
        // zygote's children get their names a moment after they start
        if (n != null && !n.startsWith("<") && !n.equals("zygote64")) return n;
        String[] a = read("/proc/" + pid + "/cmdline").split("\0");
        // Android 17's programs show as ".../linker64 PROGRAM ..."
        n = a.length > 1 && a[0].endsWith("/linker64") ? a[1] : a[0];
        if (n.endsWith("/app_process64") || n.endsWith("/app_process")) n = a[a.length - 1];
        n = n.isEmpty() ? "<" + pid + ">" : n.substring(n.lastIndexOf('/') + 1);
        names.put(pid, n);
        return n;
    }

    private static String read(String path) {
        try {
            return new String(Files.readAllBytes(new File(path).toPath()), StandardCharsets.UTF_8);
        } catch (IOException | RuntimeException e) {
            return "";
        }
    }
}
