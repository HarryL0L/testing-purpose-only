package io.github.harryl0l.a17.update;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.text.format.DateFormat;
import android.text.format.DateUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.Map;

/**
 * Settings > System > System updates: what the app's updater on the phone says
 * and does. It looks like the latest of Google's (a page of its setup design
 * library, GlifLayout's expressive kind: the sizes are that library's).
 */
public final class UpdateActivity extends Activity {
    private final Handler ui = new Handler();
    private HandlerThread thread;
    private Handler work;
    private boolean dark, shown;
    private int dp, text, primary;
    private TextView title, body, go;
    private Wave wave;
    private String word;  // what the button asks for

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        dark = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
        dp = Math.round(getResources().getDisplayMetrics().density);
        text = pick(android.R.color.system_on_surface_light, android.R.color.system_on_surface_dark);
        primary = pick(android.R.color.system_primary_light, android.R.color.system_primary_dark);
        int raised = pick(android.R.color.system_surface_container_high_light,
                android.R.color.system_surface_container_high_dark);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(pick(android.R.color.system_surface_container_light,
                android.R.color.system_surface_container_dark));
        root.setOnApplyWindowInsetsListener((v, in) -> {
            Insets i = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });

        FrameLayout top = new FrameLayout(this);
        ImageView back = new ImageView(this);
        back.setImageResource(R.drawable.back);
        back.setImageTintList(ColorStateList.valueOf(text));
        back.setScaleType(ImageView.ScaleType.CENTER);
        back.setBackground(pill(raised, text, 24));
        back.setContentDescription("Back");
        back.setOnClickListener(v -> finish());
        top.addView(back, new FrameLayout.LayoutParams(48 * dp, 48 * dp, Gravity.START | Gravity.CENTER_VERTICAL));
        ImageView icon = new ImageView(this);
        icon.setImageResource(R.drawable.icon);
        icon.setImageTintList(ColorStateList.valueOf(primary));
        top.addView(icon, new FrameLayout.LayoutParams(48 * dp, 48 * dp, Gravity.CENTER));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, 48 * dp);
        lp.setMargins(24 * dp, 8 * dp, 24 * dp, 0);
        root.addView(top, lp);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(24 * dp, 16 * dp, 24 * dp, 24 * dp);
        title = words(36, 44, text, true);
        title.setAccessibilityHeading(true);
        title.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        page.addView(title, new LinearLayout.LayoutParams(-1, -2));
        wave = new Wave(this, primary, pick(android.R.color.system_secondary_container_light,
                android.R.color.system_secondary_container_dark));
        lp = new LinearLayout.LayoutParams(-1, 16 * dp);
        lp.topMargin = 16 * dp;
        page.addView(wave, lp);
        body = words(16, 24, text, false);
        lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = 16 * dp;
        page.addView(body, lp);
        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(page);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));

        go = words(16, 24, pick(android.R.color.system_on_primary_light,
                android.R.color.system_on_primary_dark), true);
        go.setGravity(Gravity.CENTER);
        go.setBackground(pill(primary, go.getCurrentTextColor(), 28));
        go.setAccessibilityDelegate(new AsButton());  // (d8 can't read newer javacs' unnamed classes)
        go.setOnClickListener(v -> {
            if (word == null) return;
            go.setVisibility(View.INVISIBLE);  // until the answer: once is enough
            ask(word);
        });
        lp = new LinearLayout.LayoutParams(-1, 56 * dp);
        lp.setMargins(24 * dp, 16 * dp, 24 * dp, 8 * dp);
        root.addView(go, lp);
        setContentView(root);

        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setNavigationBarContrastEnforced(false);
        WindowInsetsController bars = getWindow().getInsetsController();
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        if (bars != null) bars.setSystemBarsAppearance(dark ? 0 : light, light);

        thread = new HandlerThread("link");
        thread.start();
        work = new Handler(thread.getLooper());
        show("CHECKING", java.util.Collections.emptyMap());
    }

    @Override
    protected void onStart() {
        super.onStart();
        ask(shown ? "look" : "check");  // ("check" leaves work under way alone)
        shown = true;
    }

    @Override
    protected void onStop() {
        ui.removeCallbacksAndMessages(null);
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        thread.quitSafely();
        super.onDestroy();
    }

    private void ask(String w) {
        ui.removeCallbacksAndMessages(null);
        work.post(() -> {
            Map<String, String> m;
            try {
                m = Link.ask(w);
            } catch (IOException e) {
                android.util.Log.w("a17-update", "no updater", e);
                m = null;
            }
            Map<String, String> answer = m;
            runOnUiThread(() -> answer(answer));
        });
    }

    private void answer(Map<String, String> m) {
        if (isDestroyed()) return;
        if (m == null) {
            // an app from before this page: it opens a window of its own for a file both see
            try {
                new File("/data/local/tmp/nupdate").createNewFile();
                finish();
            } catch (IOException e) {
                show("FAILED", java.util.Collections.singletonMap("error", "The app doesn't answer."));
            }
            return;
        }
        show(m.get("state"), m);
    }

    private void show(String state, Map<String, String> m) {
        String have = m.getOrDefault("have", ""), next = m.getOrDefault("new", "");
        boolean app = "1".equals(m.get("app")), busy = false, about = false;
        String head, more = "", button = null;
        int percent = -1;
        word = null;
        switch (state) {
            case "CURRENT":
                head = "Your system is up to date";
                about = true;
                button = "Check for update";
                word = "check";
                break;
            case "AVAILABLE":
                head = "System update available";
                String notes = m.getOrDefault("notes", "");
                more = (notes.isEmpty() ? "" : notes + ".\n\n") + "Version: " + next + " (you have " + have
                        + ")\nUpdate size: " + size(m.get("size")) + "\n\n" + (app
                        ? "This one updates the app: Android 17 closes while it installs, and you open the"
                        + " app again afterwards. Your apps and files stay."
                        : "Android 17 restarts once to use it. Your apps and files stay.");
                button = "Download and install";
                word = "install";
                break;
            case "DOWNLOADING":
                head = "Downloading system update…";
                percent = (int) number(m.get("percent"));
                more = percent + "% of " + size(m.get("size"));
                busy = true;
                break;
            case "INSTALLING":
                head = "Installing system update…";
                more = "The phone asks you to confirm.";
                busy = true;
                break;
            case "RESTART":
                head = "Restart to finish the update";
                more = "Version " + have + " is used from the next start.";
                button = "Restart now";
                word = "restart";
                break;
            case "FAILED":
                head = "Couldn't update";
                more = m.getOrDefault("error", "");
                button = "Try again";
                word = "check";
                break;
            default:
                head = "Checking for update…";
                busy = true;
        }
        if (about) {
            long at = number(m.get("checked"));
            more = (at > 0 ? "Last checked for update at: " + when(at) + "\n\n" : "")
                    + "Version: " + have
                    + "\nAndroid version: " + Build.VERSION.RELEASE
                    + "\nAndroid security update: " + patch();
        }
        set(title, head);
        set(body, more);
        wave.setVisibility(busy ? View.VISIBLE : View.GONE);
        if (busy) wave.set(percent);
        if (button != null) go.setText(button);
        go.setVisibility(button != null ? View.VISIBLE : View.INVISIBLE);
        ui.removeCallbacksAndMessages(null);
        if (busy && !m.isEmpty()) ui.postDelayed(() -> ask("look"), 400);
    }

    // (a screen reader reads a title that is set again again)
    private static void set(TextView t, String s) {
        if (!s.contentEquals(t.getText())) t.setText(s);
    }

    private static long number(String s) {
        try {
            return Long.parseLong(s);
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static String size(String bytes) {
        return String.format(Locale.getDefault(), "%.1f MB", number(bytes) / 1e6);
    }

    private String when(long at) {
        String time = DateFormat.getTimeFormat(this).format(new Date(at));
        return DateUtils.isToday(at) ? time : DateFormat.getMediumDateFormat(this).format(new Date(at)) + ", " + time;
    }

    private String patch() {
        try {
            return DateFormat.getLongDateFormat(this)
                    .format(new SimpleDateFormat("yyyy-MM-dd", Locale.US).parse(Build.VERSION.SECURITY_PATCH));
        } catch (ParseException e) {
            return Build.VERSION.SECURITY_PATCH;
        }
    }

    private int pick(int light, int darkColor) { return getColor(dark ? darkColor : light); }

    private TextView words(int sp, int line, int color, boolean medium) {
        TextView t = new TextView(this);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setLineHeight(android.util.TypedValue.COMPLEX_UNIT_SP, line);
        // (letters beyond Latin come from the system's fonts)
        t.setTypeface(getResources().getFont(medium ? R.font.flex500 : R.font.flex400));
        return t;
    }

    private android.graphics.drawable.Drawable pill(int color, int ripple, int radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(radius * dp);
        return ripple == 0 ? g
                : new RippleDrawable(ColorStateList.valueOf(ripple & 0xffffff | 0x1f000000), g, null);
    }

    private static final class AsButton extends View.AccessibilityDelegate {
        @Override
        public void onInitializeAccessibilityNodeInfo(View v, android.view.accessibility.AccessibilityNodeInfo i) {
            super.onInitializeAccessibilityNodeInfo(v, i);
            i.setClassName("android.widget.Button");
        }
    }
}
