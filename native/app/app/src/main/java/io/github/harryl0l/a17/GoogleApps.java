package io.github.harryl0l.a17;

import com.android.apksig.ApkVerifier;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Google's apps in Android 17, if the user wants them: the fewest that make the
 * Play Store work (Play services, the Play Store, the Services Framework), from
 * a MindTheGapps zip the user downloads. They are Google's, so neither this app
 * nor its repository has them. Nothing else of the zip goes in, and none of the
 * "Google phone" features it would declare.
 *
 * stage() takes them out of the zip, next to the running Android 17. Its next
 * start puts them in place (apply()), or takes out what was put there and its
 * updates (remove()). No Android classes here: tools/gappstest runs it on a PC.
 */
final class GoogleApps {
    static final String PAGE = "https://github.com/MindTheGapps/17.0.0-arm64/releases/latest";
    private static final String MODULE = "com.google.android.gmssystem";
    private static final String APEX = "product/apex/" + MODULE + ".apex";
    private static final String INFO = "apex/apex-info-list.xml";
    private static final String GMS = "com.google.android.gms", STORE = "com.android.vending",
            GSF = "com.google.android.gsf";

    /** SHA-256 of Google's signing certificates: Play Store, Play services, Services Framework. */
    private static final Map<String, String> SIGNERS = new HashMap<>();
    static {
        SIGNERS.put("Phonesky.apk", "f0fd6c5b410f25cb25c3b53346c8972fae30f8ee7411df910480ad6b2d60db83");
        SIGNERS.put("GoogleServicesFramework.apk", "7ce83c1b71f3d572fed04c8d40c5cb10ff75e6d87d9df6fbd53f0468c2905053");
        SIGNERS.put("PrebuiltGmsCore", "5f2391277b1dbd489000467e4c2fa6af802430080457dce2f618992e9dfb5402");
    }

    private static final Set<String> WANTED = new HashSet<>(Arrays.asList(
            "product/priv-app/Phonesky/Phonesky.apk",
            "system_ext/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk",
            "system_ext/etc/permissions/privapp-permissions-google-system_ext.xml",
            "product/etc/permissions/privapp-permissions-google-product.xml",
            "product/etc/default-permissions/default-permissions-google.xml",
            "product/etc/sysconfig/allowed_apex_" + MODULE + ".xml",
            "product/etc/sysconfig/google-hiddenapi-package-allowlist.xml",
            "product/etc/sysconfig/google.xml",
            "product/etc/security/fsverity/gms_fsverity_cert.der",
            "product/overlay/GmsOverlay.apk",
            APEX));

    /** Runs a program of Android 17's (its arguments as Android 17 sees files); the output is read to its end. */
    interface Runner { void run(String... argv) throws IOException; }

    private final File root, stage, tree, ready, list, removing;

    GoogleApps(File a17) {
        root = new File(a17, "root");
        stage = new File(root, "data/local/tmp/gapps");
        tree = new File(stage, "tree");
        ready = new File(stage, "ready");
        list = new File(a17, "gapps.list");
        removing = new File(a17, "gapps.remove");
    }

    /** In Android 17, or put there in part. */
    boolean installed() { return list.exists(); }
    /** Waiting for Android 17's next start. */
    boolean waiting() { return ready.exists(); }
    boolean leaving() { return removing.exists(); }

    void leave(boolean yes) throws IOException {
        if (yes) Files.write(removing.toPath(), new byte[0]);
        else Files.deleteIfExists(removing.toPath());
    }

    void cancel() throws IOException {
        Files.deleteIfExists(ready.toPath());
        delete(stage);
    }

