package nmode;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.media.AudioDeviceAttributes;
import android.media.AudioDeviceVolumeManager;
import android.media.VolumeInfo;
import android.os.Looper;
import android.os.PersistableBundle;
import android.os.ServiceManager;
import android.os.SystemClock;
import android.util.Log;
import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.util.Base64;

/**
 * The phone's media volume and clipboard as Android 17's own (in NetAgent's
 * process, which has a Context). From and to the host app, a line each:
 *
 *   volume INDEX MAX        the phone's media volume (to the app: INDEX alone)
 *   clip SENSITIVE BASE64   a copied text; SENSITIVE 1: hidden in previews
 *   clip?                   from the app, as the user leaves: is there a new one?
 *
 * Volume: Android 17's speaker is an "absolute volume" device, as a Bluetooth
 * headset with its own volume is: Android sends the sound at full level and
 * tells the device how loud to be. The device is the phone, so there is one
 * volume and not two on top of each other.
 */
final class PhoneLink implements AudioDeviceVolumeManager.OnAudioDeviceVolumeChangedListener {
  private static final String TAG = "nphone";
  private static final int STREAM_MUSIC = 3;
  private static final int ROLE_OUTPUT = 2, TYPE_BUILTIN_SPEAKER = 2;

  private final AudioDeviceVolumeManager mVolumes;
  private final ClipboardManager mClipboard;
  private final AudioDeviceAttributes mSpeaker =
      new AudioDeviceAttributes(ROLE_OUTPUT, TYPE_BUILTIN_SPEAKER, "");
  private final Link mLink;
  private int mMax = -1;
  private String mClip;  // what both have
  private long mSeen;  // when the last clip that was looked at was copied

  static void start(Context c) {
    Thread t = new Thread(() -> {
      // both come up after connectivity, which NetAgent waited for
      while (ServiceManager.checkService("clipboard") == null || ServiceManager.checkService("audio") == null)
        SystemClock.sleep(1000);
      Looper.prepare();
      try {
        new PhoneLink(c);
      } catch (Exception e) {
        Log.e(TAG, "no volume and clipboard link: " + e);
      }
    }, TAG);
    t.setDaemon(true);
    t.start();
  }

  private PhoneLink(Context c) {
    mVolumes = new AudioDeviceVolumeManager(c);
    mClipboard = (ClipboardManager) c.getSystemService("clipboard");
    mLink = new Link(TAG, this::line);
  }

  private void line(String l) {
    try {
      String[] w = l.split(" ");
      if (w[0].equals("volume")) volume(Integer.parseInt(w[1]), Integer.parseInt(w[2]));
      if (w[0].equals("clip?")) copied();
      if (w[0].equals("clip")) paste(w[1].equals("1"), w.length > 2 ? w[2] : "");
    } catch (Exception e) {
      Log.e(TAG, l.split(" ")[0] + ": " + e);
    }
  }

  private void volume(int index, int max) {
    VolumeInfo v = new VolumeInfo.Builder(STREAM_MUSIC)
        .setMinVolumeIndex(0).setMaxVolumeIndex(max).setVolumeIndex(index).build();
    if (max != mMax) {
      mVolumes.setDeviceAbsoluteVolumeBehavior(mSpeaker, v, Runnable::run, this);
      mMax = max;
    }
    mVolumes.notifyAbsoluteVolumeChanged(v, mSpeaker);
    Log.i(TAG, "the phone's volume: " + index + " of " + max);
  }

  /** Android 17's volume changed (its keys, its sliders, an app). */
  @Override public void onAudioDeviceVolumeChanged(AudioDeviceAttributes d, VolumeInfo now) {
    mLink.send("volume " + (now.isMuted() ? 0 : now.getVolumeIndex()));
  }

  @Override public void onAudioDeviceVolumeAdjusted(AudioDeviceAttributes d, VolumeInfo now,
      int direction, int mode) {}

  private void paste(boolean sensitive, String base64) throws Exception {
    String text = new String(Base64.getDecoder().decode(base64), "UTF-8");
    if (text.equals(mClip)) return;
    mClip = text;
    ClipData c = ClipData.newPlainText("", text);
    if (sensitive) {
      PersistableBundle b = new PersistableBundle();
      b.putBoolean(Clip.SENSITIVE, true);
      c.getDescription().setExtras(b);
    }
    mClipboard.setPrimaryClip(c);
  }

  private void copied() {
    try {
      Process p = new ProcessBuilder("/system/xbin/su", "2000", "env", "CLASSPATH=/system/framework/napexd.jar",
          "app_process64", "/system/bin", "nmode.Clip", String.valueOf(mSeen))
          .redirectError(new File("/dev/null")).start();
      String l;
      try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream()))) {
        l = r.readLine();
      }
      if (l == null) return;  // as before
      String[] w = l.split(" ");
      mSeen = Long.parseLong(w[0]);
      if (w.length < 3) return;
      String text = new String(Base64.getDecoder().decode(w[2]), "UTF-8");
      if (text.equals(mClip)) return;
      mClip = text;
      mLink.send("clip " + w[1] + " " + w[2]);
    } catch (Exception e) {
      Log.e(TAG, "clipboard: " + e);
    }
  }
}
