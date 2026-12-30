package android.net.wifi; public class WifiInfo implements android.net.TransportInfo, android.os.Parcelable {
  public WifiInfo() {}
  public void setSupplicantState(SupplicantState s) {}
  public void setIsPrimary(boolean primary) {}
  public static final class Builder {
    public Builder setSsid(byte[] ssid) { throw new RuntimeException(); }
    public Builder setBssid(String bssid) { throw new RuntimeException(); }
    public Builder setRssi(int rssi) { throw new RuntimeException(); }
    public Builder setNetworkId(int id) { throw new RuntimeException(); }
    public Builder setCurrentSecurityType(int type) { throw new RuntimeException(); }
    public WifiInfo build() { throw new RuntimeException(); }
  }
}
