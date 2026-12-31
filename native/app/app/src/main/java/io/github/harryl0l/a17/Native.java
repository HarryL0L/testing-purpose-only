package io.github.harryl0l.a17;

import android.view.Surface;

/** The app's native half (libnviewer.so): display, input, processes, import, setup. */
final class Native {
    static { System.loadLibrary("nviewer"); }

    // Display: draws ncomposer's frames (socket @ndisplay) into the surface.
    static native void viewerStart(Surface surface);
    static native void viewerStop();
    /** Frames to the phone's screen as they are (zerocopy.h), or drawn again by the viewer. */
    static native void zeroCopy(boolean on);
    /** The frame rate the picture asks the phone's screen for. */
    static native void frameRate(int fps);
    /** Android's display size once the viewer is connected: {width, height}, or null. */
    static native int[] displaySize();

    // Input: records for ninput (socket @ninput; the kinds: NInput.java).
    static native void input(int kind, int pointer, int x, int y);

    // Processes: Android 17 from a17Dir (run.sh nboot, then run.sh nzygote),
    // this process adopting their orphans; stop kills whatever runs from the root.
    static native boolean start(String a17Dir, String[] props);
    static native int stop(String a17Dir);
    static native boolean running();
    /**
     * One program from a root (argv: /system/bin/sh, dir/run.sh, ...), output
     * appended to logPath; returns its exit status (128 + signal if killed, -1
     * if it couldn't start). Blocks: not on the UI thread.
     */
    static native int run(String dir, String[] argv, String logPath);

    /** From naudio's thread: a recording found no microphone it may use. */
    @SuppressWarnings("unused")
    private static void micWanted() {
        new android.os.Handler(android.os.Looper.getMainLooper()).post(MainActivity::askMicrophone);
    }

    // Import: a tar stream (Termux: tar --xattrs ... a17) read from fd into dir.
    static native String untar(int fd, String dir);
    static native long untarBytes();

    private Native() {}
}
