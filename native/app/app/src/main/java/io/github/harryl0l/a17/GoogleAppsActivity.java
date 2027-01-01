package io.github.harryl0l.a17;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;

/** Adds Google's apps to Android 17, or takes them out (GoogleApps does it). */
public final class GoogleAppsActivity extends Activity {
    private static final int PICK = 1;
    private static final long ROOM = 1_000_000_000L;
    /** Where Google registers a device whose maker didn't: for the user's own account. */
    private static final String REGISTER = "https://www.google.com/android/uncertified/";

    // the work goes on while this window is closed
    private static volatile boolean busy;
    private static volatile String error;
    private static final long[] done = {0};
    private static volatile long size;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private GoogleApps apps;
    private TextView text;
    private ProgressBar bar;
    private Button first, second;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        setTitle("Google apps");
        setFinishOnTouchOutside(false);
        MainActivity.unpin(this);  // the browser and the file picker couldn't open
        apps = new GoogleApps(MainActivity.Paths.a17(this));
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
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(text);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(-1, -2);
        bp.topMargin = 16 * dp;
        root.addView(bar, bp);
        first = flat();
        second = flat();
        Button close = flat();
        close.setText("Close");
        close.setOnClickListener(v -> finish());
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = 8 * dp;
        root.addView(first, lp);
        root.addView(second, new LinearLayout.LayoutParams(-1, -2));
        root.addView(close, new LinearLayout.LayoutParams(-1, -2));
        setContentView(root);
        getWindow().setLayout(Math.min(getResources().getDisplayMetrics().widthPixels * 9 / 10, 480 * dp), -2);
    }

    private Button flat() {
        Button b = new Button(this, null, android.R.attr.borderlessButtonStyle);
        b.setAllCaps(false);
        b.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        return b;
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
        offer(first, null, null);
        offer(second, null, null);
        bar.setVisibility(busy ? View.VISIBLE : View.GONE);
        if (busy) {
            long d = done[0], s = size;
            bar.setIndeterminate(s <= 0 || d >= s * 98 / 100);
            if (s > 0) bar.setProgress((int) (d * 1000 / s));
            text.setText("Taking Google's apps out of the zip and checking them…\n\nKeep the app open.");
            ui.postDelayed(this::show, 300);
        } else if (apps.leaving()) {
            text.setText("Google's apps, and what you signed in to with them, are removed when Android 17 restarts.");
            offer(first, "Restart now", this::restart);
            offer(second, "Keep them", () -> change(() -> apps.leave(false)));
        } else if (apps.waiting()) {
            text.setText("Google's apps are ready. They are added when Android 17 restarts.\n\n"
                    + "The first start after that is slower.");
            offer(first, "Restart now", this::restart);
            offer(second, "Don't add them", () -> change(apps::cancel));
        } else if (apps.installed()) {
            String id = deviceId();
            text.setText("The Play Store and Google Play services are in Android 17.\n\n" + (id == null
                    ? "If signing in says the device isn't certified, come back here: once Android 17 has"
                      + " been online for a few minutes, its ID to register with Google is here."
                    : "If signing in says the device isn't certified, register this ID with Google, with your"
                      + " own account, and restart Android 17 a while later:\n\n" + id));
            if (id != null) offer(first, "Copy the ID and open Google's page", () -> {
                getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("ID", id));
                open(REGISTER);
            });
            offer(second, "Remove Google apps", this::askRemove);
        } else {
            text.setText((error == null ? "" : "Not added: " + error + ".\n\n")
                    + "Adds the Play Store and Google Play services to Android 17. Your apps and files stay,"
                    + " and you can remove them here again.\n\n"
                    + "1. Download the MindTheGapps zip for Android 17 (about 550 MB).\n"
                    + "2. Choose it here.\n\n"
                    + "They run in the background all the time, so Android 17 uses more memory and battery."
                    + " Google doesn't certify this Android 17: Play Integrity is expected to fail, and"
                    + " some apps won't install or run.");
            offer(first, "Open the download page", () -> open(GoogleApps.PAGE));
            offer(second, "Choose the zip", this::pick);
        }
    }

    private void offer(Button b, String what, Runnable then) {
        b.setVisibility(what == null ? View.GONE : View.VISIBLE);
        b.setText(what);
        b.setOnClickListener(then == null ? null : v -> then.run());
    }

    private interface Change { void run() throws IOException; }

    private void change(Change c) {
        try {
            c.run();
        } catch (IOException e) {
            Toast.makeText(this, e.getMessage(), Toast.LENGTH_LONG).show();
        }
        show();
    }

    private void askRemove() {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("Remove Google apps?")
                .setMessage("The Play Store, Google Play services and your Google sign-in leave Android 17."
                        + " Apps you installed with the Play Store stay, but those that need Google Play"
                        + " services may stop working.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Remove", (d, w) -> change(() -> apps.leave(true)))
                .show();
    }

    private void restart() {
        if (Native.running()) RuntimeService.restart(this);
        else startActivity(new Intent(this, MainActivity.class));
        finish();
    }

    private void open(String page) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(page)));
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "No browser on this phone opens it", Toast.LENGTH_LONG).show();
        }
    }

    private void pick() {
        File a17 = MainActivity.Paths.a17(this);
        if (!MainActivity.Paths.installed(this)) {
            Toast.makeText(this, "Android 17 isn't installed yet", Toast.LENGTH_LONG).show();
            return;
        }
        if (a17.getUsableSpace() < ROOM) {
            Toast.makeText(this, "This needs 1 GB of free storage", Toast.LENGTH_LONG).show();
            return;
        }
        // (a zip's type differs between file managers)
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null || busy) return;
        Uri zip = data.getData();
        Context c = getApplicationContext();
        File a17 = MainActivity.Paths.a17(this);
        busy = true;
        error = null;
        done[0] = size = 0;
        new Thread(() -> {
            try {
                try (AssetFileDescriptor f = c.getContentResolver().openAssetFileDescriptor(zip, "r")) {
                    if (f != null) size = f.getLength();
                }
                InputStream in = c.getContentResolver().openInputStream(zip);
                if (in == null) throw new IOException("can't read the file");
                new GoogleApps(a17).stage(new BufferedInputStream(in, 1 << 20), sdk(a17), done,
                        argv -> run(a17, argv));
            } catch (Exception | OutOfMemoryError e) {
                Log.e("a17", "Google apps", e);
                error = e.getMessage() != null ? e.getMessage() : e.toString();
            } finally {
                busy = false;
            }
        }, "a17-google").start();
    }

    private static String sdk(File a17) throws IOException {
        for (String l : Files.readAllLines(new File(a17, "root/system/build.prop").toPath()))
            if (l.startsWith("ro.build.version.sdk=")) return l.substring(21).trim();
        throw new IOException("can't tell Android 17's version");
    }

    // Android 17 may run meanwhile, and its supervisor (nviewer.cpp) collects
    // every child's exit status: the output's end says when this is over, and
    // what it made is checked.
    private static void run(File a17, String... argv) throws IOException {
        java.util.List<String> cmd = new java.util.ArrayList<>(
                java.util.Arrays.asList("/system/bin/sh", a17 + "/run.sh"));
        cmd.addAll(java.util.Arrays.asList(argv));
        Process p = new ProcessBuilder(cmd).redirectErrorStream(true).start();
        p.getOutputStream().close();
        StringBuilder said = new StringBuilder();
        try (java.io.Reader r = new java.io.InputStreamReader(p.getInputStream())) {
            char[] b = new char[1024];
            for (int n; (n = r.read(b)) > 0; ) if (said.length() < 4000) said.append(b, 0, n);
        }
        Log.i("a17", argv[0] + ": " + said);
    }

    // Google's name for this Android 17, once it has one: Play services keep it (the Services Framework did)
    private String deviceId() {
        for (String p : new String[] {"com.google.android.gms", "com.google.android.gsf"}) {
            File db = new File(MainActivity.Paths.a17(this), "root/data/data/" + p + "/databases/gservices.db");
            if (!db.exists()) continue;
            try (SQLiteDatabase d = SQLiteDatabase.openDatabase(db.getPath(), null, SQLiteDatabase.OPEN_READONLY);
                 Cursor c = d.rawQuery("select value from main where name = 'android_id'", null)) {
                if (c.moveToFirst() && c.getString(0) != null && c.getString(0).length() > 5) return c.getString(0);
            } catch (RuntimeException e) {
                Log.w("a17", "no Google device ID: " + e.getMessage());
            }
        }
        return null;
    }
}
