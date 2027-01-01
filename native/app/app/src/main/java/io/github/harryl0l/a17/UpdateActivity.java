package io.github.harryl0l.a17;

import android.app.Activity;
import android.app.NotificationManager;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

/** The updater's window (Updater does the work), over Android 17's screen. */
public final class UpdateActivity extends Activity {
    static final String ACTION_RESULT = "io.github.harryl0l.a17.UPDATE_RESULT";
    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView text;
    private ProgressBar bar;
    private Button go;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        setTitle("System updates");
        setFinishOnTouchOutside(false);
        MainActivity.unpin(this);  // the phone's installer couldn't open
        int dp = Math.round(getResources().getDisplayMetrics().density);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(24 * dp, 16 * dp, 24 * dp, 8 * dp);
        text = new TextView(this);
        text.setTextAppearance(android.R.style.TextAppearance_DeviceDefault_Medium);
        android.content.res.TypedArray ta = obtainStyledAttributes(new int[] {android.R.attr.textColorPrimary});
        text.setTextColor(ta.getColorStateList(0));
        ta.recycle();
        text.setTextSize(16);
        root.addView(text, new LinearLayout.LayoutParams(-1, -2));
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(-1, -2);
        bp.topMargin = 16 * dp;
        root.addView(bar, bp);
        LinearLayout buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.END);
        Button close = new Button(this, null, android.R.attr.borderlessButtonStyle);
        close.setText("Close");
        close.setOnClickListener(v -> finish());
        go = new Button(this, null, android.R.attr.borderlessButtonStyle);
        go.setOnClickListener(v -> {
            if (Updater.state == Updater.State.AVAILABLE) Updater.install(this);
            else if (Updater.state == Updater.State.RESTART) restart();
            else Updater.check(this);
            show();
        });
        buttons.addView(close);
        buttons.addView(go);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = 16 * dp;
        root.addView(buttons, lp);
        setContentView(root);
        getWindow().setLayout(Math.min(getResources().getDisplayMetrics().widthPixels * 9 / 10, 480 * dp), -2);
        getSystemService(NotificationManager.class).cancel(Updater.NOTIFICATION);
        // begin() leaves work under way alone
        if (saved == null) opened(getIntent());
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        opened(i);
    }

    private void opened(Intent i) {
        if (!result(i)) Updater.check(this);
        else if (UpdateLink.open()) finish();  // Android 17's own page shows it
    }

    // The installer's answer: ask the user, or why not. (Success ends this app.)
    private boolean result(Intent i) {
        if (!ACTION_RESULT.equals(i.getAction())) return false;
        if (i.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, 0) != Updater.session) return true;
        int status = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT);
            try {
                startActivity(ask);
                Updater.state = Updater.State.AVAILABLE;  // back here without an answer: offer it again
            } catch (RuntimeException e) {
                Updater.fail("The phone's installer doesn't open: " + e.getMessage());
            }
        } else if (status == PackageInstaller.STATUS_FAILURE_ABORTED) {
            Updater.state = Updater.State.AVAILABLE;  // the user said no
        } else if (status != PackageInstaller.STATUS_SUCCESS) {
            Updater.fail("Not installed: " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
        }
        return true;
    }

    // Like Android 17's own Restart; not running, it starts with them anyway
    private void restart() {
        if (Native.running()) RuntimeService.restart(this);
        else startActivity(new Intent(this, MainActivity.class));
        finish();
    }

    @Override
    protected void onResume() {
        super.onResume();
        show();
    }

    @Override
    protected void onPause() {
        ui.removeCallbacksAndMessages(null);
        super.onPause();
    }

    private void show() {
        ui.removeCallbacksAndMessages(null);
        Updater.State s = Updater.state;
        String have = Updater.version(this);
        boolean busy = false;
        String button = null;
        switch (s) {
            case AVAILABLE:
                String notes = Updater.notes();
                text.setText("Version " + Updater.newVersion() + " is available (you have " + have + ").\n\n"
                        + (notes.isEmpty() ? "" : notes + "\n\n") + "Download: "
                        + String.format("%.1f", Updater.size / 1e6) + " MB. " + (Updater.app
                        ? "Android 17 closes while it installs; your apps and files stay. Open the app"
                        + " again afterwards."
                        : "Only Android 17's own parts: it restarts once, and there is no app to install."));
                button = "Update";
                break;
            case CURRENT:
                text.setText("You have the latest version, " + have + ".");
                button = "Check again";
                break;
            case RESTART:
                text.setText("Version " + have + " is ready. It's used when Android 17 restarts.");
                button = "Restart now";
                break;
            case DOWNLOADING:
                text.setText("Downloading " + Updater.newVersion() + "… " + Updater.percent + "%");
                busy = true;
                break;
            case INSTALLING:
                text.setText("Installing " + Updater.newVersion() + "…");
                busy = true;
                break;
            case FAILED:
                text.setText("Couldn't update.\n\n" + Updater.error);
                button = "Try again";
                break;
            default:
                text.setText("Checking for updates…");
                busy = true;
        }
        bar.setVisibility(busy ? View.VISIBLE : View.GONE);
        bar.setIndeterminate(s != Updater.State.DOWNLOADING);
        bar.setProgress(Updater.percent);
        go.setVisibility(button != null ? View.VISIBLE : View.GONE);
        go.setText(button);
        if (busy) ui.postDelayed(this::show, 300);
    }
}
