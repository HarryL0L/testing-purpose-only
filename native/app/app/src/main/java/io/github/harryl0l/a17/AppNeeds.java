package io.github.harryl0l.a17;

import android.content.Context;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.util.Log;
import java.io.File;
import java.nio.file.Files;
import java.util.HashSet;
import java.util.Set;
import java.util.TreeSet;

/**
 * What the apps added to Android 17 say they can't do without and Android 17
 * doesn't have, in needs.log (the saved log has it). Google Play offers an app only to devices that list
 * all of it (Aurora shows version 0 otherwise).
 */
final class AppNeeds {
    private static final String TAG = "a17-needs";
    /** Android 17's "pm list features", written after each start (RuntimeService.DEXOPT). */
    static final String LIST = "root/data/local/tmp/features.list";
    private static final String LOG = "root/data/local/tmp/needs.log";

    // A permission asks for the hardware too, unless the app says it can do without
    // (developer.android.com/guide/topics/manifest/uses-feature-element#permissions)
    private static final String[][] IMPLIED = {
        {"CAMERA", "camera"}, {"CAMERA", "camera.autofocus"}, {"RECORD_AUDIO", "microphone"},
        {"ACCESS_FINE_LOCATION", "location"}, {"ACCESS_COARSE_LOCATION", "location"},
        {"BLUETOOTH", "bluetooth"}, {"BLUETOOTH_ADMIN", "bluetooth"},
        {"ACCESS_WIFI_STATE", "wifi"}, {"CHANGE_WIFI_STATE", "wifi"},
        {"CALL_PHONE", "telephony"}, {"READ_SMS", "telephony"}, {"SEND_SMS", "telephony"},
    };

    /** Once Android 17 has started; on a thread of its own. */
    static void log(Context c, File dir, long since) {
        File list = new File(dir, LIST);
        try {
            for (int i = 0; i < 300 && list.lastModified() < since; i++) Thread.sleep(2000);
            if (list.lastModified() < since) return;
            Set<String> has = new HashSet<>();
            for (String l : Files.readAllLines(list.toPath()))
                if (l.startsWith("feature:")) has.add(l.substring(8).replaceAll("=.*", "").trim());
            File[] outer = new File(dir, "root/data/app").listFiles();
            if (has.isEmpty() || outer == null) return;
            StringBuilder out = new StringBuilder();
            PackageManager pm = c.getPackageManager();
            for (File o : outer) {
                File[] inner = o.listFiles();
                if (inner == null) continue;
                for (File a : inner) {
                    File apk = new File(a, "base.apk");
                    if (!apk.exists()) continue;
                    PackageInfo p = pm.getPackageArchiveInfo(apk.getPath(),
                            PackageManager.GET_CONFIGURATIONS | PackageManager.GET_PERMISSIONS);
                    if (p == null) continue;
                    Set<String> not = missing(p, has);
                    out.append(p.packageName).append(not.isEmpty() ? ": all it requires is here"
                            : ": Android 17 lacks " + not).append('\n');
                }
            }
            Files.write(new File(dir, LOG).toPath(), out.toString().getBytes());
        } catch (InterruptedException e) {
            // stopped
        } catch (java.io.IOException | RuntimeException e) {
            Log.w(TAG, e);
        }
    }

    private static Set<String> missing(PackageInfo p, Set<String> has) {
        Set<String> not = new TreeSet<>(), said = new HashSet<>();
        if (p.reqFeatures != null)
            for (FeatureInfo f : p.reqFeatures) {
                if (f.name == null) {
                    if (f.reqGlEsVersion > 0x30001) not.add("OpenGL ES " + f.getGlEsVersion());
                    continue;
                }
                said.add(f.name);
                if ((f.flags & FeatureInfo.FLAG_REQUIRED) != 0 && !has.contains(f.name)) not.add(f.name);
            }
        if (p.requestedPermissions != null)
            for (String perm : p.requestedPermissions)
                for (String[] i : IMPLIED) {
                    String f = "android.hardware." + i[1];
                    if (perm.equals("android.permission." + i[0]) && !said.contains(f) && !has.contains(f))
                        not.add(f + " (by permission " + i[0] + ")");
                }
        return not;
    }

    private AppNeeds() {}
}
