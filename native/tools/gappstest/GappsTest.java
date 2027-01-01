// GoogleApps.java on a PC, against an unpacked Android 17: stage A17_DIR ZIP | start | leave
// (javac with it, RootBuilder, SuperImage, Erofs, Ext4, apksig.jar and android.jar; fsck.erofs from erofs-utils)
package io.github.harryl0l.a17;
import java.io.*;
public class GappsTest {
  public static void main(String[] a) throws Exception {
    GoogleApps g = new GoogleApps(new File(a[1]));
    long t = System.nanoTime(); long[] d = {0};
    try {
      switch (a[0]) {
        case "stage": g.stage(new FileInputStream(a[2]), "37", d, argv -> {
          String[] c = new String[argv.length]; for (int i = 0; i < c.length; i++) c[i] = argv[i].replace("/data/local", a[1] + "/root/data/local");
          try { Process p = new ProcessBuilder(c).redirectErrorStream(true).start(); p.getInputStream().readAllBytes(); p.waitFor(); } catch (InterruptedException e) { throw new IOException(e); } }); break;
        case "start": System.out.println("changed " + g.beforeStart()); break;
        case "leave": g.leave(true); break;
      }
    } catch (IOException e) { System.out.println("refused: " + e.getMessage()); }
    System.out.printf("%s: %d MB read, %.1f s; installed %b waiting %b leaving %b%n", a[0], d[0] >> 20, (System.nanoTime() - t) / 1e9, g.installed(), g.waiting(), g.leaving());
  }
}
