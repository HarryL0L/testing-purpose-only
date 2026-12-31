/*
 * nsensors: android.hardware.sensors.ISensors/default (V3) of native mode,
 * with the phone's sensors behind it.
 *
 * Which there are is in SENSORS (the app's PhoneSensors.java writes it before
 * each start), a line each:
 *
 *   HANDLE TYPE FLAGS MIN_DELAY_US MAX_DELAY_US RANGE RESOLUTION POWER|NAME|VENDOR
 *
 * Their readings come over the app's abstract socket "nsensors". To the app, a
 * line of text each:
 *
 *   on HANDLE PERIOD_US     (again, with another period: the new one)
 *   off HANDLE
 *
 * From it a Record per reading. SensorService reads them from the message
 * queue it hands over in initialize(): libfmq's shared memory, written here
 * directly. No batching (no FIFO), so a flush is complete at once.
 */
#include <aidl/android/hardware/sensors/BnSensors.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <android/log.h>
#include <errno.h>
#include <linux/futex.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <climits>
#include <map>
#include <mutex>
#include <thread>

using namespace aidl::android::hardware::sensors;
using aidl::android::hardware::common::fmq::MQDescriptor;
using aidl::android::hardware::common::fmq::SynchronizedReadWrite;
using ndk::ScopedAStatus;
using Payload = Event::EventPayload;

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "nsensors", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "nsensors", __VA_ARGS__)

#define SENSORS "/data/local/tmp/nsensors"

namespace {

struct Record {
  int64_t time;  // ns, CLOCK_BOOTTIME: SensorEvent.timestamp
  int32_t handle;
  int32_t accuracy;
  float v[16];
};
static_assert(sizeof(Record) == 80, "PhoneSensors.java writes these");

ScopedAStatus Bad() { return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT); }
ScopedAStatus No() { return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION); }

/** The writer's side of a libfmq queue of Events with an event flag. */
class Queue {
 public:
  ~Queue() {
    for (auto& m : maps_)
      if (m.first) munmap(m.first, m.second);
  }

  bool open(const MQDescriptor<Event, SynchronizedReadWrite>& d) {
    if (d.quantum != sizeof(Event) || d.grantors.size() < 4) return false;
    read_ = reinterpret_cast<std::atomic<uint64_t>*>(map(d, 0));
    write_ = reinterpret_cast<std::atomic<uint64_t>*>(map(d, 1));
    data_ = map(d, 2);
    flag_ = reinterpret_cast<std::atomic<uint32_t>*>(map(d, 3));
    size_ = d.grantors[2].extent;
    return read_ && write_ && data_ && flag_ && size_ >= sizeof(Event);
  }

  /** false: full (SensorService is behind), the event is dropped. */
  bool write(const Event& e) {
    uint64_t w = write_->load(std::memory_order_relaxed);
    if (w - read_->load(std::memory_order_acquire) + sizeof(Event) > size_) return false;
    memcpy(data_ + w % size_, &e, sizeof(Event));
    write_->store(w + sizeof(Event), std::memory_order_release);
    constexpr uint32_t bit = ISensors::EVENT_QUEUE_FLAG_BITS_READ_AND_PROCESS;
    if (!(flag_->fetch_or(bit) & bit))
      syscall(__NR_futex, flag_, FUTEX_WAKE_BITSET, INT_MAX, nullptr, nullptr, bit);
    return true;
  }

 private:
  uint8_t* map(const MQDescriptor<Event, SynchronizedReadWrite>& d, int i) {
    const auto& g = d.grantors[i];
    if (g.fdIndex < 0 || size_t(g.fdIndex) >= d.handle.fds.size() || g.offset < 0) return nullptr;
    size_t skip = g.offset % getpagesize(), len = g.extent + skip;
    void* p = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_SHARED, d.handle.fds[g.fdIndex].get(),
                   g.offset - skip);
    if (p == MAP_FAILED) {
      LOGE("queue: %s", strerror(errno));
      return nullptr;
    }
    maps_[i] = {p, len};
    return static_cast<uint8_t*>(p) + skip;
  }

  std::pair<void*, size_t> maps_[4] = {};
  std::atomic<uint64_t>*read_ = nullptr, *write_ = nullptr;  // in bytes, ever growing
  uint8_t* data_ = nullptr;
  std::atomic<uint32_t>* flag_ = nullptr;
  size_t size_ = 0;
};

