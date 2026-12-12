package dev.lwjgllauncher;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

/** Launcher home screen (main process): device info, component status, test launchers. */
public class LauncherActivity extends Activity {
    private static final int REQUEST_STORAGE = 1;

    private LinearLayout column;
    private volatile String lastLog;
    private volatile String installStatus;
    private volatile boolean installing;
    private int shownPercent = -1;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        ScrollView scroll = new ScrollView(this);
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(16);
        column.setPadding(pad, pad, pad, pad);
        scroll.addView(column);
        setContentView(scroll);
        // Android 8-9: logs go to Download/ only with the storage permission (asked once)
        if (savedInstanceState == null && LogExporter.needsPermission(this)) {
            requestPermissions(new String[] {android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        render();
    }

    @Override
    protected void onResume() {
        super.onResume();
        render(); // components may have changed (e.g. a runtime was installed)
    }

    private void render() {
        column.removeAllViews();
        title(getString(R.string.app_name));

        section(getString(R.string.device_section));
        ActivityManager am = (ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mem = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mem);
        int gles = am.getDeviceConfigurationInfo().reqGlEsVersion;
        line("Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")");
        line(Build.MANUFACTURER + " " + Build.MODEL + ", " + Build.HARDWARE);
        line("Process ABI: " + Components.processAbi()
                + "  (device: " + String.join(", ", Build.SUPPORTED_ABIS) + ")");
        line("OpenGL ES " + (gles >> 16) + "." + (gles & 0xffff)
                + ", RAM " + (mem.totalMem >> 20) + " MB");

        section(getString(R.string.components_section));
        boolean gl4all = Components.gl4all(this).isFile();
        line("GL4ALL (libgl4all.so): " + (gl4all ? "present" : "missing, see docs/BUILDING.md"));
        boolean jdkInApk = RuntimeInstaller.inApk(this, RuntimeInstaller.JDK21);
        boolean jdkInstalled = RuntimeInstaller.installed(this, RuntimeInstaller.JDK21);
        line("Java 21 runtime: " + (jdkInstalled ? "installed"
                : jdkInApk ? "in the APK, unpacked on first use"
                : "not in this APK for " + Components.processAbi()));
        if (installStatus != null) line(installStatus);
        line("LWJGL natives + GLFW: not built yet");

        section(getString(R.string.tests_section));
        button(getString(R.string.test_core), gl4all, v -> startGame(NativeBridge.TEST_CORE));
        button(getString(R.string.test_compat), gl4all, v -> startGame(NativeBridge.TEST_COMPAT));
        button("Java runtime test", (jdkInApk || jdkInstalled) && !installing, v -> runJavaTest());
        button(getString(R.string.launch_game), false, null);

        section("Logs");
        line("Saved to Download/" + LogExporter.FOLDER + "/ when a test ends, or with the button"
                + " (e.g. after a crash)."
                + (LogExporter.needsPermission(this)
                        ? " Storage permission not granted: saved under Android/data/"
                                + getPackageName() + "/files/logs/ instead."
                        : ""));
        if (lastLog != null) line("Last saved: " + lastLog);
        button("Save logs now", true, v -> saveLogs());
    }

    private void saveLogs() {
        new Thread(() -> {
            String msg;
            try {
                lastLog = LogExporter.save(this, "saved from the launcher");
                msg = "Log saved: " + lastLog;
            } catch (Exception e) {
                msg = "Could not save the log: " + e.getMessage();
            }
            String text = msg;
            runOnUiThread(() -> {
                Toast.makeText(this, text, Toast.LENGTH_LONG).show();
                render();
            });
        }, "save-logs").start();
    }

    /** Unpacks the runtime first if needed (once per APK), then runs the self-test jar. */
    private void runJavaTest() {
        if (RuntimeInstaller.installed(this, RuntimeInstaller.JDK21)) {
            startActivity(new Intent(this, GameActivity.class).putExtra(GameActivity.EXTRA_JAVA_TEST, true)
                    .putExtra(GameActivity.EXTRA_LAUNCHED_AT, System.currentTimeMillis()));
            return;
        }
        installing = true;
        installStatus = "Unpacking the Java runtime...";
        render();
        new Thread(() -> {
            long t0 = System.nanoTime();
            String result;
            boolean ok = false;
            try {
                RuntimeInstaller.install(this, RuntimeInstaller.JDK21, f -> {
                    int pct = (int) (f * 100);
                    runOnUiThread(() -> {
                        if (pct != shownPercent) {
                            shownPercent = pct;
                            installStatus = "Unpacking the Java runtime... " + pct + "%";
                            render();
                        }
                    });
                });
                result = String.format("Java runtime unpacked in %.1f s", (System.nanoTime() - t0) / 1e9);
                ok = true;
            } catch (Exception e) {
                android.util.Log.e("Launcher", "runtime install failed", e);
                result = "Could not unpack the Java runtime: " + e;
            }
            android.util.Log.i("Launcher", result);
            String text = result;
            boolean start = ok;
            runOnUiThread(() -> {
                installing = false;
                installStatus = text;
                render();
                if (start) runJavaTest();
            });
        }, "install-runtime").start();
    }

    private void startGame(int test) {
        Intent i = new Intent(this, GameActivity.class).putExtra(GameActivity.EXTRA_TEST, test);
        startActivity(i);
    }

    private void title(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setTextColor(0xFFFFFFFF);
        column.addView(t);
    }

    private void section(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setTextColor(0xFF66BB6A);
        t.setPadding(0, dp(20), 0, dp(6));
        column.addView(t);
    }

    private void line(String text) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextColor(0xFFDDDDDD);
        t.setTextIsSelectable(true);
        t.setPadding(0, dp(2), 0, dp(2));
        column.addView(t);
    }

    private void button(String text, boolean enabled, View.OnClickListener onClick) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setEnabled(enabled);
        b.setOnClickListener(onClick);
        column.addView(b, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }
}
