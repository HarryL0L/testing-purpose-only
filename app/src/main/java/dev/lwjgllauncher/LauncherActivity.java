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

/** Launcher home screen (main process): device info, component status, test launchers. */
public class LauncherActivity extends Activity {
    private LinearLayout column;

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
        String[] runtimes = Components.installedRuntimes(this);
        line("Java runtimes: " + (runtimes.length == 0 ? "none installed yet" : String.join(", ", runtimes)));
        line("LWJGL natives + GLFW: not built yet");

        section(getString(R.string.tests_section));
        button(getString(R.string.test_core), gl4all, v -> startGame(NativeBridge.TEST_CORE));
        button(getString(R.string.test_compat), gl4all, v -> startGame(NativeBridge.TEST_COMPAT));
        button(getString(R.string.launch_game), false, null);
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
