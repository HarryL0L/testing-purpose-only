import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProtection;
import java.io.File;
import java.nio.file.Files;
import java.security.*;
import java.security.cert.Certificate;
import java.util.Arrays;
import javax.crypto.*;
import javax.crypto.spec.*;

/** Keys that outlive a start: "make DIR TAG" makes them, "use DIR TAG" checks them, "drop DIR TAG" deletes them. */
public final class KeyTest {
    static int bad;
    static void is(String what, boolean ok) { System.out.println((ok ? "ok    " : "WRONG ") + what); if (!ok) bad++; }
    static KeyStore ks;
    static byte[] hmac(Key k) throws Exception { Mac m = Mac.getInstance("HmacSHA256"); m.init(k); return m.doFinal("words".getBytes()); }
    static KeyPair pair(String a, KeyGenParameterSpec.Builder b) throws Exception {
        KeyPairGenerator g = KeyPairGenerator.getInstance("EC", "AndroidKeyStore"); g.initialize(b.build()); return g.generateKeyPair(); }
    static boolean sign(String a) throws Exception {
        Signature s = Signature.getInstance("SHA256withECDSA"); s.initSign((PrivateKey) ks.getKey(a, null)); s.update(new byte[9]); byte[] x = s.sign();
        s = Signature.getInstance("SHA256withECDSA"); s.initVerify(ks.getCertificate(a).getPublicKey()); s.update(new byte[9]); return s.verify(x); }
    public static void main(String[] z) {
        try { run(z); } catch (Throwable t) { t.printStackTrace(System.out); bad++; }
        System.out.println(z[0] + " " + z[2] + ": " + bad + " wrong"); System.out.flush(); System.exit(bad); }
    static void run(String[] z) throws Exception {
        Class.forName("android.security.keystore2.AndroidKeyStoreProvider").getMethod("install").invoke(null);
        ks = KeyStore.getInstance("AndroidKeyStore"); ks.load(null);
        String t = "kt-" + z[2]; File ct = new File(z[1], t + ".ct"), mac = new File(z[1], t + ".mac");
        byte[] raw = new byte[32]; Arrays.fill(raw, (byte) 7);
        if (z[0].equals("make")) {
            KeyGenerator g = KeyGenerator.getInstance("AES", "AndroidKeyStore");
            g.init(new KeyGenParameterSpec.Builder(t + "a", 3).setBlockModes("GCM").setEncryptionPaddings("NoPadding").build());
            Cipher c = Cipher.getInstance("AES/GCM/NoPadding"); c.init(1, g.generateKey());
            byte[] e = c.doFinal("secret".getBytes()), o = Arrays.copyOf(c.getIV(), 12 + e.length); System.arraycopy(e, 0, o, 12, e.length);
            Files.write(ct.toPath(), o);
            ks.setEntry(t + "h", new KeyStore.SecretKeyEntry(new SecretKeySpec(raw, "HmacSHA256")), new KeyProtection.Builder(4).build());
            pair(t + "e", new KeyGenParameterSpec.Builder(t + "e", 4).setDigests("SHA-256").setAttestationChallenge(new byte[8]));
            pair(t + "k", new KeyGenParameterSpec.Builder(t + "k", 128).setDigests("SHA-256").setAttestationChallenge(new byte[8]));
            KeyPairGenerator r = KeyPairGenerator.getInstance("RSA", "AndroidKeyStore");
            r.initialize(new KeyGenParameterSpec.Builder(t + "r", 4).setDigests("SHA-256").setSignaturePaddings("PKCS1").setKeySize(2048).build()); r.generateKeyPair();
        }
        if (z[0].equals("drop")) { for (String s : new String[] {"a", "h", "e", "k", "r"}) ks.deleteEntry(t + s); ct.delete(); mac.delete(); is("gone", !ks.containsAlias(t + "a")); return; }
        byte[] o = Files.readAllBytes(ct.toPath());
        for (int i = 0; i < 2; i++) {
            Cipher c = Cipher.getInstance("AES/GCM/NoPadding"); c.init(2, ks.getKey(t + "a", null), new GCMParameterSpec(128, o, 0, 12));
            is("AES opens what it locked", "secret".equals(new String(c.doFinal(o, 12, o.length - 12))));
            Mac m = Mac.getInstance("HmacSHA256"); m.init(new SecretKeySpec(raw, "x"));
            is("imported HMAC", Arrays.equals(hmac(ks.getKey(t + "h", null)), m.doFinal("words".getBytes())));
            is("EC signs", sign(t + "e"));
            Signature s = Signature.getInstance("SHA256withRSA"); s.initSign((PrivateKey) ks.getKey(t + "r", null)); s.update(raw); byte[] x = s.sign();
            s = Signature.getInstance("SHA256withRSA"); s.initVerify(ks.getCertificate(t + "r").getPublicKey()); s.update(raw); is("RSA signs", s.verify(x));
        }
        // a key attested by another key of the app
        pair(t + "x", new KeyGenParameterSpec.Builder(t + "x", 4).setDigests("SHA-256").setAttestationChallenge(new byte[8]).setAttestKeyAlias(t + "k"));
        ks.getCertificate(t + "x").verify(ks.getCertificate(t + "k").getPublicKey());
        is("a key vouched for by another", sign(t + "x")); ks.deleteEntry(t + "x");
        KeyPairGenerator g = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
        is("attestation chain", ks.getCertificateChain(t + "e").length > 1);
    }
}