class Sensors : public BnSensors {
 public:
  Sensors() {
    FILE* f = fopen(SENSORS, "re");
    char line[512];
    while (f && fgets(line, sizeof line, f)) {
      SensorInfo s;
      int type = 0, at = 0;
      line[strcspn(line, "\n")] = 0;
      if (sscanf(line, "%d %d %d %d %d %f %f %f|%n", &s.sensorHandle, &type, &s.flags, &s.minDelayUs,
                 &s.maxDelayUs, &s.maxRange, &s.resolution, &s.power, &at) != 8 || !at) continue;
      char* vendor = strchr(line + at, '|');
      if (!vendor) continue;
      *vendor++ = 0;
      s.name = line + at;
      s.vendor = vendor;
      s.version = 1;
      s.type = SensorType(type);
      list_[s.sensorHandle] = s;
    }
    if (f) fclose(f);
    LOG("%zu sensors", list_.size());
    std::thread([this] { serve(); }).detach();
  }

  ScopedAStatus getSensorsList(std::vector<SensorInfo>* out) override {
    out->clear();
    for (auto& s : list_) out->push_back(s.second);
    return ScopedAStatus::ok();
  }

  ScopedAStatus initialize(const MQDescriptor<Event, SynchronizedReadWrite>& events,
                           const MQDescriptor<int32_t, SynchronizedReadWrite>&,
                           const std::shared_ptr<ISensorsCallback>&) override {
    auto q = std::make_unique<Queue>();
    if (!q->open(events)) {
      LOGE("can't use the event queue (%d bytes each, not %zu)", events.quantum, sizeof(Event));
      return Bad();
    }
    std::lock_guard<std::mutex> l(lock_);
    queue_ = std::move(q);
    // a new SensorService has everything off
    for (auto& a : active_) say("off %d\n", a.first);
    active_.clear();
    period_.clear();
    return ScopedAStatus::ok();
  }

  ScopedAStatus batch(int32_t h, int64_t period, int64_t) override {
    if (!list_.count(h)) return Bad();
    std::lock_guard<std::mutex> l(lock_);
    int32_t us = std::min<int64_t>(period / 1000, INT_MAX);
    period_[h] = us;
    auto a = active_.find(h);
    if (a != active_.end() && a->second != us) {
      a->second = us;
      say("on %d %d\n", h, us);
    }
    return ScopedAStatus::ok();
  }

  ScopedAStatus activate(int32_t h, bool on) override {
    if (!list_.count(h)) return Bad();
    std::lock_guard<std::mutex> l(lock_);
    if (on) {
      auto p = period_.find(h);
      active_[h] = p != period_.end() ? p->second : 200000;
      say("on %d %d\n", h, active_[h]);
    } else if (active_.erase(h)) {
      say("off %d\n", h);
    }
    return ScopedAStatus::ok();
  }

  ScopedAStatus flush(int32_t h) override {
    std::lock_guard<std::mutex> l(lock_);
    if (!active_.count(h)) return Bad();
    Event e;
    e.timestamp = 0;
    e.sensorHandle = h;
    e.sensorType = SensorType::META_DATA;
    Payload::MetaData m;
    m.what = Payload::MetaData::MetaDataEventType::META_DATA_FLUSH_COMPLETE;
    e.payload.set<Payload::meta>(m);
    if (queue_) queue_->write(e);
    return ScopedAStatus::ok();
  }

  ScopedAStatus setOperationMode(OperationMode m) override {
    return m == OperationMode::NORMAL ? ScopedAStatus::ok() : No();
  }
  ScopedAStatus injectSensorData(const Event&) override { return No(); }
  ScopedAStatus registerDirectChannel(const SharedMemInfo&, int32_t*) override { return No(); }
  ScopedAStatus unregisterDirectChannel(int32_t) override { return No(); }
  ScopedAStatus configDirectReport(int32_t, int32_t, RateLevel, int32_t*) override { return No(); }

