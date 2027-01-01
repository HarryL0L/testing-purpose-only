package nmode;

import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.Binder;
import android.os.IBinder;
import android.os.ServiceManager;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;
import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.util.TreeMap;

/**
 * ninput: touches and keys from native mode's viewer, injected into Android
 * as the input manager's own events (as the `input` command does).
 *
 * The viewer connects to the abstract socket "ninput" and sends 16-byte
 * little-endian records: int kind, int pointer, int x, int y.
 *   kind 0/1/2/3  touch down / up / move / cancel at (x, y) in display pixels
 *   kind 4        key: x = Android key code, y = 1 down / 0 up
 *   kind 5        the viewer is on the phone's screen (again): wake up
 *   kind 6        another finger's place, for the touch record that follows
 *   kind 9        lock: Android sleeps as by its power button, and wakes (kind 5,
 *                 or a touch) with its lock screen
 *   kind 10       the viewer left the phone's screen
 *   kind 7/8      one more finger down / one of several up
 * pointer is the finger's id, for the touches. The phone's screen stays upright:
 * with Android turned, (x, y) is turned to its way up (Turn).
 *
 * It also keeps Android awake behind the phone's other apps, and tells the app
 * when it goes to sleep on the screen (Awake below).
 *
 *   app_process -cp napexd.jar / nmode.NInput
 */
public final class NInput {
  private static final int SOURCE_TOUCHSCREEN = 0x1002;
  private static final int SOURCE_KEYBOARD = 0x101;
  private static final int INJECT_ASYNC = 0;  // InputEventInjectionSync.NONE

  private static Object sManager;
  private static Method sInject;

  public static void main(String[] args) throws Exception {
    // system_server's input service comes up during boot
    while (ServiceManager.checkService("input") == null) Thread.sleep(500);
    Class<?> global = Class.forName("android.hardware.input.InputManagerGlobal");
    sManager = global.getMethod("getInstance").invoke(null);
    sInject = global.getMethod("injectInputEvent", InputEvent.class, int.class);
    Thread awake = new Thread(Awake::keep, "ninput-awake");
    awake.setDaemon(true);
    awake.start();
    LocalServerSocket server = new LocalServerSocket("ninput");
    System.err.println("ninput: listening");
    while (true) {
      LocalSocket s = server.accept();
      Thread t = new Thread(() -> serve(s), "ninput-client");
      t.start();
    }
  }

  private static int le(byte[] b, int off) {
    return (b[off] & 0xff) | (b[off + 1] & 0xff) << 8 | (b[off + 2] & 0xff) << 16 | (b[off + 3] & 0xff) << 24;
  }

  private static void serve(LocalSocket s) {
    long downTime = 0;
    boolean waking = false;  // this touch only wakes the screen
    TreeMap<Integer, int[]> fingers = new TreeMap<>();  // by pointer id: where
    Turn turn = Turn.now();
    byte[] rec = new byte[16];
    try (LocalSocket sock = s) {
      DataInputStream in = new DataInputStream(sock.getInputStream());
      while (true) {
        in.readFully(rec);
        int kind = le(rec, 0), id = le(rec, 4), x = le(rec, 8), y = le(rec, 12);
        long now = SystemClock.uptimeMillis();
        Awake.viewer(kind != 10);
        if (kind == 10) continue;
        if (kind == 0) waking = Awake.wake("touch");
        if (kind == 9) {
          Awake.sleep();
          continue;
        }
        if (kind != 4 && kind != 5 && waking) continue;
        if (kind == 5) {
          Awake.wake("viewer");
        } else if (kind != 4) {
          // the fingers on the screen; an event's others come first (kind 6)
          if (kind == 0) {
            fingers.clear();
            turn = Turn.now();
            downTime = now;
          }
          // (one that came down before the viewer connected: not begun here)
          if (kind == 7 ? fingers.isEmpty() : kind != 0 && !fingers.containsKey(id)) continue;
          fingers.put(id, turn.map(x, y));
          if (kind == 6) continue;
          int at = fingers.headMap(id).size() << MotionEvent.ACTION_POINTER_INDEX_SHIFT;
          touch(kind == 0 ? MotionEvent.ACTION_DOWN : kind == 1 ? MotionEvent.ACTION_UP
              : kind == 2 ? MotionEvent.ACTION_MOVE : kind == 3 ? MotionEvent.ACTION_CANCEL
              : kind == 7 ? MotionEvent.ACTION_POINTER_DOWN | at : MotionEvent.ACTION_POINTER_UP | at,
              downTime, now, fingers, kind == 1 || kind == 8 ? id : -1);
          if (kind == 1 || kind == 3) fingers.clear();
          if (kind == 8) fingers.remove(id);
        } else {
          KeyEvent e = new KeyEvent(now, now, y != 0 ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, x, 0);
          e.setSource(SOURCE_KEYBOARD);
          inject(e);
        }
      }
    } catch (EOFException e) {
      // the viewer went away
    } catch (Exception e) {
      System.err.println("ninput: " + e);
    }
    Awake.viewer(false);
    // the viewer went in the middle of a touch
    if (!fingers.isEmpty()) touch(MotionEvent.ACTION_CANCEL, downTime, SystemClock.uptimeMillis(), fingers, -1);
  }

