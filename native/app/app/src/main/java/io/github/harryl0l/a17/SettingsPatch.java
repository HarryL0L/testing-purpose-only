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
    static final String PARTS = "root/data/local/tmp/", LIST = PARTS + "patches.txt";

    /** Before Android 17 starts; does nothing once done, or with other apps than the image's. */
    static void apply(String dir) {
        try {
            byte[] list = Files.readAllBytes(new File(dir, LIST).toPath());
            CRC32 crc = new CRC32();
            crc.update(list);
            String app = null, apk = null;
            String[] add = null;
            List<List<String[]>> dexes = new ArrayList<>();
            for (String l : (new String(list, StandardCharsets.UTF_8) + "\napp - -").split("\n")) {
                String[] w = l.trim().split(" ");
                if (w[0].isEmpty() || w[0].equals("#")) continue;
                if (w[0].equals("app")) {
                    if (app != null) apply(dir, "root/" + apk, app, crc.getValue(), dexes, add);
                    app = w[1];
                    apk = w[2];
                    dexes.clear();
                    add = null;
                } else if (w[0].equals("add")) {
                    add = w;
                    crc.update(Files.readAllBytes(new File(dir, PARTS + w[3]).toPath()));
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

    private static void apply(String dir, String name, String app, long list, List<List<String[]>> patches,
            String[] add) {
        File apk = new File(dir, name), stamp = new File(dir, app + "-patch"), tmp = new File(dir, name + ".new");
        try {
            if (!apk.isFile()) return;
            if (stamp.isFile() && id(apk, list).equals(new String(Files.readAllBytes(stamp.toPath())))) return;
            Files.copy(apk.toPath(), tmp.toPath(), StandardCopyOption.REPLACE_EXISTING);
            boolean any = false;
            for (List<String[]> p : patches) any |= patch(tmp, p.toArray(new String[0][]));
            if (add != null) {
                addDex(tmp, add[1], add[2], Files.readAllBytes(new File(dir, PARTS + add[3]).toPath()));
                any = true;
            }
            if (any) {
                tmp.setReadable(true, false);
                if (!tmp.renameTo(apk)) throw new IOException("can't replace " + apk);
                android.util.Log.i("a17", app + ": patched");
            }
            Files.write(stamp.toPath(), id(apk, list).getBytes());
        } catch (Exception e) {
            android.util.Log.e("a17", "can't patch " + app, e);
        } finally {
            tmp.delete();
        }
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

    /**
     * Puts a dex file into the APK as `name`, in front of the one that had the
     * name, which becomes `next` (as long a name): of a class in both, Android
     * takes the first. The signature
     * doesn't cover the change; of the image's own apps Android only reads whose it is.
     */
    static void addDex(File f, String name, String next, byte[] dex) throws IOException {
        try (RandomAccessFile z = new RandomAccessFile(f, "rw")) {
            byte[] tail = new byte[(int) Math.min(z.length(), 65557)];
            z.seek(z.length() - tail.length);
            z.readFully(tail);
            int eocd = tail.length - 22;
            ByteBuffer t = ByteBuffer.wrap(tail).order(ByteOrder.LITTLE_ENDIAN);
            while (eocd >= 0 && t.getInt(eocd) != 0x06054b50) eocd--;
            if (eocd < 0) throw new IOException("no ZIP directory");
            int n = t.getShort(eocd + 10) & 0xffff;
            byte[] dir = new byte[t.getInt(eocd + 12)];
            long dirAt = t.getInt(eocd + 16) & 0xffffffffL;
            z.seek(dirAt);
            z.readFully(dir);
            ByteBuffer d = ByteBuffer.wrap(dir).order(ByteOrder.LITTLE_ENDIAN);
            int at = -1, length = 0;
            boolean there = false;  // an older one of ours is
            for (int i = 0, off = 0; i < n; i++) {
                int nl = d.getShort(off + 28) & 0xffff;
                int len = 46 + nl + (d.getShort(off + 30) & 0xffff) + (d.getShort(off + 32) & 0xffff);
                String s = new String(dir, off + 46, nl, StandardCharsets.UTF_8);
                if (s.equals(name)) {
                    at = off;
                    length = len;
                }
                there |= s.equals(next);
                off += len;
            }
            byte[] named = name.getBytes(StandardCharsets.UTF_8), then = next.getBytes(StandardCharsets.UTF_8);
            if (at < 0 || then.length != named.length) throw new IOException("no " + name);
            // the signature block, right before the directory
            byte[] foot = new byte[24];
            z.seek(dirAt - 24);
            z.readFully(foot);
            long end = dirAt;
            if (new String(foot, 8, 16, StandardCharsets.US_ASCII).equals("APK Sig Block 42"))
                end -= ByteBuffer.wrap(foot).order(ByteOrder.LITTLE_ENDIAN).getLong(0) + 8;
            byte[] signed = new byte[(int) (dirAt - end)];
            z.seek(end);
            z.readFully(signed);

            CRC32 crc = new CRC32();
            crc.update(dex);
            int pad = (int) (-(end + 30 + named.length) & 3);
            ByteBuffer head = ByteBuffer.allocate(30 + named.length + pad).order(ByteOrder.LITTLE_ENDIAN);
            head.putInt(0x04034b50).putShort((short) 10).putInt(0).putInt(0x00210000)  // stored, 1980
                    .putInt((int) crc.getValue()).putInt(dex.length).putInt(dex.length)
                    .putShort((short) named.length).putShort((short) pad).put(named);
            ByteBuffer entry = ByteBuffer.allocate(46 + named.length).order(ByteOrder.LITTLE_ENDIAN);
            entry.putInt(0x02014b50).putShort((short) 10).putShort((short) 10).putInt(0).putInt(0x00210000)
                    .putInt((int) crc.getValue()).putInt(dex.length).putInt(dex.length)
                    .putShort((short) named.length);
            entry.position(42);
            entry.putInt((int) end).put(named);
            if (!there) {
                long local = d.getInt(at + 42) & 0xffffffffL;
                System.arraycopy(then, 0, dir, at + 46, then.length);
                z.seek(local + 30);
                z.write(then);
                length = 0;  // it stays
            }
            z.seek(end);
            z.write(head.array());
            z.write(dex);
            z.write(signed);
            long newDir = z.getFilePointer();
            z.write(dir, 0, at);
            z.write(entry.array());
            z.write(dir, at + length, dir.length - at - length);
            int size = (int) (z.getFilePointer() - newDir);
            t.putShort(eocd + 8, (short) (there ? n : n + 1)).putShort(eocd + 10, (short) (there ? n : n + 1))
                    .putInt(eocd + 12, size).putInt(eocd + 16, (int) newDir);
            z.write(tail, eocd, tail.length - eocd);
            z.setLength(z.getFilePointer());
        }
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
