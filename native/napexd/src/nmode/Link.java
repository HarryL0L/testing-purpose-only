package nmode;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.os.SystemClock;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.util.function.Consumer;

/**
 * A connection to the host app (its PhoneLink, the abstract socket "nphone"):
 * a line of text per message, both ways, connected again whenever it breaks.
 * PhoneLink and PhoneHals say which there are.
 */
final class Link {
  private final Consumer<String> mLine;
  private OutputStream mOut;

  Link(String name, Consumer<String> line) {
    mLine = line;
    Thread t = new Thread(this::run, name);
    t.setDaemon(true);
    t.start();
  }

  private void run() {
    while (true) {
      try (LocalSocket s = new LocalSocket()) {
        s.connect(new LocalSocketAddress("nphone"));
        synchronized (this) {
          mOut = s.getOutputStream();
        }
        BufferedReader r = new BufferedReader(new InputStreamReader(s.getInputStream(), "UTF-8"));
        for (String l; (l = r.readLine()) != null; ) mLine.accept(l);
      } catch (IOException e) {
        // the app isn't there (yet)
      }
      synchronized (this) {
        mOut = null;
      }
      SystemClock.sleep(2000);
    }
  }

  /** Dropped when the app isn't there: all of it is about now. */
  synchronized void send(String line) {
    if (mOut == null) return;
    try {
      mOut.write((line + "\n").getBytes("UTF-8"));
    } catch (IOException e) {
      mOut = null;
    }
  }
}
