package io.github.harryl0l.a17;

import android.content.Context;
import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.util.Log;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

/**
 * For Android 17's "System updates" page (tools/update-app): Updater, by the
 * abstract socket "nupdate". A connection is one word and the state after it,
 * as name=value lines: look, check, install (what was found) or restart
 * (Android 17, to use it).
 */
final class UpdateLink {
    private static final String TAG = "a17-update";
    private static volatile long asked;

    private final Context context;
    private LocalServerSocket server;
    private volatile boolean stopped;

    UpdateLink(Context c) {
        context = c.getApplicationContext();
        new Thread(this::serve, TAG).start();
    }

    /** The page is open: it asks several times a second while an update is under way. */
    static boolean open() {
        return asked != 0 && android.os.SystemClock.elapsedRealtime() - asked < 60_000;
    }

    void stop() {
        stopped = true;
        try {
            if (server != null) {
                // accept() doesn't return when the socket is closed under it
                android.system.Os.shutdown(server.getFileDescriptor(), android.system.OsConstants.SHUT_RDWR);
                server.close();
            }
        } catch (IOException | android.system.ErrnoException e) {
            Log.w(TAG, "stop", e);
        }
    }

    private void serve() {
        while (!stopped) {
            try {
                server = new LocalServerSocket("nupdate");
                while (!stopped) {
                    try (LocalSocket s = server.accept()) {
                        client(s);
                    } catch (RuntimeException e) {
                        Log.w(TAG, "nupdate", e);
                    }
                }
            } catch (IOException e) {
                if (stopped) return;
                Log.w(TAG, "nupdate", e);
                try {
                    if (server != null) server.close();
                } catch (IOException x) {
                    // closed already
                }
                android.os.SystemClock.sleep(2000);
            }
        }
    }

    private void client(LocalSocket s) {
        try {
            // Abstract sockets have no owner: only Android 17's processes, which are this app's
            if (s.getPeerCredentials().getUid() != android.os.Process.myUid()) return;
            s.setSoTimeout(2000);
            String word = new BufferedReader(
                    new InputStreamReader(s.getInputStream(), StandardCharsets.UTF_8)).readLine();
            if (word == null) return;
            asked = android.os.SystemClock.elapsedRealtime();
            boolean restart = false;
            switch (word) {
                case "check":
                    // (begin() lets an install waiting for its answer start over: not by opening the page)
                    if (Updater.state != Updater.State.INSTALLING) Updater.check(context);
                    break;
                case "install":
                    if (Updater.state == Updater.State.AVAILABLE) Updater.install(context);
                    break;
                case "restart":
                    restart = Updater.state == Updater.State.RESTART;
                    break;
                default:
            }
            s.getOutputStream().write(state().getBytes(StandardCharsets.UTF_8));
            if (restart) RuntimeService.restart(context);
        } catch (IOException e) {
            Log.w(TAG, "the page went away", e);
        }
    }

    private String state() {
        Updater.State now = Updater.state;
        StringBuilder b = new StringBuilder();
        add(b, "state", now.name());
        add(b, "have", Updater.version(context));
        add(b, "checked", "" + Updater.checked(context));
        add(b, "percent", "" + Updater.percent);
        add(b, "error", Updater.error);
        if (Updater.release != null) {
            add(b, "new", Updater.newVersion());
            add(b, "notes", Updater.notes());
            add(b, "size", "" + Updater.size);
            add(b, "app", Updater.app ? "1" : "0");
        }
        return b.toString();
    }

    private static void add(StringBuilder b, String name, String value) {
        if (value != null) b.append(name).append('=').append(value.replaceAll("\\s+", " ")).append('\n');
    }
}
