package nmode;

import android.net.DhcpInfo;
import android.net.wifi.SoftApConfiguration;
import android.net.wifi.SupplicantState;
import android.net.wifi.WifiConfiguration;
import android.net.wifi.WifiInfo;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.RemoteException;
import android.os.ServiceManager;
import android.util.Log;
import com.android.wifi.x.com.android.modules.utils.ParceledListSlice;
import java.io.File;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * The Wi-Fi service, android.net.wifi.IWifiManager: there is no Wi-Fi hardware
 * for Android 17 here, but without a service WifiManager is null, which
 * Settings' network pages and others don't expect (they crash). It shows what
 * the phone has (/data/local/tmp/nnet, see NetAgent): on and connected to one
 * network while the phone is on Wi-Fi, off otherwise. Nothing can be switched:
 * every other call is accepted and does nothing.
 *
 * Apps get a WifiManager only if the image says it has Wi-Fi, and then
 * system_server starts its own service too, which finds no hardware and stays
 * off: this one takes the name back when it does.
 */
final class Wifi extends StubService {
  static final String NAME = "wifi";
  private static final String DESCRIPTOR = "android.net.wifi.IWifiManager";
  private static final String LISTENER = "android.net.wifi.IWifiStateChangedListener";
  private static final File STATE = new File("/data/local/tmp/nnet");
  // The phone doesn't tell apps its network's name without the location permission
  private static final String SSID = "Phone's Wi-Fi";
  private static final int NETWORK_ID = 0, SECURITY_TYPE_PSK = 2;
  private static final int WIFI_STATE_DISABLED = 1, WIFI_STATE_ENABLED = 3, WIFI_AP_STATE_DISABLED = 11;
  // WifiManager.calculateSignalLevel: levels 0 to 4 from these
  private static final int[] LEVELS = {-88, -77, -66, -55};
  private static final int[] RSSI = {-92, -82, -71, -60, -50};

  private final Map<Integer, Method> mCalls = new HashMap<>();
  private final List<IBinder> mListeners = new ArrayList<>();
  private volatile List<String> mState = state();

  Wifi() throws Exception {
    super(DESCRIPTOR);
    Class<?> stub = Class.forName(DESCRIPTOR + "$Stub");
    for (Method m : Class.forName(DESCRIPTOR).getDeclaredMethods()) {
      Field f;
      try {
        f = stub.getDeclaredField("TRANSACTION_" + m.getName());
      } catch (NoSuchFieldException e) {
        continue;
      }
      f.setAccessible(true);
      mCalls.put(f.getInt(null), m);
    }
  }

  /** What WifiManager's callers use without a check for null: empty instead. */
  private static Parcelable empty(Class<?> type) {
    if (type == ParceledListSlice.class) return new ParceledListSlice<>(new ArrayList<>());
    if (type == SoftApConfiguration.class) return new SoftApConfiguration.Builder().build();
    if (type == DhcpInfo.class) return new DhcpInfo();
    return null;  // (lists and maps read "no data" as empty)
  }

  void serve() {
    ServiceManager.addService(NAME, this);
    new Thread(this::follow, "wifi").start();
  }

  /** nnet's lines: transport, metered, signal=0..4, DNS servers. */
  static List<String> state() {
    try {
      List<String> l = Files.readAllLines(STATE.toPath());
      if (!l.isEmpty()) return l;
    } catch (Exception e) {
      // not written yet
    }
    return Collections.singletonList("none");
  }

  static boolean on(List<String> state) {
    return state.get(0).equals("wifi");
  }

