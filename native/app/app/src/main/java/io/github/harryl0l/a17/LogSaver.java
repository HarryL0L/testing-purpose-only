package io.github.harryl0l.a17;

import android.content.ContentValues;
import android.content.Context;
import android.net.Uri;
import android.os.Environment;
import android.provider.MediaStore;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/** The whole log, uncut, as one .log file in the phone's Download folder. */
final class LogSaver {
    /** log.txt is only ever appended to: past MAX its older part goes, at a start. */
    private static final long MAX = 64 << 20, KEEP = 32 << 20;

    /** The report, then every log file whole; returns the file's name. */
    static String save(Context c, String report) throws IOException {
        String name = "android17-"
                + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date()) + ".log";
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
        v.put(MediaStore.MediaColumns.MIME_TYPE, "application/octet-stream");  // text/plain would add .txt
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
        v.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri u = null;
        try {
            u = c.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            if (u == null) throw new IOException("MediaStore made no file");
            try (OutputStream out = c.getContentResolver().openOutputStream(u)) {
                write(c, report, out);
            }
            ContentValues done = new ContentValues();
            done.put(MediaStore.MediaColumns.IS_PENDING, 0);
            c.getContentResolver().update(u, done, null, null);
            return name;
        } catch (IOException | RuntimeException e) {
            // half a file is no use
            if (u != null) c.getContentResolver().delete(u, null, null);
            // The app targets API 28: with the storage permission it may also
            // write there directly.
            if (c.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
                    != android.content.pm.PackageManager.PERMISSION_GRANTED) {
                throw new SecurityException(e.toString());
            }
        }
        File dir = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS);
        dir.mkdirs();
        File f = new File(dir, name);
        try (OutputStream out = new FileOutputStream(f)) {
            write(c, report, out);
        } catch (IOException e) {
            f.delete();
            throw e;
        }
        return name;
    }

    private static void write(Context c, String report, OutputStream out) throws IOException {
        out.write(report.getBytes(StandardCharsets.UTF_8));
        for (File f : files(c)) {
            long len = f.length();
            if (len == 0) continue;
            out.write(("\n======== " + f.getName() + ", whole (" + len + " bytes)\n")
                    .getBytes(StandardCharsets.UTF_8));
            // Up to its length now: Android 17 goes on writing while this reads.
            try (InputStream in = new FileInputStream(f)) {
                byte[] buf = new byte[1 << 16];
                for (int n; len > 0 && (n = in.read(buf, 0, (int) Math.min(buf.length, len))) > 0; len -= n) {
                    out.write(buf, 0, n);
                }
            }
        }
    }

    // log.txt, the big one, last
    private static List<File> files(Context c) {
        List<File> out = new ArrayList<>();
        out.add(SetupService.logFile(c));
        out.add(LogTail.bootLog(c));
        File root = new File(MainActivity.Paths.a17(c), "root");
        File[] logs = new File(root, "data/local/tmp").listFiles((d, n) -> n.endsWith(".log"));
        if (logs != null) {
            Arrays.sort(logs);
            out.addAll(Arrays.asList(logs));
        }
        File[] anr = new File(root, "data/anr").listFiles();
        if (anr != null && anr.length > 0) {
            Arrays.sort(anr, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
            out.add(anr[0]);
        }
        out.add(LogTail.file(c));
        return out;
    }

    /** Before a start, while nothing writes it: a log past MAX keeps its last KEEP bytes. */
    static void trim(File log) {
        if (log.length() <= MAX) return;
        File tmp = new File(log.getPath() + ".part");
        try (RandomAccessFile in = new RandomAccessFile(log, "r");
             OutputStream out = new FileOutputStream(tmp)) {
            in.seek(in.length() - KEEP);
            in.readLine();  // the partial first line
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        } catch (IOException e) {
            tmp.delete();
            return;
        }
        tmp.renameTo(log);
    }

    private LogSaver() {}
}
