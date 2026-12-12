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

    /** Java runtimes, unpacked from the APK on first use: files/runtimes/<name>/. */
    static File runtimesDir(Context ctx) {
        return new File(ctx.getFilesDir(), "runtimes");
    }

    static File runtime(Context ctx, String name) {
        return new File(runtimesDir(ctx), name);
    }

    /** Where HotSpot writes hs_err_pid*.log crash reports; LogExporter adds them to the log. */
    static File jvmCrashDir(Context ctx) {
        return new File(ctx.getCacheDir(), "jvm-crash");
    }

    /** Java's stdout and stderr from the last run; see GameActivity and LogExporter. */
    static File javaOutput(Context ctx) {
        return new File(jvmCrashDir(ctx), "java-output.txt");
    }

    /** GL4ALL's persistent shader cache. */
    static File shaderCacheDir(Context ctx) {
        return new File(ctx.getCacheDir(), "gl4all");
    }

    static String[] installedRuntimes(Context ctx) {
        String[] names = runtimesDir(ctx).list((dir, name) -> new File(dir, name + "/.installed").isFile());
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
