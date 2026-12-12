package dev.lwjgllauncher;

import android.content.Context;
import android.content.pm.PackageManager;
import android.system.ErrnoException;
import android.system.Os;

import org.tukaani.xz.XZInputStream;

import java.io.BufferedInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Unpacks the Java runtimes shipped in the APK (assets/runtimes/&lt;name&gt;-&lt;abi&gt;.tar.xz,
 * built by scripts/jdk/build-jdk.sh) into files/runtimes/&lt;name&gt;/. A runtime is
 * unpacked again when the APK changes.
 */
final class RuntimeInstaller {
    static final String JDK21 = "jdk21";
    private static final String MARKER = ".installed";

    interface Progress {
        /** fraction in [0, 1]; called from the installing thread */
        void update(float fraction);
    }

    private RuntimeInstaller() {
    }

    static String assetName(String name) {
        return "runtimes/" + name + "-" + Components.processAbi() + ".tar.xz";
    }

    /** True if this APK carries the runtime for this process's ABI. */
    static boolean inApk(Context ctx, String name) {
        try (InputStream in = ctx.getAssets().open(assetName(name))) {
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    /** True if unpacked from this very APK. */
    static boolean installed(Context ctx, String name) {
        File marker = new File(Components.runtime(ctx, name), MARKER);
        try {
            return marker.isFile() && new String(Files.readAllBytes(marker.toPath()),
                    StandardCharsets.UTF_8).equals(stamp(ctx));
        } catch (IOException e) {
            return false;
        }
    }

    private static String stamp(Context ctx) {
        try {
            return "apk " + ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0).lastUpdateTime;
        } catch (PackageManager.NameNotFoundException e) {
            return "apk ?";
        }
    }

    /** Unpacks the runtime; replaces an older copy. Run off the UI thread. */
    static void install(Context ctx, String name, Progress progress) throws IOException {
        File dest = Components.runtime(ctx, name);
        File tmp = new File(dest.getParentFile(), name + ".tmp");
        deleteTree(tmp);
        if (!tmp.mkdirs()) throw new IOException("cannot create " + tmp);
        try (InputStream asset = ctx.getAssets().open(assetName(name))) {
            final long total = Math.max(1, asset.available());
            InputStream counted = new FilterInputStream(asset) {
                long done;

                @Override
                public int read(byte[] b, int off, int len) throws IOException {
                    int n = super.read(b, off, len);
                    if (n > 0) {
                        done += n;
                        progress.update(Math.min(1f, done / (float) total));
                    }
                    return n;
                }
            };
            untar(new XZInputStream(new BufferedInputStream(counted, 1 << 16)), tmp);
        }
        try (OutputStream o = new FileOutputStream(new File(tmp, MARKER))) {
            o.write(stamp(ctx).getBytes(StandardCharsets.UTF_8));
        }
        deleteTree(dest);
        if (!tmp.renameTo(dest)) throw new IOException("cannot rename " + tmp + " to " + dest);
    }

    /** Copies an asset to files/&lt;path&gt; (small files: the test jar). */
    static File copyAsset(Context ctx, String asset, String path) throws IOException {
        File f = new File(ctx.getFilesDir(), path);
        File dir = f.getParentFile();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        try (InputStream in = ctx.getAssets().open(asset); OutputStream out = new FileOutputStream(f)) {
            copy(in, out, Long.MAX_VALUE);
        }
        return f;
    }

    // --- tar (GNU and ustar: regular files, directories, symlinks, long names) ---

    private static void untar(InputStream in, File root) throws IOException {
        byte[] h = new byte[512];
        String longName = null, longLink = null;
        String rootPath = root.getCanonicalPath() + File.separator;
        while (true) {
            readFully(in, h);
            if (isZero(h)) break; // end of archive
            char type = (char) h[156];
            long size = octal(h, 124, 12);
            if (type == 'L' || type == 'K') { // GNU long name / long link target
                byte[] b = new byte[(int) size];
                readFully(in, b);
                skip(in, pad(size));
                String s = cstr(b, 0, b.length);
                if (type == 'L') longName = s;
                else longLink = s;
                continue;
            }
            String name = longName != null ? longName : ustarName(h);
            String link = longLink != null ? longLink : cstr(h, 157, 100);
            longName = longLink = null;
            int mode = (int) octal(h, 100, 8);

            while (name.startsWith("./")) name = name.substring(2);
            File f = new File(root, name);
            if (name.isEmpty() || name.equals(".")) {
                skip(in, size + pad(size));
                continue;
            }
            if (!f.getCanonicalPath().startsWith(rootPath)) {
                throw new IOException("unsafe path in archive: " + name);
            }
            switch (type) {
                case '5':
                    if (!f.isDirectory() && !f.mkdirs()) throw new IOException("cannot create " + f);
                    break;
                case '2':
                    mkParent(f);
                    try {
                        Os.symlink(link, f.getPath());
                    } catch (ErrnoException e) {
                        throw new IOException("symlink " + f + " -> " + link + ": " + e.getMessage());
                    }
                    break;
                case '0':
                case '\0':
                case '7':
                    mkParent(f);
                    try (OutputStream out = new FileOutputStream(f)) {
                        copy(in, out, size);
                    }
                    skip(in, pad(size));
                    if ((mode & 0111) != 0) f.setExecutable(true, true);
                    continue;
                default: // pax headers, hard links, devices: not used by jlink images
                    break;
            }
            skip(in, size + pad(size));
        }
    }

    private static String ustarName(byte[] h) {
        String name = cstr(h, 0, 100);
        if (cstr(h, 257, 5).equals("ustar")) {
            String prefix = cstr(h, 345, 155);
            if (!prefix.isEmpty()) name = prefix + "/" + name;
        }
        return name;
    }

    private static void mkParent(File f) throws IOException {
        File d = f.getParentFile();
        if (!d.isDirectory() && !d.mkdirs()) throw new IOException("cannot create " + d);
    }

    private static long pad(long size) {
        return (512 - size % 512) % 512;
    }

    private static boolean isZero(byte[] b) {
        for (byte x : b) if (x != 0) return false;
        return true;
    }

    private static String cstr(byte[] b, int off, int len) {
        int end = off;
        while (end < off + len && b[end] != 0) end++;
        return new String(b, off, end - off, StandardCharsets.UTF_8);
    }

    private static long octal(byte[] b, int off, int len) {
        long v = 0;
        for (int i = off; i < off + len; i++) {
            if (b[i] == 0 || b[i] == ' ') {
                if (v != 0) break;
                continue;
            }
            v = v * 8 + (b[i] - '0');
        }
        return v;
    }

    private static void readFully(InputStream in, byte[] b) throws IOException {
        for (int off = 0; off < b.length; ) {
            int n = in.read(b, off, b.length - off);
            if (n < 0) throw new EOFException("archive ends early");
            off += n;
        }
    }

    private static void skip(InputStream in, long n) throws IOException {
        byte[] buf = new byte[8192];
        while (n > 0) {
            int r = in.read(buf, 0, (int) Math.min(buf.length, n));
            if (r < 0) throw new EOFException("archive ends early");
            n -= r;
        }
    }

    private static void copy(InputStream in, OutputStream out, long n) throws IOException {
        byte[] buf = new byte[65536];
        while (n > 0) {
            int r = in.read(buf, 0, (int) Math.min(buf.length, n));
            if (r < 0) {
                if (n == Long.MAX_VALUE) return;
                throw new EOFException("archive ends early");
            }
            out.write(buf, 0, r);
            n -= r;
        }
    }

    static void deleteTree(File f) {
        if (f.isDirectory() && !isSymlink(f)) {
            File[] kids = f.listFiles();
            if (kids != null) for (File k : kids) deleteTree(k);
        }
        f.delete();
    }

    private static boolean isSymlink(File f) {
        return Files.isSymbolicLink(f.toPath());
    }
}
