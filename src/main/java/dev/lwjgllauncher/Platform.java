package dev.lwjgllauncher;

import java.util.Locale;

/** Detects the host OS/CPU and maps it to an LWJGL 3 natives classifier. */
public enum Platform {
    LINUX_X64("natives-linux"),
    LINUX_ARM64("natives-linux-arm64"),
    LINUX_ARM32("natives-linux-arm32"),
    LINUX_PPC64LE("natives-linux-ppc64le"),
    LINUX_RISCV64("natives-linux-riscv64"),
    MACOS_X64("natives-macos"),
    MACOS_ARM64("natives-macos-arm64"),
    WINDOWS_X64("natives-windows"),
    WINDOWS_X86("natives-windows-x86"),
    WINDOWS_ARM64("natives-windows-arm64");

    private final String classifier;

    Platform(String classifier) {
        this.classifier = classifier;
    }

    public String classifier() {
        return classifier;
    }

    public boolean isMac() {
        return this == MACOS_X64 || this == MACOS_ARM64;
    }

    public boolean isWindows() {
        return name().startsWith("WINDOWS");
    }

    public static Platform current() {
        String os = System.getProperty("os.name", "").toLowerCase(Locale.ROOT);
        String arch = System.getProperty("os.arch", "").toLowerCase(Locale.ROOT);
        boolean arm64 = arch.equals("aarch64") || arch.equals("arm64");
        boolean is64 = arch.contains("64");

        if (os.contains("win")) {
            if (arm64) return WINDOWS_ARM64;
            return is64 ? WINDOWS_X64 : WINDOWS_X86;
        }
        if (os.contains("mac") || os.contains("darwin")) {
            return arm64 ? MACOS_ARM64 : MACOS_X64;
        }
        if (os.contains("linux") || os.contains("nux") || os.contains("bsd")) {
            if (arm64) return LINUX_ARM64;
            if (arch.startsWith("arm")) return LINUX_ARM32;
            if (arch.equals("ppc64le")) return LINUX_PPC64LE;
            if (arch.equals("riscv64")) return LINUX_RISCV64;
            return LINUX_X64;
        }
        throw new IllegalStateException("Unsupported platform: " + os + " / " + arch);
    }

    public static Platform fromClassifier(String classifier) {
        for (Platform p : values()) {
            if (p.classifier.equals(classifier)) return p;
        }
        throw new IllegalArgumentException("Unknown natives classifier: " + classifier);
    }
}
