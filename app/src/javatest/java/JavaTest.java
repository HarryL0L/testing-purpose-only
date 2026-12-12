import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.zip.Deflater;
import java.util.zip.Inflater;

/**
 * Runtime self-test, run by the launcher's "Java runtime test" button. Compiled for
 * Java 8 so the same jar checks every runtime. Prints one line per check; never calls
 * System.exit (that would end the :game process before its log is saved).
 */
public class JavaTest {
    private static int passed, failed;

    interface Check {
        String run() throws Exception;
    }

    private static void check(String name, Check c) {
        long t0 = System.nanoTime();
        try {
            String detail = c.run();
            passed++;
            System.out.println("PASS " + name + ": " + detail + ms(t0));
        } catch (Throwable e) {
            failed++;
            System.out.println("FAIL " + name + ": " + e + ms(t0));
            // short trace: the screen shows only the newest lines
            for (Throwable t = e; t != null; t = t.getCause()) {
                if (t != e) System.out.println("  caused by " + t);
                StackTraceElement[] st = t.getStackTrace();
                for (int i = 0; i < Math.min(3, st.length); i++) System.out.println("    at " + st[i]);
            }
        }
    }

    /** Checks Math against known values (to 1e-15 relative); null if all match. */
    private static String mathRound(double one) {
        double[][] cases = {
                {Math.sqrt(2 * one), 1.4142135623730951},
                {Math.sin(one), 0.8414709848078965},
                {Math.cos(one), 0.5403023058681398},
                {Math.tan(one), 1.5574077246549023},
                {Math.log(2 * one), 0.6931471805599453},
                {Math.log10(1000 * one), 3.0},
                {Math.exp(one), 2.718281828459045},
                {Math.pow(2 * one, 0.5), 1.4142135623730951},
                {Math.abs(-1.5 * one), 1.5},
                {(double) (float) Math.sqrt(9 * one), 3.0},
        };
        String[] names = {"sqrt(2)", "sin(1)", "cos(1)", "tan(1)", "log(2)", "log10(1000)", "exp(1)",
                "pow(2, 0.5)", "abs(-1.5)", "(float) sqrt(9)"};
        for (int i = 0; i < cases.length; i++) {
            double got = cases[i][0], want = cases[i][1];
            double diff = got > want ? got - want : want - got; // no Math here: it is under test
            if (!(diff <= want * 1e-15))
                return "Math." + names[i] + " = " + got + ", expected " + want;
        }
        return null;
    }

    private static double mathSum(int i) {
        double x = i * 1e-5;
        return Math.sqrt(x) + Math.sin(x) + Math.cos(x) + Math.tan(x) + Math.log(x + 1) + Math.log10(x + 1)
                + Math.exp(x) + Math.pow(x, 0.5) + Math.abs(-x) + (mathRound(1) == null ? 0 : 1);
    }

    private static String ms(long t0) {
        return String.format(" (%.0f ms)", (System.nanoTime() - t0) / 1e6);
    }

