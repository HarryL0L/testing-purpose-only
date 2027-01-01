package io.github.harryl0l.a17;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.StringReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Properties;

/**
 * Newer versions from this app's GitHub repository, of the app (the phone asks
 * to install it) or only of Android 17's parts (SystemUpdate: they need Android
 * 17's restart). UpdateActivity shows it; the work goes on while that is closed.
 */
final class Updater {
    // tools/release.sh and release-system.sh write the files
    private static final String BASE =
            "https://raw.githubusercontent.com/HarryL0L/testing-purpose-only/native-android17/native/prebuilt/";
    private static final String CHANNEL = "update";
    private static final long EVERY = 12 * 60 * 60 * 1000L;
    static final int NOTIFICATION = 3;

    enum State { IDLE, CHECKING, CURRENT, AVAILABLE, DOWNLOADING, INSTALLING, RESTART, FAILED }

    /** What prebuilt/update.properties says. */
    static final class Release {
        final int code;
        final String name, sha256, notes;
        final long size;
        final SystemUpdate system;

        Release(String text) throws IOException {
            Properties p = new Properties();
            p.load(new StringReader(text));
            try {
                code = Integer.parseInt(p.getProperty("versionCode", "").trim());
                size = Long.parseLong(p.getProperty("size", "").trim());
            } catch (NumberFormatException e) {
                throw new IOException("GitHub's version file can't be read");
            }
            name = p.getProperty("versionName", "" + code).trim();
            sha256 = p.getProperty("sha256", "").trim();
            notes = p.getProperty("notes", "").trim();
            if (sha256.length() != 64 || size <= 0) throw new IOException("GitHub's version file can't be read");
            system = new SystemUpdate(p);
        }
    }

    static volatile State state = State.IDLE;
    static volatile Release release;
    static volatile String error;
    static volatile int percent;
    static volatile boolean app;   // the update is the app's; else only Android 17's parts
    static volatile long size;     // its download
    static volatile boolean restart;  // parts are waiting for Android 17's next start
    static volatile int session;  // the install under way; answers about others are old

    static File systemDir(Context c) { return new File(c.getFilesDir(), "system"); }

    static int code(Context c) { return (int) installed(c).getLongVersionCode(); }

    /** "0.76", or with a system update "0.76.2". */
    static String version(Context c) {
        int s = SystemUpdate.version(systemDir(c), code(c));
        return installed(c).versionName + (s > 0 ? "." + s : "");
    }

    static String newVersion() { return release.name + (app ? "" : "." + release.system.version); }
    static String notes() { return app ? release.notes : release.system.notes; }

