package dev.lwjgllauncher;

import android.view.Surface;

/** JNI entry points of libgamebridge.so. Used only in the :game process. */
final class NativeBridge {
    static {
        System.loadLibrary("gamebridge");
    }

    /** Test scenes for {@link #startTest}. */
    static final int TEST_CORE = 0;
    static final int TEST_COMPAT = 1;

    private NativeBridge() {
    }

    /** setenv() in this process; must happen before the library reading it is first used. */
    static native void setEnv(String name, String value);

    /** Loads libgl4all.so by path. Returns null on success, else the error. */
    static native String loadGl4all(String path);

    /** Starts the render thread; it waits for the first window. */
    static native void startTest(int test);

    /** surfaceCreated / surfaceChanged (surface != null) or surfaceDestroyed (null). Blocks
     *  until GL4ALL no longer uses the previous window, as surfaceDestroyed requires. */
    static native void setSurface(Surface surface, int width, int height);

    /** One line of status for the overlay (renderer, FPS, errors). */
    static native String status();

    /** Stops the render thread and releases GL objects. */
    static native void stop();

    /**
     * Starts the Java runtime in {@code javaHome} (libjli's JLI_Launch) on its own thread,
     * with {@code args} as the java command line (without "java"), in {@code workDir}.
     * stdout and stderr go to logcat (tag "java") and to {@link #javaStatus}. Once per
     * process. The output is also kept in the file {@code output}, truncated here.
     */
    static native void startJava(String javaHome, String workDir, String[] args, String output);

    /** UTF-8: the launcher state line, then the newest lines of Java's output. */
    static native byte[] javaStatus();
}
