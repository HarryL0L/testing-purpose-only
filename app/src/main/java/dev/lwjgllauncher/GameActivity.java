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

/**
 * Game screen, in the ":game" process. Today it runs GL4ALL test scenes; later the
 * JVM runs here, with LWJGL's GLFW rendering into the same SurfaceView.
 *
 * The process is killed when the activity finishes: a JVM cannot be started twice
 * in one process, so each launch gets a fresh one.
 */
public class GameActivity extends Activity implements SurfaceHolder.Callback {
    static final String EXTRA_TEST = "test";

    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView overlay;
    private SurfaceView view;
    private boolean started;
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
                String where = LogExporter.save(this, "test " + getIntent().getIntExtra(EXTRA_TEST, 0) + " ended");
                Log.i("GameActivity", "log saved to " + where);
            } catch (Exception e) {
                Log.e("GameActivity", "could not save the log", e);
            }
            // One game per process: the next launch starts a fresh :game process.
            Process.killProcess(Process.myPid());
        }
    }
}
