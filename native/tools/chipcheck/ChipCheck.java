import android.security.keystore.KeyGenParameterSpec;
import java.nio.charset.StandardCharsets;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.security.cert.Certificate;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * What the phone's security chip signs about the system that made a key (key
 * attestation), in plain words. Runs in Termux by app_process; makes one key and
 * deletes it. Prints no serial number or other identifier.
 */
public final class ChipCheck {
    /** SHA-256 of Google's attestation root keys (android.googleapis.com/attestation/root). */
    private static final List<String> GOOGLE = Arrays.asList(
            "feb2ea7551ee316ed4bb443c8293b884dbfdea40b603ee3e4f4a897e4580fbae",
            "3ee44512a1af2beb39c889490c60ea3f82e43f5d5a5532f5ab9419f676cd07ec");
    private static final String ALIAS = "chipcheck", EXTENSION = "1.3.6.1.4.1.11129.2.1.17";
    private static final String[] LEVEL = {"software only, no chip", "the phone's security hardware (TEE)", "a separate security chip (StrongBox)"};
    private static final String[] BOOT = {"Verified (the maker's own system)", "SelfSigned (another system, locked)", "Unverified (bootloader unlocked)", "Failed"};

    /** One DER element: its tag number and where its contents are. */
    private static final class Der {
        final byte[] b; final int tag, from, to;
        Der(byte[] b, int at, int end) {
            this.b = b;
            int t = b[at++] & 0x1f;
            if (t == 0x1f) { t = 0; int c; do { c = b[at++]; t = t << 7 | c & 0x7f; } while (c < 0); }
            int n = b[at++] & 0xff;
            if (n > 0x80) { int k = n & 0x7f; n = 0; while (k-- > 0) n = n << 8 | b[at++] & 0xff; }
            tag = t; from = at; to = at + n;
            if (n < 0 || to > end) throw new IllegalArgumentException("bad DER");
        }
        Der(byte[] b) { this(b, 0, b.length); }
        List<Der> list() {
            List<Der> l = new ArrayList<>();
            for (int at = from; at < to; ) { Der d = new Der(b, at, to); l.add(d); at = d.to; }
            return l;
        }
        byte[] bytes() { return Arrays.copyOfRange(b, from, to); }
        long number() { long v = 0; for (int i = from; i < to; i++) v = v << 8 | b[i] & 0xff; return v; }
        /** The value with this tag in an authorization list, or null. */
        Der find(int t) { for (Der d : list()) if (d.tag == t) return d.list().get(0); return null; }
    }

    private static String pick(String[] names, long i) {
        return i >= 0 && i < names.length ? names[(int) i] : "unknown (" + i + ")";
    }

