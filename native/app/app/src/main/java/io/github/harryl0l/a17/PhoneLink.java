package io.github.harryl0l.a17;

import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.database.ContentObserver;
import android.media.AudioManager;
import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PersistableBundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.provider.Settings;
import android.util.Base64;
import android.util.Log;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * What the phone and Android 17 share while it runs: the media volume, the
 * clipboard (text), the vibrator and the backlight. Android 17's side
 * (napexd: nmode.PhoneLink and nmode.PhoneHals, which list the messages)
 * connects to the abstract socket "nphone"; a line of text per message.
 */
final class PhoneLink {
    private static final String TAG = "a17-link";
    private static final String VOLUME_CHANGED = "android.media.VOLUME_CHANGED_ACTION";
    private static final String SENSITIVE = "android.content.extra.IS_SENSITIVE";
    private static final int CLIP_MAX = 100_000;

    private static volatile PhoneLink current;

    static PhoneLink current() { return current; }

    private final Context context;
    private final AudioManager audio;
    private final Vibrator vibrator;
    private final ClipboardManager clipboard;
    private final HandlerThread thread = new HandlerThread(TAG);
    private final Handler handler;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final List<OutputStream> clients = new CopyOnWriteArrayList<>();
    private LocalServerSocket server;
    private volatile boolean stopped;
    private int volume = -1;           // what both have
    private long seen = -1;            // the phone's clip that was looked at last
    private volatile String clip;      // what both have
    private volatile boolean clipSensitive;
    /** The backlight Android 17's slider asked for (0..1), or -1: the phone's own. */
    private volatile float light = -1;

    PhoneLink(Context c) {
        context = c.getApplicationContext();
        audio = c.getSystemService(AudioManager.class);
        vibrator = c.getSystemService(Vibrator.class);
        clipboard = c.getSystemService(ClipboardManager.class);
        thread.start();
        handler = new Handler(thread.getLooper());
        context.registerReceiver(volumeChanged, new IntentFilter(VOLUME_CHANGED), null, handler);
        context.getContentResolver().registerContentObserver(
                Settings.System.getUriFor(Settings.System.SCREEN_BRIGHTNESS), false, phoneLight);
        new Thread(this::serve, TAG).start();
        current = this;
        ui.post(this::entered);  // the screen may be there already
    }

    void stop() {
        stopped = true;
        if (current == this) current = null;
        context.unregisterReceiver(volumeChanged);
        context.getContentResolver().unregisterContentObserver(phoneLight);
        vibrator.cancel();
        try {
            if (server != null) {
                // accept() doesn't return when the socket is closed under it
                android.system.Os.shutdown(server.getFileDescriptor(), android.system.OsConstants.SHUT_RDWR);
                server.close();
            }
        } catch (IOException | android.system.ErrnoException e) {
            Log.w(TAG, "stop", e);
        }
        thread.quitSafely();
    }

    private void serve() {
        while (!stopped) {
            try {
                server = new LocalServerSocket("nphone");
                while (!stopped) {
                    LocalSocket s = server.accept();
                    new Thread(() -> client(s), TAG).start();
                }
            } catch (IOException e) {
                if (stopped) return;
                Log.w(TAG, "nphone", e);
                android.os.SystemClock.sleep(2000);
            }
        }
    }

    private void client(LocalSocket s) {
        OutputStream out = null;
        try (LocalSocket sock = s) {
            // Abstract sockets have no owner: only Android 17's processes, which are this app's
            if (sock.getPeerCredentials().getUid() != android.os.Process.myUid()) return;
            out = sock.getOutputStream();
            OutputStream o = out;
            clients.add(o);
            handler.post(() -> {
                volume = audio.getStreamVolume(AudioManager.STREAM_MUSIC);
                write(o, volumeLine());
                if (clip != null) write(o, clipLine());
            });
            BufferedReader r = new BufferedReader(
                    new InputStreamReader(sock.getInputStream(), StandardCharsets.UTF_8));
            for (String l; (l = r.readLine()) != null && !stopped; ) {
                String line = l;
                handler.post(() -> line(line));
            }
        } catch (IOException e) {
            // it went away
        } finally {
            clients.remove(out);
        }
    }

