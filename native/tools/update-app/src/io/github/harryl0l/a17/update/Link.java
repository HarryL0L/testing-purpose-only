package io.github.harryl0l.a17.update;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.Map;
import java.util.TreeMap;

/**
 * The updater itself is the app's, on the phone (UpdateLink.java there, which
 * lists the words). One request per connection: a word, then its state back.
 */
final class Link {
    static Map<String, String> ask(String word) throws IOException {
        try (LocalSocket s = new LocalSocket()) {
            s.connect(new LocalSocketAddress("nupdate"));
            s.setSoTimeout(5000);
            s.getOutputStream().write((word + "\n").getBytes(StandardCharsets.UTF_8));
            BufferedReader r = new BufferedReader(
                    new InputStreamReader(s.getInputStream(), StandardCharsets.UTF_8));
            Map<String, String> m = new TreeMap<>();
            for (String l; (l = r.readLine()) != null; ) {
                int i = l.indexOf('=');
                if (i > 0) m.put(l.substring(0, i), l.substring(i + 1));
            }
            if (!m.containsKey("state")) throw new IOException("no answer");
            return m;
        }
    }

    private Link() {}
}