    private static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format("%02x", x));
        return s.toString();
    }

    public static void main(String[] args) {
        int code = 0;
        try {
            check();
        } catch (Throwable t) {
            System.out.println("It didn't work: " + t);
            StackTraceElement[] at = t.getStackTrace();
            for (int i = 0; i < at.length && i < 6; i++) System.out.println("  at " + at[i]);
            for (Throwable c = t.getCause(); c != null; c = c.getCause()) System.out.println("  because: " + c);
            code = 1;
        }
        System.out.flush();
        System.exit(code);
    }

    /**
     * Android 13 tells its key provisioning app, through the program's Application,
     * that an attested key was made. Termux's programs have no Application (it
     * crashed there, the key was made already) and can't reach that app: this one
     * says so with the exception Android expects then, and carries on.
     */
    private static final class NoApp extends android.app.Application {
        @Override public android.content.pm.PackageManager getPackageManager() {
            throw NoApp.<RuntimeException>as(new android.os.RemoteException("no app here"));
        }
        @SuppressWarnings("unchecked")
        private static <T extends Throwable> T as(Throwable t) throws T { throw (T) t; }
    }

    static void beAnApp() throws Exception {
        // asks the Application as it loads, and takes none for an answer
        Class.forName("android.app.AppOpsManager");
        if (android.os.Looper.getMainLooper() == null) android.os.Looper.prepareMainLooper();
        Class<?> c = Class.forName("android.app.ActivityThread");
        java.lang.reflect.Constructor<?> make = c.getDeclaredConstructor();
        make.setAccessible(true);
        Object thread = make.newInstance();
        java.lang.reflect.Field app = c.getDeclaredField("mInitialApplication"), now = c.getDeclaredField("sCurrentActivityThread");
        app.setAccessible(true);
        now.setAccessible(true);
        app.set(thread, new NoApp());
        now.set(null, thread);
    }

    private static void beNoApp() throws Exception {
        java.lang.reflect.Field now = Class.forName("android.app.ActivityThread").getDeclaredField("sCurrentActivityThread");
        now.setAccessible(true);
        now.set(null, null);
    }

    private static void check() throws Exception {
        // what an app's process does as it starts
        for (String c : new String[] {"android.security.keystore2.AndroidKeyStoreProvider", "android.security.keystore.AndroidKeyStoreProvider"})
            try { Class.forName(c).getMethod("install").invoke(null); break; } catch (ClassNotFoundException e) { }
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        byte[] challenge = new byte[16];
        new SecureRandom().nextBytes(challenge);
        Certificate[] chain;
        try {
            KeyPairGenerator g = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
            g.initialize(new KeyGenParameterSpec.Builder(ALIAS, 4 /* PURPOSE_SIGN */)
                    .setDigests("SHA-256").setAttestationChallenge(challenge).build());
            beAnApp();
            try { g.generateKeyPair(); } finally { beNoApp(); }
            chain = store.getCertificateChain(ALIAS);
        } finally {
            store.deleteEntry(ALIAS);
        }
        for (int i = 0; i < chain.length; i++) chain[i].verify(chain[Math.min(i + 1, chain.length - 1)].getPublicKey());
        String root = hex(MessageDigest.getInstance("SHA-256").digest(chain[chain.length - 1].getPublicKey().getEncoded()));

        byte[] x = ((X509Certificate) chain[0]).getExtensionValue(EXTENSION);
        if (x == null) throw new IllegalStateException("the key came without a statement");
        List<Der> d = new Der(new Der(x).bytes()).list();
        if (!Arrays.equals(d.get(4).bytes(), challenge)) throw new IllegalStateException("the statement isn't for this key");
        Der soft = d.get(6), hard = d.get(7);
        long level = d.get(1).number();

        System.out.println("The signed statement about this system");
        boolean google = GOOGLE.contains(root);
        System.out.println("  Signed by:       " + pick(LEVEL, level) + (google ? "" : " - it says, but nothing proves it"));
        System.out.println("  Leads to Google: " + (google ? "yes, a real Google root" : "NO, so Google won't believe the rest"));
        Der boot = hard.find(704);
        if (boot == null) System.out.println("  Started system:  not stated by hardware");
        else {
            System.out.println("  Bootloader:      " + (boot.list().get(1).number() != 0 ? "locked" : "UNLOCKED"));
            System.out.println("  Started system:  " + pick(BOOT, boot.list().get(2).number()));
        }
        Der os = hard.find(705), patch = hard.find(706);
        System.out.println("  Android version: " + (os == null ? "not stated by hardware" : String.valueOf(os.number() / 10000)));
        System.out.println("  Security patch:  " + (patch == null ? "not stated by hardware" : patch.number() / 100 + "-" + String.format("%02d", patch.number() % 100)));
        Der id = soft.find(709);
        if (id == null) id = hard.find(709);
        StringBuilder apps = new StringBuilder();
        if (id != null) for (Der p : new Der(id.bytes()).list().get(0).list())
            apps.append(apps.length() > 0 ? ", " : "").append(new String(p.list().get(0).bytes(), StandardCharsets.UTF_8));
        System.out.println("  App asking:      " + (apps.length() == 0 ? "not stated" : apps));
    }
}
