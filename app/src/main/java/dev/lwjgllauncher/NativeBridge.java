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
}
