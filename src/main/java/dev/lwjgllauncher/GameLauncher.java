package dev.lwjgllauncher;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;
import java.util.jar.Attributes;
import java.util.jar.JarFile;
import java.util.jar.Manifest;

/** Builds the JVM command line for a game and runs it as a child process. */
public final class GameLauncher {
    private GameLauncher() {
    }

    public static List<String> buildCommand(Profile profile, Platform platform, List<Path> lwjglJars) throws IOException {
        Path gameJar = Path.of(profile.gameJar).toAbsolutePath();
        if (!Files.exists(gameJar)) {
            throw new IOException("Game jar/directory not found: " + gameJar);
        }
        String mainClass = profile.mainClass.isBlank() ? readMainClass(gameJar) : profile.mainClass.trim();
        if (mainClass == null) {
            throw new IOException("No main class given and " + gameJar.getFileName() + " has no Main-Class in its manifest");
        }

        List<String> cmd = new ArrayList<>();
        cmd.add(resolveJava(profile.javaPath, platform));
        if (profile.maxMemoryMb > 0) cmd.add("-Xmx" + profile.maxMemoryMb + "m");
        // GLFW on macOS must run on the process's first thread.
        if (platform.isMac()) cmd.add("-XstartOnFirstThread");
        // Keep extracted natives inside the launcher home rather than the system temp dir.
        cmd.add("-Dorg.lwjgl.system.SharedLibraryExtractPath="
                + Profile.launcherHome().resolve("natives").toAbsolutePath());
        cmd.addAll(splitArgs(profile.jvmArgs));

        StringBuilder cp = new StringBuilder(gameJar.toString());
        for (Path jar : lwjglJars) {
            cp.append(File.pathSeparatorChar).append(jar.toAbsolutePath());
        }
        cmd.add("-cp");
        cmd.add(cp.toString());
        cmd.add(mainClass);
        cmd.addAll(splitArgs(profile.gameArgs));
        return cmd;
    }

    /** Starts the process; stdout and stderr are merged and streamed line by line to {@code log}. */
    public static Process start(List<String> command, Path workingDir, Consumer<String> log) throws IOException {
        ProcessBuilder pb = new ProcessBuilder(command).redirectErrorStream(true);
        if (workingDir != null) {
            Files.createDirectories(workingDir);
            pb.directory(workingDir.toFile());
        }
        Process process = pb.start();
        Thread pump = new Thread(() -> {
            try (BufferedReader r = new BufferedReader(new InputStreamReader(process.getInputStream(), StandardCharsets.UTF_8))) {
                String line;
                while ((line = r.readLine()) != null) log.accept(line);
            } catch (IOException ignored) {
                // stream closed when the process exits
            }
        }, "game-output");
        pump.setDaemon(true);
        pump.start();
        return process;
    }

    static String readMainClass(Path gameJar) throws IOException {
        if (!Files.isRegularFile(gameJar)) return null;
        try (JarFile jar = new JarFile(gameJar.toFile())) {
            Manifest mf = jar.getManifest();
            return mf == null ? null : mf.getMainAttributes().getValue(Attributes.Name.MAIN_CLASS);
        }
    }

    static String resolveJava(String configured, Platform platform) {
        if (configured != null && !configured.isBlank()) return configured.trim();
        String exe = platform.isWindows() ? "java.exe" : "java";
        Path fromHome = Path.of(System.getProperty("java.home"), "bin", exe);
        return Files.isExecutable(fromHome) ? fromHome.toString() : "java";
    }

    /** Splits a command-line string on whitespace, honouring single and double quotes. */
    static List<String> splitArgs(String s) {
        List<String> out = new ArrayList<>();
        if (s == null) return out;
        StringBuilder cur = new StringBuilder();
        char quote = 0;
        boolean inToken = false;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (quote != 0) {
                if (c == quote) quote = 0;
                else cur.append(c);
            } else if (c == '"' || c == '\'') {
                quote = c;
                inToken = true;
            } else if (Character.isWhitespace(c)) {
                if (inToken) {
                    out.add(cur.toString());
                    cur.setLength(0);
                    inToken = false;
                }
            } else {
                cur.append(c);
                inToken = true;
            }
        }
        if (inToken) out.add(cur.toString());
        return out;
    }
}
