package android.net;

import android.content.Context;
import android.os.Looper;

public abstract class NetworkAgent {
  public NetworkAgent(Context c, Looper l, String tag, NetworkCapabilities nc, LinkProperties lp,
      NetworkScore score, NetworkAgentConfig config, NetworkProvider provider) {}
  public Network register() { throw new RuntimeException(); }
  public void markConnected() {}
  public void unregister() {}
  public void sendLinkProperties(LinkProperties lp) {}
  public void sendNetworkCapabilities(NetworkCapabilities nc) {}
}
