package io.github.harryl0l.a17;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.Adler32;
import java.util.zip.CRC32;

/**
 * Changes the code of the image's own apps where it crashes or falls short here:
 * patches.txt says what and why (an asset, installed with Android 17's other
 * parts, so that a system update can bring a new one).
 */
final class SettingsPatch {
    /** Where RuntimeService puts patches.txt. */
    static final String LIST = "root/data/local/tmp/patches.txt";

    /** Before Android 17 starts; does nothing once done, or with other apps than the image's. */
    static void apply(String dir) {
        try {
            byte[] list = Files.readAllBytes(new File(dir, LIST).toPath());
            CRC32 crc = new CRC32();
            crc.update(list);
            String app = null, apk = null;
            List<List<String[]>> dexes = new ArrayList<>();
            for (String l : (new String(list, StandardCharsets.UTF_8) + "\napp - -").split("\n")) {
                String[] w = l.trim().split(" ");
                if (w[0].isEmpty() || w[0].equals("#")) continue;
                if (w[0].equals("app")) {
                    if (app != null) apply(dir, "root/" + apk, app, crc.getValue(), dexes);
                    app = w[1];
                    apk = w[2];
                    dexes.clear();
                } else if (w[0].equals("dex")) {
                    dexes.add(new ArrayList<>());
                } else {
                    dexes.get(dexes.size() - 1).add(w);
                }
            }
        } catch (IOException | RuntimeException e) {
            android.util.Log.e("a17", "can't read " + LIST, e);
        }
    }

    private static void apply(String dir, String name, String app, long list, List<List<String[]>> patches) {
        File apk = new File(dir, name), stamp = new File(dir, app + "-patch"), tmp = new File(dir, name + ".new");
        try {
            if (!apk.isFile()) return;
            if (stamp.isFile() && id(apk, list).equals(new String(Files.readAllBytes(stamp.toPath())))) return;
            Files.copy(apk.toPath(), tmp.toPath(), StandardCopyOption.REPLACE_EXISTING);
            boolean any = false;
            for (List<String[]> p : patches) any |= patch(tmp, p.toArray(new String[0][]));
            if (any) {
                tmp.setReadable(true, false);
                if (!tmp.renameTo(apk)) throw new IOException("can't replace " + apk);
                android.util.Log.i("a17", app + ": patched");
                recompile(dir, app);
            }
            Files.write(stamp.toPath(), id(apk, list).getBytes());
        } catch (Exception e) {
            android.util.Log.e("a17", "can't patch " + app, e);
        } finally {
            tmp.delete();
        }
    }

    // Its compiled code is for the old dex: nzygote's list of apps already compiled
    static void recompile(String dir, String app) throws IOException {
        File done = new File(dir, "root/data/local/tmp/dexopt.done");
        if (!done.isFile()) return;
        String s = new String(Files.readAllBytes(done.toPath()));
        Files.write(done.toPath(), s.replace(app + "\n", "").getBytes());
    }

    private static String id(File f, long list) {
        return list + " " + f.length() + " " + f.lastModified();
    }

    /**
     * The dex that has all of code, each once: patched, with its checksums. An
     * older list may have made some of the changes already.
     */
    static boolean patch(File f, String[][] code) throws Exception {
        if (code.length == 0) return false;
        try (RandomAccessFile z = new RandomAccessFile(f, "rw")) {
            byte[] tail = new byte[(int) Math.min(z.length(), 65557)];
            z.seek(z.length() - tail.length);
            z.readFully(tail);
            ByteBuffer t = ByteBuffer.wrap(tail).order(ByteOrder.LITTLE_ENDIAN);
            int eocd = tail.length - 22;
            while (eocd >= 0 && t.getInt(eocd) != 0x06054b50) eocd--;
            if (eocd < 0) return false;
            int n = t.getShort(eocd + 10) & 0xffff;
            byte[] dir = new byte[t.getInt(eocd + 12)];
            long dirAt = t.getInt(eocd + 16) & 0xffffffffL;
            z.seek(dirAt);
            z.readFully(dir);
            ByteBuffer d = ByteBuffer.wrap(dir).order(ByteOrder.LITTLE_ENDIAN);
            for (int i = 0, off = 0; i < n; i++) {
                int nl = d.getShort(off + 28) & 0xffff;
                String name = new String(dir, off + 46, nl, StandardCharsets.UTF_8);
                if (name.matches("classes[0-9]*\\.dex") && d.getShort(off + 10) == 0) {
                    long local = d.getInt(off + 42) & 0xffffffffL;
                    byte[] h = new byte[30];
                    z.seek(local);
                    z.readFully(h);
                    ByteBuffer hb = ByteBuffer.wrap(h).order(ByteOrder.LITTLE_ENDIAN);
                    long data = local + 30 + (hb.getShort(26) & 0xffff) + (hb.getShort(28) & 0xffff);
                    byte[] dex = new byte[d.getInt(off + 24)];
                    z.seek(data);
                    z.readFully(dex);
                    if (patch(dex, code)) {
                        z.seek(data);
                        z.write(dex);
                        CRC32 crc = new CRC32();
                        crc.update(dex);
                        byte[] c = ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN)
                                .putInt((int) crc.getValue()).array();
                        z.seek(dirAt + off + 16);
                        z.write(c);
                        if ((hb.getShort(6) & 8) == 0) {  // else it follows the data
                            z.seek(local + 14);
                            z.write(c);
                        }
                        return true;
                    }
                }
                off += 46 + nl + (d.getShort(off + 30) & 0xffff) + (d.getShort(off + 32) & 0xffff);
            }
        }
        return false;
    }

    private static boolean patch(byte[] dex, String[][] code) throws Exception {
        int[] at = new int[code.length];
        boolean any = false;
        for (int i = 0; i < code.length; i++) {
            byte[] from = hex(code[i][0]);
            at[i] = find(dex, from, 0);
            if (at[i] < 0 ? find(dex, hex(code[i][1]), 0) < 0 : find(dex, from, at[i] + 2) >= 0) return false;
            any |= at[i] >= 0;
        }
        if (!any) return false;
        for (int i = 0; i < code.length; i++) {
            if (at[i] < 0) continue;
            byte[] to = hex(code[i][1]);
            System.arraycopy(to, 0, dex, at[i], to.length);
        }
        MessageDigest sha = MessageDigest.getInstance("SHA-1");
        sha.update(dex, 32, dex.length - 32);
        System.arraycopy(sha.digest(), 0, dex, 12, 20);
        Adler32 sum = new Adler32();
        sum.update(dex, 12, dex.length - 12);
        ByteBuffer.wrap(dex).order(ByteOrder.LITTLE_ENDIAN).putInt(8, (int) sum.getValue());
        return true;
    }

    // Code is 2-byte aligned.
    private static int find(byte[] b, byte[] what, int from) {
        outer:
        for (int i = from; i + what.length <= b.length; i += 2) {
            for (int k = 0; k < what.length; k++) if (b[i + k] != what[k]) continue outer;
            return i;
        }
        return -1;
    }

    private static byte[] hex(String s) {
        byte[] b = new byte[s.length() / 2];
        for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(s.substring(2 * i, 2 * i + 2), 16);
        return b;
    }

    private SettingsPatch() {}
}
