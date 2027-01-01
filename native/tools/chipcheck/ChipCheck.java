import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import java.nio.charset.StandardCharsets;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.Signature;
import java.security.cert.Certificate;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.SecretKeyFactory;
import javax.crypto.spec.GCMParameterSpec;

/**
 * What the phone's security chip signs about the system that made a key (key
 * attestation), in plain words. Runs in Termux by app_process; makes two keys and
 * deletes them. Also signs words of ours and locks a secret away. Prints no serial number or other identifier.
 */
public final class ChipCheck {
    /** SHA-256 of Google's attestation root keys (android.googleapis.com/attestation/root). */
    private static final List<String> GOOGLE = Arrays.asList(
            "feb2ea7551ee316ed4bb443c8293b884dbfdea40b603ee3e4f4a897e4580fbae",
            "3ee44512a1af2beb39c889490c60ea3f82e43f5d5a5532f5ab9419f676cd07ec");
    private static final String ALIAS = "chipcheck", VAULT = "chipcheck-vault", EXTENSION = "1.3.6.1.4.1.11129.2.1.17";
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
        byte[] words = "Hello from Android 17".getBytes(StandardCharsets.UTF_8), signed;
        try {
            KeyPairGenerator g = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
            g.initialize(new KeyGenParameterSpec.Builder(ALIAS, 4 /* PURPOSE_SIGN */)
                    .setDigests("SHA-256").setAttestationChallenge(challenge).build());
            beAnApp();
            try { g.generateKeyPair(); } finally { beNoApp(); }
            chain = store.getCertificateChain(ALIAS);
            Signature s = Signature.getInstance("SHA256withECDSA");
            s.initSign((PrivateKey) store.getKey(ALIAS, null));
            s.update(words);
            signed = s.sign();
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

        // Any words of ours can be signed; the statement above is the chip's own.
        Signature v = Signature.getInstance("SHA256withECDSA");
        v.initVerify(chain[0].getPublicKey());
        v.update(words);
        boolean right = v.verify(signed);
        v.initVerify(chain[0].getPublicKey());
        v.update("Hello from Android 18".getBytes(StandardCharsets.UTF_8));
        System.out.println();
        System.out.println("Words of ours, signed with that key");
        System.out.println("  \"" + new String(words, StandardCharsets.UTF_8) + "\": " + (right ? "signed, and the signature is right" : "the signature is WRONG"));
        System.out.println("  Other words:     " + (v.verify(signed) ? "accepted, WRONG" : "refused, as they should be"));
        System.out.println("  What it proves:  the key above signed these words, not that they're true");
        vault(store);
    }

    /** Can it lock a secret away (what Android 17's own keys would need)? */
    private static void vault(KeyStore store) throws Exception {
        byte[] secret = new byte[32], back = null;
        new SecureRandom().nextBytes(secret);
        long lock = 0, open = 0;
        int level;
        boolean hidden, tampered = false;
        try {
            KeyGenerator g = KeyGenerator.getInstance("AES", "AndroidKeyStore");
            g.init(new KeyGenParameterSpec.Builder(VAULT, 3 /* PURPOSE_ENCRYPT | PURPOSE_DECRYPT */)
                    .setKeySize(256).setBlockModes("GCM").setEncryptionPaddings("NoPadding").build());
            g.generateKey();
            SecretKey k = (SecretKey) store.getKey(VAULT, null);
            hidden = k.getEncoded() == null;
            level = ((KeyInfo) SecretKeyFactory.getInstance("AES", "AndroidKeyStore").getKeySpec(k, KeyInfo.class)).getSecurityLevel();
            final int times = 10;
            for (int i = 0; i < times; i++) {
                long t = System.nanoTime();
                Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
                c.init(Cipher.ENCRYPT_MODE, k);
                byte[] locked = c.doFinal(secret);
                lock += System.nanoTime() - t;
                GCMParameterSpec iv = new GCMParameterSpec(128, c.getIV());
                t = System.nanoTime();
                c.init(Cipher.DECRYPT_MODE, k, iv);
                back = c.doFinal(locked);
                open += System.nanoTime() - t;
                if (!Arrays.equals(secret, back)) throw new IllegalStateException("the secret came back wrong");
                if (i == 0) {
                    locked[0] ^= 1;
                    c.init(Cipher.DECRYPT_MODE, k, iv);
                    try { c.doFinal(locked); } catch (java.security.GeneralSecurityException e) { tampered = true; }
                }
            }
            lock /= times;
            open /= times;
        } finally {
            store.deleteEntry(VAULT);
        }
        System.out.println();
        System.out.println("A secret of ours, locked with a key that stays inside");
        System.out.println("  Key is in:       " + pick(LEVEL, level));
        System.out.println("  Key readable:    " + (hidden ? "no" : "YES"));
        System.out.println("  Lock and open:   right 10 of 10 times, " + lock / 1000000 + " ms and " + open / 1000000 + " ms");
        System.out.println("  Changed by 1 bit: " + (tampered ? "refused" : "ACCEPTED"));
    }
}