    /** From the zip (what it reads is counted in done[0]) to the stage. */
    void stage(InputStream zip, String sdk, long[] done, Runner runner) throws IOException {
        if (installed() || leaving()) throw new IOException("Google's apps are in Android 17 already");
        cancel();
        if (!tree.mkdirs()) throw new IOException("can't write to Android 17's storage");
        boolean ok = false;
        try {
            Set<String> got = new HashSet<>();
            String arch = null, version = null;
            try (ZipInputStream z = new ZipInputStream(new Counted(zip, done))) {
                for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                    String n = e.getName();
                    if (n.equals("build.prop")) {
                        for (String l : text(z).split("\n")) {
                            if (l.startsWith("arch=")) arch = l.substring(5).trim();
                            if (l.startsWith("version=")) version = l.substring(8).trim();
                        }
                        check(arch, version, sdk);
                        continue;
                    }
                    if (!n.startsWith("system/")) continue;
                    n = n.substring(7);
                    if (n.startsWith("product/apex/" + MODULE) && n.endsWith(".apex")) n = APEX;
                    if (WANTED.contains(n) && got.add(n)) copy(z, new File(tree, n));
                }
            } catch (java.util.zip.ZipException | java.io.EOFException | IllegalArgumentException e) {
                throw new IOException("the zip is damaged: download it again");
            }
            check(arch, version, sdk);
            for (String n : WANTED) if (!got.contains(n)) throw new IOException("the zip has no " + n);
            unpackModule(runner);
            verify(new File(tree, "product/priv-app/Phonesky/Phonesky.apk"), "Phonesky.apk");
            verify(new File(tree, "system_ext/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk"),
                    "GoogleServicesFramework.apk");
            verify(gmsCore(), "PrebuiltGmsCore");
            List<String> files = new ArrayList<>();
            files(tree, "", files);
            for (String n : files)
                if (new File(root, n).exists()) throw new IOException("Android 17 already has " + n);
            Files.write(ready.toPath(), new byte[0]);
            ok = true;
        } finally {
            if (!ok) cancel();
        }
    }

    private static void check(String arch, String version, String sdk) throws IOException {
        if (arch == null || version == null) throw new IOException("this isn't a MindTheGapps zip");
        if (!arch.equals("arm64") || !version.equals(sdk))
            throw new IOException("this zip is for another Android (" + arch + ", level " + version
                    + "): it must be the one for Android 17, arm64");
    }

    // Play services come in a module, which apexd would mount: its files instead
    private void unpackModule(Runner runner) throws IOException {
        File payload = new File(stage, "payload.img"), out = new File(tree, "apex/" + MODULE);
        RootBuilder.apexPayload(new File(tree, APEX), payload);
        if (!out.getParentFile().mkdirs()) throw new IOException("can't make " + out.getParent());
        String guest = "/data/local/tmp/gapps/";
        runner.run("fsck.erofs", "--extract=" + guest + "tree/apex/" + MODULE, "--no-preserve", guest + "payload.img");
        payload.delete();
        if (!new File(out, "apex_manifest.pb").exists()) throw new IOException("can't unpack Play services");
    }

    private File gmsCore() throws IOException {
        File[] dirs = new File(tree, "apex/" + MODULE + "/priv-app").listFiles();
        if (dirs != null && dirs.length == 1) {
            File[] apks = dirs[0].listFiles();
            if (apks != null && apks.length == 1) return apks[0];
        }
        throw new IOException("Play services aren't where they should be in the zip");
    }

    // They get rights only the system's own apps have: nobody else's in their place.
    private static void verify(File apk, String signer) throws IOException {
        try {
            ApkVerifier.Result r = new ApkVerifier.Builder(apk).setMinCheckedPlatformVersion(33).build().verify();
            List<X509Certificate> by = r.getSignerCertificates();
            if (r.isVerified() && by.size() == 1) {
                StringBuilder s = new StringBuilder();
                for (byte b : MessageDigest.getInstance("SHA-256").digest(by.get(0).getEncoded()))
                    s.append(String.format("%02x", b));
                if (s.toString().equals(SIGNERS.get(signer))) return;
            }
        } catch (Exception e) {
            throw new IOException(apk.getName() + ": can't check its signature (" + e.getMessage() + ")");
        }
        throw new IOException(apk.getName() + " isn't signed by Google: not added");
    }

    /** Before a start: what was asked for. Whether anything changed. */
    boolean beforeStart() throws IOException {
        if (leaving()) {
            remove();
            return true;
        }
        if (!waiting()) return false;
        apply();
        return true;
    }

    // Each step can be done again, should the phone stop it half way.
    private void apply() throws IOException {
        List<String> files = new ArrayList<>();
        if (list.exists()) files.addAll(Files.readAllLines(list.toPath()));
        else {
            files(tree, "", files);
            write(list, String.join("\n", files) + "\n");
        }
        for (String n : files) {
            File from = new File(tree, n), to = new File(root, n);
            if (!from.exists()) {
                if (to.exists()) continue;  // moved before
                throw new IOException("lost " + n);
            }
            folders(to.getParentFile());
            from.setReadable(true, false);
            Files.move(from.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        info(true);
        cancel();
    }

    private void remove() throws IOException {
        cancel();
        info(false);
        // what the Play Store installed over them; without the system's own
        // copies PackageManager then forgets the apps, and their data with them
        File[] random = new File(root, "data/app").listFiles();
        if (random != null) for (File r : random) {
            File[] in = r.getName().startsWith("~~") ? r.listFiles() : null;
            if (in != null) for (File d : in)
                for (String p : new String[] {GMS, STORE, GSF})
                    if (d.getName().startsWith(p + "-")) {
                        delete(d);
                        r.delete();  // (empty now)
                    }
        }
        if (list.exists()) for (String n : Files.readAllLines(list.toPath())) {
            File f = new File(root, n);
            Files.deleteIfExists(f.toPath());
            // the folders made for it: those left empty
            for (File d = f.getParentFile(); d.getParentFile() != null
                    && !d.getParentFile().equals(root) && d.delete(); d = d.getParentFile()) { }
        }
        Files.deleteIfExists(list.toPath());
        leave(false);
    }

    // the module's line in apexd's list (RootBuilder.writeApexInfo)
    private void info(boolean with) throws IOException {
        File f = new File(root, INFO);
        List<String> out = new ArrayList<>();
        for (String l : Files.readAllLines(f.toPath())) {
            if (l.contains("moduleName=\"" + MODULE + "\"")) continue;
            if (with && l.trim().equals("</apex-info-list>")) {
                Object v = RootBuilder.apexManifest(Files.readAllBytes(
                        new File(root, "apex/" + MODULE + "/apex_manifest.pb").toPath())).get(2);
                out.add("    <apex-info moduleName=\"" + MODULE + "\" modulePath=\"/" + APEX
                        + "\" preinstalledModulePath=\"/" + APEX + "\" versionCode=\"" + v
                        + "\" versionName=\"\" isFactory=\"true\" isActive=\"true\" lastUpdateMillis=\"0\" "
                        + "provideSharedApexLibs=\"false\" partition=\"PRODUCT\"/>");
            }
            out.add(l);
        }
        write(f, String.join("\n", out) + "\n");
    }

    private void folders(File d) {
        if (d.isDirectory()) return;
        folders(d.getParentFile());
        d.mkdir();
        d.setReadable(true, false);
        d.setExecutable(true, false);
    }

    private static void files(File dir, String at, List<String> out) throws IOException {
        File[] in = dir.listFiles();
        if (in == null) throw new IOException("can't read " + dir);
        Arrays.sort(in);
        for (File f : in) {
            if (Files.isSymbolicLink(f.toPath())) throw new IOException("unexpected link " + at + f.getName());
            if (f.isDirectory()) files(f, at + f.getName() + "/", out);
            else out.add(at + f.getName());
        }
    }

    private static void write(File f, String s) throws IOException {
        File tmp = new File(f.getPath() + ".new");
        Files.write(tmp.toPath(), s.getBytes(StandardCharsets.UTF_8));
        tmp.setReadable(true, false);
        Files.move(tmp.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private static void copy(InputStream in, File to) throws IOException {
        to.getParentFile().mkdirs();
        try (OutputStream out = new FileOutputStream(to)) {
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
        }
    }

    private static String text(InputStream in) throws IOException {
        byte[] b = new byte[4096];
        int n = 0;
        for (int k; n < b.length && (k = in.read(b, n, b.length - n)) > 0; ) n += k;
        return new String(b, 0, n, StandardCharsets.UTF_8);
    }

    private static void delete(File f) throws IOException {
        if (Files.isDirectory(f.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)) {
            File[] in = f.listFiles();
            if (in != null) for (File i : in) delete(i);
        }
        Files.deleteIfExists(f.toPath());
    }

    private static final class Counted extends java.io.FilterInputStream {
        private final long[] done;
        Counted(InputStream in, long[] done) { super(in); this.done = done; }
        @Override public int read() throws IOException {
            int b = super.read();
            if (b >= 0) done[0]++;
            return b;
        }
        @Override public int read(byte[] b, int at, int n) throws IOException {
            int k = super.read(b, at, n);
            if (k > 0) done[0] += k;
            return k;
        }
    }
}
