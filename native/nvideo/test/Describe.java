package io.github.harryl0l.a17;

import java.nio.file.Files;
import java.nio.file.Paths;

/** What the app would tell Android 17 about this phone, software decoders too: into the folder given. */
public final class Describe {
    public static void main(String[] a) throws Exception {
        StringBuilder conf = new StringBuilder(), xml = new StringBuilder(), said = new StringBuilder();
        PhoneVideo.describe(conf, xml, said, false);
        Files.write(Paths.get(a[0], "c2phone.conf"), conf.toString().getBytes("UTF-8"));
        Files.write(Paths.get(a[0], "media_codecs_c2.xml"), xml.toString().getBytes("UTF-8"));
        System.out.println(said);
        System.out.flush();
        System.exit(0);
    }
}
