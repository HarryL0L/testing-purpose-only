# native

Running Android 17 directly on the phone's kernel, the way Termux runs its
programs: Android's core libraries are rebuilt from AOSP source for the app's
folder, instead of a second kernel (UMLDroid's User-Mode Linux) or runtime
interception.

Step 1 (this commit): build Android 17's own bionic (`libc.so`, `linker64`),
unchanged, from a minimal AOSP checkout on GitHub Actions
(`.github/workflows/bionic.yml`, projects in `bionic-projects.txt`).

`rust-shims/` holds stand-ins for two small no_std Rust helpers that Android
17's libc and linker link (`libbionic_panic_abort`: abort on panic;
`liblibc_alloc_rust`: Rust allocations via malloc/free). Their real
definitions aren't in the public `android-17.0.0_r1` source tree.

Status: step 1 works. Run 24 built Android 17's `libc.so` (1.28 MB) and
`linker64` (2.42 MB) for arm64 (artifact `bionic-android17-arm64`).

Step 2 (`bionic-paths/`): libc and the linker look up absolute paths under
`$ANDROID_NATIVE_ROOT` (the folder holding the image's /system, /vendor,
/apex, ...); /proc, /sys and /dev stay host paths (except /dev/__properties__
and /dev/socket). execve() starts dynamic programs through the image's own
linker. Without ANDROID_NATIVE_ROOT, libc behaves like stock. `apply.py`
renames the path-taking system call stubs in SYSCALLS.TXT and adds
`native_root.cpp` to libc.

