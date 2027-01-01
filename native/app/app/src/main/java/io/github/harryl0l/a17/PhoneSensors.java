package io.github.harryl0l.a17;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.content.pm.PackageManager;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;
import android.util.SparseArray;
import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * The phone's sensors for Android 17: its sensors HAL (native/nsensors, which
 * describes both files and messages) connects to the abstract socket
 * "nsensors" and says which are on.
 */
final class PhoneSensors implements SensorEventListener {
    private static final String TAG = "a17-sensors";
    private static final String LIST = "root/data/local/tmp/nsensors";
    private static final String MANIFEST = "root/vendor/etc/vintf/manifest/native-sensors.xml";
    private static final String FEATURES = "root/vendor/etc/permissions/native-sensors.xml";
    private static final String JAZZHAND = PackageManager.FEATURE_TOUCHSCREEN_MULTITOUCH_JAZZHAND;
    // More than 200 readings a second take a permission of its own
    private static final int FASTEST_US = 5000;

    private static final int[] TYPES = {
        Sensor.TYPE_ACCELEROMETER, Sensor.TYPE_MAGNETIC_FIELD, Sensor.TYPE_GYROSCOPE,
        Sensor.TYPE_LIGHT, Sensor.TYPE_PRESSURE, Sensor.TYPE_PROXIMITY, Sensor.TYPE_GRAVITY,
        Sensor.TYPE_LINEAR_ACCELERATION, Sensor.TYPE_ROTATION_VECTOR,
        Sensor.TYPE_RELATIVE_HUMIDITY, Sensor.TYPE_AMBIENT_TEMPERATURE,
        Sensor.TYPE_MAGNETIC_FIELD_UNCALIBRATED, Sensor.TYPE_GAME_ROTATION_VECTOR,
        Sensor.TYPE_GYROSCOPE_UNCALIBRATED, Sensor.TYPE_STEP_DETECTOR, Sensor.TYPE_STEP_COUNTER,
        Sensor.TYPE_GEOMAGNETIC_ROTATION_VECTOR, Sensor.TYPE_ACCELEROMETER_UNCALIBRATED,
    };
    private static final Object[][] FEATURE = {
        {Sensor.TYPE_ACCELEROMETER, "accelerometer"}, {Sensor.TYPE_MAGNETIC_FIELD, "compass"},
        {Sensor.TYPE_GYROSCOPE, "gyroscope"}, {Sensor.TYPE_LIGHT, "light"},
        {Sensor.TYPE_PROXIMITY, "proximity"}, {Sensor.TYPE_PRESSURE, "barometer"},
        {Sensor.TYPE_RELATIVE_HUMIDITY, "relative_humidity"},
        {Sensor.TYPE_AMBIENT_TEMPERATURE, "ambient_temperature"},
        {Sensor.TYPE_STEP_DETECTOR, "stepdetector"}, {Sensor.TYPE_STEP_COUNTER, "stepcounter"},
    };

    private static volatile PhoneSensors current;
    private static volatile boolean shown;

    private final Context context;
    private final SensorManager sensors;
    private final HandlerThread thread = new HandlerThread(TAG);
    private final Handler handler;
    private final SparseArray<Integer> on = new SparseArray<>();  // type: period, us
    private final ByteBuffer record = ByteBuffer.allocate(80).order(ByteOrder.LITTLE_ENDIAN);
    private LocalServerSocket server;
    private OutputStream out;  // the HAL's
    private volatile boolean stopped;

    PhoneSensors(Context c) {
        context = c.getApplicationContext();
        sensors = c.getSystemService(SensorManager.class);
        thread.start();
        handler = new Handler(thread.getLooper());
        new Thread(this::serve, TAG).start();
        current = this;
    }

