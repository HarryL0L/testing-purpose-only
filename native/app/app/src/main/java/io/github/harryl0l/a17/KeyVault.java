package io.github.harryl0l.a17;

import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyProperties;
import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.SecretKeyFactory;
import javax.crypto.spec.GCMParameterSpec;

/**
 * The secret that locks Android 17's keys (native/nkeys). On disk it's encrypted
 * by an AES key in the phone's chip, which never leaves it; KeyMint gets it at
 * each start, by the abstract socket "nkeys", once.
 */
final class KeyVault {
    private static final String TAG = "a17-keys", ALIAS = "a17-keys", SOCKET = "nkeys";
    private static final String GCM = "AES/GCM/NoPadding";
    private static final int IV = 12, SECRET = 32;

    /** For the Log screen: what happened at this start. */
    static volatile String status = "not started yet";

    private static LocalServerSocket waiting;

    /** In dir: not one that is backed up, as another phone's chip can't open it. */
    static File file(File dir) { return new File(dir, "keys.locked"); }

    /**
     * The secret, made the first time. An exception with file() there: the chip
     * doesn't open it. (Never a new one then: it would lose the keys.)
     */
    static byte[] open(File dir) throws GeneralSecurityException, IOException {
        File f = file(dir);
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        if (f.exists()) return unseal(ks, Files.readAllBytes(f.toPath()));
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setKeySize(256)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        SecretKey key = g.generateKey();
        byte[] secret = new byte[SECRET];
        new SecureRandom().nextBytes(secret);
        Cipher e = Cipher.getInstance(GCM);
        e.init(Cipher.ENCRYPT_MODE, key);
        byte[] sealed = e.doFinal(secret), iv = e.getIV();
        if (iv.length != IV) throw new GeneralSecurityException("an IV of " + iv.length);
        File tmp = new File(f.getPath() + ".new");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(iv);
            out.write(sealed);
            out.getFD().sync();
        }
        // it becomes the secret only if it can be had again
        if (!Arrays.equals(secret, unseal(ks, Files.readAllBytes(tmp.toPath())))) {
            tmp.delete();
            throw new GeneralSecurityException("the chip gave another secret back");
        }
        if (!tmp.renameTo(f)) throw new IOException("can't keep the secret");
        return secret;
    }

    private static byte[] unseal(KeyStore ks, byte[] b) throws GeneralSecurityException, IOException {
        if (b.length <= IV) throw new IOException("keys.locked is cut off");
        SecretKey key = (SecretKey) ks.getKey(ALIAS, null);
        if (key == null) throw new GeneralSecurityException("the chip's key is gone");
        Cipher d = Cipher.getInstance(GCM);
        d.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(128, b, 0, IV));
        byte[] secret = d.doFinal(b, IV, b.length - IV);
        if (secret.length != SECRET) throw new IOException("keys.locked holds something else");
        return secret;
    }

    /** What the phone says about where that key is: not every phone has such a chip. */
    private static String where() {
        try {
            KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
            ks.load(null);
            SecretKey key = (SecretKey) ks.getKey(ALIAS, null);
            KeyInfo i = (KeyInfo) SecretKeyFactory.getInstance(key.getAlgorithm(), "AndroidKeyStore")
                    .getKeySpec(key, KeyInfo.class);
            return i.isInsideSecureHardware() ? "the phone's chip" : "the phone's software (it has no chip for it)";
        } catch (GeneralSecurityException | IOException | RuntimeException e) {
            return "the phone (it doesn't say where: " + e + ")";
        }
    }

    /** Waits for KeyMint, on a thread of its own, and wipes the secret. */
    static synchronized void serve(byte[] secret) throws IOException {
        close(waiting);  // a start that ended before KeyMint asked
        LocalServerSocket server = waiting = new LocalServerSocket(SOCKET);
        status = "KeyMint hasn't asked for the secret";
        new Thread(() -> {
            // KeyMint starts before any app of Android 17's, and only the first is answered
            try {
                for (boolean given = false; !given; ) {
                    try (LocalSocket s = server.accept()) {
                        if (s.getPeerCredentials().getUid() != android.os.Process.myUid()) continue;
                        s.getOutputStream().write(secret);
                        given = true;
                    }
                }
                status = "locked by " + where();
            } catch (IOException e) {
                Log.w(TAG, "nkeys", e);
            } finally {
                Arrays.fill(secret, (byte) 0);
                close(server);
            }
        }, TAG).start();
    }

    private static void close(LocalServerSocket s) {
        if (s == null) return;
        try {
            // accept() doesn't return when the socket is closed under it
            android.system.Os.shutdown(s.getFileDescriptor(), android.system.OsConstants.SHUT_RDWR);
        } catch (android.system.ErrnoException | RuntimeException e) {
            // closed already
        }
        try {
            s.close();
        } catch (IOException e) {
            // the same
        }
    }

    private KeyVault() {}
}
