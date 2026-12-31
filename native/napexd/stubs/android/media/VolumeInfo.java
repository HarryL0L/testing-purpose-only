package android.media;
public final class VolumeInfo {
  public int getVolumeIndex() { return 0; }
  public boolean isMuted() { return false; }
  public static final class Builder {
    public Builder(int streamType) {}
    public Builder setMinVolumeIndex(int i) { return this; }
    public Builder setMaxVolumeIndex(int i) { return this; }
    public Builder setVolumeIndex(int i) { return this; }
    public VolumeInfo build() { return null; }
  }
}
