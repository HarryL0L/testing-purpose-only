package io.github.harryl0l.a17;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.io.File;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** The phone's own apps, to add to Android 17 (AppCopy). */
public final class AppsActivity extends Activity {
    private static final class App {
        ApplicationInfo info;
        String name, size;
        Drawable icon;
    }

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final List<App> apps = new ArrayList<>();
    private Set<String> there = new HashSet<>();
    private TextView state;
    private boolean wasBusy;
    private int words, faint;

    private final BaseAdapter list = new BaseAdapter() {
        @Override public int getCount() { return apps.size(); }
        @Override public Object getItem(int i) { return apps.get(i); }
        @Override public long getItemId(int i) { return i; }
        @Override public View getView(int i, View v, ViewGroup parent) {
            LinearLayout row = (LinearLayout) v;
            if (row == null) {
                row = new LinearLayout(AppsActivity.this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(dp(20), dp(10), dp(20), dp(10));
                row.addView(new ImageView(AppsActivity.this), new LinearLayout.LayoutParams(dp(44), dp(44)));
                LinearLayout names = new LinearLayout(AppsActivity.this);
                names.setOrientation(LinearLayout.VERTICAL);
                names.setPadding(dp(16), 0, 0, 0);
                names.addView(label(16, words));
                names.addView(label(13, faint));
                row.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
            }
            App a = apps.get(i);
            ((ImageView) row.getChildAt(0)).setImageDrawable(a.icon);
            LinearLayout names = (LinearLayout) row.getChildAt(1);
            ((TextView) names.getChildAt(0)).setText(a.name);
            ((TextView) names.getChildAt(1)).setText(
                    there.contains(a.info.packageName) ? a.size + " \u00b7 in Android 17" : a.size);
            return row;
        }
    };

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        boolean you = android.os.Build.VERSION.SDK_INT >= 31;
        int back = you ? getColor(android.R.color.system_neutral1_900) : 0xff1b1b1f;
        words = you ? getColor(android.R.color.system_neutral1_100) : 0xffe4e1e6;
        faint = you ? getColor(android.R.color.system_neutral2_300) : 0xffaaa9b1;
        getWindow().setStatusBarColor(back);
        getWindow().setNavigationBarColor(back);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(back);
        TextView title = label(22, words);
        title.setText("Add an app from this phone");
        title.setPadding(dp(20), dp(16), dp(20), dp(4));
        root.addView(title);
        state = label(14, faint);
        state.setPadding(dp(20), 0, dp(20), dp(12));
        root.addView(state);
        ListView l = new ListView(this);
        l.setDivider(null);
        l.setAdapter(list);
        l.setOnItemClickListener((p, v, i, id) -> ask(apps.get(i)));
        root.addView(l, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(root);
        new Thread(this::load, "a17-apps").start();
    }

    @Override
    protected void onStart() {
        super.onStart();
        ui.post(tick);
    }

    @Override
    protected void onStop() {
        super.onStop();
        ui.removeCallbacks(tick);
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            String s = AppCopy.progress();
            state.setText(s.isEmpty() ? "The app itself is copied, not its data or logins" : s);
            if (wasBusy && !AppCopy.busy) new Thread(() -> {
                Set<String> now = installed();
                ui.post(() -> {
                    there = now;
                    list.notifyDataSetChanged();
                });
            }).start();
            wasBusy = AppCopy.busy;
            ui.postDelayed(this, 500);
        }
    };

    private void load() {
        PackageManager pm = getPackageManager();
        Set<String> seen = new HashSet<>();
        List<App> found = new ArrayList<>();
        Intent main = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        for (ResolveInfo r : pm.queryIntentActivities(main, 0)) {
            ApplicationInfo i = r.activityInfo.applicationInfo;
            // the phone maker's own apps need the phone maker's system
            if ((i.flags & ApplicationInfo.FLAG_SYSTEM) != 0 || i.packageName.equals(getPackageName())
                    || !seen.add(i.packageName)) continue;
            App a = new App();
            a.info = i;
            a.name = i.loadLabel(pm).toString();
            a.icon = i.loadIcon(pm);
            a.size = android.text.format.Formatter.formatFileSize(this, AppCopy.size(i));
            found.add(a);
        }
        java.text.Collator by = java.text.Collator.getInstance();
        found.sort((x, y) -> by.compare(x.name, y.name));
        Set<String> now = installed();
        ui.post(() -> {
            there = now;
            apps.clear();
            apps.addAll(found);
            list.notifyDataSetChanged();
        });
    }

    // Android 17's user apps: /data/app/~~RANDOM/PACKAGE-RANDOM
    private Set<String> installed() {
        Set<String> out = new HashSet<>();
        File[] dirs = new File(MainActivity.Paths.a17(this), "root/data/app").listFiles();
        if (dirs != null) for (File d : dirs) {
            String[] in = d.getName().startsWith("~~") ? d.list() : null;
            if (in != null) for (String n : in) if (n.indexOf('-') > 0) out.add(n.substring(0, n.indexOf('-')));
        }
        return out;
    }

    private void ask(App a) {
        if (AppCopy.busy) return;
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(a.name)
                .setMessage("Add it to Android 17? This copies " + a.size + ".")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Add", (d, w) -> AppCopy.start(getApplicationContext(), a.info, a.name))
                .show();
    }

    private TextView label(int sp, int color) {
        TextView t = new TextView(this);
        t.setTextSize(sp);
        t.setTextColor(color);
        return t;
    }

    private int dp(int n) {
        return Math.round(n * getResources().getDisplayMetrics().density);
    }
}
