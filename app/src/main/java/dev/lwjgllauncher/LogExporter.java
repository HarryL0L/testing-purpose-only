package dev.lwjgllauncher;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.concurrent.TimeUnit;

/**
 * Saves this app's log (logcat of both processes, including GL4ALL and native crash
 * lines) as a text file in Download/LWJGL-Launcher/, so it can be sent without adb.
 *
 * Android 10+: through MediaStore, no permission needed. Android 8-9: needs
 * WRITE_EXTERNAL_STORAGE; without it the file goes to the app's own external folder
 * (Android/data/dev.lwjgllauncher/files/logs/).
 */
final class LogExporter {
    static final String FOLDER = "LWJGL-Launcher";

    private LogExporter() {
    }

    /** True if saving to Download needs a permission that has not been granted yet. */
    static boolean needsPermission(Context ctx) {
        return Build.VERSION.SDK_INT < 29
                && ctx.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
                        != PackageManager.PERMISSION_GRANTED;
    }

    /**
     * Writes the log file. {@code reason} names what triggered it (e.g. "core test").
     * Returns where the file was saved, as a path the user can find.
     */
    static String save(Context ctx, String reason) throws IOException {
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date());
        String name = "lwjgl-launcher-" + stamp + ".txt";
        byte[] data = (header(ctx, reason) + readLogcat() + jvmCrashReports(ctx)).getBytes(StandardCharsets.UTF_8);

        if (Build.VERSION.SDK_INT >= 29) {
            ContentResolver cr = ctx.getContentResolver();
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            v.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/" + FOLDER);
            v.put(MediaStore.MediaColumns.IS_PENDING, 1);
            Uri uri = cr.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            if (uri == null) throw new IOException("MediaStore refused to create " + name);
            try (OutputStream out = cr.openOutputStream(uri)) {
                if (out == null) throw new IOException("cannot open " + uri);
                out.write(data);
            }
            v.clear();
            v.put(MediaStore.MediaColumns.IS_PENDING, 0);
            cr.update(uri, v, null, null);
            return Environment.DIRECTORY_DOWNLOADS + "/" + FOLDER + "/" + name;
        }

        File dir = needsPermission(ctx)
                ? new File(ctx.getExternalFilesDir(null), "logs")
                : new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS), FOLDER);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        File file = new File(dir, name);
        try (OutputStream out = new FileOutputStream(file)) {
            out.write(data);
        }
        return file.getAbsolutePath();
    }

    private static String header(Context ctx, String reason) {
        StringBuilder sb = new StringBuilder();
        sb.append("LWJGL Launcher log\n");
        sb.append("Saved: ").append(new Date()).append(" (").append(reason).append(")\n");
        try {
            sb.append("App: ").append(ctx.getPackageManager()
                    .getPackageInfo(ctx.getPackageName(), 0).versionName).append('\n');
        } catch (PackageManager.NameNotFoundException ignored) {
        }
        sb.append("Android ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT)
                .append("), ").append(Build.FINGERPRINT).append('\n');
        sb.append("Device: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL)
                .append(", hardware ").append(Build.HARDWARE).append('\n');
        sb.append("ABIs: ").append(String.join(", ", Build.SUPPORTED_ABIS))
                .append("; process: ").append(Components.processAbi()).append('\n');
        File gl4all = Components.gl4all(ctx);
        sb.append("GL4ALL: ").append(gl4all.isFile() ? gl4all.length() + " bytes" : "missing").append('\n');
        sb.append("Java runtimes: ").append(String.join(", ", Components.installedRuntimes(ctx))).append('\n');
        sb.append("\n==== logcat (this app only) ====\n");
        return sb.toString();
    }

    /** The last {@code lines} lines of a text file, from at most its last 64 KB. */
    static String tail(File f, int lines) {
        try (java.io.RandomAccessFile r = new java.io.RandomAccessFile(f, "r")) {
            long start = Math.max(0, r.length() - 65536);
            byte[] b = new byte[(int) (r.length() - start)];
            r.seek(start);
            r.readFully(b);
            String[] all = new String(b, StandardCharsets.UTF_8).split("\n", -1);
            int from = Math.max(0, all.length - 1 - lines);
            return String.join("\n", java.util.Arrays.asList(all).subList(from, all.length));
        } catch (IOException e) {
            return "(could not read " + f + ": " + e + ")";
        }
    }

    /** Java's output of the last run (its end), then HotSpot crash reports. */
    private static String jvmCrashReports(Context ctx) {
        File out = Components.javaOutput(ctx);
        String output = out.isFile() ? "\n==== Java output, last run (" + new Date(out.lastModified())
                + ") ====\n" + tail(out, 300) : "";
        return output + hsErrReports(ctx);
    }

    /** HotSpot crash reports (hs_err_pid*.log) from the last day, newest first, at most 3. */
    private static String hsErrReports(Context ctx) {
        File[] files = Components.jvmCrashDir(ctx).listFiles((d, n) -> n.startsWith("hs_err"));
        if (files == null || files.length == 0) return "";
        java.util.Arrays.sort(files, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
        StringBuilder sb = new StringBuilder();
        long dayAgo = System.currentTimeMillis() - TimeUnit.DAYS.toMillis(1);
        for (int i = 0; i < Math.min(3, files.length); i++) {
            if (files[i].lastModified() < dayAgo) break;
            sb.append("\n==== ").append(files[i].getName()).append(" (").append(new Date(files[i].lastModified()))
                    .append(") ====\n");
            try {
                sb.append(new String(java.nio.file.Files.readAllBytes(files[i].toPath()), StandardCharsets.UTF_8));
            } catch (IOException e) {
                sb.append("(could not read: ").append(e).append(")\n");
            }
        }
        return sb.toString();
    }

    /** Own-UID logcat (no READ_LOGS needed): both processes, main/system/crash buffers. */
    private static String readLogcat() {
        try {
            Process p = new ProcessBuilder("logcat", "-d", "-b", "main,system,crash", "-v", "threadtime")
                    .redirectErrorStream(true).start();
            ByteArrayOutputStream buf = new ByteArrayOutputStream();
            try (InputStream in = p.getInputStream()) {
                byte[] b = new byte[16384];
                int n;
                while ((n = in.read(b)) > 0) buf.write(b, 0, n);
            }
            p.waitFor(5, TimeUnit.SECONDS);
            return buf.toString("UTF-8");
        } catch (IOException | InterruptedException e) {
            return "(could not read logcat: " + e + ")\n";
        }
    }
}
