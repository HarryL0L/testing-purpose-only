package dev.lwjgllauncher;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.time.Duration;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HexFormat;
import java.util.List;
import java.util.function.Consumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Downloads LWJGL 3 jars (and the natives jar for the host platform) from Maven Central into a local
 * cache, verifying each file against the SHA-1 checksum published next to it.
 */
public final class LwjglResolver {
    public static final String REPO = "https://repo1.maven.org/maven2";
    private static final String GROUP_PATH = "org/lwjgl";
    private static final Pattern VERSION_TAG = Pattern.compile("<version>([^<]+)</version>");

    /** Reports overall progress as (filesDone, filesTotal). */
    public interface Progress {
        void update(int done, int total);
    }

    private final Path libraryDir;
    private final Consumer<String> log;
    private final HttpClient http;

    public LwjglResolver(Path libraryDir, Consumer<String> log) {
        this.libraryDir = libraryDir;
        this.log = log;
        this.http = HttpClient.newBuilder()
                .followRedirects(HttpClient.Redirect.NORMAL)
                .connectTimeout(Duration.ofSeconds(15))
                .build();
    }

    /** Lists released LWJGL 3 versions, newest first. */
    public List<String> fetchVersions() throws IOException, InterruptedException {
        String xml = getString(REPO + "/" + GROUP_PATH + "/lwjgl/maven-metadata.xml");
        List<String> versions = new ArrayList<>();
        Matcher m = VERSION_TAG.matcher(xml);
        while (m.find()) {
            String v = m.group(1).trim();
            if (v.startsWith("3.") && !v.contains("SNAPSHOT")) versions.add(v);
        }
        Collections.reverse(versions);
        return versions;
    }

    /**
     * Resolves every module's main jar plus its natives jar for {@code platform}. Modules that publish
     * no natives for this platform (for example lwjgl-vulkan outside macOS) are resolved as Java-only.
     */
    public List<Path> resolve(String version, List<String> modules, Platform platform, Progress progress)
            throws IOException, InterruptedException {
        List<Path> jars = new ArrayList<>();
        int total = modules.size() * 2;
        int done = 0;
        for (String module : modules) {
            jars.add(fetch(module, version, null, true));
            progress.update(++done, total);
            Path natives = fetch(module, version, platform.classifier(), false);
            if (natives != null) jars.add(natives);
            progress.update(++done, total);
        }
        return jars;
    }

    /** Returns the cached file, downloading it first if needed; null if optional and not published. */
    private Path fetch(String artifact, String version, String classifier, boolean required)
            throws IOException, InterruptedException {
        String fileName = artifact + "-" + version + (classifier == null ? "" : "-" + classifier) + ".jar";
        String relative = GROUP_PATH + "/" + artifact + "/" + version + "/" + fileName;
        Path target = libraryDir.resolve(relative);
        Path shaFile = target.resolveSibling(fileName + ".sha1");
        Path missingMarker = target.resolveSibling(fileName + ".missing");

        if (Files.isRegularFile(target) && Files.isRegularFile(shaFile)) {
            String expected = Files.readString(shaFile).trim();
            if (expected.equalsIgnoreCase(sha1(target))) {
                log.accept("Cached    " + fileName);
                return target;
            }
            log.accept("Checksum mismatch, re-downloading " + fileName);
        }
        if (!required && Files.exists(missingMarker)) {
            return null;
        }

        String url = REPO + "/" + relative;
        String expectedSha;
        try {
            HttpResponse<String> shaResp = http.send(get(url + ".sha1"), HttpResponse.BodyHandlers.ofString());
            if (shaResp.statusCode() == 404) {
                if (required) throw new IOException("Not found on Maven Central: " + url);
                Files.createDirectories(missingMarker.getParent());
                Files.writeString(missingMarker, "");
                log.accept("No " + classifier + " natives for " + artifact + " (Java-only module)");
                return null;
            }
            if (shaResp.statusCode() != 200) {
                throw new IOException("HTTP " + shaResp.statusCode() + " for " + url + ".sha1");
            }
            // .sha1 files sometimes contain "<hash>  <filename>"
            expectedSha = shaResp.body().trim().split("\\s+")[0];
        } catch (IOException e) {
            if (Files.isRegularFile(target)) {
                log.accept("Offline? Using unverified cached " + fileName + " (" + e.getMessage() + ")");
                return target;
            }
            throw e;
        }

        log.accept("Download  " + fileName);
        Files.createDirectories(target.getParent());
        Path tmp = Files.createTempFile(target.getParent(), fileName, ".part");
        try {
            HttpResponse<InputStream> resp = http.send(get(url), HttpResponse.BodyHandlers.ofInputStream());
            if (resp.statusCode() != 200) {
                resp.body().close();
                throw new IOException("HTTP " + resp.statusCode() + " for " + url);
            }
            try (InputStream in = resp.body(); OutputStream out = Files.newOutputStream(tmp)) {
                in.transferTo(out);
            }
            String actual = sha1(tmp);
            if (!actual.equalsIgnoreCase(expectedSha)) {
                throw new IOException("SHA-1 mismatch for " + fileName + ": expected " + expectedSha + ", got " + actual);
            }
            Files.move(tmp, target, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            Files.writeString(shaFile, expectedSha);
            return target;
        } finally {
            Files.deleteIfExists(tmp);
        }
    }

    private HttpRequest get(String url) {
        return HttpRequest.newBuilder(URI.create(url))
                .timeout(Duration.ofMinutes(2))
                .header("User-Agent", "lwjgl-launcher/1.0")
                .GET()
                .build();
    }

    private String getString(String url) throws IOException, InterruptedException {
        HttpResponse<String> resp = http.send(get(url), HttpResponse.BodyHandlers.ofString(StandardCharsets.UTF_8));
        if (resp.statusCode() != 200) throw new IOException("HTTP " + resp.statusCode() + " for " + url);
        return resp.body();
    }

    static String sha1(Path file) throws IOException {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-1");
            try (InputStream in = Files.newInputStream(file)) {
                byte[] buf = new byte[64 * 1024];
                int n;
                while ((n = in.read(buf)) > 0) md.update(buf, 0, n);
            }
            return HexFormat.of().formatHex(md.digest());
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }
}
