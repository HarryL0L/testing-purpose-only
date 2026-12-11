package dev.lwjgllauncher;

import java.awt.GraphicsEnvironment;
import java.io.File;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.stream.Collectors;

/** Entry point: opens the GUI by default, or runs headless when given command-line actions. */
public final class Main {
    private static final String USAGE = String.join("\n",
            "Usage: java -jar lwjgl-launcher.jar [options]",
            "",
            "With no options (and a display available) the launcher window opens.",
            "",
            "Actions (run without a window):",
            "  --launch             Resolve LWJGL and start the game",
            "  --dry-run            Resolve LWJGL and print the command instead of running it",
            "  --classpath          Resolve LWJGL and print its classpath (for compiling against it)",
            "  --list-versions      Print the LWJGL 3 versions on Maven Central",
            "",
            "Settings (override the saved profile):",
            "  --profile FILE       Profile file (default: ~/.lwjgl-launcher/profile.properties)",
            "  --jar PATH           Game jar (or classes directory)",
            "  --main CLASS         Main class (default: Main-Class from the jar manifest)",
            "  --lwjgl VERSION      LWJGL version, e.g. 3.3.6",
            "  --modules a,b,c      LWJGL modules, e.g. lwjgl,lwjgl-glfw,lwjgl-opengl",
            "  --xmx MB             Max heap in MB",
            "  --jvm-args \"...\"     Extra JVM arguments",
            "  --args \"...\"         Arguments passed to the game",
            "  --java PATH          Java executable to run the game with",
            "  --workdir DIR        Working directory for the game",
            "  --natives CLASSIFIER Force a natives classifier, e.g. natives-windows",
            "  --save               Save the resulting settings back to the profile",
            "  --help               Show this help");

    private Main() {
    }

    public static void main(String[] argv) throws Exception {
        List<String> args = new ArrayList<>(Arrays.asList(argv));
        if (args.contains("--help") || args.contains("-h")) {
            System.out.println(USAGE);
            return;
        }

        Path profileFile = Profile.defaultFile();
        int pi = args.indexOf("--profile");
        if (pi >= 0 && pi + 1 < args.size()) profileFile = Path.of(args.get(pi + 1));
        Profile profile = Profile.load(profileFile);

        String action = null;
        boolean save = false;
        Platform platform = Platform.current();
        for (int i = 0; i < args.size(); i++) {
            String a = args.get(i);
            switch (a) {
                case "--launch", "--dry-run", "--classpath", "--list-versions" -> action = a;
                case "--save" -> save = true;
                case "--profile" -> i++;
                case "--jar" -> profile.gameJar = value(args, ++i, a);
                case "--main" -> profile.mainClass = value(args, ++i, a);
                case "--lwjgl" -> profile.lwjglVersion = value(args, ++i, a);
                case "--modules" -> profile.modules = Arrays.stream(value(args, ++i, a).split(","))
                        .map(String::trim).filter(s -> !s.isEmpty()).collect(Collectors.toList());
                case "--xmx" -> profile.maxMemoryMb = Integer.parseInt(value(args, ++i, a));
                case "--jvm-args" -> profile.jvmArgs = value(args, ++i, a);
                case "--args" -> profile.gameArgs = value(args, ++i, a);
                case "--java" -> profile.javaPath = value(args, ++i, a);
                case "--workdir" -> profile.workingDir = value(args, ++i, a);
                case "--natives" -> platform = Platform.fromClassifier(value(args, ++i, a));
                default -> fail("Unknown option: " + a);
            }
        }
        if (save) profile.save(profileFile);

        if (action == null) {
            if (GraphicsEnvironment.isHeadless()) {
                fail("No display available. Use --launch, --dry-run, --classpath or --list-versions.");
            }
            LauncherWindow.open(profile, profileFile);
            return;
        }

        // Log to stderr so --classpath / --dry-run output on stdout stays machine-readable.
        LwjglResolver resolver = new LwjglResolver(Profile.launcherHome().resolve("libraries"), System.err::println);
        if (action.equals("--list-versions")) {
            resolver.fetchVersions().forEach(System.out::println);
            return;
        }

        System.err.println("Platform: " + platform.classifier() + ", LWJGL " + profile.lwjglVersion
                + " " + profile.modules);
        List<Path> jars = resolver.resolve(profile.lwjglVersion, profile.modules, platform, (d, t) -> { });

        switch (action) {
            case "--classpath" -> System.out.println(jars.stream()
                    .map(p -> p.toAbsolutePath().toString())
                    .collect(Collectors.joining(File.pathSeparator)));
            case "--dry-run" -> System.out.println(String.join(" ",
                    GameLauncher.buildCommand(profile, platform, jars).stream().map(Main::quote).toList()));
            case "--launch" -> {
                List<String> cmd = GameLauncher.buildCommand(profile, platform, jars);
                Path wd = profile.workingDir.isBlank() ? null : Path.of(profile.workingDir);
                Process p = GameLauncher.start(cmd, wd, System.out::println);
                int code = p.waitFor();
                System.err.println("Game exited with code " + code);
                System.exit(code);
            }
            default -> throw new IllegalStateException(action);
        }
    }

    private static String value(List<String> args, int i, String option) {
        if (i >= args.size()) fail("Missing value for " + option);
        return args.get(i);
    }

    private static String quote(String s) {
        return s.isEmpty() || s.matches(".*[\\s\"'].*") ? "\"" + s.replace("\"", "\\\"") + "\"" : s;
    }

    private static void fail(String msg) {
        System.err.println(msg);
        System.err.println("Run with --help for usage.");
        System.exit(2);
    }
}