    static PackageInfo installed(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0);
        } catch (PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e);
        }
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("update", Context.MODE_PRIVATE);
    }

    /** When GitHub last answered (ms), or 0. */
    static long checked(Context c) { return prefs(c).getLong("looked", 0); }

    private static synchronized boolean begin(State s) {
        // INSTALLING may have been left without an answer: that can start over
        if (state == State.CHECKING || state == State.DOWNLOADING) return false;
        error = null;
        percent = 0;
        state = s;
        return true;
    }

    static void fail(String why) {
        error = why;
        state = State.FAILED;
    }

    private static void fail(Exception e) {
        android.util.Log.w("a17", "update", e);
        fail(e instanceof java.net.UnknownHostException ? "No internet connection" :
                e.getMessage() != null ? e.getMessage() : e.toString());
    }

    static void check(Context c) {
        if (!begin(State.CHECKING)) return;
        new Thread(() -> look(c.getApplicationContext()), "a17-update").start();
    }

    private static void look(Context c) {
        try {
            Release r = new Release(new String(get(BASE + "update.properties")));
            release = r;
            int code = code(c);
            app = r.code > code;
            if (!app) new File(c.getCacheDir(), "update.apk").delete();
            boolean system = r.code == code && r.system.version > SystemUpdate.version(systemDir(c), code);
            size = app ? r.size : system ? r.system.download(systemDir(c)) : 0;
            prefs(c).edit().putLong("looked", System.currentTimeMillis()).apply();
            state = app || system ? State.AVAILABLE : restart ? State.RESTART : State.CURRENT;
        } catch (Exception e) {
            fail(e);
        }
    }

    /** At Android 17's start, twice a day at most: a notification if there is a newer version. */
    static void checkQuietly(Context context) {
        Context c = context.getApplicationContext();
        SharedPreferences p = prefs(c);
        long now = System.currentTimeMillis(), last = p.getLong("checked", 0);
        if (now >= last && now - last < EVERY || !begin(State.CHECKING)) return;
        look(c);
        if (state == State.FAILED) {  // no internet, say: at the next start, then
            state = State.IDLE;
            return;
        }
        p.edit().putLong("checked", now).apply();
        if (state != State.AVAILABLE) return;
        NotificationManager nm = c.getSystemService(NotificationManager.class);
        nm.createNotificationChannel(
                new NotificationChannel(CHANNEL, "Updates", NotificationManager.IMPORTANCE_DEFAULT));
        nm.notify(NOTIFICATION, new Notification.Builder(c, CHANNEL)
                .setContentTitle("Update to " + newVersion())
                .setContentText(notes())
                .setSmallIcon(android.R.drawable.stat_sys_download_done)
                .setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(c, 4, new Intent(c, UpdateActivity.class),
                        PendingIntent.FLAG_IMMUTABLE))
                .build());
    }

    /** Downloads the release found and hands it to the phone's installer. */
    static void install(Context context) {
        Release r = release;
        if (r == null || !begin(State.DOWNLOADING)) return;
        Context c = context.getApplicationContext();
        if (!app) {
            new Thread(() -> prepare(c, r), "a17-update").start();
            return;
        }
        new Thread(() -> {
            File apk = new File(c.getCacheDir(), "update.apk");
            try {
                if (apk.length() != r.size || !r.sha256.equalsIgnoreCase(sha256(apk))) {
                    download(BASE + "android17.apk", apk, r.size);
                    // Just pushed: GitHub may serve one file new and the other old for 5 minutes
                    if (!r.sha256.equalsIgnoreCase(sha256(apk))) {
                        apk.delete();
                        throw new IOException("The download isn't the version expected. If it was"
                                + " released just now, try again in a few minutes.");
                    }
                }
                state = State.INSTALLING;
                commit(c, apk);
            } catch (Exception e) {
                fail(e);
            }
        }, "a17-update").start();
    }

    private static void prepare(Context c, Release r) {
        try {
            long[] done = {0};
            r.system.prepare(systemDir(c), r.code, (p, to) -> {
                long all = Math.max(1, size);
                download(BASE + "system/" + p.name + ".gz", to, p.download,
                        n -> percent = (int) Math.min(100, (done[0] + n) * 100 / all));
                done[0] += p.download;
            });
            restart = true;
            state = State.RESTART;
        } catch (Exception e) {
            fail(e);
        }
    }

    // The answer (first: "ask the user") goes to UpdateActivity.
    private static void commit(Context c, File apk) throws IOException {
        PackageInstaller pi = c.getPackageManager().getPackageInstaller();
        for (PackageInstaller.SessionInfo old : pi.getMySessions()) {
            try {
                pi.abandonSession(old.getSessionId());
            } catch (RuntimeException e) {
                // over already
            }
        }
        PackageInstaller.SessionParams sp =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        sp.setAppPackageName(c.getPackageName());
        sp.setSize(apk.length());
        int id = pi.createSession(sp);
        session = id;
        try (PackageInstaller.Session s = pi.openSession(id)) {
            try (InputStream in = new FileInputStream(apk);
                 OutputStream out = s.openWrite("a17", 0, apk.length())) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
                s.fsync(out);
            }
            Intent answer = new Intent(c, UpdateActivity.class).setAction(UpdateActivity.ACTION_RESULT)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            int mutable = android.os.Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
            s.commit(PendingIntent.getActivity(c, 5, answer,
                    PendingIntent.FLAG_UPDATE_CURRENT | mutable).getIntentSender());
        }
    }

    private static HttpURLConnection open(String url) throws IOException {
        HttpURLConnection h = (HttpURLConnection) new URL(url).openConnection();
        h.setConnectTimeout(15000);
        h.setReadTimeout(30000);
        h.setUseCaches(false);
        h.setRequestProperty("User-Agent", "a17-updater");  // not the phone's model
        int code = h.getResponseCode();
        if (code != 200) {
            h.disconnect();
            throw new IOException("GitHub answered " + code);
        }
        return h;
    }

    static byte[] get(String url) throws IOException {
        HttpURLConnection h = open(url);
        try (InputStream in = h.getInputStream()) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) > 0; ) {
                out.write(buf, 0, n);
                if (out.size() > 1 << 16) throw new IOException("GitHub's version file can't be read");
            }
            return out.toByteArray();
        } finally {
            h.disconnect();
        }
    }

    private static void download(String url, File to, long size) throws IOException {
        download(url, to, size, n -> percent = (int) (n * 100 / size));
    }

    private static void download(String url, File to, long size, java.util.function.LongConsumer progress)
            throws IOException {
        HttpURLConnection h = open(url);
        try (InputStream in = h.getInputStream(); OutputStream out = new FileOutputStream(to)) {
            byte[] buf = new byte[1 << 16];
            long done = 0;
            for (int n; (n = in.read(buf)) > 0; ) {
                out.write(buf, 0, n);
                done += n;
                if (done > size) break;  // another file: its checksum says so
                progress.accept(done);
            }
        } finally {
            h.disconnect();
        }
    }

    static String sha256(File f) throws Exception {
        MessageDigest d = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0; ) d.update(buf, 0, n);
        }
        StringBuilder sb = new StringBuilder();
        for (byte b : d.digest()) sb.append(String.format("%02x", b));
        return sb.toString();
    }

    private Updater() {}
}
