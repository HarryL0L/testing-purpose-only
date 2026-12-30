package android.net;

import java.net.InetAddress;

public final class LinkProperties {
  public void setInterfaceName(String name) {}
  public boolean addLinkAddress(LinkAddress a) { throw new RuntimeException(); }
  public boolean addRoute(RouteInfo r) { throw new RuntimeException(); }
  public boolean addDnsServer(InetAddress a) { throw new RuntimeException(); }
}
