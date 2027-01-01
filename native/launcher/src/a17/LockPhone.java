package a17;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;

/** Asks the phone's app (its PhoneLink, socket "nphone") to lock the phone. */
public final class LockPhone extends Thread {
    public static void now() { new LockPhone().start(); }

    @Override public void run() {
        try (LocalSocket s = new LocalSocket()) {
            s.connect(new LocalSocketAddress("nphone"));
            s.getOutputStream().write("lock\n".getBytes());
            s.shutdownOutput();
            s.getInputStream().read();  // until it has been read
        } catch (Exception e) {
            android.util.Log.w("a17", "lock: " + e);
        }
    }
}