  /** How Android's picture is turned on the screen, and the screen's size (upright). */
  private static final class Turn {
    private int mRotation, mWidth, mHeight;

    static Turn now() {
      Turn t = new Turn();
      try {
        Class<?> g = Class.forName("android.hardware.display.DisplayManagerGlobal");
        Object i = g.getMethod("getDisplayInfo", int.class).invoke(g.getMethod("getInstance").invoke(null), 0);
        Class<?> c = i.getClass();
        int w = c.getField("logicalWidth").getInt(i), h = c.getField("logicalHeight").getInt(i);
        t.mRotation = c.getField("rotation").getInt(i);
        t.mWidth = t.mRotation % 2 == 0 ? w : h;
        t.mHeight = t.mRotation % 2 == 0 ? h : w;
      } catch (Exception e) {
        System.err.println("ninput: rotation: " + e);
      }
      return t;
    }

    int[] map(int x, int y) {
      switch (mRotation) {
        case 1: return new int[] {y, mWidth - 1 - x};
        case 2: return new int[] {mWidth - 1 - x, mHeight - 1 - y};
        case 3: return new int[] {mHeight - 1 - y, x};
        default: return new int[] {x, y};
      }
    }
  }

  /** One event with all fingers on the screen; `up`: the id of the one that leaves. */
  private static void touch(int action, long downTime, long now, TreeMap<Integer, int[]> fingers, int up) {
    int n = fingers.size(), i = 0;
    MotionEvent.PointerProperties[] pp = new MotionEvent.PointerProperties[n];
    MotionEvent.PointerCoords[] pc = new MotionEvent.PointerCoords[n];
    for (java.util.Map.Entry<Integer, int[]> f : fingers.entrySet()) {
      pp[i] = new MotionEvent.PointerProperties();
      pp[i].id = f.getKey();
      // a finger, as `input tap` sends: apps such as Files ignore
      // pointers whose tool type is unknown
      pp[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
      pc[i] = new MotionEvent.PointerCoords();
      pc[i].x = f.getValue()[0];
      pc[i].y = f.getValue()[1];
      pc[i].pressure = f.getKey() == up ? 0f : 1f;
      pc[i].size = 1f;
      i++;
    }
    MotionEvent e = MotionEvent.obtain(downTime, now, action, n, pp, pc, 0, 0, 1f, 1f, 0, 0, SOURCE_TOUCHSCREEN, 0);
    inject(e);
    e.recycle();
  }

  /**
   * Android's own screen timeout runs while it is on the phone's screen; when it
   * ends (or its power menu or an app puts Android to sleep) the host app is told
   * "asleep" and switches the phone's screen off. A touch or the viewer wakes it
   * (injected touches by themselves don't). Behind the phone's other apps the
   * timeout must not run, or Android would be found locked after a minute away:
   * a screen wake lock then.
   */
  private static final class Awake {
    private static final int SCREEN_BRIGHT_WAKE_LOCK = 0x0a;
    private static final int WAKE_REASON_APPLICATION = 2;
    private static final int SLEEP_REASON_POWER_BUTTON = 4, SLEEP_NO_DOZE = 1;
    private static final IBinder sLock = new Binder();
    private static volatile Object sPower;
    private static final int ON_AFTER_RELEASE = 0x20000000;  // the timeout starts at the release
    private static boolean sHeld;
    private static volatile boolean sViewer;
    private static final Link sApp = new Link("nphone-in", l -> {});

    /** Whether Android is on the phone's screen. */
    static void viewer(boolean there) {
      if (there == sViewer) return;
      sViewer = there;
      hold();
    }

    private static synchronized void hold() {
      Object pm = sPower;
      boolean want = !sViewer;
      if (pm == null || want == sHeld) return;
      try {
        // (lock, flags, tag, package, WorkSource, history tag, display, callback)
        if (want) call(pm, "acquireWakeLock", sLock, SCREEN_BRIGHT_WAKE_LOCK | ON_AFTER_RELEASE, "ninput",
            "android", null, null, -1, null);
        else call(pm, "releaseWakeLock", sLock, 0);
        sHeld = want;
        Log.i("ninput", want ? "screen kept on" : "its own screen timeout");
      } catch (Exception e) {
        Log.e("ninput", "wake lock: " + why(e));
      }
    }

    static void keep() {
      IBinder held = null;
      boolean was = false;  // awake
      while (true) {
        try {
          // again when system_server has started again
          IBinder b = held != null && held.isBinderAlive() ? held : ServiceManager.checkService("power");
          if (b != null && b != held) {
            Object pm = Class.forName("android.os.IPowerManager$Stub")
                .getMethod("asInterface", IBinder.class).invoke(null, b);
            synchronized (Awake.class) {
              sPower = pm;
              sHeld = false;
            }
            held = b;
            hold();
            wake("start");
          }
          if (held != null) {
            boolean is = (Boolean) call(sPower, "isInteractive");
            if (was && !is && sViewer) {
              sApp.send("asleep");
              Log.i("ninput", "asleep");
            }
            was = is;
          }
        } catch (Exception e) {
          Log.e("ninput", "power: " + why(e));
        }
        SystemClock.sleep(held != null ? 1000 : 5000);
      }
    }

    /** Whether the screen was off (it comes on now). */
    static boolean wake(String why) {
      Object pm = sPower;
      if (pm == null) return false;
      try {
        if ((Boolean) call(pm, "isInteractive")) return false;
        call(pm, "wakeUp", SystemClock.uptimeMillis(), WAKE_REASON_APPLICATION, "ninput:" + why, "android");
        Log.i("ninput", "woken (" + why + ")");
        return true;
      } catch (Exception e) {
        Log.e("ninput", "wake: " + why(e));
        return false;
      }
    }

    static void sleep() {
      Object pm = sPower;
      if (pm == null) return;
      try {
        // (time, reason, flags)
        call(pm, "goToSleep", SystemClock.uptimeMillis(), SLEEP_REASON_POWER_BUTTON, SLEEP_NO_DOZE);
        Log.i("ninput", "asleep (two taps)");
      } catch (Exception e) {
        Log.e("ninput", "sleep: " + why(e));
      }
    }

    private static Object call(Object o, String name, Object... args) throws Exception {
      for (Method m : o.getClass().getMethods()) {
        if (m.getName().equals(name) && m.getParameterCount() == args.length) {
          m.setAccessible(true);
          return m.invoke(o, args);
        }
      }
      throw new NoSuchMethodException(name + "/" + args.length);
    }

    private static Throwable why(Exception e) {
      return e.getCause() != null ? e.getCause() : e;
    }
  }

  private static void inject(InputEvent e) {
    try {
      sInject.invoke(sManager, e, INJECT_ASYNC);
    } catch (Exception ex) {
      System.err.println("ninput: inject: " + ex);
    }
  }
}
