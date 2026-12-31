package android.media;
public class AudioDeviceVolumeManager {
  public interface OnAudioDeviceVolumeChangedListener {
    void onAudioDeviceVolumeChanged(AudioDeviceAttributes device, VolumeInfo vol);
    void onAudioDeviceVolumeAdjusted(AudioDeviceAttributes device, VolumeInfo vol, int direction, int mode);
  }
  public AudioDeviceVolumeManager(android.content.Context c) {}
  public void setDeviceAbsoluteVolumeBehavior(AudioDeviceAttributes d, VolumeInfo v,
      java.util.concurrent.Executor e, OnAudioDeviceVolumeChangedListener l) {}
  public void notifyAbsoluteVolumeChanged(VolumeInfo v, AudioDeviceAttributes d) {}
}