    private void write(OutputStream o, String line) {
        try {
            o.write((line + "\n").getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            clients.remove(o);
        }
    }

    private void tell(String line) {
        handler.post(() -> {
            for (OutputStream o : clients) write(o, line);
        });
    }

    private void line(String l) {
        String[] w = l.split(" ");
        try {
            switch (w[0]) {
                case "volume":
                    volume = Integer.parseInt(w[1]);
                    audio.setStreamVolume(AudioManager.STREAM_MUSIC, volume, 0);
                    checkVolume();  // the phone may not go along (its hearing limit)
                    break;
                case "vibrate": {
                    int ms = Integer.parseInt(w[1]), amplitude = Integer.parseInt(w[2]);
                    if (ms > 0) vibrator.vibrate(VibrationEffect.createOneShot(ms, amplitude));
                    break;
                }
                case "effect":
                    vibrator.vibrate(VibrationEffect.createPredefined(Integer.parseInt(w[1])));
                    break;
                case "still":
                    vibrator.cancel();
                    break;
                case "lock":  // two taps on Android 17's home screen
                    ui.post(MainActivity::lockPhone);
                    break;
                case "light":
                    light(Integer.parseInt(w[1]));
                    break;
                case "asleep":
                    ui.post(MainActivity::asleep);
                    break;
                case "clip": {
                    String text = new String(Base64.decode(w[2], Base64.DEFAULT), StandardCharsets.UTF_8);
                    if (text.equals(clip)) return;
                    clip = text;
                    ClipData c = ClipData.newPlainText("Android 17", text);
                    if (w[1].equals("1")) {
                        PersistableBundle b = new PersistableBundle();
                        b.putBoolean(SENSITIVE, true);
                        c.getDescription().setExtras(b);
                    }
                    clipboard.setPrimaryClip(c);
                    break;
                }
            }
        } catch (RuntimeException e) {
            Log.w(TAG, w[0], e);
        }
    }

    // ------------------------------------------------------------- volume

    private final BroadcastReceiver volumeChanged = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) { checkVolume(); }
    };

    // The phone's volume, once it rests: while keys are held on Android 17's
    // side, its earlier steps come back from the phone and must not go there.
    private void checkVolume() {
        handler.removeCallbacks(tellVolume);
        handler.postDelayed(tellVolume, 300);
    }

    private final Runnable tellVolume = this::tellVolume;

    private void tellVolume() {
        int now = audio.getStreamVolume(AudioManager.STREAM_MUSIC);
        if (now == volume) return;
        volume = now;
        tell(volumeLine());
    }

    private String volumeLine() {
        return "volume " + volume + " " + audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
    }

    // ---------------------------------------------------------- clipboard

    private String clipLine() {
        return "clip " + (clipSensitive ? 1 : 0) + " "
                + Base64.encodeToString(clip.getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP);
    }

    /**
     * Android 17's screen has the phone's focus: only now may an app read the
     * phone's clipboard. Each clip is read once (the phone may say so).
     */
    void entered() {
        ClipDescription d = clipboard.getPrimaryClipDescription();
        if (d == null || d.getTimestamp() == seen) return;
        seen = d.getTimestamp();
        if (!d.hasMimeType("text/*")) return;
        ClipData c = clipboard.getPrimaryClip();
        if (c == null || c.getItemCount() == 0) return;
        CharSequence t = c.getItemAt(0).getText();
        if (t == null || t.length() == 0 || t.length() > CLIP_MAX) return;
        PersistableBundle x = d.getExtras();
        String text = t.toString();
        if (text.equals(clip)) return;
        clip = text;
        clipSensitive = x != null && x.getBoolean(SENSITIVE, false);
        tell(clipLine());
    }

    /** The user left Android 17's screen: what they copied there comes to the phone. */
    void left() { tell("clip?"); }

    // ---------------------------------------------------------- backlight

    float light() { return light; }

    private int lightWas;         // the last value that came
    private volatile boolean dim; // what comes isn't a choice
    private long dimUntil;

    /** Android 17's screen goes off: what it says of the light as it comes back isn't a choice. */
    void dimmed(boolean off) {
        handler.post(() -> {
            dim = true;
            dimUntil = off ? 0 : android.os.SystemClock.uptimeMillis() + 2000;
        });
    }

    // Someone at Android 17's slider, or Android 17 itself: it dims before its
    // screen timeout, and comes back from that. The phone follows the first only.
    private void light(int v) {
        long now = android.os.SystemClock.uptimeMillis();
        boolean down = v < lightWas;
        lightWas = v;
        if (now - MainActivity.touched > 3000) {
            dim = down;
            dimUntil = 0;
            return;
        }
        if (dim) {  // the touch that woke it
            if (dimUntil == 0) dimUntil = now + 2000;
            if (now < dimUntil) return;
            dim = false;
        }
        setLight(Math.max(1, v) / 255f);
    }

    private void setLight(float v) {
        light = v;
        ui.post(MainActivity::showLight);
    }

    // The phone's own slider moved: its brightness again (adaptive brightness
    // moves it by itself, and is no reason to).
    private final ContentObserver phoneLight = new ContentObserver(ui) {
        @Override public void onChange(boolean self) {
            if (light < 0 || Settings.System.getInt(context.getContentResolver(),
                    Settings.System.SCREEN_BRIGHTNESS_MODE, 0) != 0) return;
            setLight(-1);
        }
    };
}
