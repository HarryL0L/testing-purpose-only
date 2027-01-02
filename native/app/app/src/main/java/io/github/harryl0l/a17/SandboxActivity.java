package io.github.harryl0l.a17;

import android.app.Activity;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** The apps of Android 17 to leave out of the sandbox, for those that don't work in it. */
public final class SandboxActivity extends Activity {
    private static final class App {
        String pkg, name, about;
        Drawable icon;
        boolean added;  // by the user
    }

    private final List<App> apps = new ArrayList<>();
    private Set<String> outside = new HashSet<>();
    private TextView state;
    private int words, faint, accent, onAccent, tone;

    private final BaseAdapter list = new BaseAdapter() {
        @Override public int getCount() { return apps.size(); }
        @Override public Object getItem(int i) { return apps.get(i); }
        @Override public long getItemId(int i) { return i; }
        @Override public View getView(int i, View v, ViewGroup parent) {
            LinearLayout row = (LinearLayout) v;
            if (row == null) {
                row = new LinearLayout(SandboxActivity.this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(dp(20), dp(10), dp(20), dp(10));
                row.addView(new ImageView(SandboxActivity.this), new LinearLayout.LayoutParams(dp(44), dp(44)));
                LinearLayout names = new LinearLayout(SandboxActivity.this);
                names.setOrientation(LinearLayout.VERTICAL);
                names.setPadding(dp(16), 0, dp(12), 0);
                names.addView(label(16, words));
                names.addView(label(13, faint));
                row.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
                MaterialSwitch s = new MaterialSwitch(SandboxActivity.this, accent, onAccent, tone, faint);
                // the row is what is tapped
                s.setClickable(false);
                s.setFocusable(false);
                row.addView(s, new LinearLayout.LayoutParams(-2, -2));
            }
            App a = apps.get(i);
            ((ImageView) row.getChildAt(0)).setImageDrawable(a.icon);
            LinearLayout names = (LinearLayout) row.getChildAt(1);
            ((TextView) names.getChildAt(0)).setText(a.name);
            boolean out = outside.contains(a.pkg);
            ((TextView) names.getChildAt(1)).setText(out ? "Outside the sandbox" : a.about);
            MaterialSwitch s = (MaterialSwitch) row.getChildAt(2);
            s.setContentDescription(a.name + " in the sandbox");
            s.setChecked(!out);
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
        accent = you ? getColor(android.R.color.system_accent1_200) : 0xffffb59a;
        onAccent = you ? getColor(android.R.color.system_accent1_800) : 0xff55200a;
        tone = you ? getColor(android.R.color.system_neutral2_700) : 0xff47464a;
        getWindow().setStatusBarColor(back);
        getWindow().setNavigationBarColor(back);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(back);
        TextView title = label(22, words);
        title.setText("Apps in the sandbox");
        title.setPadding(dp(20), dp(16), dp(20), dp(4));
        root.addView(title);
        state = label(14, faint);
        state.setPadding(dp(20), 0, dp(20), dp(12));
        root.addView(state);
        ListView l = new ListView(this);
        l.setDivider(null);
        l.setAdapter(list);
        l.setOnItemClickListener((p, v, i, id) -> change(apps.get(i)));
        root.addView(l, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(root);
        outside = Sandbox.exceptions(this);
        say();
        new Thread(this::load, "a17-sandbox").start();
    }

    private void say() {
        state.setText((Sandbox.on(this) ? "" : "The sandbox is off now. ")
                + "Switch off an app that doesn't work in it. It can then open every app's files."
                + " From that app's next start.");
    }

    private void change(App a) {
        if (!Sandbox.setException(this, a.pkg, !outside.contains(a.pkg)))
            Toast.makeText(this, "Couldn't save this", Toast.LENGTH_LONG).show();
        outside = Sandbox.exceptions(this);
        list.notifyDataSetChanged();
    }

    private void load() {
        PackageManager pm = getPackageManager();
        File root = new File(MainActivity.Paths.a17(this), "root");
        Map<String, App> found = new HashMap<>();
        // the user's: /data/app/~~RANDOM/PACKAGE-RANDOM/base.apk
        for (File o : files(new File(root, "data/app")))
            for (File d : files(o)) read(pm, new File(d, "base.apk"), true, found);
        // Android 17's own: PARTITION/app/NAME/NAME.apk
        for (String p : new String[] {"system", "system_ext", "product"})
            for (File d : files(new File(root, p + "/app"))) read(pm, new File(d, d.getName() + ".apk"), false, found);
        List<App> out = new ArrayList<>();
        for (String pkg : Sandbox.apps(this)) {
            App a = found.get(pkg);
            if (a == null) {
                // (settings in the form of an app: no code, nothing to lock in)
                if (pkg.matches(".*(overlay|auto_generated|theme|resources|\\.rro|internal\\.|cutout|cuttlefish).*")) continue;
                a = new App();
                a.pkg = a.name = pkg;
                a.icon = pm.getDefaultActivityIcon();
                a.about = "Comes with Android 17";
            }
            out.add(a);
        }
        java.text.Collator by = java.text.Collator.getInstance();
        out.sort((x, y) -> x.added != y.added ? (x.added ? -1 : 1) : by.compare(x.name, y.name));
        App pages = new App();
        pages.pkg = Sandbox.PAGES;
        pages.name = "Web pages";
        pages.about = "In the browsers that give them processes of their own";
        pages.icon = pm.getDefaultActivityIcon();
        out.add(0, pages);
        runOnUiThread(() -> {
            apps.clear();
            apps.addAll(out);
            list.notifyDataSetChanged();
        });
    }

    private static File[] files(File dir) {
        File[] f = dir.listFiles();
        return f == null ? new File[0] : f;
    }

    private void read(PackageManager pm, File apk, boolean added, Map<String, App> to) {
        if (!apk.exists()) return;
        PackageInfo p = pm.getPackageArchiveInfo(apk.getPath(), 0);
        if (p == null || (p.applicationInfo.flags & ApplicationInfo.FLAG_HAS_CODE) == 0) return;
        p.applicationInfo.sourceDir = p.applicationInfo.publicSourceDir = apk.getPath();
        App a = new App();
        a.pkg = p.packageName;
        a.added = added;
        a.about = added ? "Added by you" : "Comes with Android 17";
        try {
            a.name = p.applicationInfo.loadLabel(pm).toString();
            a.icon = p.applicationInfo.loadIcon(pm);
        } catch (RuntimeException e) {  // (an app made for a newer Android than the phone's)
            a.name = a.pkg;
            a.icon = pm.getDefaultActivityIcon();
        }
        to.put(a.pkg, a);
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