    private static String readAll(InputStream in) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        return new String(out.toByteArray(), "UTF-8");
    }

    public static void main(String[] args) throws Exception {
        long start = System.nanoTime();
        System.out.println(System.getProperty("java.vm.name") + " " + System.getProperty("java.runtime.version")
                + ", " + System.getProperty("os.name") + " " + System.getProperty("os.arch"));
        System.out.println("java.home=" + System.getProperty("java.home"));
        Runtime rt = Runtime.getRuntime();
        System.out.println("cpus=" + rt.availableProcessors() + ", max heap " + rt.maxMemory() / 1048576 + " MB"
                + ", timezone " + java.util.TimeZone.getDefault().getID()
                + ", encoding " + System.getProperty("file.encoding"));

        check("threads + JIT", () -> {
            ExecutorService ex = Executors.newFixedThreadPool(4);
            List<Future<Long>> fs = new ArrayList<>();
            long t0 = System.nanoTime();
            for (int t = 0; t < 4; t++) {
                final long seed = t;
                fs.add(ex.submit(() -> {
                    long x = seed;
                    for (int i = 0; i < 50_000_000; i++) x = x * 6364136223846793005L + 1442695040888963407L;
                    return x;
                }));
            }
            long sum = 0;
            for (Future<Long> f : fs) sum += f.get();
            ex.shutdown();
            double s = (System.nanoTime() - t0) / 1e9;
            return String.format("4 x 50M iterations, %.0f M/s, result %x", 200 / s, sum);
        });

        check("floating point", () -> {
            // Interpreted first, then again once the JIT has compiled mathRound: the two
            // paths pass doubles differently on 32-bit ARM.
            String first = mathRound(1);
            double sink = 0;
            for (int i = 0; i < 200_000; i++) sink += mathSum(i);
            String jit = mathRound(1);
            if (first != null) throw new IllegalStateException("interpreted: " + first);
            if (jit != null) throw new IllegalStateException("compiled: " + jit);
            String f = String.format("%.3f", 1.5);
            if (!"1.500".equals(f)) throw new IllegalStateException("String.format(\"%.3f\", 1.5) = " + f);
            return "Math.sqrt/sin/cos/tan/log/log10/exp/pow/abs, interpreted and compiled; format " + f
                    + (sink == 0 ? "" : "");
        });

        check("zip", () -> {
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < 1000; i++) sb.append("LWJGL launcher ");
            byte[] in = sb.toString().getBytes("UTF-8");
            Deflater d = new Deflater();
            d.setInput(in);
            d.finish();
            byte[] buf = new byte[65536];
            int n = d.deflate(buf);
            Inflater f = new Inflater();
            f.setInput(buf, 0, n);
            byte[] out = new byte[in.length];
            f.inflate(out);
            if (!Arrays.equals(in, out)) throw new IllegalStateException("round trip differs");
            return in.length + " -> " + n + " bytes and back";
        });

        check("garbage collection", () -> {
            List<byte[]> keep = new ArrayList<>();
            for (int i = 0; i < 5000; i++) {
                keep.add(new byte[100_000]);
                if (keep.size() > 50) keep.remove(0);
            }
            System.gc();
            return "500 MB allocated; heap now " + (rt.totalMemory() - rt.freeMemory()) / 1048576 + " MB used";
        });

        check("files", () -> {
            File f = new File(System.getProperty("java.io.tmpdir"), "javatest.tmp");
            try (FileOutputStream o = new FileOutputStream(f)) {
                o.write(new byte[1 << 20]);
            }
            long len = f.length();
            if (!f.delete()) throw new IllegalStateException("could not delete " + f);
            return "wrote and deleted " + len + " bytes in " + f.getParent();
        });

        check("child process", () -> {
            Process p = new ProcessBuilder("/system/bin/sh", "-c", "echo hello from sh; getprop ro.build.version.release")
                    .redirectErrorStream(true).start();
            String out = readAll(p.getInputStream()).trim().replace('\n', ' ');
            return "\"" + out + "\", exit " + p.waitFor();
        });

        check("HTTPS", () -> {
            // Minecraft's public version list: the same TLS stack sign-in and downloads use.
            HttpURLConnection c = (HttpURLConnection) new URL(
                    "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json").openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(15000);
            String body = readAll(c.getInputStream());
            String latest = body.replaceAll("(?s).*?\"release\"\\s*:\\s*\"([^\"]+)\".*", "$1");
            String proto = c instanceof javax.net.ssl.HttpsURLConnection
                    ? ((javax.net.ssl.HttpsURLConnection) c).getCipherSuite() : "?";
            return "HTTP " + c.getResponseCode() + ", " + body.length() + " bytes, latest release " + latest
                    + ", " + proto;
        });

        check("ImageIO", () -> {
            java.awt.image.BufferedImage img = new java.awt.image.BufferedImage(64, 64,
                    java.awt.image.BufferedImage.TYPE_INT_ARGB);
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            javax.imageio.ImageIO.write(img, "png", o);
            java.awt.image.BufferedImage back = javax.imageio.ImageIO.read(new java.io.ByteArrayInputStream(o.toByteArray()));
            return "PNG " + o.size() + " bytes, read back " + back.getWidth() + "x" + back.getHeight();
        });

        System.err.println("(this line went to stderr)");
        System.out.println(String.format("done: %d passed, %d failed, %.1f s", passed, failed,
                (System.nanoTime() - start) / 1e9));
    }
}