 private:
  // with lock_ held
  template <typename... A>
  void say(const char* f, A... a) {
    if (app_ < 0) return;
    char b[64];
    int n = snprintf(b, sizeof b, f, a...);
    send(app_, b, n, MSG_NOSIGNAL);  // (a broken connection: serve() notices)
  }

  void serve() {
    while (true) {
      int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
      sockaddr_un a = {.sun_family = AF_UNIX};
      memcpy(a.sun_path + 1, "nsensors", 8);
      if (connect(s, reinterpret_cast<sockaddr*>(&a), offsetof(sockaddr_un, sun_path) + 9) == 0) {
        {
          std::lock_guard<std::mutex> l(lock_);
          app_ = s;
          for (auto& on : active_) say("on %d %d\n", on.first, on.second);
        }
        Record r;
        while (recv(s, &r, sizeof r, MSG_WAITALL) == sizeof r) event(r);
        std::lock_guard<std::mutex> l(lock_);
        app_ = -1;
      }
      close(s);
      sleep(2);
    }
  }

  void event(const Record& r) {
    auto s = list_.find(r.handle);
    if (s == list_.end()) return;
    Event e;
    e.timestamp = r.time;
    e.sensorHandle = r.handle;
    e.sensorType = s->second.type;
    switch (s->second.type) {
      case SensorType::ACCELEROMETER:
      case SensorType::MAGNETIC_FIELD:
      case SensorType::ORIENTATION:
      case SensorType::GYROSCOPE:
      case SensorType::GRAVITY:
      case SensorType::LINEAR_ACCELERATION: {
        Payload::Vec3 v;
        v.x = r.v[0], v.y = r.v[1], v.z = r.v[2];
        v.status = SensorStatus(r.accuracy);
        e.payload.set<Payload::vec3>(v);
        break;
      }
      case SensorType::ACCELEROMETER_UNCALIBRATED:
      case SensorType::MAGNETIC_FIELD_UNCALIBRATED:
      case SensorType::GYROSCOPE_UNCALIBRATED: {
        Payload::Uncal v;
        v.x = r.v[0], v.y = r.v[1], v.z = r.v[2];
        v.xBias = r.v[3], v.yBias = r.v[4], v.zBias = r.v[5];
        e.payload.set<Payload::uncal>(v);
        break;
      }
      case SensorType::GAME_ROTATION_VECTOR: {
        Payload::Vec4 v;
        v.x = r.v[0], v.y = r.v[1], v.z = r.v[2], v.w = r.v[3];
        e.payload.set<Payload::vec4>(v);
        break;
      }
      case SensorType::ROTATION_VECTOR:
      case SensorType::GEOMAGNETIC_ROTATION_VECTOR: {
        Payload::Data v;
        for (int i = 0; i < 16; i++) v.values[i] = r.v[i];
        e.payload.set<Payload::data>(v);
        break;
      }
      case SensorType::STEP_COUNTER:
        e.payload.set<Payload::stepCount>(int64_t(r.v[0]));
        break;
      default:  // light, proximity, pressure, humidity, temperature, step detector
        e.payload.set<Payload::scalar>(r.v[0]);
    }
    std::lock_guard<std::mutex> l(lock_);
    // (one on its way as it was switched off)
    if (queue_ && active_.count(r.handle)) queue_->write(e);
  }

  std::map<int32_t, SensorInfo> list_;
  std::mutex lock_;
  std::map<int32_t, int32_t> active_, period_;  // us
  std::unique_ptr<Queue> queue_;
  int app_ = -1;
};

}  // namespace

int main() {
  ABinderProcess_setThreadPoolMaxThreadCount(2);
  ABinderProcess_startThreadPool();
  auto service = ndk::SharedRefBase::make<Sensors>();
  std::string name = std::string(Sensors::descriptor) + "/default";
  binder_status_t st = AServiceManager_addService(service->asBinder().get(), name.c_str());
  if (st != STATUS_OK) {
    LOGE("addService %s: %d", name.c_str(), st);
    return 1;
  }
  ABinderProcess_joinThreadPool();
  return 1;
}
