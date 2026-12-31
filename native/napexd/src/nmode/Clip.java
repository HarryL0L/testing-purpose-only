package nmode;

import android.content.ClipData;
import android.content.ClipDescription;
import android.os.IBinder;
import android.os.PersistableBundle;
import android.os.ServiceManager;
import java.lang.reflect.Method;
import java.util.Base64;

/**
 * Prints Android 17's clipboard, if it was copied at another time than SEEN:
 *
 *   TIMESTAMP SENSITIVE BASE64     (TIMESTAMP alone: nothing to pass on)
 *
 * A program of its own, as the shell's uid: of what runs here only that may
 * read the clipboard without having the focus. PhoneLink runs it when the user
 * leaves Android 17's screen.
 *
 *   su 2000 app_process64 /system/bin nmode.Clip SEEN
 */
public final class Clip {
  static final String SENSITIVE = "android.content.extra.IS_SENSITIVE";
  static final int MAX = 100_000;  // characters: binder's limit is near 1 MB for everything

  public static void main(String[] args) throws Exception {
    Object service = Class.forName("android.content.IClipboard$Stub")
        .getMethod("asInterface", IBinder.class).invoke(null, ServiceManager.checkService("clipboard"));
    ClipDescription d = (ClipDescription) call(service, "getPrimaryClipDescription");
    if (d != null && d.getTimestamp() != Long.parseLong(args[0])) {
      // (only this makes Android say that something was pasted)
      ClipData c = d.hasMimeType("text/*") ? (ClipData) call(service, "getPrimaryClip") : null;
      CharSequence t = c != null && c.getItemCount() > 0 ? c.getItemAt(0).getText() : null;
      PersistableBundle b = d.getExtras();
      System.out.println(d.getTimestamp() + (t == null || t.length() == 0 || t.length() > MAX ? ""
          : " " + (b != null && b.getBoolean(SENSITIVE, false) ? 1 : 0) + " "
              + Base64.getEncoder().encodeToString(t.toString().getBytes("UTF-8"))));
    }
    System.exit(0);
  }

  private static Object call(Object service, String name) throws Exception {
    Method m = service.getClass().getMethod(name, String.class, String.class, int.class, int.class);
    m.setAccessible(true);
    return m.invoke(service, "com.android.shell", null, 0, 0);  // user 0, the phone's own screen
  }

  private Clip() {}
}
