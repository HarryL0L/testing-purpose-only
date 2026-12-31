package nmode;

import android.content.Context;
import android.net.IpPrefix;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.NetworkAgent;
import android.net.NetworkAgentConfig;
import android.net.NetworkCapabilities;
import android.net.NetworkScore;
import android.net.RouteInfo;
import android.os.IBinder;
import android.os.Looper;
import android.os.ServiceManager;
import android.os.SystemClock;
import android.util.Log;
import java.io.File;
import java.net.InetAddress;
import java.nio.file.Files;
import java.util.List;

/**
 * Android 17's network: the phone's, as ConnectivityService knows networks.
 * Sockets work without it (NetService), but apps that ask whether they are
 * online were told no.
 *
 * The host app writes what the phone is connected with to /data/local/tmp/nnet:
 *
 *   wifi|cellular|ethernet|none     (Android 17 is offline when the phone is)
 *   metered|unmetered
 *   signal=0..4                     (Wi-Fi's bars)
 *   a DNS server per line
 *
 * Ends when system_server does (its Context is of no use to the next one):
 * nzygote starts it again.
 *
 *   app_process -cp napexd.jar / nmode.NetAgent
 */
public final class NetAgent {
  private static final String TAG = "nnet";
  private static final File STATE = new File("/data/local/tmp/nnet");
  // NetworkCapabilities
  private static final int TRANSPORT_CELLULAR = 0, TRANSPORT_WIFI = 1, TRANSPORT_ETHERNET = 3;
  private static final int NOT_METERED = 11, INTERNET = 12, NOT_ROAMING = 18, NOT_CONGESTED = 20,
      NOT_SUSPENDED = 21, NOT_VCN_MANAGED = 28;
  // ConnectivityManager's old network types
  private static final int TYPE_MOBILE = 0, TYPE_WIFI = 1, TYPE_ETHERNET = 9;

  private static final class Agent extends NetworkAgent {
    Agent(Context c, NetworkCapabilities nc, LinkProperties lp, NetworkAgentConfig config) {
      super(c, Looper.getMainLooper(), TAG, nc, lp, new NetworkScore.Builder().setLegacyInt(60).build(),
          config, null);
    }
  }

  public static void main(String[] args) throws Exception {
    IBinder service;
    while ((service = ServiceManager.checkService("connectivity")) == null) SystemClock.sleep(1000);
    // The phone has checked its network already; and the answer here would be
    // about sockets without netd.
    new ProcessBuilder("/system/bin/settings", "put", "global", "captive_portal_mode", "0")
        .start().waitFor();
    Looper.prepareMainLooper();
    Class<?> at = Class.forName("android.app.ActivityThread");
    Context context = (Context) at.getMethod("getSystemContext").invoke(at.getMethod("systemMain").invoke(null));
    PhoneLink.start(context);
    IBinder s = service;
    new Thread(() -> follow(context, s), TAG).start();
    Looper.loop();
  }

  private static void follow(Context context, IBinder service) {
    Agent agent = null;
    String now = "none";
    long seen = -1;
    boolean wifi = false;
    while (service.isBinderAlive()) {
      long t = STATE.lastModified();
      if (t != seen) {
        try {
          List<String> l = Files.readAllLines(STATE.toPath());
          String transport = l.isEmpty() ? "none" : l.get(0);
          if (!transport.equals(now) && agent != null) {
            agent.unregister();
            agent = null;
          }
          now = transport;
          if (!transport.equals("none")) {
            if (agent == null) {
              agent = new Agent(context, capabilities(l), link(l), config(transport));
              agent.register();
              agent.markConnected();
            } else {
              agent.sendNetworkCapabilities(capabilities(l));
              agent.sendLinkProperties(link(l));
            }
          }
          if (Wifi.on(l) != wifi) {  // apps that listen for Wi-Fi's own switch
            wifi = !wifi;
            // wifi_state, previous_wifi_state: WifiManager's 1 off, 3 on
            new ProcessBuilder("/system/bin/am", "broadcast", "--user", "0", "-a", "android.net.wifi.WIFI_STATE_CHANGED",
                "--ei", "wifi_state", wifi ? "3" : "1", "--ei", "previous_wifi_state", wifi ? "1" : "3").start();
          }
          Log.i(TAG, "the phone's network: " + String.join(" ", l));
        } catch (Exception e) {
          Log.e(TAG, "network: " + e);
        }
        seen = t;
      }
      SystemClock.sleep(2000);
    }
    System.exit(0);
  }

  private static NetworkAgentConfig config(String transport) {
    boolean wifi = transport.equals("wifi"), cell = transport.equals("cellular");
    return new NetworkAgentConfig.Builder()
        .setLegacyType(wifi ? TYPE_WIFI : cell ? TYPE_MOBILE : TYPE_ETHERNET)
        .setLegacyTypeName(wifi ? "WIFI" : cell ? "MOBILE" : "Ethernet").build();
  }

  private static NetworkCapabilities capabilities(List<String> l) {
    NetworkCapabilities.Builder b = new NetworkCapabilities.Builder()
        .addTransportType(l.get(0).equals("wifi") ? TRANSPORT_WIFI
            : l.get(0).equals("cellular") ? TRANSPORT_CELLULAR : TRANSPORT_ETHERNET)
        .addCapability(INTERNET).addCapability(NOT_ROAMING).addCapability(NOT_CONGESTED)
        .addCapability(NOT_SUSPENDED).addCapability(NOT_VCN_MANAGED);
    if (l.size() > 1 && l.get(1).equals("unmetered")) b.addCapability(NOT_METERED);
    if (Wifi.on(l)) b.setTransportInfo(Wifi.info(l));
    return b.build();
  }

  /**
   * An IPv4 address of no meaning, whatever the phone has: with IPv6 only,
   * Android would set up its own IPv4 translation, which the phone does.
   */
  private static LinkProperties link(List<String> l) throws Exception {
    LinkProperties lp = new LinkProperties();
    lp.setInterfaceName("nnet0");
    lp.addLinkAddress(new LinkAddress("192.0.2.2/24"));
    lp.addRoute(new RouteInfo(new IpPrefix("0.0.0.0/0"), InetAddress.getByName("192.0.2.1"), "nnet0"));
    int dns = 0;
    for (String a : l.subList(Math.min(2, l.size()), l.size())) {
      if (a.isEmpty() || a.contains("=") || a.contains("%")) continue;
      lp.addDnsServer(InetAddress.getByName(a));
      dns++;
    }
    if (dns == 0) lp.addDnsServer(InetAddress.getByName("1.1.1.1"));
    return lp;
  }

  private NetAgent() {}
}
