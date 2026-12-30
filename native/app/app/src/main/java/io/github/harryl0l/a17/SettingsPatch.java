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
import java.util.zip.Adler32;
import java.util.zip.CRC32;

/**
 * Settings' "Developer options" crashes without a Wi-Fi service: its switches
 * "Wi-Fi scan throttling" and "Wi-Fi verbose logging" (WifiScanThrottling-,
 * WifiVerboseLoggingPreferenceController) call WifiManager without checking
 * that there is one. These calls are taken out of the image's Settings.apk:
 * the first shows as on, the second as off, and neither does anything.
 * "Connected devices" crashes without Bluetooth: BluetoothUtils asks a null
 * BluetoothAdapter whether it can share audio, and two parts of the page
 * whether it is on. They are told no.
 * The launcher (Launcher3QuickStep.apk) themes icons on the home screen, in
 * folders and in the taskbar, but not in the app drawer: there too, when the
 * Minimal icon style is chosen. The dex files are stored uncompressed and the
 * image has no compiled copy of them.
 */
final class SettingsPatch {
    private static final String SETTINGS = "root/system_ext/priv-app/Settings/Settings.apk";
    private static final String LAUNCHER =
            "root/system_ext/priv-app/Launcher3QuickStep/Launcher3QuickStep.apk";
    // {code as in the image, the same length without the call}; one dex file each
    private static final String[][] WIFI = {
        // scan throttling
        // updateState: v0 = mWifiManager.isScanThrottleEnabled() -> v0 = true
        {"6e10f50800000a00", "1210000000000000"},
        // onDeveloperOptionsSwitchDisabled: setScanThrottleEnabled(true) -> nothing
        {"12116e20fd0810005422e568", "12110000000000005422e568"},
        // onPreferenceChange: setScanThrottleEnabled(value) -> nothing
        {"54008b446e20fd08100012100f00", "54008b4400000000000012100f00"},
        // verbose logging: v1 = false, and nothing twice
        {"6e10f70801000a01", "1201000000000000"},
        {"12016e20ff0810005422e568", "12010000000000005422e568"},
        {"54008e446e20ff08100012100f00", "54008e4400000000000012100f00"},
    };
    private static final String[][] BLUETOOTH = {
        // isAudioSharingSupported: getDefaultAdapter()... -> return false
        {"7100060300000c0012017100fc0d0000", "12000f000000000012017100fc0d0000"},
    };
    private static final String[][] BLUETOOTH_PAGE = {
        // SavedBluetoothDeviceUpdater.forceUpdate: v0 = mBluetoothAdapter.isEnabled() -> v0 = false
        {"544019376e10080300000a0038003200", "54401937120000000000000038003200"},
        // DiscoverableFooterPreferenceController.onStart: getState() -> STATE_OFF
        {"5440ce376e10040300000a007020e7680400", "5440ce3713000a00000000007020e7680400"},
    };

    private static final String[][] DRAWER = {
        // BubbleTextView.shouldUseTheme: home screen, folder or taskbar? -> return true
        {"5211698938010b00122032010800125033010300280312010f0112110f01",
         "12110f0138010b00122032010800125033010300280312010f0112110f01"},
    };

    // The drawer's icons are read without their themed part, and stayed so until
    // it was opened a second time: read them with it.
    private static final String[][] DRAWER_ICONS = {
        // LoaderTask.getAppInfoIconRequestInfo: flag.withUseLowRes(false), which it is
        // -> flag.withThemeIcon()
        {"6209320d6e20091d09000c0970403b2638941108", "6209320d6e10051d09000c0970403b2638941108"},
        // IconCache.getTitleAndIcon (an app installed or updated): if (Utilities.ATLEAST_V),
        // which it is -> flag = flag.withThemeIcon()
        {"63006e073800100038030e006e10f5020300", "6e10051d04000c0438030e006e10f5020300"},
    };

    /** Before Android 17 starts; does nothing once done, or with other apps than the image's. */
    static void apply(String dir) {
        apply(dir, SETTINGS, "settings-patch", "com.android.settings", WIFI, BLUETOOTH, BLUETOOTH_PAGE);
        apply(dir, LAUNCHER, "launcher-patch", "com.android.launcher3", DRAWER, DRAWER_ICONS);
    }

    private static void apply(String dir, String name, String done, String app, String[][]... patches) {
        File apk = new File(dir, name), stamp = new File(dir, done), tmp = new File(dir, name + ".new");
        try {
            if (!apk.isFile()) return;
            if (stamp.isFile() && id(apk).equals(new String(Files.readAllBytes(stamp.toPath())))) return;
            Files.copy(apk.toPath(), tmp.toPath(), StandardCopyOption.REPLACE_EXISTING);
            boolean any = false;
            for (String[][] p : patches) any |= patch(tmp, p);
            if (any) {
                tmp.setReadable(true, false);
                if (!tmp.renameTo(apk)) throw new IOException("can't replace " + apk);
                android.util.Log.i("a17", app + ": patched");
                recompile(dir, app);
            }
            Files.write(stamp.toPath(), id(apk).getBytes());
        } catch (Exception e) {
            android.util.Log.e("a17", "can't patch " + app, e);
        } finally {
            tmp.delete();
        }
    }

    // Its compiled code is for the old dex: nzygote's list of apps already compiled
    private static void recompile(String dir, String app) throws IOException {
        File done = new File(dir, "root/data/local/tmp/dexopt.done");
        if (!done.isFile()) return;
        String s = new String(Files.readAllBytes(done.toPath()));
        Files.write(done.toPath(), s.replace(app + "\n", "").getBytes());
    }

    private static String id(File f) {
        return "2 " + f.length() + " " + f.lastModified();
    }

    /** The dex that has all of code, each once: patched, with its checksums. */
    static boolean patch(File f, String[][] code) throws Exception {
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
        for (int i = 0; i < code.length; i++) {
            byte[] from = hex(code[i][0]);
            at[i] = find(dex, from, 0);
            if (at[i] < 0 || find(dex, from, at[i] + 2) >= 0) return false;
        }
        for (int i = 0; i < code.length; i++) {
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
