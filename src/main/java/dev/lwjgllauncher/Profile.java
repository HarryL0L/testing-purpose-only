package dev.lwjgllauncher;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Properties;

/** Launch settings, persisted as a properties file in the launcher's home directory. */
public final class Profile {
    public static final List<String> DEFAULT_MODULES = List.of("lwjgl", "lwjgl-glfw", "lwjgl-opengl", "lwjgl-openal", "lwjgl-stb");

    public String gameJar = "";
    public String mainClass = "";
    public String lwjglVersion = "3.3.6";
    public List<String> modules = new ArrayList<>(DEFAULT_MODULES);
    public int maxMemoryMb = 2048;
    public String jvmArgs = "";
    public String gameArgs = "";
    public String javaPath = "";
    public String workingDir = "";

    public static Path launcherHome() {
        String override = System.getenv("LWJGL_LAUNCHER_HOME");
        if (override != null && !override.isBlank()) return Path.of(override);
        return Path.of(System.getProperty("user.home"), ".lwjgl-launcher");
    }

    public static Path defaultFile() {
        return launcherHome().resolve("profile.properties");
    }

    public static Profile load(Path file) {
        Profile p = new Profile();
        if (!Files.isRegularFile(file)) return p;
        Properties props = new Properties();
        try (InputStream in = Files.newInputStream(file)) {
            props.load(in);
        } catch (IOException e) {
            System.err.println("Could not read profile " + file + ": " + e.getMessage());
            return p;
        }
        p.gameJar = props.getProperty("gameJar", p.gameJar);
        p.mainClass = props.getProperty("mainClass", p.mainClass);
        p.lwjglVersion = props.getProperty("lwjglVersion", p.lwjglVersion);
        String mods = props.getProperty("modules");
        if (mods != null && !mods.isBlank()) {
            p.modules = new ArrayList<>(Arrays.asList(mods.split("\\s*,\\s*")));
        }
        try {
            p.maxMemoryMb = Integer.parseInt(props.getProperty("maxMemoryMb", String.valueOf(p.maxMemoryMb)));
        } catch (NumberFormatException ignored) {
        }
        p.jvmArgs = props.getProperty("jvmArgs", p.jvmArgs);
        p.gameArgs = props.getProperty("gameArgs", p.gameArgs);
        p.javaPath = props.getProperty("javaPath", p.javaPath);
        p.workingDir = props.getProperty("workingDir", p.workingDir);
        return p;
    }

    public void save(Path file) throws IOException {
        Files.createDirectories(file.getParent());
        Properties props = new Properties();
        props.setProperty("gameJar", gameJar);
        props.setProperty("mainClass", mainClass);
        props.setProperty("lwjglVersion", lwjglVersion);
        props.setProperty("modules", String.join(",", modules));
        props.setProperty("maxMemoryMb", String.valueOf(maxMemoryMb));
        props.setProperty("jvmArgs", jvmArgs);
        props.setProperty("gameArgs", gameArgs);
        props.setProperty("javaPath", javaPath);
        props.setProperty("workingDir", workingDir);
        try (OutputStream out = Files.newOutputStream(file)) {
            props.store(out, "LWJGL Launcher profile");
        }
    }
}