Tested on the phone (RMX3031, Android 13, kernel 4.19) in Termux: Android 17's
toybox and mksh run from `a17-mini` with no root and no second kernel. `ls`
shows the image's /system/bin, cd/pwd, file writes, and programs starting
other programs (through the image's linker) all work; no system call was
blocked by the app sandbox.

Step 3 (`nprops/`): Android properties. nprops does init's part: it builds
/dev/__properties__ from the image's property_contexts, loads build.prop and
answers setprop on /dev/socket/property_service (init's protocol, ro.* stays
read-only). libc now also maps AF_UNIX socket paths (bind/connect), so
setprop reaches nprops instead of the phone's own property service.
Property files in an app belong to the app's uid, so the property readers
accept files owned by the caller as well as by root. Tested on the phone:
113 properties loaded, getprop/setprop work.

Step 4 (`nbinder/`): binder. An app can't get a binder context from the
kernel, so nbinder is a userspace binder driver (drivers/android/binder.c's
commands, reference counting, nested calls, oneway ordering and death
notifications), and libc's `native_binder.cpp` turns open/ioctl/mmap on
/dev/binder into messages to it: libbinder runs unchanged. Transaction data
goes straight into the receiver's buffer (a memfd shared with nbinder); fds
travel as SCM_RIGHTS. HIDL's scatter-gather objects are not supported.
`/sys/fs/selinux` is a permissive stand-in in the root, so servicemanager's
SELinux checks pass. `./run.sh nboot` starts nlogd (logd's socket, to /data/local/tmp/log.txt), nprops, nbinder and the
image's servicemanager; `./run.sh service list` asks it for its services.
`nbinder/test/nbtest.cpp` runs both halves against each other on the CI
runner.
Checked on the CI-built root under qemu-aarch64: Android 17's servicemanager
becomes the context manager and `service list` gets
`0 manager: [android.os.IServiceManager]` back through nbinder.
On the phone servicemanager came up but registered nothing: Android's
services check the caller's uid, and an app uid may not register services.
libc now virtualizes user and group ids like proot -0: programs see root
(ids passed on through ANDROID_NATIVE_IDS), set*id() change the virtual
ids, files owned by the app look owned by them and chown() succeeds; libc
tells nbinder its virtual euid, which binder reports to callees.
Tested on the phone (Termux): `./run.sh nboot` brings up nlogd, nprops,
nbinder and servicemanager (`servicemanager.ready=true`); `./run.sh service
list` prints `0 manager: [android.os.IServiceManager]`; `./run.sh id` gives
`uid=0(root)`. Binder works natively in an app, without root.

Step 5 (`tools/a17root.py`): the full root, built on the phone. From the
image zip it streams the system partition out of super.img, unpacks it with
the image's own fsck.erofs (run natively from a17-mini), unpacks every APEX
under /apex (ext4 payloads with `ext4x.py`, pure Python), makes absolute
symlinks relative, puts our runtime on top, then does what init and apexd
do at boot: apex-info-list.xml, linkerconfig, derive_classpath (the boot
environment goes to /system/etc/native-env.sh, which run.sh loads). nprops
now derives ro.product.*, ro.build.fingerprint and ro.product.cpu.abilist*
like init. Checked under qemu: Android 17's ART runs Java from the framework
(`abx` converts XML to binary XML and back; `am` runs until it needs
system_server).
Tested on the phone: a17root.py builds the full root in Termux (system
914 MB, 38 APEXes, linkerconfig, derive_classpath); `./run.sh nboot` and
Android 17's ART running abx (XML to binary XML and back) work natively.

Step 6 (in progress): zygote and system_server. Under qemu, Android 17's
zygote starts, loads the framework and preloads classes. Learned so far:
- ART needs device properties a vendor partition would set (heap sizes,
  ro.zygote, ISA variant): nprops sets defaults when nothing else does.
- The image's boot image is built for the userfaultfd (CMC) collector; on a
  kernel without MREMAP_DONTUNMAP ART uses the concurrent-copying collector,
  which can't use it. odrefresh compiles a fitting one into /data at the end
  of a17root.py (trusted through odsign.verification.success=true).
- libc now also fakes what zygote does for each process it forks: capget/
  capset (remembered), capability prctls, mount/umount2/unshare/setns, SELinux
  context writes to /proc/<pid>/attr/* and security.selinux xattrs.
- nsocket creates init-style service sockets; nzygote starts zygote with
  them, as init.zygote64.rc does.
Phone, step 6: zygote reaches nativeForkSystemServer (the fork qemu can't
do), and the log works (crash_dump's backtrace lands in log.txt). Zygote's
fd check (fd_utils.cpp: only /dev/null, its sockets, framework jars...)
refused the redirected stdout; nzygote now gives it /dev/null as init does,
and nsocket closes every other inherited fd.
Phone: zygote forks system_server (pid created, zygote accepting command
connections), after 0.76 s of zygote start-up. system_server then spun in
zygote's bounding-set loop (the PR_CAPBSET_READ fake turned the ending
EINVAL into "present"); only EPERM is faked now.
With ART's single-threaded check patched in a local copy (qemu-only: qemu
adds a thread to every process), system_server runs under qemu too: it
starts its bootstrap and core services (activity manager, package-related
services, power, thermal, lights, recovery) and stops at the display
manager, which waits for SurfaceFlinger (step 8). On the way: init's
directories, cgroups as folders, memfd instead of ashmem, napexd (an
apexservice stand-in: the APEXes are unpacked already), the image's own
suspend service and installd, init.environ.rc's environment, hwbinder as an
empty binder context.
Phone: same as qemu - system_server runs the core services natively and
waits at the display manager for SurfaceFlinger (the watchdog then kills
it, as expected without a display).

Step 8 (display), plan: the Cuttlefish vendor graphics HALs (ranchu and
drm_hwcomposer composers, minigbm allocator) all need /dev/dri, which an app
can't open; the image does have ANGLE (system) and SwiftShader
(vulkan.pastel.so in vendor's com.google.cf.vulkan), so rendering can run on
the CPU. Needed: the vendor partition in the root, a memfd-backed allocator
service + stable-C mapper, and a composer3 service that takes SurfaceFlinger's
client target and hands the frames to a viewer.
Under qemu, with native/gfx (nalloc, mapper.native, ncomposer writing
frames to /data/vendor/nfb, nfb2png.py to view them), Android 17 boots to
the home screen: SurfaceFlinger reports "Boot is finished" after 90 s,
user 0 unlocks and the launcher, wallpaper, status and navigation bars
draw (2.5 min for the launcher under emulation). Missing pieces filled in
on the way: stand-ins for vold, netd and dnsresolver (StubService), lmkd
(nlmkd), userspace BPF in libc for the network stack's maps and programs,
the vendor HALs (health, keymint, gatekeeper, power, audio, ...) and
daemons (audioserver, keystore2, gatekeeperd, idmap2d, tombstoned),
SO_PEERCRED and /proc/<pid>/status reporting the virtual ids, and a
dex2oat verify pass over the apps (their prebuilt odex files don't match
the concurrent-copying boot image odrefresh builds).

Phone (RMX3031, Android 13, kernel 4.19, unrooted, in Termux): the same
boot reaches the home screen natively, "Boot is finished" after 15 s
(python3 a17-mini/nstart.py a17; the lock screen is turned off with
./run.sh locksettings set-disabled true). Running as an app, not root,
needed: Unix-socket stand-ins for vsock and uevent sockets, the root's
/dev/input and kernel config, plain clocks for the alarm clocks, BPF pins
copied where SELinux forbids hard links, owner bits added for a moment
where owner/label records and pins need them, the image's labels for files
without a record, and nstart.py as the parent of every process (realme
kills orphaned processes).

GPU (phone): PanVK (Mesa's Vulkan driver for Mali on the kbase kernel
driver) works as the image's Vulkan driver: copied into the root as
/apex/com.google.cf.vulkan/lib64/hw/vulkan.panvk.so and selected with
ro.hardware.vulkan=panvk (in /data/local/native.prop to keep it), ANGLE
runs OpenGL ES on it and SurfaceFlinger and apps render on the Mali-G77
(the launcher draws in 2 s instead of minutes). Graphics buffers come from
ION's ion_mm_heap (nalloc; MediaTek's 4.19 ION, legacy allocation
interface): kbase refused buffers from the system heap.
native/gfx/nvkprobe checks a Vulkan driver inside the root,
native/gfx/nionprobe what ION offers an app.

Speed (v0.49). The image's apps have no compiled code, so SystemUI, the
launcher and the rest ran interpreted after every start: nzygote now has ART
Service compile them once a root, in the background after boot
(/data/local/tmp/dexopt.log). nbinder looked at every thread of the system
after each message; it now only looks at processes with new work
(nbinder/test/nbbench.cpp). The Log screen lists the busiest programs.
Under qemu, for testing the whole system: patch ART's single-threaded check,
keep setuid bits (chown drops them; clatd's are checked), set
ro.hw_timeout_multiplier=50 and debug.sf.nobootanimation=1.

v0.51: the GPU driver (vulkan.panvk.so, Mesa 26.2.3 PanVK for kbase, the
user's build) ships in the app and is always selected. Until then only a root
imported from Termux had one: a root from the app's own setup drew everything
on the CPU (nprops' default, SwiftShader). The viewer writes frame gaps, the
wait for Android's GPU and its own drawing time to /data/local/tmp/viewer.log
(Log screen, "smoothness"); "busiest programs" also shows the loaded Vulkan
driver, the cores Android 17 may use and their clocks. Window blur, off in
v0.50 on a wrong guess, is on again.

v0.52: that driver asks libui for the layout of a buffer and refuses GPU-only
buffers without an answer (older builds assumed linear). Its linker namespace
has no libui, so SurfaceFlinger aborted on its first frame ("Failed to create a
valid texture"). gfx/libui.cpp, installed next to the driver, answers those
calls from the buffer's handle. ncomposer also survives SurfaceFlinger dying:
its viewer thread belonged to the client that went away with it.

v0.53: on the phone v0.52 used about one CPU core in all and waited 0.6-4 ms
for the GPU, yet frames took 20-50 ms: short bursts on small cores at low
clocks. app/.../cpp/clockfloor.h gives everything Android 17 starts a utilization
floor (sched_setattr, UTIL_CLAMP_MIN; apps may call it and this phone's kernel
honours it, kernel/sched/tune.c), and debug.sf.*.duration starts an app's frame
30 ms ahead instead of one vsync, so a slow one isn't dropped. The Log screen
shows the floor's effect ("clocks") and HWUI's frame statistics.

v0.54: a probe for zero copy (Android 17 drawing straight into the phone's
screen buffers, without the viewer's redraw). Once, while Android 17 starts:
which of the phone's buffers have plain rows, whether PanVK can draw into one
(gfx/nzcprobe.c), and whether the phone shows them as they are, at what rate,
and at 120 Hz if asked (app/.../cpp/zcprobe.h). Log screen: "zero-copy probe".
On the realme X7 Max all of it works, except that the screen stays at 60 Hz.

v0.55: zero copy. SurfaceFlinger's four screen buffers come from the phone's own
allocator (nalloc asks the app for them, socket @nscreen), and each finished
frame is handed to the phone's SurfaceFlinger as it is, without the viewer's
redraw (app/.../cpp/zerocopy.h; the probe is gone). Whatever can't go that way
is drawn as before. ncomposer's vsync follows the phone's. The Log screen has a
switch ("Zero copy"), which also works while Android 17 runs.

v0.56: themed (Material You) icons in Wallpaper & style. ThemePicker offers them
only if the launcher's manifest has "com.android.launcher3.themedicon.option",
which AOSP's Launcher3 lacks although it can do them; an overlay
(tools/themed-icons-overlay) has ThemePicker look for the key that is there.
"Developer options" opens: two of its Wi-Fi switches crashed Settings, there
being no Wi-Fi service (app/.../SettingsPatch.java). The viewer no longer waits
for the phone's vsync when it closes: with the screen off that could hang it.

v0.57: no more black screen after a while on battery. Android 17 went to sleep
by its own screen timeout (on the charger it stays on), and an injected touch
doesn't wake it. The input service (napexd, NInput) now holds a screen wake
lock, and wakes Android when the viewer comes back or on a touch. If Android 17
has stopped meanwhile, the app shows its log instead of nothing; the Log screen
lists why the phone ended the app before.
120 Hz on phones whose screen can (native.display.fps; the app asks the phone
for that mode once Android 17 is up). The Log screen has a switch, for the next
start.

v0.58: the "Minimal" sample in Wallpaper & style's Icons page was a black
square: it draws the monochrome layer of Camera's icon, which this Camera
lacks. An overlay (tools/camera-icon-overlay) adds one.

v0.59: apps that ask whether Android 17 is online were told no (their sockets
did work): ConnectivityService had no network. napexd's nmode.NetAgent
registers one that follows the phone's: Wi-Fi, mobile data (metered) or none,
as the app writes it to /data/local/tmp/nnet, with the phone's DNS servers.
NetService also answers raw DNS queries (DnsResolver, resnsend).
Quick Settings, fully open, drew its clock under a camera in the screen's
corner: an overlay on SystemUI's header (tools/shade-header-overlay) starts it
where the notification shade's starts, beside the camera.

v0.60: Settings' "Network & internet" crashed, as other apps could, because
there was no WifiManager. napexd's nmode.Wifi stands in for the Wi-Fi service
and shows the phone's: on and connected ("Phone's Wi-Fi", with its bars) while
the phone is on Wi-Fi, else off. Nothing can be switched from Android 17.
config/native-unavailable-features.xml no longer drops the Wi-Fi feature; the
app installs it from assets/features.xml (a copy).
The shade's clock is in the middle of the real status bar's height, level with
the camera, half open and fully open (it was laid out for the stock 24dp).

v0.61: fully open Quick Settings has its icons level with the camera, as half
open, and the big clock and the date below the camera (tools/shade-header-overlay).
Settings' "Connected devices" no longer crashes without Bluetooth
(SettingsPatch).

v0.62: "Phone is starting..." stayed for WindowManager's whole 30 second limit,
because the boot animation's process never ended when asked to; napexd's
nmode.BootAnim stops it. (Test this with the animation: without
debug.sf.nobootanimation=1.) The app removes two test apps of the image,
ThreadNetworkDemoApp and Browser2 (WebView Browser Tester; not WebView).

v0.63: the log screen's "Save .log" writes everything, uncut (the report, then
each log file whole, log.txt last), to the phone's Download folder as
android17-DATE-TIME.log. log.txt grew without limit: past 64 MB it is cut to
its last 32 MB when Android 17 starts.
PanVK runs without AFBC (debug.mesa.panvk.debug=noafbc): stray 16x16 squares in
an icon's colour showed beside home screen icons on the phone, the size of
AFBC's blocks. A guess from the picture; the emulator has no Mali to try it on.

v0.64: graphics buffers of 1, 2 and 3 bytes a pixel have rows of a multiple of
64 bytes (gfx/nmem_format.h). They had 16 pixels, which PanVK refuses ("WSI
pitch not properly aligned"), so the launcher's 8-bit images never reached the
GPU. nalloc, libui.so and mapper.native.so must agree on it: the app now
installs the mapper as well.

v0.65: Android 17 lost the internet some time after a start ("Could not resolve
host"; Termux: all mirrors "bad"). nmode.NetService dropped the LocalSockets its
two servers' descriptors came from, so the first garbage collection closed them,
and both accept loops spun (150% CPU). They are kept now, a broken server ends
instead of spinning, and nzygote starts the service again when it ends.

v0.66: several fingers at once (pinch to zoom). The viewer sent the first
finger only; ninput's records now carry them all (NInput.java).

v0.67: the keyboard has a Material 3 Expressive look: separate rounded keys,
wallpaper colours, a dark version that follows the system, keys that change
shape while pressed. It is an overlay on the image's own keyboard (AOSP
LatinIME).

v0.68: the keyboard is now a fork of AOSP LatinIME (keyboard/, a patch plus the
theme.py that draws its look), in place of v0.67's overlay. New: a symbols page
with ten keys a row and a number pad with the calculator signs, a row of tools
(emoji, paste, settings) where word suggestions go, no "Suggest contact names?"
notice, the navigation bar in the keyboard's colour, and icons that follow a
switch between light and dark at once.

v0.69: the keyboard has a clipboard history: its clipboard button opens a page
with the texts copied lately, to paste, pin or delete. Texts that aren't pinned
go away after an hour, and texts marked as sensitive are never kept.

v0.70: icons and the battery's number with 16x16 squares missing or filled.
ANGLE wrote textures in place with the CPU (VK_EXT_host_image_copy); the small
masks HWUI cuts shapes out with, in textures it uses again and again, came out
with wrong tiles. debug.angle.feature_overrides_disabled turns that
off: the GPU copies them. gfx/ngltest.c tries both ways after each start (Log
screen, "GPU texture test"). The cause is read off a picture from the phone: it
can't be reproduced without a Mali.

v0.71: a new GPU driver (PanVK, the user's build 17). Textures in exportable
memory, written by the CPU, had stale 16x16 tiles (the CPU's cache was never
cleaned); on a Mali-G77 its test has them right now. It also has two graphics
queues instead of one, which HWUI needs to draw with Vulkan itself
(debug.hwui.renderer=skiavk; with one queue it aborts, every app with it):
"Vulkan UI" on the Log screen, off by default. SurfaceFlinger stays on ANGLE.

v0.72: the phone's screen mostly stayed at 60 Hz with Android 17 at 120: the
layer the picture is in asks for 120 Hz too, not only the window. The Log
screen has the phone's vsync, its refresh rate settings, power saving and heat.

v0.73: the app drawer has themed icons too with the Minimal icon style (AOSP's
launcher keeps them to the home screen, folders and the taskbar): a patch of
Launcher3QuickStep.apk like that of Settings (SettingsPatch.java).

v0.74: the app updates itself (Updater.java): Settings > System > System updates
in Android 17 (tools/update-app, which the image has nothing for), "Update" on
the Log screen, or a notification when Android 17 starts and there is a newer
version. It reads prebuilt/update.properties on GitHub, downloads
prebuilt/android17.apk, checks its SHA-256 and has the phone ask to install it.
tools/release.sh writes both files: push them together.

v0.75: a new Gallery (gallery/): the image's own Gallery2 with a new main screen,
viewer and photo editor in Material You, in a dex in front of its own code. (The
image's editor crashes when it opens, in the original too: its build's shrinker
removed the filters' constructors, which are only called by reflection; and the
cropper for other apps had no visible Done.) Video trimmer and widget are the old ones.
gallery/build.sh takes the image's Gallery2.apk; the result is the asset
gallery.bin, which RuntimeService installs like the keyboard.

v0.76: system updates without a new app (SystemUpdate.java): parts of Android 17
that the app installs at each start (Gallery, the keyboard, the GPU driver, ...)
come alone from prebuilt/system, only those that changed, and are used from
Android 17's next start. Three starts that don't get through: back to the app's
own. tools/release-system.sh publishes them; a change in the app's own code
still needs release.sh and the phone's installer.

v0.77: the phone and Android 17 share (PhoneLink.java, a line of text per message
over the socket @nphone; Android 17's side: nmode.PhoneLink, PhoneHals, Clip)
- the media volume: one volume, not Android 17's on top of the phone's
- the clipboard (text), when the user enters or leaves Android 17's screen
- the vibrator: a HAL of our own instead of the image's example
- the brightness: Android 17's slider sets the screen's while it shows
and Android 17 records from the phone's microphone (naudio), once an app there
wants to and the user allows it. The image's audio HAL lost 13% of every
recording; naudio/patch_nbaio.py corrects it.

v0.78: Settings' "Sound & vibration" and "Accessibility" no longer crash without
Bluetooth. What SettingsPatch changes in the image's apps is now a list,
assets/patches.txt, one of the parts a system update can bring.

v0.79: the phone's sensors, and Android 17 turns with the phone. nsensors
(nsensors/) is Android 17's sensors HAL; the app's PhoneSensors gives it the
phone's sensors and their readings (socket @nsensors), motion only while Android
17's screen shows. The app itself stays upright: NInput turns the touches.

v0.80: the Log screen tidied: display switches on top, the log below, colours
from the phone's Material You. MaterialSwitch draws Material 3's switch.

v0.81: more apps have compiled code. Gallery's never compiled (ART wants an APK
others can read), the keyboard's was for the APK before v0.68, and the apps one
installs were only verified. nzygote now keeps a line per app and its APK
(/data/local/tmp/dexopt.list) and compiles what is new or changed, the user's
apps included, also while Android 17 runs. The Log screen lists app start times
and the apps' shader caches.

System update 1 for v0.81: system_server no longer looks for adbd and storaged
every second for good (StubService: USB debugging off, a stand-in storaged).
They were most of what log.txt gained while Android 17 was idle.

v0.82: the GPU's speed as things start to move. The phone's GPU driver looks at
the load every 100 ms and hears nothing of PanVK's frames, so short animations
(all apps, opening an app, the shade) ran on a slow GPU at first: frames got
steadily later and then recovered. app/.../cpp/gpustart.h gives the GPU a lowest
clock for the first 450 ms of a movement, by /proc/ged, and always gives it
back. A random half goes without, to see what it's worth: the Log screen's "the
GPU's speed as things start to move" has late frames with and without.

v0.83: Android 17 gives the phone's own brand, model, device and chip
(RuntimeService.phone) instead of "Cuttlefish arm64 phone 64-bit only", in About
phone and to apps: game settings go by them, and so does what Google Play offers
to Aurora. The build stays the image's own (fingerprint, product name).

v0.84: "Add an app from this phone" on the Log screen (AppsActivity, AppCopy):
an app installed on the phone goes into Android 17 with its splits, through
Android 17's own installer, which reads the phone's APK files as they are. For
apps Google Play offers no version of to this Android 17 (Aurora: "Version 0
isn't available"; the reason isn't known yet). Data and logins stay on the phone; an app without 64-bit code is
refused.

v0.85: web pages inside apps (WebView). Each page's process died at
setresgid(99000), "Operation not permitted": the WebView zygote runs as 1053 with
CAP_SETUID, and libc let only virtual root set other ids. Seen as Genshin's login
waiting for ever, its robot check being such a page. In the local test, start with
pinner.pin_webview_size=0: under a low memlock limit Android skips that zygote
and the crash doesn't show.

v0.86: Panfrost OpenGL, a switch on the Log screen (off): OpenGL ES by Mesa's
Panfrost on /dev/mali0 instead of by ANGLE on PanVK. It is the phone owner's Android
build of Mesa 26.2.3 (egl/gles1/gles2.panfrost.so, gallium.bin = libgallium_dri.so),
put beside PanVK in the com.google.cf.vulkan APEX (`ro.hardware.egl=panfrost`,
`ro.egl.apex`), whose libui answers for our buffers' layout. nzygote first runs
gfx/nglwindow.c, which draws eight frames into a window and compares every pixel;
if that fails, SurfaceFlinger ends three times, or Android 17 hasn't started after
three minutes, the app turns the switch off and starts it with ANGLE
(panfrost.log). Tested without a Mali: the driver loads, finds no GPU, and the
start falls back.

System update 1 for v0.86: WebView pages again (Genshin's robot check). With the
page processes starting, Chromium's seccomp sandbox ended them: our fstat() also
reads the file's recorded owner, and fgetxattr isn't a call it allows. In a
process that installed a filter libc now makes no call of its own. The sandbox
stays on. bionic-paths/test/sandboxtest.c checks the app's libc under Chromium's
rules on a real arm64 kernel (sandbox-test.yml), as qemu-user has no seccomp.
On the phone Panfrost (v0.86) passed its check and started Android 17.

System update 2 for v0.86: Android 17 tells apps Vulkan 1.4, PanVK's version
(android.hardware.vulkan.version in features.xml). The image's own file says 1.3,
its virtual phone's; SystemConfig keeps the higher of the two.

System update 3 for v0.86: games of Vulkan 1.0 (Payback 3) no longer crash at the
start. Android 17's libvulkan asks the driver about 24-bit window colour through
a Vulkan 1.1 function without checking for it (SupportsSurfaceFormat); Mesa, as
the specification says, doesn't have it for a 1.0 app. It only asks when the
allocator says such buffers can be drawn to: nalloc no longer does.
gfx/nvkformats.c asks as the game does; with a driver lacking the function it
crashed before and passes now.

v0.87: the log has the instructions around the last native crash of an app
(CrashCode.java; code only, no memory). Payback 3 gets past libvulkan now and
then stops itself: AGAPI_FindMemoryType found no Vulkan memory type with the
properties it wants, and its message doesn't say which. PanVK has the ones the
specification requires. The system updates of v0.86 are in this APK.

v0.88: that part of the log is of the last crash, not the first one in the file.

System update 1 for v0.88: PanVK pkg18 (md5 fc5f70fde98f604c30ac48d82d650f1f),
built by the driver session. Two changes on kbase:
- a HOST_VISIBLE | HOST_CACHED memory type, which Payback 3 requires (0xa for a
  vertex/index buffer; optional in Vulkan). PanVK's own memory stays uncached.
- exportable memory of the HOST_COHERENT type is uncached ION now. It was mapped
  cached: 112340 of 1048576 words read stale by the GPU, now 0 (its memcache test
  on the phone). Host copy and texture tests pass, no slower.
Open: an import bound to the cached type gets no cache maintenance.

v0.89: a gesture lock, and two taps to lock. Log screen > "Gesture lock" (off):
the whole window is a gesture exclusion area (MainActivity.lockGestures; with the
navigation bar hidden the phone sets no limit to it), so back from the edges is a
swipe in Android 17, and the app is pinned (startLockTask), which keeps home,
recents and the notifications away; the phone asks each time the app is opened.
"Double tap to lock" (on): Launcher3's WorkspaceTouchListener with onDoubleTap
(native/launcher), a dex that patches.txt's new "add" puts in front of the
launcher's own; it says "lock" on "nphone". The app covers the picture with black
and asks for the phone's shortest screen timeout, about 10 s: no right needed,
and the fingerprint still unlocks. A touch before that brings the picture back.

v0.90: two taps lock Android 17 too, not only the phone: the app tells ninput
(kind 9), which puts it to sleep as the power button does; it wakes with its lock
screen (if Settings > Security has one: "None" shows none), at the touch that
brings the picture back or when the app is on the screen again.

v0.91: realme's phone doesn't follow the short timeout two taps asked for, and
stayed on, black. LockService, an accessibility service without events or window
content, locks it at once (GLOBAL_ACTION_LOCK_SCREEN), once the user allows it
(Log screen > "Allow it to turn the screen off"); without it, as before. The log
says what the phone's timeout is and whether it stays on while charging.

v0.92: Android 17's own screen timeout works. NInput held a screen wake lock for
good; now only while Android 17 isn't on the phone's screen (kind 10: the viewer
left). When it goes to sleep there, by its timeout (15 s: asleep after 15 s in the
test Android) or its power menu, ninput says "asleep" on "nphone" and the app
locks the phone as for two taps. Cuttlefish's "Stay awake" while charging is
switched off once. Android 17 dims before its timeout; PhoneLink.light keeps that
from becoming the phone's brightness.

v0.93: our own build instead of Cuttlefish's names. ourBuild: ro.product.name
a17_RMX3031, fingerprint a17/a17_RMX3031/<device>:17/<AOSP's ID and number>:userdebug/
test-keys; board, platform and an app's memory limits are the phone's own;
ro.hardware.virtual_device 0 (only ART reads it, for its collector). A new fingerprint counts as a system update, whose
dexopt at boot replaced the compiled apps with verified ones, which DEXOPT (its
list unchanged) wouldn't have compiled again: pm.dexopt.boot-after-ota=skip.
features.xml no longer lists what isn't so here (hardware keystore, attestation,
verified boot, the compatible security model, virtual machines, IPsec) and lists
audio output, which works, and with the phone's own screen five and more fingers.
AppNeeds: after a start, needs.log says what each added app requires and Android 17
doesn't list (Google Play doesn't offer it then: Aurora's "version 0").

v0.94: nglaep (gfx/nglaep.c) runs before zygote and lists android.hardware.opengles.aep
only when the OpenGL ES in use has the whole extension pack and a geometry and a
tessellation shader draw right (aep.log). Genshin Impact requires it. Panfrost has
neither stage; ANGLE gets them from PanVK with VK_EXT_primitives_generated_query
(pkg19). With ANGLE the OpenGL ES version is the one found at the last start.

v0.95: assets/audiopolicy.xml replaces the image's primary audio policy, without the
MMAP (low latency) and compressed streams that its HAL only simulates. An AAudio
client asking for low latency got a stream that disconnected at once and played
nothing; Wuthering Waves reopened it some 200 times, then died (SIGBUS, cause not
proven). Such clients now get the normal output.

v0.96: Log screen > Add Google apps (GoogleApps.java, GoogleAppsActivity.java). The
user picks a MindTheGapps zip for Android 17 arm64; only Play services, the Play Store,
the Services Framework and their permission files are taken, after checking Google's
signatures, and go in at the next start (listed in a17/gapps.list; the build number
gets ".gapps", so PackageManager grants the system apps' rights). Remove takes out the
same files and the Play Store's updates of them. Google's files are never in this
repository or the APK, no "Google phone" feature is declared, and nothing pretends to
be certified. tools/gappstest runs the same code on a PC.

v0.97: signing in to Google crashed. The page is a WebView, drawn with 4 samples into
a shared buffer; ANGLE left that to PanVK (VK_EXT_multisampled_render_to_single_sampled),
which had no multisampled image for the buffer: a null pointer in
panvk_v9_cmd_init_render_state. ANGLE keeps its own multisampled image now
(debug.angle.feature_overrides_disabled). gfx/nglms.c draws the same way at each start,
with and without the driver's extension (nglms.log, Log screen): "By the driver" shows
when PanVK can do it.

v0.98: installing into an app that's there already (a split more, a feature on
demand: Play services do it all the time) failed: installd hard-links the APKs it
keeps, which the phone's SELinux forbids. libc's linkat() copies them in /data/app.
And keystore2 runs as the user keystore, not root: PackageManager told it nothing
about the app asking, so a key with an attestation was never made. Attestations are
KeyMint's own here, software: the root certificate says so, but the statement itself
claims a TEE (the image's test KeyMint does), which nothing proves (tools/chipcheck).

v0.99: the Play Store's debug messages are in the log (log.tag.Finsky=D), for its
Updates card: "Something went wrong" is all it says when the list of apps failed or
came back empty.

v1.0: PanVK pkg20, which makes the multisampled pictures of an imported buffer when
they're first drawn to (pkg19 crashed: signing in to Google). Apps still don't get
that way of drawing: gfx/nglms.c tries it at each start, and it's for them once the
log says 0 of 20 pictures wrong on the phone. The Play Store's debug messages are off
again: its Updates card works since v0.98.

v1.1: "GPU compression" on the Log screen, off by default: PanVK with AFBC. v0.63
turned that off for stray squares on a guess, v0.70 found another cause of such
squares. Payback 3 keeps the GPU at 886 MHz, 90-96% busy, at 24-36 pictures a second
without it. Whether it's faster and free of squares: to be seen on the phone.

System update 1 for v1.1: PanVK pkg21. pkg20 looked at a picture that could be gone
already when one of its views was destroyed.

v1.2: Settings' "System updates" is a page of Android 17's own (tools/update-app), made
like Google's latest (the setup design library's expressive layout, with Google Sans
Flex, which is open source now); the updater stays in the app (UpdateLink.java). With
Google's apps added, Play services' page had taken its place: that one has priority 1
and knows only Google's own updates, so it said "up to date" whatever there was. Ours
has priority 2 and is in priv-app, without which Android ignores a priority.

v1.3: Android 17's keys are locked by the phone's chip. The image's KeyMint encrypts
the keys it hands out with a root key of zeros, the same in every copy: who has the
files has the keys. nkeys (a library loaded into KeyMint) encrypts them once more with
a random secret, which the app keeps encrypted by a key inside the phone's TEE and
hands over at each start (KeyVault.java). Keys from before are locked as they're used.
In use they are in memory as before, and attestation says what it said. There's no way
back: an older version, or another phone, can't open locked keys (the screen lock's is
one). If the chip doesn't open the secret, Android 17 doesn't start and says so; nothing
is deleted. The Log screen has a line for it ("Android 17's keys").

v1.4: the Log screen scrolls. Its switches and buttons had grown until the log below
them had no room left; now they scroll away, and Refresh, Share and Save stay.

v1.5: closed memory (native/nguard): keystore2, KeyMint and
gatekeeper aren't "dumpable", so no other program of the app's user can read their memory
or trace them. It keeps out a program that reads memory, not one written against this
app: Android 17's files and the phone's keystore are still open to every program in it.
/proc hides such programs from the app too, so its stop looks for them by pid (stopall.h).
What would separate the apps themselves: tools/sandcheck tries it.

v1.6: a sandbox for Android 17's apps (bionic-paths/native_nbox.cpp), behind one switch on
the Log screen, off at first. To the phone all of Android 17 is one user, so any app in
it could open any other's files, and this app's. With the switch on, a new app process
gets a kernel filter (seccomp; it can't be taken off) that refuses all calls with a path
in them, and a helper process that does those the app may do: its own folders, the
system's files to read, the shared storage but for other apps' Android/data, sockets of
native mode's services. Which apps: packages.list, so new ones are in by themselves; also
the processes of web pages. Not: Android's own parts with more rights than an app has
(signed with its key or "privapp": Settings, SystemUI, Play services), and the exceptions
("Apps in the sandbox"). An app outside can still read everyone's files, and all apps the
shared storage, whatever their permissions. ptrace is refused, so no proot in there and no
native crash dumps. What was refused is in the saved log. ANGLE uses
multisampled_render_to_single_sampled again: PanVK has it right since pkg21. The log
says which version of this app it is from.
/sdcard led nowhere (nothing made /storage/self/primary, which vold mounts on a phone).

v1.6.1: with the switch on, no app started on the phone in v1.6. Zygote has an app's new
SELinux context checked by writing it to /sys/fs/selinux/context after setresuid(), and
the box refused that; the test machine's stand-in for libselinux had skipped the call.
And web pages' processes would have ended: Chromium opens /proc, then self/fd in it.
.github/workflows/android-test.yml now starts all of Android 17 on a real arm64 kernel with
the switch on and opens apps.

v1.7: apps in a sandbox get only the services and properties that Android 17's own SELinux
policy lets them. npolicy/npolicy.c reads the image's compiled policy at each start with
Android's libsepol (LGPL 2.1, unchanged; npolicy/build.sh fetches it) and writes the answers
to /data/misc/nbox/policy. libnpolicy.so, in servicemanager, goes by them for services (a
normal app may have 273 of the 565 named, a web page's process 4), and each app's helper for
the files of /dev/__properties__ (136 of 393 kinds: not the serial number). nbinder gives
servicemanager each boxed app's context by that policy, and "su" for all else. Android still
says "Permissive", which is true: calls to a service an app already holds, files' labels and
all outside the sandbox aren't checked against the policy.

v1.8: Android 17's apps decode video with the phone's own decoders (nvideo/),
H.264, HEVC, VP9 and AV1 as far as the phone has them; Android's own stay as
the second choice. c2phone is a Codec2 service in Android 17 (the store
"default", next to the software one): it sends each frame to the app
(nvideo.cpp, socket /dev/socket/nvideo), which has the phone's MediaCodec decode
it and copies the picture once, into Android 17's own buffer. PhoneVideo.java
writes what the phone's list says of its decoders to c2phone.conf and
media_codecs_c2.xml at each start (none of it if switched off on the Log
screen). Not for protected video. nvideo/test: VideoCheck compares all pictures
with the software decoders' in Android 17, hostcheck the app's side with
ffmpeg's on a real Android 13 (.github/workflows/video-test.yml).
The graphics driver's settings (vendor.mesa.) have a label apps may read.