    void stop() {
        stopped = true;
        if (current == this) current = null;
        sensors.unregisterListener(this);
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

    /**
     * Before Android 17 starts: which sensors there are, as its HAL's list and
     * as its features (features.xml has taken all of them out by now). Its
     * SensorService waits for a HAL the manifest declares, so without the
     * program (or its line in nzygote) there is no manifest.
     */
    static void install(Context c, String dir, boolean starts) {
        SensorManager m = c.getSystemService(SensorManager.class);
        StringBuilder list = new StringBuilder();
        for (int type : TYPES) {
            Sensor s = m.getDefaultSensor(type);
            if (s == null) continue;
            list.append(type).append(' ').append(type).append(' ')
                    .append(s.getReportingMode() << 1 | (s.isWakeUpSensor() ? 1 : 0)).append(' ')
                    .append(s.getMinDelay() > 0 ? Math.max(FASTEST_US, s.getMinDelay()) : s.getMinDelay())
                    .append(' ').append(s.getMaxDelay()).append(' ').append(s.getMaximumRange()).append(' ')
                    .append(s.getResolution()).append(' ').append(s.getPower()).append('|')
                    .append(s.getName().replace('|', ' ')).append('|')
                    .append(s.getVendor().replace('|', ' ')).append('\n');
        }
        File manifest = new File(dir, MANIFEST), features = new File(dir, FEATURES);
        File missing = new File(dir, RuntimeService.FEATURES);
        if (!starts) {
            Log.e(TAG, "no sensors: nothing starts nsensors");
            manifest.delete();
            features.delete();
            return;
        }
        try {
            Files.write(new File(dir, LIST).toPath(), list.toString().getBytes(StandardCharsets.UTF_8));
            StringBuilder has = new StringBuilder("<permissions>\n");
            String not = new String(Files.readAllBytes(missing.toPath()), StandardCharsets.UTF_8);
            for (Object[] f : FEATURE) {
                if (m.getDefaultSensor((Integer) f[0]) == null) continue;
                String name = " name=\"android.hardware.sensor." + f[1] + "\" />\n";
                has.append("    <feature").append(name);
                not = not.replace("    <unavailable-feature" + name, "");
            }
            // as many fingers as the phone's screen feels (MainActivity passes on every one)
            if (c.getPackageManager().hasSystemFeature(JAZZHAND))
                has.append("    <feature name=\"" + JAZZHAND + "\" />\n");
            write(features, has.append("</permissions>\n").toString());
            write(missing, not);
        } catch (IOException e) {
            Log.e(TAG, "features", e);
        }
    }

    private static void write(File f, String s) throws IOException {
        Files.write(f.toPath(), s.getBytes(StandardCharsets.UTF_8));
        f.setReadable(true, false);
    }

    private void serve() {
        while (!stopped) {
            try {
                server = new LocalServerSocket("nsensors");
                while (!stopped) client(server.accept());
            } catch (IOException e) {
                if (stopped) return;
                Log.w(TAG, "nsensors", e);
                android.os.SystemClock.sleep(2000);
            }
        }
    }

    // One at a time: there is one HAL.
    private void client(LocalSocket s) {
        try (LocalSocket sock = s) {
            // Abstract sockets have no owner: only Android 17's processes, which are this app's
            if (sock.getPeerCredentials().getUid() != android.os.Process.myUid()) return;
            OutputStream o = sock.getOutputStream();
            handler.post(() -> out = o);
            BufferedReader r = new BufferedReader(
                    new InputStreamReader(sock.getInputStream(), StandardCharsets.UTF_8));
            for (String l; (l = r.readLine()) != null && !stopped; ) {
                String[] w = l.split(" ");
                int type = Integer.parseInt(w[1]);
                Integer period = w[0].equals("on") ? Integer.valueOf(w[2]) : null;
                handler.post(() -> {
                    if (period != null) on.put(type, period);
                    else on.remove(type);
                    listen(type);
                });
            }
        } catch (IOException | RuntimeException e) {
            // it went away
        } finally {
            handler.post(() -> {
                out = null;
                on.clear();
                sensors.unregisterListener(this);
            });
        }
    }

    // On the handler's thread
    private void listen(int type) {
        Sensor s = sensors.getDefaultSensor(type);
        if (s == null) return;
        sensors.unregisterListener(this, s);
        Integer period = on.get(type);
        // Motion (Android 17 always listens for a turn of the phone) only while
        // its screen shows; steps, light and such as they come.
        if (period == null || !shown && s.getReportingMode() == Sensor.REPORTING_MODE_CONTINUOUS) return;
        if (type == Sensor.TYPE_STEP_COUNTER || type == Sensor.TYPE_STEP_DETECTOR) {
            if (context.checkSelfPermission(Manifest.permission.ACTIVITY_RECOGNITION)
                    != PackageManager.PERMISSION_GRANTED) {
                MainActivity.ask(Manifest.permission.ACTIVITY_RECOGNITION);
                return;
            }
        }
        if (!sensors.registerListener(this, s, Math.max(FASTEST_US, period), handler))
            Log.w(TAG, "can't listen to " + s.getName());
    }

    /** Android 17's screen comes to the phone's, or goes; or a permission came. */
    static void shown(boolean now) {
        shown = now;
        PhoneSensors p = current;
        if (p == null) return;
        p.handler.post(() -> {
            for (int i = 0; i < p.on.size(); i++) p.listen(p.on.keyAt(i));
        });
    }

    @Override public void onSensorChanged(SensorEvent e) {
        if (out == null) return;
        record.clear();
        record.putLong(e.timestamp).putInt(e.sensor.getType()).putInt(e.accuracy);
        for (int i = 0; i < 16; i++) record.putFloat(i < e.values.length ? e.values[i] : 0);
        try {
            out.write(record.array());
        } catch (IOException x) {
            out = null;  // client() sees it too
        }
    }

    @Override public void onAccuracyChanged(Sensor s, int accuracy) {}
}