  /** The connection, for NetAgent's network too: the same one for whoever compares them. */
  static WifiInfo info(List<String> state) {
    if (!on(state)) return new WifiInfo();
    int level = 4;
    for (String l : state) if (l.startsWith("signal=")) level = Integer.parseInt(l.substring(7));
    WifiInfo i = new WifiInfo.Builder().setSsid(SSID.getBytes()).setBssid("02:00:00:00:01:00")
        .setRssi(RSSI[Math.max(0, Math.min(4, level))]).setNetworkId(NETWORK_ID)
        .setCurrentSecurityType(SECURITY_TYPE_PSK).build();
    i.setSupplicantState(SupplicantState.COMPLETED);
    i.setIsPrimary(true);
    return i;
  }

  private ParceledListSlice<WifiConfiguration> configured() {
    List<WifiConfiguration> l = new ArrayList<>();
    if (on(mState)) {
      WifiConfiguration c = new WifiConfiguration();
      c.networkId = NETWORK_ID;
      c.SSID = "\"" + SSID + "\"";
      c.setSecurityParams(SECURITY_TYPE_PSK);
      l.add(c);
    }
    return new ParceledListSlice<>(l);
  }

  @Override
  protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
    Method method = mCalls.get(code);
    if (method == null) return super.onTransact(code, data, reply, flags);
    String call = method.getName();
    data.enforceInterface(DESCRIPTOR);
    if (call.equals("addWifiStateChangedListener") || call.equals("removeWifiStateChangedListener")) {
      IBinder b = data.readStrongBinder();
      synchronized (mListeners) {
        mListeners.remove(b);
        // (SystemUI has the state only from here: a new listener is told at once)
        if (b != null && call.startsWith("add") && tell(b)) mListeners.add(b);
      }
    }
    if (reply == null) return true;
    int level = 0;
    if (call.equals("calculateSignalLevel")) {
      int rssi = data.readInt();
      while (level < LEVELS.length && rssi >= LEVELS[level]) level++;
    }
    reply.writeNoException();
    switch (call) {
      case "getWifiEnabledState":
        reply.writeInt(on(mState) ? WIFI_STATE_ENABLED : WIFI_STATE_DISABLED);
        break;
      case "getWifiApEnabledState":
        reply.writeInt(WIFI_AP_STATE_DISABLED);
        break;
      case "calculateSignalLevel":
        reply.writeInt(level);
        break;
      case "isScanThrottleEnabled":
        reply.writeInt(1);
        break;
      case "getConnectionInfo":
        reply.writeTypedObject(info(mState), Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
        break;
      case "getConfiguredNetworks":
      case "getPrivilegedConfiguredNetworks":
        reply.writeTypedObject(configured(), Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
        break;
      default:
        Parcelable p = empty(method.getReturnType());
        if (p != null) reply.writeTypedObject(p, Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
    }
    return true;
  }

  private void follow() {
    long seen = STATE.lastModified();
    IBinder theirs = null;
    while (true) {
      try {
        Thread.sleep(500);
      } catch (InterruptedException e) {
        return;
      }
      // system_server adds its scanner right after its Wi-Fi service (whose own
      // name says nothing here: this process has its own service cached for it)
      if (theirs != null && !theirs.isBinderAlive()) theirs = null;
      if (theirs == null && (theirs = ServiceManager.checkService("wifiscanner")) != null) {
        ServiceManager.addService(NAME, this);
        Log.i("nwifi", "in place of system_server's");
      }
      long t = STATE.lastModified();
      if (t == seen) continue;
      seen = t;
      boolean was = on(mState);
      mState = state();
      if (on(mState) != was) changed();
    }
  }

  /** IWifiStateChangedListener.onWifiStateChanged(); false if it's gone. */
  private static boolean tell(IBinder listener) {
    Parcel p = Parcel.obtain();
    try {
      p.writeInterfaceToken(LISTENER);
      listener.transact(1, p, null, IBinder.FLAG_ONEWAY);
      return true;
    } catch (RemoteException e) {
      return false;
    } finally {
      p.recycle();
    }
  }

  private void changed() {
    synchronized (mListeners) {
      mListeners.removeIf(b -> !tell(b));
    }
    Log.i("nwifi", on(mState) ? "on" : "off");
  }
}
