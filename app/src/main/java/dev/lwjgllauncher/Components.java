package dev.lwjgllauncher;

import android.content.Context;
import android.os.Build;

import java.io.File;

/** Where the launcher's native pieces live, and which of them are present. */
final class Components {
    private Components() {
    }

    /** APK-extracted native libraries (packaging.jniLibs.useLegacyPackaging). */
    static File nativeLibDir(Context ctx) {
        return new File(ctx.getApplicationInfo().nativeLibraryDir);
    }

    static File gl4all(Context ctx) {
        return new File(nativeLibDir(ctx), "libgl4all.so");
    }

    /** Java runtimes, unpacked on first use: files/runtimes/<name>/ (milestone 1). */
    static File runtimesDir(Context ctx) {
        return new File(ctx.getFilesDir(), "runtimes");
    }

    /** GL4ALL's persistent shader cache. */
    static File shaderCacheDir(Context ctx) {
        return new File(ctx.getCacheDir(), "gl4all");
    }

    static String[] installedRuntimes(Context ctx) {
        String[] names = runtimesDir(ctx).list();
        return names == null ? new String[0] : names;
    }

    /** ABI this process runs as (a 32-bit install on a 64-bit phone reports armeabi-v7a). */
    static String processAbi() {
        boolean is64 = android.os.Process.is64Bit();
        for (String abi : Build.SUPPORTED_ABIS) {
            if (abi.contains("64") == is64) return abi;
        }
        return Build.SUPPORTED_ABIS[0];
    }
}
