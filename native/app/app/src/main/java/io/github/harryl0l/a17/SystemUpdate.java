package io.github.harryl0l.a17;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;
import java.util.zip.GZIPInputStream;

/**
 * Android 17's own parts (Gallery, the keyboard, the GPU driver, ...) newer than
 * the ones in this app, without a new version of the app: they are kept in
 * files/system, and RuntimeService.installUpdates takes them from there instead
 * of from the assets at Android 17's next start.
 *
 * update.properties (tools/release-system.sh) names the parts that differ from
 * the app version it names, so an update holds all earlier ones.
 */
final class SystemUpdate {
    /** One file: its name in the assets, and in prebuilt/system with .gz. */
    static final class Part {
        final String name, sha256;
        final long size, download;

        Part(String name, String value) throws IOException {
            String[] v = value.trim().split("\\s+");
            // the name becomes a path
            if (!name.matches("[a-z0-9_-]+(\\.[a-z0-9_-]+)*") || v.length != 3 || !v[2].matches("[0-9a-f]{64}")) {
                throw new IOException("GitHub's version file can't be read");
            }
            this.name = name;
            try {
                size = Long.parseLong(v[0]);
                download = Long.parseLong(v[1]);
            } catch (NumberFormatException e) {
                throw new IOException("GitHub's version file can't be read");
            }
            sha256 = v[2];
        }
    }

    interface Source { void fetch(Part p, File to) throws IOException; }

    private static final int TRIES = 3;
    private static final String INFO = "info", TRIED = "tried";

    final int version;      // counts up within one version of the app; 0: none
    final String notes;
    final List<Part> parts = new ArrayList<>();

    /** From update.properties. */
    SystemUpdate(Properties p) throws IOException {
        String v = p.getProperty("system.version");
        notes = p.getProperty("system.notes", "").trim();
        if (v == null) {
            version = 0;
            return;
        }
        try {
            version = Integer.parseInt(v.trim());
        } catch (NumberFormatException e) {
            throw new IOException("GitHub's version file can't be read");
        }
        for (String k : p.stringPropertyNames()) {
            if (k.startsWith("system.file.")) parts.add(new Part(k.substring(12), p.getProperty(k)));
        }
        if (version < 1 || parts.isEmpty()) throw new IOException("GitHub's version file can't be read");
    }

    /** What is left to download. */
    long download(File dir) {
        long n = 0;
        for (Part p : parts) if (!has(dir, p)) n += p.download;
        return n;
    }

    private static boolean has(File dir, Part p) {
        File f = new File(dir, p.name);
        try {
            return f.length() == p.size && p.sha256.equals(Updater.sha256(f));
        } catch (Exception e) {
            return false;
        }
    }

    /** Fetches and checks all of it, and only then puts it in place of the last one. */
    void prepare(File dir, int app, Source source) throws Exception {
        File next = new File(dir.getPath() + ".new");
        for (Part p : parts) {
            if (has(next, p)) continue;  // from a try that was cut short
            next.mkdirs();
            File to = new File(next, p.name), gz = new File(next, p.name + ".gz");
            if (has(dir, p)) {
                Files.copy(new File(dir, p.name).toPath(), to.toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                continue;
            }
            source.fetch(p, gz);
            try (InputStream in = new GZIPInputStream(new FileInputStream(gz));
                 FileOutputStream out = new FileOutputStream(to)) {
                byte[] buf = new byte[1 << 16];
                long left = p.size + 1;
                for (int n; left > 0 && (n = in.read(buf, 0, (int) Math.min(left, buf.length))) > 0; left -= n) {
                    out.write(buf, 0, n);
                }
                out.getFD().sync();
            }
            gz.delete();
            if (!has(next, p)) {
                to.delete();
                // Just pushed: GitHub may serve one file new and the other old for 5 minutes
                throw new IOException("The download isn't the version expected. If it was"
                        + " released just now, try again in a few minutes.");
            }
        }
        Files.write(new File(next, INFO).toPath(), (app + " " + version).getBytes());
        synchronized (SystemUpdate.class) {
            remove(dir);
            if (!next.renameTo(dir)) throw new IOException("can't write " + dir);
        }
    }

    /** The version in place for this version of the app, or 0. */
    static int version(File dir, int app) {
        try {
            String[] v = new String(Files.readAllBytes(new File(dir, INFO).toPath())).trim().split(" ");
            return Integer.parseInt(v[0]) == app ? Integer.parseInt(v[1]) : 0;
        } catch (IOException | RuntimeException e) {
            return 0;
        }
    }

    /**
     * Before a start: false if the app's own parts are to be used. An update
     * goes when the app has a newer version (which has newer parts), and when
     * Android 17 didn't get through its last three starts with it.
     */
    static synchronized boolean begin(File dir, int app, boolean started) {
        if (version(dir, app) == 0) {
            remove(dir);
            return false;
        }
        File tried = new File(dir, TRIED);
        int n = started ? 0 : (int) tried.length();
        if (n >= TRIES) {
            remove(dir);
            return false;
        }
        try {
            Files.write(tried.toPath(), new byte[n + 1]);
        } catch (IOException e) {
            // no space: not counted
        }
        return true;
    }

    /** The update's own copy of a part, or null. */
    static File part(File dir, String name) {
        File f = new File(dir, name);
        return f.isFile() ? f : null;
    }

    static long time(File dir) { return new File(dir, INFO).lastModified(); }

    private static void remove(File dir) {
        new File(dir, INFO).delete();  // first: without it the rest isn't used
        File[] l = dir.listFiles();
        if (l != null) for (File f : l) f.delete();
        dir.delete();
    }
}
