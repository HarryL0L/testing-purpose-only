package io.github.harryl0l.a17;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.IBinder;

/**
 * Keeps Android 17's processes running (a foreground service, so the phone
 * doesn't stop the app in the background) and stops them with the app.
 */
public final class RuntimeService extends Service {
    private static final String CHANNEL = "runtime";
    private static final String ACTION_STOP = "io.github.harryl0l.a17.STOP";

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_STOP.equals(intent.getAction())) {
            stopSelf();
            return START_NOT_STICKY;
        }
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(
                new NotificationChannel(CHANNEL, "Android 17", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        PendingIntent stop = PendingIntent.getService(this, 1,
                new Intent(this, RuntimeService.class).setAction(ACTION_STOP),
                PendingIntent.FLAG_IMMUTABLE);
        Notification n = new Notification.Builder(this, CHANNEL)
                .setContentTitle("Android 17 is running")
                .setSmallIcon(android.R.drawable.stat_sys_upload_done)
                .setContentIntent(open)
                .addAction(new Notification.Action.Builder(null, "Log",
                        PendingIntent.getActivity(this, 2, new Intent(this, LogActivity.class),
                                PendingIntent.FLAG_IMMUTABLE)).build())
                .addAction(new Notification.Action.Builder(null, "Import file",
                        PendingIntent.getActivity(this, 3, new Intent(this, ImportActivity.class),
                                PendingIntent.FLAG_IMMUTABLE)).build())
                .addAction(new Notification.Action.Builder(null, "Stop", stop).build())
                .setOngoing(true)
                .build();
        startForeground(1, n);
        String a17 = MainActivity.Paths.a17(this).getAbsolutePath();
        if (battery == null) {
            battery = new BroadcastReceiver() {
                @Override public void onReceive(Context c, Intent i) { writeBattery(a17, i); }
            };
            Intent sticky = registerReceiver(battery, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (sticky != null) writeBattery(a17, sticky);
        }
        if (network == null) {
            // The phone's DNS servers for Android 17's name lookups (napexd's
            // nmode.NetService answers getaddrinfo with them), and what the
            // phone is connected with, for Android 17's own network
            // (nmode.NetAgent): on Wi-Fi, on mobile data or offline with it
            android.net.ConnectivityManager cm = getSystemService(android.net.ConnectivityManager.class);
            network = new android.net.ConnectivityManager.NetworkCallback() {
                @Override public void onLinkPropertiesChanged(android.net.Network n,
                        android.net.LinkProperties lp) {
                    links = lp;
                    writeDns(a17, lp);
                    writeNetwork(a17);
                }
                @Override public void onCapabilitiesChanged(android.net.Network n,
                        android.net.NetworkCapabilities nc) {
                    capabilities = nc;
                    writeNetwork(a17);
                }
                @Override public void onLost(android.net.Network n) {
                    links = null;
                    capabilities = null;
                    writeNetwork(a17);
                }
            };
            writeNetwork(a17);  // offline, until the phone says otherwise
            cm.registerDefaultNetworkCallback(network);
        }
        if (link == null) link = new PhoneLink(this);
        if (sensors == null) sensors = new PhoneSensors(this);
        if (updates == null) updates = new UpdateLink(this);
        if (!Native.running()) {
            String dir = a17;
            new Thread(() -> startAndroid(dir), "a17-start").start();
        }
        return START_STICKY;
    }

    private static final String KEYBOARD = "latinime.bin", GALLERY = "gallery.bin", GALLIUM = "gallium.bin";
    static final String FEATURES = "root/vendor/etc/permissions/native-unavailable-features.xml";
    // libEGL takes the driver from here with ro.egl.apex: the APEX has our libui,
    // which the driver asks for a buffer's layout, as PanVK does
    private static final String GL = "root/apex/com.google.cf.vulkan/lib64/egl/";
    private static final String NKEYS = "root/apex/com.android.hardware.keymint/lib64/libnkeys.so";
    private static final String HAL = "  [ -x \"$hal\" ] && \"$hal\" </dev/null";
    private static final String NGUARD_HAL = "root/apex/com.android.hardware.gatekeeper/lib64/libnguard.so";
    private static final String NGUARD = "root/system/lib64/libnguard.so";
    // (after this start of it, an older root's nzygote has it too)
    private static final String HAL_NKEYS =
            "  # the keys' lock and their closed memory (native/nkeys, native/nguard)\n"
            + "  k=; case $hal in *keymint-service*) k=" + NKEYS.substring(4)
            + ";; *gatekeeper-service*) k=" + NGUARD_HAL.substring(4) + ";; esac\n"
            + "  [ -f \"$k\" ] && k=\"env LD_PRELOAD=$k${LD_PRELOAD:+:$LD_PRELOAD}\" || k=\n"
            + "  [ -x \"$hal\" ] && $k \"$hal\" </dev/null";
    private static final String HAL_NKEYS_13 =  // v1.3
            "  # the keys' lock (native/nkeys)\n"
            + "  k=; case $hal in *keymint-service*) k=" + NKEYS.substring(4)
            + "; [ -f $k ] && k=\"env LD_PRELOAD=$k\" || k=;; esac\n"
            + "  [ -x \"$hal\" ] && $k \"$hal\" </dev/null";
    private static final String GUARD = "g=" + NGUARD.substring(4)
            + "; [ -f $g ] && g=\"env LD_PRELOAD=$g${LD_PRELOAD:+:$LD_PRELOAD}\" || g=\n$g ";
    // nboot: what Android's own SELinux policy lets apps do, and servicemanager going by it
    private static final String SERVICES = "\nservicemanager > ";
    private static final String NPOLICY =
            "\n# What Android's own SELinux policy lets apps do, and servicemanager going by it (npolicy/)\n"
            + "# (our graphics mapper gets the label of the image's own, which apps may use)\n"
            + "c=/vendor/etc/selinux/vendor_service_contexts\n"
            + "[ -f $c ] && ! grep -q \"^mapper/native \" $c && echo \"mapper/native u:object_r:hal_graphics_mapper_service:s0\" >> $c\n"
            + "mkdir -p /data/misc/nbox; rm -f /data/misc/nbox/policy\n"
            + "[ -x /system/bin/npolicy ] && npolicy \"\" /data/misc/nbox/policy\n"
            + "p=; [ -f /system/lib64/libnpolicy.so ] && p=\"env LD_PRELOAD=/system/lib64/libnpolicy.so${LD_PRELOAD:+:$LD_PRELOAD}\"\n"
            + "$p servicemanager > ";
    private static final String GATEKEEPER = "gatekeeperd /data/misc/gatekeeper </dev/null";
    private static final String PANVK = "root/apex/com.google.cf.vulkan/lib64/hw/vulkan.panvk.so";

    /**
     * Programs of native mode that ship with the app, newer than the imported
     * root's: copied over the root's copy before each start.
     */
    private void installUpdates(String dir) {
        String[][] files = {
            {"nbinder", "root/system/bin/nbinder"},
            // the composer HAL (it resends the last frame to a viewer that
            // reconnects, e.g. after the app was in the background)
            {"ncomposer", "root/system/bin/ncomposer"},
            // the property service (it reports sys.powerctl: Power off, Restart)
            {"nprops", "root/system/bin/nprops"},
            // the log (it has the sandboxed apps' own process numbers)
            {"nlogd", "root/system/bin/nlogd"},
            // what Android's own SELinux policy lets apps in a sandbox do (native/npolicy)
            {"npolicy", "root/system/bin/npolicy"},
            {"libnpolicy.so", "root/system/lib64/libnpolicy.so"},
            // our bionic (one build: libc, libdl, libm and the linker together)
            {"libc.so", "root/apex/com.android.runtime/lib64/bionic/libc.so"},
            {"libdl.so", "root/apex/com.android.runtime/lib64/bionic/libdl.so"},
            {"libm.so", "root/apex/com.android.runtime/lib64/bionic/libm.so"},
            {"linker64", "root/apex/com.android.runtime/bin/linker64"},
            // vold's stand-in (shared storage) and the codec store's (napexd)
            {"napexd.jar", "root/system/framework/napexd.jar"},
            // what SettingsPatch changes in the image's own apps
            {"patches.txt", SettingsPatch.LIST},
            // the launcher's double tap (native/launcher), which patches.txt adds
            {"launchertap.dex", SettingsPatch.PARTS + "launchertap.dex"},
            // hardware the image declares and native mode lacks (config/); Wi-Fi
            // isn't in it any more: napexd shows the phone's
            {"features.xml", FEATURES},
            // the sensors HAL, the phone's behind it (PhoneSensors); and that there is one
            {"nsensors", "root/system/bin/nsensors"},
            {"native-sensors.xml", "root/vendor/etc/vintf/manifest/native-sensors.xml"},
            // the keys' lock, loaded into KeyMint (native/nkeys; KeyVault has its secret)
            {"libnkeys.so", NKEYS},
            // and the memory of the others that handle keys, closed to apps (native/nguard)
            {"libnguard.so", NGUARD_HAL},
            {"libnguard.so", NGUARD},
            // video: PanVK's gralloc0 module (YUV buffers, else SurfaceFlinger
            // aborts on the first frame) and the libhardware that finds it
            {"gralloc.default.so", "root/apex/com.google.cf.vulkan/lib64/hw/gralloc.default.so"},
            {"libhardware.so", "root/apex/com.google.cf.vulkan/lib64/libhardware.so"},
            // the GPU driver (PanVK, Mesa's Vulkan for Mali on kbase). The image
            // only has SwiftShader, which draws on the CPU.
            {"vulkan.panvk.so", PANVK},
            // OpenGL ES by the same Mesa (Panfrost), in place of ANGLE on PanVK if
            // the Log screen's switch says so; and its check (gfx/nglwindow.c)
            {"egl.panfrost.so", GL + "libEGL_panfrost.so"},
            {"gles1.panfrost.so", GL + "libGLESv1_CM_panfrost.so"},
            {"gles2.panfrost.so", GL + "libGLESv2_panfrost.so"},
            {GALLIUM, GL + "libgallium_dri.so"},
            {"nglwindow", "root/data/local/tmp/nglwindow"},
            // whether OpenGL ES has the whole extension pack (gfx/nglaep.c)
            {"nglaep", "root/data/local/tmp/nglaep"},
            // the driver asks libui for a buffer's layout, else it refuses
            // SurfaceFlinger's buffers (native/gfx/libui.cpp)
            {"libui.so", "root/apex/com.google.cf.vulkan/lib64/libui.so"},
            // the graphics allocator (screen buffers from the phone's own)
            {"nalloc", "root/vendor/bin/nalloc"},
            // its other half, loaded by whatever draws: the same buffer layout
            {"mapper.native.so", "root/vendor/lib64/hw/mapper.native.so"},
            // themed (Material You) icons in Wallpaper & style (tools/themed-icons-overlay)
            {"themedicons.apk", "root/product/overlay/A17ThemedIcons/A17ThemedIcons.apk"},
            // and that page's sample of them (tools/camera-icon-overlay)
            {"cameraicon.apk", "root/product/overlay/A17CameraIcon/A17CameraIcon.apk"},
            // Quick Settings' clock beside a camera in the corner, not under it
            // (tools/shade-header-overlay)
            {"shadeheader.apk", "root/product/overlay/A17ShadeHeader/A17ShadeHeader.apk"},
            // Settings > System > System updates: opens this app's updater
            // (tools/update-app)
            {"sysupdate.apk", "root/system_ext/priv-app/A17Update/A17Update.apk"},
            // the keyboard: a fork of the image's own (native/keyboard), an APK
            // under another name so that the build compresses it
            {KEYBOARD, "root/product/app/LatinIME/LatinIME.apk"},
            // Gallery: the image's own with a new main screen and viewer (native/gallery)
            {GALLERY, "root/product/app/Gallery2/Gallery2.apk"},
            // sound: the audio HAL's tinyalsa, to naudio (the phone's speaker)
            {"libtinyalsav2.so", "root/apex/com.android.hardware.audio/lib64/libtinyalsav2.so"},
            // video: the phone's own decoders as Android 17's (native/nvideo, PhoneVideo)
            {"c2phone", "root/apex/com.android.media.swcodec/bin/c2phone"},
            // without the low latency and compressed streams it only simulates
            {"audiopolicy.xml", "root/vendor/etc/primary_audio_policy_configuration.xml"},
            // and its microphone pipe, which lost 13% of the sound (native/naudio/patch_nbaio.py)
            {"libnbaio_mono.so", "root/apex/com.android.hardware.audio/lib64/libnbaio_mono.so"},
            // A one-off check at start of MediaProvider's FUSE library on this
            // kernel (tools/fusetest); libfuse.so is MediaProvider's own.
            {"fusetest", "root/data/local/tmp/fusetest/fusetest"},
            // whether small textures arrive whole on the GPU (gfx/ngltest.c)
            {"ngltest", "root/data/local/tmp/ngltest"},
            // and multisampled drawing into a shared buffer, a WebView's way (gfx/nglms.c)
            {"nglms", "root/data/local/tmp/nglms"},
            {"libfuse.so", "root/data/local/tmp/fusetest/libfuse.so"},
        };
        // Newer ones than the app's (System updates)
        java.io.File updates = Updater.systemDir(this), started = new java.io.File(dir, STARTED);
        boolean had = updates.exists();
        boolean updated = SystemUpdate.begin(updates, Updater.code(this), started.exists());
        boolean back = had && !updated;  // to the app's own parts: whatever is in place
        started.delete();
        Updater.restart = false;
        if (Updater.state == Updater.State.RESTART) Updater.state = Updater.State.IDLE;
        // not in priv-app until v1.1: Google Play services' page came first
        java.io.File page = new java.io.File(dir, "root/system_ext/app/A17Update");
        if (page.exists()) {
            try {
                RootBuilder.deleteTree(page);  // (with what ART compiled of it)
            } catch (java.io.IOException e) {
                android.util.Log.e("a17", "can't remove " + page, e);
            }
        }
        // v0.67 had the keyboard's look as an overlay
        java.io.File overlay = new java.io.File(dir, "root/product/overlay/A17Keyboard");
        new java.io.File(overlay, "A17Keyboard.apk").delete();
        overlay.delete();
        for (String[] f : files) {
            java.io.File dst = new java.io.File(dir, f[1]);
            java.io.File tmp = new java.io.File(dir, f[1] + ".new");
            if (dst.getParentFile().mkdirs()) {
                dst.getParentFile().setReadable(true, false);
                dst.getParentFile().setExecutable(true, false);
            }
            // ART compiles no app whose APK others can't read
            if (f[0].endsWith(".bin")) dst.setReadable(true, false);
            java.io.File part = updated ? SystemUpdate.part(updates, f[0]) : null;
            try (java.io.InputStream in = part != null ? new java.io.FileInputStream(part) : getAssets().open(f[0]);
                 java.io.OutputStream out = f[0].endsWith(".bin") && !back && isCurrent(dst, in.available(), updates)
                         ? null : new java.io.FileOutputStream(tmp)) {
                if (out == null) continue;
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            } catch (java.io.IOException e) {
                android.util.Log.e("a17", "can't install " + f[0], e);
                tmp.delete();
                continue;
            }
            if (f[0].endsWith(".bin")) {
                if (same(tmp, dst)) {
                    tmp.delete();
                    continue;
                }
            }
            tmp.setExecutable(true, false);
            if (f[0].endsWith(".bin")) tmp.setReadable(true, false);
            if (!tmp.renameTo(dst)) android.util.Log.e("a17", "can't replace " + dst);
        }
    }

    private static boolean same(java.io.File a, java.io.File b) {
        if (a.length() != b.length()) return false;
        try (java.io.DataInputStream x = new java.io.DataInputStream(new java.io.FileInputStream(a));
             java.io.DataInputStream y = new java.io.DataInputStream(new java.io.FileInputStream(b))) {
            byte[] p = new byte[1 << 16], q = new byte[1 << 16];
            for (long left = a.length(); left > 0; left -= p.length) {
                int n = (int) Math.min(left, p.length);
                x.readFully(p, 0, n);
                y.readFully(q, 0, n);
                if (!java.util.Arrays.equals(p, q)) return false;
            }
            return true;
        } catch (java.io.IOException e) {
            return false;
        }
    }

    /** Installed by this version of the app, or update, already (large, and Android 17 scans a changed APK). */
    private boolean isCurrent(java.io.File file, long length, java.io.File updates) {
        try {
            return file.length() == length && file.lastModified() > Math.max(SystemUpdate.time(updates),
                    getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime);
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return false;
        }
    }

    /**
     * On a phone /storage/emulated/0 is /data/media/0 (through MediaProvider's
     * FUSE): one set of files. Older roots made them two folders, so Files saw
     * one and MediaProvider (and imports) the other. The real folder is
     * /storage/emulated/0 (apps resolve paths and expect them there; the
     * storage provider refuses anything else) and /data/media/0 links to it.
     */
    private static void linkSharedStorage(String dir) {
        java.io.File media = new java.io.File(dir, "root/data/media/0");
        java.io.File user = new java.io.File(dir, "root/storage/emulated/0");
        java.nio.file.Path mp = media.toPath(), up = user.toPath();
        // and where /sdcard leads (on a phone, a mount of vold's)
        java.nio.file.Path card = new java.io.File(dir, "root/storage/self/primary").toPath();
        try {
            if (!java.nio.file.Files.exists(card, java.nio.file.LinkOption.NOFOLLOW_LINKS)) {
                java.nio.file.Files.createDirectories(card.getParent());
                java.nio.file.Files.createSymbolicLink(card, java.nio.file.Paths.get("../emulated/0"));
            }
        } catch (Exception e) {
            android.util.Log.e("a17", "/sdcard", e);
        }
        try {
            if (java.nio.file.Files.isSymbolicLink(mp)) return;  // done already
            if (java.nio.file.Files.isSymbolicLink(up)) {
                // v0.27 linked the other way round: swap
                java.nio.file.Files.delete(up);
                if (media.isDirectory() && !media.renameTo(user)) {
                    android.util.Log.e("a17", "can't move " + media);
                    return;
                }
            } else if (media.isDirectory()) {
                user.mkdirs();
                mergeInto(media, user);
                java.io.File rest = new java.io.File(user, ".old-data-media-0");
                if (!media.delete() && !media.renameTo(rest)) {
                    android.util.Log.e("a17", "can't replace " + media);
                    return;
                }
            }
            user.mkdirs();
            media.getParentFile().mkdirs();
            java.nio.file.Files.createSymbolicLink(mp, java.nio.file.Paths.get("../../storage/emulated/0"));
        } catch (Exception e) {
            android.util.Log.e("a17", "shared storage link", e);
        }
    }

    // Moves what `from` holds into `to`, one level of folders deep; what both
    // have stays in `from`.
    private static void mergeInto(java.io.File from, java.io.File to) {
        java.io.File[] items = from.listFiles();
        if (items == null) return;
        for (java.io.File item : items) {
            java.io.File t = new java.io.File(to, item.getName());
            if (!t.exists()) {
                item.renameTo(t);
            } else if (item.isDirectory() && t.isDirectory()) {
                java.io.File[] inner = item.listFiles();
                if (inner != null) {
                    for (java.io.File i : inner) {
                        java.io.File ti = new java.io.File(t, i.getName());
                        if (!ti.exists()) i.renameTo(ti);
                    }
                }
            }
        }
    }

    private BroadcastReceiver battery;
    private PhoneLink link;
    private PhoneSensors sensors;
    private UpdateLink updates;

    private android.net.ConnectivityManager.NetworkCallback network;
    private android.net.LinkProperties links;
    private android.net.NetworkCapabilities capabilities;
    private String written;

    private static final String NET_AGENT =
            "# Android 17's network, as the phone's (nmode.NetAgent); it ends with system_server\n"
            + "while :; do CLASSPATH=/system/framework/napexd.jar app_process64 /system/bin nmode.NetAgent; sleep 5; done \\\n"
            + "    </dev/null >/dev/null 2>&1 &\n";

    private static final String COMPOSER = "ncomposer </dev/null >/dev/null 2>&1 &\n";
    private static final String SENSORS = "# The phone's sensors (SensorService waits for them)\n"
            + "while :; do nsensors; sleep 1; done </dev/null >/dev/null 2>&1 &\n";
    private static final String STUBS = "CLASSPATH=/system/framework/napexd.jar app_process64 /system/bin nmode.StubService";
    private static final String NET_SERVICE_ONCE =
            "\nCLASSPATH=/system/framework/napexd.jar app_process64 /system/bin nmode.NetService \\\n";
    private static final String NET_SERVICE_RUN =
            "while :; do CLASSPATH=/system/framework/napexd.jar app_process64 /system/bin nmode.NetService; sleep 1; done \\\n";
    private static final String NET_SERVICE =
            "# fwmarkd and dnsproxyd: netd's sockets every app's connect() and\n"
            + "# getaddrinfo() use (nmode.NetService, napexd.jar)\n"
            + NET_SERVICE_RUN
            + "    </dev/null >/dev/null 2>&1 &\n";

    // media.extractor and media.swcodec (their seccomp filters are skipped by
    // libc: they allow only the binder driver's system calls)
    private static final String EXTRACTOR =
            "mediaextractor </dev/null >/dev/null 2>&1 &\n"
            + "/apex/com.android.media.swcodec/bin/mediaswcodec </dev/null >/dev/null 2>&1 &\n";
    // Android 17 waits for the two codec services for ever, so they are started
    // again as init does. The phone's own decoders: native/nvideo, PhoneVideo.
    private static final String SWCODEC = "\n/apex/com.android.media.swcodec/bin/mediaswcodec </dev/null >/dev/null 2>&1 &\n";
    private static final String CODECS =
            "\nwhile :; do /apex/com.android.media.swcodec/bin/mediaswcodec; sleep 1; done </dev/null >/dev/null 2>&1 &\n"
            + "[ -f /vendor/etc/c2phone.conf ] && { while :; do /apex/com.android.media.swcodec/bin/c2phone; sleep 1; done"
            + " </dev/null >/dev/null 2>&1 & }\n";

    // keystore2 runs as the user keystore, as init has it: PackageManager tells
    // only keystore which app asks for a key (an attestation has that), and
    // refused root. Every such key failed, after a second of retries.
    private static final String KEYSTORE = "keystore2 /data/misc/keystore </dev/null";
    private static final String KEYSTORE_USER =
            "k=; [ -x /system/xbin/su ] && k=\"/system/xbin/su keystore,keystore,readproc,log\"\n"
            + "$k /system/bin/";

    private static final String MEDIA_SERVICES =
            "# media.player, media.metrics, media.camera\n"
            + EXTRACTOR
            + "mediaserver </dev/null >/dev/null 2>&1 &\n"
            + "mediametrics </dev/null >/dev/null 2>&1 &\n"
            + "cameraserver </dev/null >/dev/null 2>&1 &\n";

    // The image's apps come without compiled code, and setup only verifies
    // them: SystemUI, the launcher and the rest ran in ART's interpreter after
    // every start, until its JIT caught up; an app one installs is only verified
    // too. ART Service compiles them once, in the background; a program uses it
    // from its next start.
    private static final String DEXOPT =
            "# The system's apps, compiled once, and the user's (ART Service; /data/local/tmp/dexopt.log)\n"
            + "(until [ \"$(getprop sys.boot_completed)\" = 1 ]; do sleep 2; done\n"
            + "touch /data/local/tmp/nstarted\n"  // STARTED
            + "pm list features >/data/local/tmp/features.list\n"  // AppNeeds
            // v0.50 switched window blur off: on again, once
            + "b=/data/local/tmp/blur.done\n"
            + "[ ! -e $b ] || { settings put global disable_window_blurs 0 && rm $b; }\n"
            // the image's name, kept from the first start
            + "[ \"$(settings get global device_name)\" != \"Cuttlefish arm64 phone 64-bit only\" ] ||\n"
            + "  settings put global device_name \"$(getprop ro.product.model)\"\n"
            // the image's "Stay awake" while charging (a developer option), off once:
            // its screen timeout didn't run then
            + "s=/data/local/tmp/stayon.done\n"
            + "[ -e $s ] || { settings put global stay_on_while_plugged_in 0 && touch $s; }\n"
            + "sleep 40\n"
            // textures written by the CPU (what the property below turns off) or the GPU
            + "(cd /; t=/data/local/tmp/ngltest; $t 'GPU copies'\n"
            + "export ANGLE_FEATURE_OVERRIDES_DISABLED=none\n"
            + "export ANGLE_FEATURE_OVERRIDES_ENABLED=supportsHostImageCopy\n"
            + "$t 'CPU writes') >/data/local/tmp/ngltest.log 2>&1\n"
            // multisampled drawing as the apps have it, and by the driver (it may crash)
            + "(cd /; t=/data/local/tmp/nglms; $t 'As apps have it'\n"
            + "export ANGLE_FEATURE_OVERRIDES_DISABLED=supportsHostImageCopy\n"
            + "$t 'By the driver'; echo \"By the driver: ended with $?\")"
            + " >/data/local/tmp/nglms.log 2>&1\n"
            // A line per app and its APK as it was: one that changed is compiled again
            + "rm -f /data/local/tmp/dexopt.done; d=/data/local/tmp/dexopt.list; touch $d\n"
            + "compile() {\n"
            + "  a=$(pm path $1 | head -n 1); a=${a#package:}; [ -n \"$a\" ] || return\n"
            + "  k=\"$1 $(stat -c '%n %s %Y' $a)\"; grep -qxF \"$k\" $d && return\n"
            + "  r=$(cmd package compile -m ${2:-speed} -p PRIORITY_BACKGROUND -f $1 2>&1)\n"
            + "  echo \"$(date) $1: $r\"\n"
            + "  case \"$r\" in *Success*) grep -v \"^$1 \" $d >$d.new; echo \"$k\" >>$d.new; mv $d.new $d;; esac\n"
            + "}\n"
            + "for p in com.android.systemui com.android.launcher3 com.android.settings \\\n"
            + "    com.android.inputmethod.latin com.android.gallery3d com.android.documentsui \\\n"
            + "    com.android.providers.media.module com.android.permissioncontroller \\\n"
            + "    com.android.packageinstaller com.android.intentresolver com.android.wallpaper; do\n"
            + "  compile $p\n"
            + "done\n"
            // Google's, if added (GoogleApps): huge, so only what gets used
            + "for p in com.google.android.gms com.android.vending; do compile $p speed-profile; done\n"
            // the user's own apps, and later those installed or updated meanwhile
            + "was=none\n"
            + "while :; do\n"
            + "  now=$(pm list packages -3 -f)\n"
            + "  if [ \"$now\" != \"$was\" ]; then\n"
            + "    for p in $(pm list packages -3); do compile ${p#package:}; done\n"
            + "    [ \"$was\" != none ] || for p in com.android.contacts com.android.dialer com.android.messaging \\\n"
            + "        com.android.deskclock com.android.calendar com.android.camera2 com.android.photopicker \\\n"
            + "        com.android.webview com.android.phone com.android.quicksearchbox \\\n"
            + "        com.android.settings.intelligence com.android.providers.contacts; do\n"
            + "      compile $p\n"
            + "    done\n"
            + "    was=$now; echo \"$(date) done\"\n"
            + "  fi\n"
            + "  sleep 300\n"
            + "done) </dev/null >>/data/local/tmp/dexopt.log 2>&1 &\n";

    // SurfaceFlinger and zygote restart when they end, as init restarts them
    // (native/tools/mini_root.py has the same lines): with SurfaceFlinger gone,
    // system_server waits for it forever and its watchdog kills it.
    private static final String DEXOPT_BEGIN = "# The system's apps, compiled once";
    private static final String DEXOPT_END = ">>/data/local/tmp/dexopt.log 2>&1 &\n";
    // OpenGL ES by Panfrost. Everything on the screen needs it, so nzygote tries
    // it before SurfaceFlinger, and if that or the start fails asks the app for
    // another start, without it (startAndroid finds the file).
    private static final String GL_FAILED = "root/data/local/tmp/npanfrost.failed";
    private static final String GL_BEGIN = "# OpenGL ES by Panfrost";
    private static final String GL_END = "# (end of Panfrost)\n";
    private static final String GL_CHECK =
            GL_BEGIN + " (the app's switch), or by ANGLE again if that doesn't work\n"
            + "gl=$(getprop ro.egl.apex) gllog=/data/local/tmp/panfrost.log\n"
            + "nogl() {\n"
            + "  echo \"$(date) $1: back to ANGLE\" >>$gllog\n"
            + "  touch /data/local/tmp/npanfrost.failed\n"
            + "  setprop sys.powerctl reboot,panfrost\n"
            + "  sleep 60\n"
            + "}\n"
            + "if [ -n \"$gl\" ]; then\n"
            + "  timeout 30 /data/local/tmp/nglwindow >$gllog 2>&1 || nogl \"the check failed ($?)\"\n"
            + "  (sleep 180; [ \"$(getprop sys.boot_completed)\" = 1 ] ||\n"
            + "    nogl \"Android 17 didn't start in 3 minutes\") </dev/null >/dev/null 2>&1 &\n"
            + "fi\n"
            // lists android.hardware.opengles.aep, if it's so, before system_server reads
            + "timeout 20 /data/local/tmp/nglaep /vendor/etc/permissions/native-aep.xml"
            + " </dev/null >/data/local/tmp/aep.log 2>&1\n"
            + GL_END;
    private static final String SF_RUN = "  surfaceflinger </dev/null >/dev/null 2>&1\n";
    private static final String SF_COUNT =
            "  [ -z \"$gl\" ] || { n=$((n + 1)); [ $n -lt 3 ] || nogl \"SurfaceFlinger ended $n times\"; }\n";
    private static final String AUDIOSERVER = "audioserver </dev/null >/dev/null 2>&1 &\n";
    private static final String SURFACEFLINGER = "surfaceflinger </dev/null >/dev/null 2>&1 &\n";
    private static final String SURFACEFLINGER_BEGIN =
            "# SurfaceFlinger restarts when it ends, and zygote with it, as init does\n";
    private static final String SURFACEFLINGER_RESTART =
            SURFACEFLINGER_BEGIN
            + "# (surfaceflinger.rc: onrestart restart zygote): system_server and the apps\n"
            + "# hold the old one's layers, and system_server waits for it forever (its\n"
            + "# watchdog kills it after a minute, PowerManagerService blocked). Zygote's\n"
            + "# children (system_server, the apps) go; zygote follows system_server and\n"
            + "# comes back (below).\n"
            + "(while true; do\n"
            + "  surfaceflinger </dev/null >/dev/null 2>&1\n"
            + "  z=$(cat /dev/socket/.zygote 2>/dev/null)\n"
            + "  [ -n \"$z\" ] && for f in $(grep -lx \"PPid:[[:space:]]*$z\" /proc/[0-9]*/status 2>/dev/null); do\n"
            + "    f=${f%/status}; kill -9 ${f#/proc/}\n"
            + "  done\n"
            + "  sleep 1\n"
            + "done) &\n";
    private static final String ZYGOTE =
            "exec nsocket zygote:stream:0660 usap_pool_primary:stream:0660 -- \\\n"
            + "    /system/bin/app_process64 -Xzygote /system/bin --zygote --start-system-server \\\n"
            + "    --socket-name=zygote </dev/null >/dev/null 2>&1\n";
    private static final String ZYGOTE_RESTART =
            "# Zygote restarts when it ends (it follows system_server: the watchdog, a\n"
            + "# crash, SurfaceFlinger's restart above), as init restarts it. Its pid is for\n"
            + "# SurfaceFlinger's restart.\n"
            + "while true; do\n"
            + "  nsocket zygote:stream:0660 usap_pool_primary:stream:0660 -- \\\n"
            + "      /system/bin/app_process64 -Xzygote /system/bin --zygote --start-system-server \\\n"
            + "      --socket-name=zygote </dev/null >/dev/null 2>&1 &\n"
            + "  echo $! >/dev/socket/.zygote\n"
            + "  wait $!\n"
            + "  sleep 1\n"
            + "done\n";

    /** What the phone is connected with, for nmode.NetAgent (its file says how). */
    private synchronized void writeNetwork(String dir) {
        android.net.NetworkCapabilities nc = capabilities;
        String transport = nc == null ? "none"
                : nc.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI) ? "wifi"
                : nc.hasTransport(android.net.NetworkCapabilities.TRANSPORT_CELLULAR) ? "cellular" : "ethernet";
        StringBuilder sb = new StringBuilder(transport).append('\n').append(nc != null
                && nc.hasCapability(android.net.NetworkCapabilities.NET_CAPABILITY_NOT_METERED)
                ? "unmetered\n" : "metered\n");
        // bars, from the signal strength (which changes all the time)
        if (transport.equals("wifi")) {
            int rssi = nc.getSignalStrength();
            sb.append("signal=").append(rssi == android.net.NetworkCapabilities.SIGNAL_STRENGTH_UNSPECIFIED || rssi >= -55
                    ? 4 : rssi >= -66 ? 3 : rssi >= -77 ? 2 : rssi >= -88 ? 1 : 0).append('\n');
        }
        if (nc != null && links != null)
            for (java.net.InetAddress a : links.getDnsServers()) sb.append(a.getHostAddress()).append('\n');
        if (sb.toString().equals(written) && new java.io.File(dir, "root/data/local/tmp/nnet").exists()) return;
        java.io.File f = new java.io.File(dir, "root/data/local/tmp/nnet");
        java.io.File tmp = new java.io.File(dir, "root/data/local/tmp/nnet.new");
        if (!f.getParentFile().isDirectory()) return;
        try {
            java.nio.file.Files.write(tmp.toPath(), sb.toString().getBytes());
            if (tmp.renameTo(f)) written = sb.toString();
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't write the network", e);
        }
    }

    /** The graphics driver's settings are for every app to read, as on any phone whose driver is Mesa. */
    private static void labelDriverProps(String dir) {
        java.nio.file.Path f = java.nio.file.Paths.get(dir, "root/vendor/etc/selinux/vendor_property_contexts");
        try {
            String s = new String(java.nio.file.Files.readAllBytes(f));
            if (!s.contains("\nvendor.mesa. "))
                java.nio.file.Files.write(f, (s + "\nvendor.mesa. u:object_r:debug_prop:s0\n").getBytes());
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't label the driver's settings", e);
        }
    }

    private static void writeDns(String dir, android.net.LinkProperties lp) {
        StringBuilder sb = new StringBuilder();
        for (java.net.InetAddress a : lp.getDnsServers()) sb.append(a.getHostAddress()).append('\n');
        java.io.File f = new java.io.File(dir, "root/data/local/tmp/ndns");
        java.io.File tmp = new java.io.File(dir, "root/data/local/tmp/ndns.new");
        try {
            java.nio.file.Files.write(tmp.toPath(), sb.toString().getBytes());
            tmp.renameTo(f);
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't write DNS servers", e);
        }
    }

    /**
     * The phone's battery for Android 17's battery HAL (napexd's nmode.Health),
     * in BatteryManager's own numbers.
     */
    private void writeBattery(String dir, Intent i) {
        BatteryManager bm = getSystemService(BatteryManager.class);
        int scale = i.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        int level = i.getIntExtra(BatteryManager.EXTRA_LEVEL, 50);
        String s = "level=" + (scale > 0 ? level * 100 / scale : level)
                + "\nstatus=" + i.getIntExtra(BatteryManager.EXTRA_STATUS, 1)
                + "\nhealth=" + i.getIntExtra(BatteryManager.EXTRA_HEALTH, 2)
                + "\nplugged=" + i.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0)
                + "\npresent=" + (i.getBooleanExtra(BatteryManager.EXTRA_PRESENT, true) ? 1 : 0)
                + "\nvoltage=" + i.getIntExtra(BatteryManager.EXTRA_VOLTAGE, 3800)
                + "\ntemperature=" + i.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 250)
                + "\ncurrent_now=" + bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW)
                + "\ncurrent_average=" + bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_AVERAGE)
                + "\ncharge_counter=" + bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CHARGE_COUNTER)
                + "\n";
        java.io.File dst = new java.io.File(dir, "root/data/local/tmp/nbattery");
        java.io.File tmp = new java.io.File(dir, "root/data/local/tmp/nbattery.new");
        if (!dst.getParentFile().isDirectory()) return;
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(tmp)) {
            out.write(s.getBytes());
        } catch (java.io.IOException e) {
            return;
        }
        tmp.setReadable(true, false);
        tmp.renameTo(dst);
    }

    /**
     * Older roots' nzygote starts the image's battery HAL (cuttlefish's, a fixed
     * 85%, always charging); napexd serves the phone's battery in its place.
     * Returns whether it starts nsensors.
     */
    private static boolean patchNzygote(String dir) {
        java.io.File f = new java.io.File(dir, "root/system/bin/nzygote");
        String line = "    /apex/com.google.cf.health/bin/hw/android.hardware.health-service.cuttlefish \\\n";
        // mediaserver (media.player: MediaProvider's scanner waits for it
        // forever), its metrics, and the camera service (no cameras yet).
        String audio = "audioserver </dev/null";
        String media = MEDIA_SERVICES + audio;
        try {
            String s = new String(java.nio.file.Files.readAllBytes(f.toPath()));
            String t = s.replace(line, "");
            // the vibrator and the backlight: napexd's nmode.PhoneHals
            for (String hal : new String[] {
                    "com.android.hardware.vibrator/bin/hw/android.hardware.vibrator-service.example",
                    "com.google.cf.light/bin/hw/android.hardware.light-service.cuttlefish"})
                t = t.replace("    /apex/" + hal + " \\\n", "");
            if (!t.contains("mediaserver </dev/null")) t = t.replace(audio, media);
            if (!t.contains("mediaextractor </dev/null"))
                t = t.replace("mediaserver </dev/null", EXTRACTOR + "mediaserver </dev/null");
            t = t.replace(SWCODEC, CODECS);
            if (!t.contains("nmode.NetService")) t = t.replace(STUBS, NET_SERVICE + STUBS);
            t = t.replace(HAL_NKEYS_13, HAL).replace(HAL, HAL_NKEYS);
            if (!t.contains(KEYSTORE_USER)) t = t.replace("\n" + KEYSTORE, "\n" + KEYSTORE_USER + KEYSTORE);
            for (String s1 : new String[] {"$k /system/bin/" + KEYSTORE, GATEKEEPER})
                t = t.replace("\n" + s1, "\n" + GUARD + s1);
            t = t.replace(NET_SERVICE_ONCE, "\n" + NET_SERVICE_RUN);  // until v0.64
            if (!t.contains("do nsensors;")) t = t.replace(COMPOSER, COMPOSER + SENSORS);
            if (!t.contains("nmode.NetAgent")) t = t.replace(STUBS, NET_AGENT + STUBS);
            if (!t.contains("/dev/socket/.zygote") && t.contains(SURFACEFLINGER) && t.contains(ZYGOTE))
                t = t.replace(SURFACEFLINGER, SURFACEFLINGER_RESTART).replace(ZYGOTE, ZYGOTE_RESTART);
            int a = t.indexOf(GL_BEGIN), b = a < 0 ? -1 : t.indexOf(GL_END, a);
            if (b >= 0) t = t.substring(0, a) + t.substring(b + GL_END.length());
            t = t.replace(SF_COUNT, "").replace(SF_RUN, SF_RUN + SF_COUNT);
            t = t.replace(SURFACEFLINGER_BEGIN, GL_CHECK + SURFACEFLINGER_BEGIN);
            // v0.49's block, or an older version of it, goes first
            int from = t.indexOf(DEXOPT_BEGIN);
            int to = from < 0 ? -1 : t.indexOf(DEXOPT_END, from);
            if (to >= 0) t = t.substring(0, from) + t.substring(to + DEXOPT_END.length());
            t = t.replace(AUDIOSERVER, AUDIOSERVER + DEXOPT);
            if (!t.equals(s)) java.nio.file.Files.write(f.toPath(), t.getBytes());
            return t.contains("do nsensors;") && new java.io.File(dir, "root/system/bin/nsensors").canExecute();
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't update nzygote", e);
            return false;
        }
    }

    private static void patchNboot(String dir) {
        java.io.File f = new java.io.File(dir, "root/system/bin/nboot");
        try {
            String s = new String(java.nio.file.Files.readAllBytes(f.toPath()));
            String t = s.replace(SERVICES, NPOLICY);
            if (!t.equals(s)) java.nio.file.Files.write(f.toPath(), t.getBytes());
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't update nboot", e);
        }
    }

    /** Test apps of the image that are of no use here (PackageManager forgets them at boot). */
    private static void removeTestApps(String dir) {
        for (String f : new String[] {
                // Thread (smart home radio) demo; there is no such radio
                "system_ext/priv-app/ThreadNetworkDemoApp/ThreadNetworkDemoApp.apk",
                "system_ext/priv-app/ThreadNetworkDemoApp",
                "system_ext/etc/permissions/privapp-permissions-com.android.threadnetwork.demoapp.xml",
                // "WebView Browser Tester" (org.chromium.webview_shell), not WebView itself
                "product/app/Browser2/Browser2.apk",
                "product/app/Browser2"}) {
            new java.io.File(dir, "root/" + f).delete();
        }
    }

    static final String ACTION_POWER_OFF = "io.github.harryl0l.a17.POWER_OFF";
    /** The refresh rate Android 17 was started with (MainActivity asks the phone for it), or 0. */
    static volatile int rate;
    private volatile boolean watching;

    private static void phone(java.util.List<String> props, String name, String value) {
        if (value != null && !value.isEmpty() && !value.equals(android.os.Build.UNKNOWN))
            props.add(name + "=" + value);
    }

    /** Google's apps, added or removed before a start if the user asked for it (GoogleAppsActivity). */
    private void googleApps(String dir) {
        try {
            if (new GoogleApps(new java.io.File(dir)).beforeStart()) android.util.Log.i("a17", "Google apps changed");
        } catch (java.io.IOException | RuntimeException e) {
            android.util.Log.e("a17", "Google apps", e);
            new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> android.widget.Toast.makeText(
                    this, "Google apps: " + e.getMessage(), android.widget.Toast.LENGTH_LONG).show());
        }
    }

    private static String phoneProp(String name) {
        try {
            Process p = new ProcessBuilder("/system/bin/getprop", name).start();
            try (java.io.BufferedReader r = new java.io.BufferedReader(
                    new java.io.InputStreamReader(p.getInputStream()))) {
                String v = r.readLine();
                return v == null ? "" : v.trim();
            }
        } catch (java.io.IOException e) {
            return "";
        }
    }

    /**
     * The build's name: this app's own for this phone (a17_RMX3031), neither the
     * image's (Google's virtual phone) nor the phone maker's. What it is made of
     * stays said: AOSP's build ID and number, a userdebug build with test keys,
     * and the partitions' own fingerprints (ro.system.build.fingerprint, ...).
     */
    private void ourBuild(String dir, java.util.List<String> props) {
        java.util.Map<String, String> is = new java.util.HashMap<>();
        try {
            for (String l : java.nio.file.Files.readAllLines(
                    new java.io.File(dir, "root/system/build.prop").toPath())) {
                int eq = l.indexOf('=');
                if (eq > 0) is.putIfAbsent(l.substring(0, eq), l.substring(eq + 1).trim());
            }
        } catch (java.io.IOException | RuntimeException e) {
            android.util.Log.w("a17", "build.prop", e);
        }
        String release = is.get("ro.build.version.release"), id = is.get("ro.build.id"),
                number = is.get("ro.build.version.incremental"), type = is.get("ro.build.type"),
                tags = is.get("ro.build.tags");
        if (release == null || id == null || number == null || type == null || tags == null) return;
        // With Google's apps it is another build; PackageManager gives the system's
        // apps their rights when the name changes.
        if (new GoogleApps(new java.io.File(dir)).installed()) {
            number += ".gapps";
            props.add("ro.build.version.incremental=" + number);
        }
        String name = "a17_" + android.os.Build.MODEL.replaceAll("[^A-Za-z0-9_]+", "_");
        props.add("ro.product.name=" + name);
        props.add("ro.build.flavor=" + name + "-" + type);
        props.add("ro.build.description=" + name + "-" + type + " " + release + " " + id + " " + number
                + " " + tags);
        props.add("ro.build.display.id=" + name + " " + Updater.version(this) + " (" + id + ")");
        props.add("ro.build.fingerprint=a17/" + name + "/" + android.os.Build.DEVICE + ":" + release + "/"
                + id + "/" + number + ":" + type + "/" + tags);
    }

    private void startAndroid(String dir) {
        googleApps(dir);
        installUpdates(dir);
        Sandbox.begin(this);
        // v0.47's boot animation; the image has none, only the built-in logo
        new java.io.File(dir, "root/product/media/bootanimation.zip").delete();
        LogSaver.trim(LogTail.file(this));
        removeTestApps(dir);
        patchNboot(dir);
        PhoneSensors.install(this, dir, patchNzygote(dir));
        PhoneVideo.install(this, dir);
        labelDriverProps(dir);
        SettingsPatch.apply(dir);
        linkSharedStorage(dir);
        repairAppDataOwners(dir);
        new java.io.File(dir, POWERCTL).delete();
        new java.io.File(dir, UPDATE).delete();
        java.util.List<String> props = MainActivity.Paths.screenProps(this);
        props.add("ro.input.video_enabled=false");
        // Material 3 Expressive: its aconfig flag is on in this image, but
        // Settings' Compose pages ask only this property (SpaEnvironment), and
        // SettingsThemeHelper (Settings, SystemUI, Launcher3) asks it first.
        props.add("is_expressive_design_enabled=true");
        // A key's attestation: by KeyMint's own key if the provisioning server has
        // none. The image takes only the server's (Google's for tests). KeyMint is
        // software here, and its certificates say so.
        props.add("remote_provisioning.tee.rkp_only=0");
        // PanVK's debug build and libui log several errors a frame in every
        // process that draws: silent (liblog drops them before writing).
        props.add("log.tag.PANVKANB=S");
        // nprops' default is SwiftShader (vulkan.pastel.so)
        if (new java.io.File(dir, PANVK).exists()) props.add("ro.hardware.vulkan=panvk");
        props.add("log.tag.Fence=S");
        // PanVK (its PANVK_DEBUG): no AFBC, the GPU's texture compression, unless
        // switched on. Icons had stray squares beside them, the size of AFBC's
        // blocks; ANGLE's host image copy turned out to make such squares (v0.70).
        if (!LogActivity.compression(this)) props.add("debug.mesa.panvk.debug=noafbc");
        // OpenGL ES by Panfrost instead of ANGLE (nzygote checks it: GL_CHECK)
        if (new java.io.File(dir, GL_FAILED).delete()) {
            LogActivity.panfrostFailed(this);
            new android.os.Handler(android.os.Looper.getMainLooper()).post(() ->
                    android.widget.Toast.makeText(this, "Panfrost OpenGL didn't work here. Starting with ANGLE"
                            + " again; the log says why.", android.widget.Toast.LENGTH_LONG).show());
        }
        if (LogActivity.panfrost(this) && new java.io.File(dir, GL + "libgallium_dri.so").exists()) {
            props.add("ro.hardware.egl=panfrost");
            props.add("ro.egl.apex=com.google.cf.vulkan");
            props.add("ro.opengles.version=196609");  // 3.1
        } else {
            // ANGLE's depends on PanVK: what the last start found (nglaep), nprops says 3.2
            boolean es32 = false;
            for (String l : LogTail.lines(new java.io.File(dir, "root/data/local/tmp/aep.log"), 4096))
                es32 |= l.startsWith("GL: ANGLE") && l.contains("OpenGL ES 3.2");
            props.add("ro.opengles.version=" + (es32 ? 196610 : 196609));
        }
        // ANGLE wrote textures in place with the CPU (VK_EXT_host_image_copy).
        // The small masks that cut out icons and digits, in textures used again
        // and again, had wrong 16x16 squares on the Mali (PanVK's tiles), most
        // likely from that (ngltest.log tells). Now the GPU copies them from a buffer.
        props.add("debug.angle.feature_overrides_disabled=supportsHostImageCopy");
        // The apps' own drawing (HWUI) on Vulkan itself instead of through ANGLE
        if (LogActivity.vulkan(this)) props.add("debug.hwui.renderer=skiavk");
        boolean fast = LogActivity.highRate(this) && LogActivity.fastMode(this) != null;
        rate = fast ? 120 : 60;
        props.add("native.display.fps=" + rate);
        // How long before its vsync a frame is started. AOSP's defaults leave
        // an app one frame (16.6 ms) for its part; here a frame takes 20-50 ms
        // now and then, and each such one was dropped. With 30 ms the app
        // starts earlier and a slow frame still makes it, for one frame more
        // between touch and picture. SurfaceFlinger's own part stays.
        // Four screen buffers instead of three: with zero copy the phone holds
        // two (the one on its screen and the next), and one is on its way.
        props.add("ro.surface_flinger.max_frame_buffer_acquired_buffers=4");
        props.add("debug.sf.use_phase_offsets_as_durations=1");
        for (String when : new String[] {"late", "early", "earlyGl"}) {
            props.add("debug.sf." + when + ".app.duration=30000000");
            props.add("debug.sf." + when + ".sf.duration=15600000");
        }
        // compiling apps in the background: on the four small cores only
        props.add("dalvik.vm.background-dex2oat-cpu-set=0,1,2,3");
        props.add("dalvik.vm.background-dex2oat-threads=4");
        // The phone Android 17 runs on, instead of the image's virtual one: what
        // the phone itself says. The build is ours, and says so (ourBuild).
        phone(props, "ro.product.brand", android.os.Build.BRAND);
        phone(props, "ro.product.manufacturer", android.os.Build.MANUFACTURER);
        phone(props, "ro.product.model", android.os.Build.MODEL);
        phone(props, "ro.product.device", android.os.Build.DEVICE);
        if (android.os.Build.VERSION.SDK_INT >= 31) {
            phone(props, "ro.soc.manufacturer", android.os.Build.SOC_MANUFACTURER);
            phone(props, "ro.soc.model", android.os.Build.SOC_MODEL);
        }
        phone(props, "ro.product.board", android.os.Build.BOARD);
        phone(props, "ro.board.platform", phoneProp("ro.board.platform"));
        props.add("ro.hardware.virtual_device=0");
        // how much memory one app may use: as on the phone
        phone(props, "dalvik.vm.heapgrowthlimit", phoneProp("dalvik.vm.heapgrowthlimit"));
        phone(props, "dalvik.vm.heapsize", phoneProp("dalvik.vm.heapsize"));
        ourBuild(dir, props);
        // A new build name counts as a system update, after which every app was
        // verified before the start went on: DEXOPT compiles them after it.
        props.add("pm.dexopt.boot-after-ota=skip");
        // the phone's time zone (the clock is the phone's already)
        props.add("persist.sys.timezone=" + java.util.TimeZone.getDefault().getID());
        // Zygote hides other apps' data by mounting a tmpfs over /data/data
        // and recreating the app's own directory, as root, in it. Mounts do
        // nothing in an app, so that marked every started app's real data
        // directory root-owned; at the next boot installd refused it and
        // PackageManager "recovered" by wiping the app's data.
        props.add("persist.zygote.app_data_isolation=false");
        props.add("persist.zygote.vold_app_data_isolation=false");
        Native.stop(dir);  // this app's leftovers, so that what answers below isn't ours
        if (otherInstance()) {
            String msg = "Another Android 17 is running on this phone (Termux's?). Stop it"
                    + " (force-stop Termux) and start again.";
            android.util.Log.e("a17", msg);
            new android.os.Handler(android.os.Looper.getMainLooper()).post(() ->
                    android.widget.Toast.makeText(this, msg, android.widget.Toast.LENGTH_LONG).show());
            return;
        }
        if (!lockKeys(dir)) return;
        Native.zeroCopy(LogActivity.zeroCopy(this));
        Native.frameRate(rate);
        Native.start(dir, props.toArray(new String[0]));
        if (!watching) {
            watching = true;
            new Thread(() -> watchPower(dir), "a17-power").start();
            long now = System.currentTimeMillis();
            new Thread(() -> AppNeeds.log(this, new java.io.File(dir), now), "a17-needs").start();
            new Thread(() -> Updater.checkQuietly(this), "a17-update-check").start();
            new Thread(() -> new CpuLog(dir).run(() -> watching), "a17-cpu").start();
        }
    }

    /**
     * The secret that locks Android 17's keys, for KeyMint (KeyVault). Once there
     * is one, Android 17 doesn't start without it: its screen lock and its apps'
     * keys wouldn't open.
     */
    private boolean lockKeys(String dir) {
        java.io.File keys = getNoBackupFilesDir();
        boolean had = KeyVault.file(keys).exists();
        Exception why = null;
        try {
            String s = new String(java.nio.file.Files.readAllBytes(
                    new java.io.File(dir, "root/system/bin/nzygote").toPath()));
            if (!s.contains(HAL_NKEYS) || !new java.io.File(dir, NKEYS).exists())
                why = new java.io.IOException("Android 17's part of it isn't in place");
        } catch (java.io.IOException e) {
            why = e;
        }
        for (int i = 0; i < 3 && why == null; i++) {
            try {
                KeyVault.serve(KeyVault.open(keys));
                return true;
            } catch (Exception e) {
                android.util.Log.e("a17", "the keys' secret, try " + i, e);
                if (i == 2 || !had) why = e;
                else android.os.SystemClock.sleep(1000);
            }
        }
        // (the file may be there by now, its secret not handed over: as if it was before)
        if (!had && !KeyVault.file(keys).exists()) {
            KeyVault.status = "not locked: " + why;
            return true;
        }
        KeyVault.status = "the secret doesn't open: " + why;
        MainActivity.keysClosed("" + why);
        return false;
    }

    // The viewer's sockets are abstract: one namespace for every app on the
    // phone. A second Android 17 (Termux's test copy, which restarts itself)
    // holds @ninput, and this one's input service dies ("Address already in
    // use").
    private static boolean otherInstance() {
        try (android.net.LocalSocket s = new android.net.LocalSocket()) {
            s.connect(new android.net.LocalSocketAddress("ninput"));
            return true;
        } catch (java.io.IOException e) {
            return false;  // nobody listening
        }
    }

    // Android 17's power menu: "Power off" and "Restart" end in sys.powerctl,
    // which nprops writes to this file (init would act on it).
    private static final String POWERCTL = "root/data/local/tmp/npowerctl";

    /** Android 17's restart, asked from this side. */
    static void restart(Context c) {
        java.io.File f = new java.io.File(MainActivity.Paths.a17(c), POWERCTL);
        try {
            java.nio.file.Files.write(f.toPath(), "reboot".getBytes());
        } catch (java.io.IOException e) {
            android.util.Log.e("a17", "can't restart", e);
        }
    }

    // It got through its last start (nzygote, DEXOPT): a system update works
    private static final String STARTED = "root/data/local/tmp/nstarted";

    // Android 17's "System updates" was opened (tools/update-app).
    private static final String UPDATE = "root/data/local/tmp/nupdate";

    private void watchPower(String dir) {
        java.io.File f = new java.io.File(dir, POWERCTL), update = new java.io.File(dir, UPDATE);
        while (watching) {
            try {
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                return;
            }
            if (update.delete()) {
                startActivity(new Intent(this, UpdateActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
            if (!f.exists()) continue;
            String v;
            try {
                v = new String(java.nio.file.Files.readAllBytes(f.toPath())).trim();
            } catch (java.io.IOException e) {
                v = "";
            }
            f.delete();
            android.util.Log.i("a17", "sys.powerctl=" + v);
            Native.stop(dir);
            if (v.startsWith("reboot")) {
                startAndroid(dir);
            } else {
                watching = false;
                sendBroadcast(new Intent(ACTION_POWER_OFF).setPackage(getPackageName()));
                stopForeground(STOP_FOREGROUND_REMOVE);
                stopSelf();
            }
        }
    }

    /**
     * App data directories marked root-owned by zygote's data isolation (see
     * startAndroid) get their app's owner back, from their cache directory
     * (which keeps it), before installd checks them.
     */
    private static void repairAppDataOwners(String dir) {
        for (String base : new String[] {"root/data/data", "root/data/user_de/0"}) {
            java.io.File[] pkgs = new java.io.File(dir, base).listFiles();
            if (pkgs == null) continue;
            for (java.io.File p : pkgs) {
                try {
                    int[] own = owner(p.getPath());
                    if (own == null || own[0] != 0 || own[1] != 0) continue;
                    int[] cache = owner(p.getPath() + "/cache");
                    if (cache == null || cache[0] % 100000 < 10000) continue;
                    java.nio.ByteBuffer b = java.nio.ByteBuffer.allocate(8)
                            .order(java.nio.ByteOrder.LITTLE_ENDIAN).putInt(cache[0]).putInt(cache[0]);
                    android.system.Os.setxattr(p.getPath(), OWNER_XATTR, b.array(), 0);
                } catch (Exception e) {
                    // a symlink, or no record: leave it
                }
            }
        }
    }

    // native mode's libc keeps file owners here (uint32 uid, gid)
    private static final String OWNER_XATTR = "user.nmode.owner";

    private static int[] owner(String path) throws android.system.ErrnoException {
        byte[] v = android.system.Os.getxattr(path, OWNER_XATTR);
        if (v.length != 8) return null;
        java.nio.ByteBuffer b = java.nio.ByteBuffer.wrap(v).order(java.nio.ByteOrder.LITTLE_ENDIAN);
        return new int[] {b.getInt(), b.getInt()};
    }

    @Override
    public void onDestroy() {
        watching = false;
        if (battery != null) unregisterReceiver(battery);
        if (link != null) link.stop();
        if (sensors != null) sensors.stop();
        if (updates != null) updates.stop();
        if (network != null) {
            getSystemService(android.net.ConnectivityManager.class).unregisterNetworkCallback(network);
            network = null;
        }
        Native.stop(MainActivity.Paths.a17(this).getAbsolutePath());
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
