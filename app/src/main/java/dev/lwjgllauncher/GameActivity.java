package dev.lwjgllauncher;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.util.Log;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.TimeZone;

/**
 * Game screen, in the ":game" process. It runs either a GL4ALL test scene or a Java
 * program on the bundled runtime (today the runtime self-test; later the game, with
 * LWJGL's GLFW rendering into the same SurfaceView).
 *
 * The process is killed when the activity finishes: a JVM cannot be started twice
 * in one process, so each launch gets a fresh one.
 */
public class GameActivity extends Activity implements SurfaceHolder.Callback {
    static final String EXTRA_TEST = "test";
    /** Run the Java runtime self-test (assets/javatest.jar) instead of a GL test. */
    static final String EXTRA_JAVA_TEST = "java_test";
    /** When the launcher asked for this run (System.currentTimeMillis). */
    static final String EXTRA_LAUNCHED_AT = "launched_at";

    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView overlay;
    private SurfaceView view;
    private boolean started;
    private boolean javaMode;
    /** Why the Java test could not start; shown instead of the Java status. */
    private String javaError;
    private String selfTestNote = "";

    /*
     * Window self-test: hides and shows the SurfaceView, which destroys its window
     * and creates a new one, the same detach/reattach path as Home and return.
     * The GL context must survive and rendering must continue in the new window.
     * Cycle 1: hidden 6 s -> 11 s. Cycle 2: a quick 300 ms toggle at 16 s.
     */
    private static final long[][] SELF_TEST = {{6000, 5000}, {16000, 300}};

    private void scheduleSelfTest() {
        for (long[] step : SELF_TEST) {
            final long hideAt = step[0], hiddenFor = step[1];
            handler.postDelayed(() -> {
                Log.i("GameActivity", "self-test: hiding the window for " + hiddenFor + " ms");
                selfTestNote = "\nself-test: window hidden";
                view.setVisibility(View.INVISIBLE);
            }, hideAt);
            handler.postDelayed(() -> {
                Log.i("GameActivity", "self-test: showing the window again");
                selfTestNote = "\nself-test: window shown again at " + (hideAt + hiddenFor) / 1000.0 + " s";
                view.setVisibility(View.VISIBLE);
            }, hideAt + hiddenFor);
        }
    }

    private final Runnable updateOverlay = new Runnable() {
        @Override
        public void run() {
            if (started) overlay.setText(NativeBridge.status() + selfTestNote);
            else if (javaError != null) overlay.setText(javaError);
            else if (javaMode) overlay.setText(new String(NativeBridge.javaStatus(), StandardCharsets.UTF_8));
            handler.postDelayed(this, 500);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        FrameLayout root = new FrameLayout(this);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        root.addView(view);
        overlay = new TextView(this);
        overlay.setTextColor(Color.WHITE);
        overlay.setShadowLayer(3, 1, 1, Color.BLACK);
        overlay.setPadding(24, 16, 24, 16);
        root.addView(overlay, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START));
        setContentView(root);

        if (getIntent().getBooleanExtra(EXTRA_JAVA_TEST, false)) {
            startJavaTest();
            return;
        }
        // Must be set before GL4ALL initializes.
        Components.shaderCacheDir(this).mkdirs();
        NativeBridge.setEnv("GL4ALL_SHADER_CACHE_DIR", Components.shaderCacheDir(this).getAbsolutePath());
        String err = NativeBridge.loadGl4all(Components.gl4all(this).getAbsolutePath());
        if (err != null) {
            overlay.setText("GL4ALL could not be loaded:\n" + err);
            return;
        }
        NativeBridge.startTest(getIntent().getIntExtra(EXTRA_TEST, NativeBridge.TEST_CORE));
        started = true;
        scheduleSelfTest();
    }

    private void startJavaTest() {
        javaMode = true;
        overlay.setTextSize(11);
        overlay.setTypeface(android.graphics.Typeface.MONOSPACE);
        File home = Components.runtime(this, RuntimeInstaller.JDK21);
        if (!RuntimeInstaller.installed(this, RuntimeInstaller.JDK21)) {
            javaError = "The Java runtime is not installed.";
            Log.e("GameActivity", javaError);
            return;
        }
        File jar;
        try {
            jar = RuntimeInstaller.copyAsset(this, "javatest.jar", "tests/javatest.jar");
        } catch (Exception e) {
            javaError = "Could not unpack the test jar: " + e;
            Log.e("GameActivity", javaError, e);
            return;
        }
        File crashDir = Components.jvmCrashDir(this);
        crashDir.mkdirs();
        // When Java ends the process (the VM failing to start, or System.exit), Android
        // recreates this activity with the same intent in a new process. Starting again
        // would loop forever. An output file written since the launcher asked for this
        // run means that happened: show that output instead.
        File output = Components.javaOutput(this);
        long launchedAt = getIntent().getLongExtra(EXTRA_LAUNCHED_AT, 0);
        if (output.isFile() && output.lastModified() >= launchedAt) {
            javaError = "Java ended the app process, so it was not started again. Its output:\n"
                    + LogExporter.tail(output, 40);
            Log.e("GameActivity", javaError);
            return;
        }
        List<String> args = new ArrayList<>();
        // Android has no /tmp, no TZ, and no SIGQUIT for HotSpot (ART's signal catcher owns it).
        args.add("-Xrs");
        args.add("-Djava.io.tmpdir=" + getCacheDir().getAbsolutePath());
        args.add("-Duser.home=" + getFilesDir().getAbsolutePath());
        args.add("-Duser.timezone=" + TimeZone.getDefault().getID());
        // ProcessBuilder without jspawnhelper: apps cannot exec files from their data dir.
        args.add("-Djdk.lang.Process.launchMechanism=VFORK");
        args.add("-XX:ErrorFile=" + crashDir.getAbsolutePath() + "/hs_err_pid%p.log");
        args.add("-cp");
        args.add(jar.getAbsolutePath());
        args.add("JavaTest");
        Log.i("GameActivity", "starting Java: " + home + " " + String.join(" ", args));
        NativeBridge.startJava(home.getAbsolutePath(), getFilesDir().getAbsolutePath(), args.toArray(new String[0]),
                output.getAbsolutePath());
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
        handler.post(updateOverlay);
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(updateOverlay);
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    // SurfaceHolder.Callback: the window comes and goes with pause/resume; the GL
    // context stays (GL4ALL detaches and reattaches the surface).

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        // size follows in surfaceChanged, which always comes next
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        if (started) NativeBridge.setSurface(holder.getSurface(), width, height);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        if (started) NativeBridge.setSurface(null, 0, 0);
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacksAndMessages(null); // overlay updates and pending self-test steps
        if (started) NativeBridge.stop();
        super.onDestroy();
        if (isFinishing()) {
            // Save this session's log before the process goes away.
            try {
                String where = LogExporter.save(this, javaMode ? "Java test ended"
                        : "test " + getIntent().getIntExtra(EXTRA_TEST, 0) + " ended");
                Log.i("GameActivity", "log saved to " + where);
            } catch (Exception e) {
                Log.e("GameActivity", "could not save the log", e);
            }
            // One game per process: the next launch starts a fresh :game process.
            Process.killProcess(Process.myPid());
        }
    }
}
