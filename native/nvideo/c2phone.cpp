/*
 * c2phone: the phone's own video decoders as Android 17's codecs. It is the
 * device's codec service (android.hardware.media.c2.IComponentStore/default,
 * a Codec2 store); the decoding is done by the phone's MediaCodec in the app
 * (nvideo.cpp, over /dev/socket/nvideo). What the phone has is in
 * /vendor/etc/c2phone.conf and media_codecs_c2.xml, which the app writes from
 * the phone's own list before each start (PhoneVideo.java):
 *
 *   NAME-HERE NAME-ON-THE-PHONE MIME MAXW MAXH DELAY PROFILE:LEVEL,...
 *
 * (profiles and levels as MediaCodecInfo's numbers). Only 8-bit pictures: for
 * others, and if the phone's decoder is busy, Android 17's own are still there.
 */
#define LOG_TAG "c2phone"

#include <C2AllocatorGralloc.h>
#include <C2Component.h>
#include <C2Config.h>
#include <C2PlatformSupport.h>
#include <Codec2Mapper.h>
#include <SimpleC2Interface.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <codec2/aidl/ComponentStore.h>
#include <cutils/native_handle.h>
#include <log/log.h>
#include <media/stagefright/foundation/MediaDefs.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <system/graphics.h>
#include <util/C2InterfaceHelper.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "../gfx/nmem_format.h"
#include "../gfx/nmem.h"
#include "nv_io.h"

using namespace android;

namespace {

constexpr char kConf[] = "/vendor/etc/c2phone.conf";

struct Codec {
  std::string name, phone, mime;
  uint32_t max_w, max_h, delay;
  std::vector<uint32_t> profiles;
  std::vector<uint32_t> levels;  // the last is what every profile reaches
};

// ---- what a decoder can do -------------------------------------------------

class Intf : public SimpleInterface<void>::BaseParams {
 public:
  Intf(const std::shared_ptr<C2ReflectorHelper>& helper, const Codec& c)
      : SimpleInterface<void>::BaseParams(helper, c.name, C2Component::KIND_DECODER,
                                          C2Component::DOMAIN_VIDEO, c.mime) {
    noPrivateBuffers();
    noInputReferences();
    noOutputReferences();
    noInputLatency();
    noTimeStretch();

    addParameter(DefineParam(mAttrib, C2_PARAMKEY_COMPONENT_ATTRIBUTES)
                     .withConstValue(new C2ComponentAttributesSetting(C2Component::ATTRIB_IS_TEMPORAL))
                     .build());
    addParameter(DefineParam(mActualOutputDelay, C2_PARAMKEY_OUTPUT_DELAY)
                     .withConstValue(new C2PortActualDelayTuning::output(c.delay))
                     .build());
    const uint32_t w = c.max_w, h = c.max_h, m = std::max(w, h);
    addParameter(DefineParam(mSize, C2_PARAMKEY_PICTURE_SIZE)
                     .withDefault(new C2StreamPictureSizeInfo::output(0u, 320, 240))
                     .withFields({C2F(mSize, width).inRange(1, m), C2F(mSize, height).inRange(1, m)})
                     .withSetter(SizeSetter)
                     .build());
    addParameter(DefineParam(mMaxSize, C2_PARAMKEY_MAX_PICTURE_SIZE)
                     .withDefault(new C2StreamMaxPictureSizeTuning::output(0u, 320, 240))
                     .withFields({C2F(mMaxSize, width).inRange(1, m), C2F(mMaxSize, height).inRange(1, m)})
                     .withSetter(MaxSizeSetter, mSize)
                     .build());
    addParameter(DefineParam(mFrameRate, C2_PARAMKEY_FRAME_RATE)
                     .withDefault(new C2StreamFrameRateInfo::output(0u, 30.))
                     .withFields({C2F(mFrameRate, value).greaterThan(0.)})
                     .withSetter(Setter<decltype(*mFrameRate)>::NonStrictValueWithNoDeps)
                     .build());
    addParameter(DefineParam(mProfileLevel, C2_PARAMKEY_PROFILE_LEVEL)
                     .withDefault(new C2StreamProfileLevelInfo::input(
                         0u, static_cast<C2Config::profile_t>(c.profiles[0]),
                         static_cast<C2Config::level_t>(c.levels.back())))
                     .withFields({C2F(mProfileLevel, profile).oneOf(c.profiles),
                                  C2F(mProfileLevel, level).oneOf(c.levels)})
                     .withSetter(ProfileLevelSetter, mSize)
                     .build());
    addParameter(DefineParam(mMaxInputSize, C2_PARAMKEY_INPUT_MAX_BUFFER_SIZE)
                     .withDefault(new C2StreamMaxBufferSizeInfo::input(0u, 1u << 20))
                     .withFields({C2F(mMaxInputSize, value).any()})
                     .calculatedAs(MaxInputSizeSetter, mMaxSize)
                     .build());

    std::shared_ptr<C2StreamColorInfo::output> color = C2StreamColorInfo::output::AllocShared(
        {C2ChromaOffsetStruct::ITU_YUV_420_0()}, 0u, 8u /* bitDepth */, C2Color::YUV_420);
    helper->addStructDescriptors<C2ChromaOffsetStruct>();
    addParameter(DefineParam(mColorInfo, C2_PARAMKEY_CODED_COLOR_INFO).withConstValue(color).build());

    // The stream's colours, else what the app says they are.
    addParameter(DefineParam(mDefaultAspects, C2_PARAMKEY_DEFAULT_COLOR_ASPECTS)
                     .withDefault(new C2StreamColorAspectsTuning::output(
                         0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED,
                         C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
                     .withFields(AspectFields(mDefaultAspects))
                     .withSetter(AspectsSetter<C2StreamColorAspectsTuning::output>)
                     .build());
    addParameter(DefineParam(mCodedAspects, C2_PARAMKEY_VUI_COLOR_ASPECTS)
                     .withDefault(new C2StreamColorAspectsInfo::input(
                         0u, C2Color::RANGE_LIMITED, C2Color::PRIMARIES_UNSPECIFIED,
                         C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
                     .withFields(AspectFields(mCodedAspects))
                     .withSetter(AspectsSetter<C2StreamColorAspectsInfo::input>)
                     .build());
    addParameter(DefineParam(mAspects, C2_PARAMKEY_COLOR_ASPECTS)
                     .withDefault(new C2StreamColorAspectsInfo::output(
                         0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED,
                         C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
                     .withFields(AspectFields(mAspects))
                     .withSetter(MergedAspects, mDefaultAspects, mCodedAspects)
                     .build());
    addParameter(DefineParam(mPixelFormat, C2_PARAMKEY_PIXEL_FORMAT)
                     .withConstValue(new C2StreamPixelFormatInfo::output(0u, HAL_PIXEL_FORMAT_YCBCR_420_888))
                     .build());
  }

  nv_open Opening() {
    Lock l = lock();
    nv_open o = {};
    o.width = static_cast<int32_t>(mSize->width);
    o.height = static_cast<int32_t>(mSize->height);
    o.max_width = static_cast<int32_t>(mMaxSize->width);
    o.max_height = static_cast<int32_t>(mMaxSize->height);
    o.fps = mFrameRate->value > 1 && mFrameRate->value < 1000 ? static_cast<int32_t>(mFrameRate->value + .5f) : 0;
    o.max_input = static_cast<int32_t>(mMaxInputSize->value);
    return o;
  }
  std::shared_ptr<C2StreamColorAspectsInfo::output> Aspects() {
    Lock l = lock();
    return mAspects;
  }
  C2BlockPool::local_id_t Pool() {
    Lock l = lock();
    return mOutputPoolIds && mOutputPoolIds->flexCount() ? mOutputPoolIds->m.values[0]
                                                         : C2BlockPool::BASIC_GRAPHIC;
  }

 private:
  template <typename T>
  static std::vector<C2ParamFieldValues> AspectFields(std::shared_ptr<T>& p) {
    return {C2F(p, range).inRange(C2Color::RANGE_UNSPECIFIED, C2Color::RANGE_OTHER),
            C2F(p, primaries).inRange(C2Color::PRIMARIES_UNSPECIFIED, C2Color::PRIMARIES_OTHER),
            C2F(p, transfer).inRange(C2Color::TRANSFER_UNSPECIFIED, C2Color::TRANSFER_OTHER),
            C2F(p, matrix).inRange(C2Color::MATRIX_UNSPECIFIED, C2Color::MATRIX_OTHER)};
  }
  static C2R SizeSetter(bool, const C2P<C2StreamPictureSizeInfo::output>& old,
                        C2P<C2StreamPictureSizeInfo::output>& me) {
    C2R res = C2R::Ok();
    if (!me.F(me.v.width).supportsAtAll(me.v.width)) {
      res = res.plus(C2SettingResultBuilder::BadValue(me.F(me.v.width)));
      me.set().width = old.v.width;
    }
    if (!me.F(me.v.height).supportsAtAll(me.v.height)) {
      res = res.plus(C2SettingResultBuilder::BadValue(me.F(me.v.height)));
      me.set().height = old.v.height;
    }
    return res;
  }
  static C2R MaxSizeSetter(bool, C2P<C2StreamMaxPictureSizeTuning::output>& me,
                           const C2P<C2StreamPictureSizeInfo::output>& size) {
    me.set().width = std::max(me.v.width, size.v.width);
    me.set().height = std::max(me.v.height, size.v.height);
    return C2R::Ok();
  }
  static C2R MaxInputSizeSetter(bool, C2P<C2StreamMaxBufferSizeInfo::input>& me,
                                const C2P<C2StreamMaxPictureSizeTuning::output>& max) {
    // half of a whole picture, as AOSP's decoders
    me.set().value = std::min(std::max(max.v.width * max.v.height * 3 / 4, 1u << 20), 8u << 20);
    return C2R::Ok();
  }
  static C2R ProfileLevelSetter(bool, C2P<C2StreamProfileLevelInfo::input>&,
                                const C2P<C2StreamPictureSizeInfo::output>&) {
    return C2R::Ok();
  }
  template <typename T>
  static C2R AspectsSetter(bool, C2P<T>& me) {
    if (me.v.range > C2Color::RANGE_OTHER) me.set().range = C2Color::RANGE_OTHER;
    if (me.v.primaries > C2Color::PRIMARIES_OTHER) me.set().primaries = C2Color::PRIMARIES_OTHER;
    if (me.v.transfer > C2Color::TRANSFER_OTHER) me.set().transfer = C2Color::TRANSFER_OTHER;
    if (me.v.matrix > C2Color::MATRIX_OTHER) me.set().matrix = C2Color::MATRIX_OTHER;
    return C2R::Ok();
  }
  static C2R MergedAspects(bool, C2P<C2StreamColorAspectsInfo::output>& me,
                           const C2P<C2StreamColorAspectsTuning::output>& def,
                           const C2P<C2StreamColorAspectsInfo::input>& coded) {
    me.set().range = coded.v.range == C2Color::RANGE_UNSPECIFIED ? def.v.range : coded.v.range;
    me.set().primaries =
        coded.v.primaries == C2Color::PRIMARIES_UNSPECIFIED ? def.v.primaries : coded.v.primaries;
    me.set().transfer =
        coded.v.transfer == C2Color::TRANSFER_UNSPECIFIED ? def.v.transfer : coded.v.transfer;
    me.set().matrix = coded.v.matrix == C2Color::MATRIX_UNSPECIFIED ? def.v.matrix : coded.v.matrix;
    return C2R::Ok();
  }

  std::shared_ptr<C2StreamPictureSizeInfo::output> mSize;
  std::shared_ptr<C2StreamMaxPictureSizeTuning::output> mMaxSize;
  std::shared_ptr<C2StreamFrameRateInfo::output> mFrameRate;
  std::shared_ptr<C2StreamProfileLevelInfo::input> mProfileLevel;
  std::shared_ptr<C2StreamMaxBufferSizeInfo::input> mMaxInputSize;
  std::shared_ptr<C2StreamColorInfo::output> mColorInfo;
  std::shared_ptr<C2StreamColorAspectsTuning::output> mDefaultAspects;
  std::shared_ptr<C2StreamColorAspectsInfo::input> mCodedAspects;
  std::shared_ptr<C2StreamColorAspectsInfo::output> mAspects;
  std::shared_ptr<C2StreamPixelFormatInfo::output> mPixelFormat;
};

// ---- a decoder -------------------------------------------------------------

int Connect() {
  struct sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  strcpy(a.sun_path, NVIDEO_SOCKET);
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (s >= 0 && connect(s, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) != 0) {
    close(s);
    s = -1;
  }
  return s;
}

// Two threads per running decoder: one sends the input, one fetches pictures
// as the phone has them. Work waits in mQueue, then (sent) in mPending until
// its picture is there.
class Decoder : public C2Component, public std::enable_shared_from_this<Decoder> {
 public:
  Decoder(const Codec& c, c2_node_id_t id, const std::shared_ptr<Intf>& impl)
      : mCodec(c), mImpl(impl), mIntf(std::make_shared<SimpleInterface<Intf>>(c.name.c_str(), id, impl)) {}
  ~Decoder() override { End(); }

  c2_status_t setListener_vb(const std::shared_ptr<Listener>& l, c2_blocking_t may) override {
    std::lock_guard<std::mutex> g(mLock);
    if (mState == RELEASED || (mState == RUNNING && l)) return C2_BAD_STATE;
    if (mState == RUNNING && may != C2_MAY_BLOCK) return C2_BLOCKING;
    mListener = l;
    return C2_OK;
  }

  c2_status_t queue_nb(std::list<std::unique_ptr<C2Work>>* const items) override {
    std::lock_guard<std::mutex> g(mLock);
    if (mState != RUNNING) return C2_BAD_STATE;
    while (!items->empty()) {
      mQueue.push_back(std::move(items->front()));
      items->pop_front();
    }
    mCv.notify_all();
    return C2_OK;
  }
  c2_status_t announce_nb(const std::vector<C2WorkOutline>&) override { return C2_OMITTED; }

  c2_status_t flush_sm(flush_mode_t, std::list<std::unique_ptr<C2Work>>* const flushed) override {
    nv_msg m = {};
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState != RUNNING) return C2_BAD_STATE;
      m.gen = ++mGen;
      for (auto& p : mPending) flushed->push_back(std::move(p.second));
      mPending.clear();
      for (auto& w : mQueue)
        if (w) flushed->push_back(std::move(w));
      mQueue.clear();
      mDraining = false;
    }
    mCv.notify_all();
    m.type = NV_FLUSH;
    std::lock_guard<std::mutex> g(mSend);
    nv_send(mSocket, m);
    return C2_OK;
  }

  c2_status_t drain_nb(drain_mode_t mode) override {
    if (mode == DRAIN_CHAIN) return C2_OMITTED;
    std::lock_guard<std::mutex> g(mLock);
    if (mState != RUNNING) return C2_BAD_STATE;
    mQueue.push_back(nullptr);
    mCv.notify_all();
    return C2_OK;
  }

  c2_status_t start() override {
    std::lock_guard<std::mutex> c(mControl);
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState != STOPPED) return C2_BAD_STATE;
    }
    Join();
    int s = Connect();
    if (s < 0) {
      ALOGW("%s: the app's side isn't there: %s", mCodec.name.c_str(), strerror(errno));
      return C2_NO_INIT;
    }
    nv_msg m = {};
    m.type = NV_OPEN;
    m.open = mImpl->Opening();
    std::string text = mCodec.phone + " " + mCodec.mime;
    m.size = static_cast<uint32_t>(text.size());
    struct timeval wait = {5, 0}, ever = {0, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    nv_msg r = {};
    if (!nv_send(s, m, text.data()) || !nv_recv(s, &r) || r.type != NV_OPENED || r.status != 0) {
      ALOGW("%s: the phone didn't start %s for %dx%d (%d)", mCodec.name.c_str(), mCodec.phone.c_str(),
            m.open.width, m.open.height, r.status);
      close(s);
      return C2_NO_MEMORY;  // as when all of a device's decoders are in use
    }
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &ever, sizeof(ever));
    ALOGI("%s: %s on the phone, %dx%d (up to %dx%d), %d fps", mCodec.name.c_str(), mCodec.phone.c_str(),
          m.open.width, m.open.height, m.open.max_width, m.open.max_height, m.open.fps);
    std::lock_guard<std::mutex> g(mLock);
    mSocket = s;
    mGen = 0;
    mDraining = false;
    mWidth = mHeight = 0;
    mStats = {};
    mState = RUNNING;
    auto self = shared_from_this();
    mThreads[0] = std::thread([self] { self->Sending(); });
    mThreads[1] = std::thread([self] { self->Receiving(); });
    return C2_OK;
  }

  c2_status_t stop() override {
    std::lock_guard<std::mutex> c(mControl);
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState != RUNNING) return C2_BAD_STATE;
    }
    End();
    return C2_OK;
  }
  c2_status_t reset() override {
    std::lock_guard<std::mutex> c(mControl);
    End();
    return C2_OK;
  }
  c2_status_t release() override {
    std::lock_guard<std::mutex> c(mControl);
    End();
    std::lock_guard<std::mutex> g(mLock);
    mState = RELEASED;
    mListener.reset();
    return C2_OK;
  }
  std::shared_ptr<C2ComponentInterface> intf() override { return mIntf; }

 private:
  enum State { STOPPED, RUNNING, RELEASED };
  typedef std::unique_lock<std::mutex> Lock;
  struct Stats { int64_t pictures, copy_us, decode_us, slowest_us; };

  void End() {
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState == RUNNING) mState = STOPPED;
      if (mSocket >= 0) shutdown(mSocket, SHUT_RDWR);
    }
    mCv.notify_all();
    Join();
    std::lock_guard<std::mutex> g(mLock);
    mQueue.clear();
    mPending.clear();
    if (mSocket >= 0) close(mSocket);
    mSocket = -1;
  }

  void Join() {
    for (auto& t : mThreads)
      if (t.joinable()) {
        if (t.get_id() == std::this_thread::get_id()) t.detach();  // (the last one to let go)
        else t.join();
      }
  }

  // Back to the client. Call without mLock.
  void Done(std::unique_ptr<C2Work> w) {
    std::shared_ptr<Listener> l;
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState == RUNNING) l = mListener;
    }
    if (!l) return;
    std::list<std::unique_ptr<C2Work>> list;
    list.push_back(std::move(w));
    l->onWorkDone_nb(shared_from_this(), std::move(list));
  }

  void Empty(std::unique_ptr<C2Work> w) {  // no picture comes of it
    Fill(w, 0);
    Done(std::move(w));
  }

  static void Fill(std::unique_ptr<C2Work>& w, uint32_t flags) {
    auto& out = w->worklets.front()->output;
    out.flags = static_cast<C2FrameData::flags_t>((w->input.flags & C2FrameData::FLAG_END_OF_STREAM) | flags);
    out.buffers.clear();
    out.ordinal = w->input.ordinal;
    w->workletsProcessed = 1u;
    w->result = C2_OK;
  }

  void Error(c2_status_t e) {
    std::shared_ptr<Listener> l;
    {
      std::lock_guard<std::mutex> g(mLock);
      if (mState == RUNNING) l = mListener;
    }
    if (l) l->onError_nb(shared_from_this(), e);
  }

  // ---- input
  void Sending() {
    bool csd_wanted = mCodec.mime == MEDIA_MIMETYPE_VIDEO_AVC || mCodec.mime == MEDIA_MIMETYPE_VIDEO_HEVC;
    for (;;) {
      std::unique_ptr<C2Work> w;
      std::vector<std::shared_ptr<C2Buffer>> buffers;
      nv_msg m = {};
      m.type = NV_INPUT;
      uint32_t gen;
      bool config = false, drain = false, eos = false;
      {
        Lock g(mLock);
        // (a drained decoder takes input again only once it was flushed: Ended)
        auto ready = [this] { return mState != RUNNING || (!mQueue.empty() && !mDraining); };
        if (mPending.size() <= mCodec.delay) {
          mCv.wait(g, ready);
        } else if (!mCv.wait_for(g, std::chrono::milliseconds(100), ready)) {
          Refused(g);
          continue;
        }
        if (mState != RUNNING) return;
        w = std::move(mQueue.front());
        mQueue.pop_front();
        gen = mGen;
        if (!w) {
          drain = true;
          if (mPending.empty()) continue;
          mDraining = true;
        } else {
          std::vector<C2Param*> updates;
          for (auto& p : w->input.configUpdate)
            if (p) updates.push_back(p.get());
          if (!updates.empty()) {
            std::vector<std::unique_ptr<C2SettingResult>> failures;
            mIntf->config_vb(updates, C2_MAY_BLOCK, &failures);
          }
          buffers = std::move(w->input.buffers);
          w->input.buffers.clear();
          config = w->input.flags & C2FrameData::FLAG_CODEC_CONFIG;
          eos = w->input.flags & C2FrameData::FLAG_END_OF_STREAM;
          m.ts = static_cast<int64_t>(w->input.ordinal.timestamp.peeku());
        }
      }
      if (w && w->worklets.empty()) w->worklets.emplace_back(new C2Worklet);
      C2ReadView* view = nullptr;
      std::unique_ptr<C2ReadView> held;
      if (!buffers.empty() && buffers[0] && !buffers[0]->data().linearBlocks().empty()) {
        held = std::make_unique<C2ReadView>(buffers[0]->data().linearBlocks().front().map().get());
        view = held.get();
        if (view->error() != C2_OK) {
          ALOGE("input can't be read (%d)", view->error());
          w->result = C2_CORRUPTED;
          w->workletsProcessed = 1u;
          Done(std::move(w));
          continue;
        }
        m.size = std::min(view->capacity(), NVIDEO_MAX_INPUT);
      }
      if (drain || eos) m.flags |= NV_FLAG_EOS;
      if (config) m.flags |= NV_FLAG_CONFIG;
      if (!drain && !eos && (m.size == 0 || (config && !csd_wanted))) {
        Empty(std::move(w));
        continue;
      }
      if (w && !(config && !eos)) {
        std::lock_guard<std::mutex> g(mLock);
        if (gen != mGen) {  // flushed meanwhile
          // the client has forgotten it; say so as SimpleC2Component does
          w->result = C2_NOT_FOUND;
        } else {
          if (eos) mDraining = true;
          mPending[w->input.ordinal.frameIndex.peeku()] = std::move(w);
        }
      }
      if (w && w->result == C2_NOT_FOUND) {
        Done(std::move(w));
        continue;
      }
      bool sent = true;
      {
        std::lock_guard<std::mutex> s(mSend);
        bool now;
        {
          std::lock_guard<std::mutex> g(mLock);
          now = gen == mGen;
          mSentAt = std::chrono::steady_clock::now();
        }
        if (now) sent = nv_send(mSocket, m, view ? view->data() : nullptr);
      }
      held.reset();
      buffers.clear();
      if (!sent) {
        Error(C2_CORRUPTED);
        return;
      }
      if (w) Empty(std::move(w));  // the stream's headers
    }
  }

  // ---- pictures
  void Receiving() {
    std::shared_ptr<C2BlockPool> pool;
    nv_msg m;
    std::deque<nv_msg> early;  // pictures said to be ready while one was written
    for (;;) {
      if (!early.empty()) {
        m = early.front();
        early.pop_front();
      } else {
        {
          Lock g(mLock);
          mWaiting = true;
          mWaitingSince = std::chrono::steady_clock::now();
        }
        bool got = nv_recv(mSocket, &m);
        {
          Lock g(mLock);
          mWaiting = false;
        }
        if (!got) return Error(C2_CORRUPTED);  // (nothing, if it was stopped)
      }
      if (m.type == NV_ERROR) {
        ALOGE("%s: the phone's decoder gave up (%d)", mCodec.name.c_str(), m.status);
        return Error(C2_CORRUPTED);
      }
      if (m.type != NV_OUTPUT) continue;
      if (m.id) {
        std::shared_ptr<C2GraphicBlock> block;
        nv_msg r = {};
        r.type = NV_RENDER;
        r.id = m.id;
        r.gen = m.gen;
        int fd = -1;
        uint64_t frame = 0;
        bool wanted = Which(m, &frame);
        if (wanted) {
          c2_status_t e = Fetch(&pool, m.output, &block, &r.render, &fd);
          if (e != C2_OK) return Error(e);
          wanted = block != nullptr;
        }
        if (!wanted) r.flags = NV_FLAG_DISCARD;
        {
          std::lock_guard<std::mutex> s(mSend);
          if (!nv_send(mSocket, r, nullptr, wanted ? fd : -1)) return Error(C2_CORRUPTED);
        }
        nv_msg d;
        for (;;) {
          if (!nv_recv(mSocket, &d)) return Error(C2_CORRUPTED);
          if (d.type == NV_DONE && d.id == m.id) break;
          early.push_back(d);
        }
        if (wanted && d.status == 0) {
          Shown(m, d, frame, block);
        } else if (wanted && d.status < -1) {
          ALOGE("%s: a %dx%d picture wasn't written (%d)", mCodec.name.c_str(), m.output.width,
                m.output.height, d.status);
          return Error(C2_CORRUPTED);
        }
      }
      if (m.flags & NV_FLAG_EOS) Ended(m.gen);
    }
  }

  // More is in the phone's decoder than it may hold back, and it has given
  // nothing for a while: it couldn't decode them (a damaged stream), which it
  // doesn't say. The client sends no more until it has some of them back.
  void Refused(Lock& g) {
    auto now = std::chrono::steady_clock::now(), then = now - std::chrono::milliseconds(1500);
    if (!mWaiting || mDraining || mWaitingSince > then || mSentAt > then) return;
    std::vector<std::unique_ptr<C2Work>> none;
    while (mPending.size() > mCodec.delay / 2) {
      none.push_back(std::move(mPending.begin()->second));
      mPending.erase(mPending.begin());
    }
    g.unlock();
    ALOGW("%s: no picture of %zu frames", mCodec.name.c_str(), none.size());
    for (auto& w : none) Empty(std::move(w));
  }

  // The work a picture belongs to: the one with its time.
  bool Which(const nv_msg& m, uint64_t* frame) {
    std::lock_guard<std::mutex> g(mLock);
    if (m.gen != mGen || mPending.empty()) return false;
    for (auto& p : mPending)
      if (static_cast<int64_t>(p.second->input.ordinal.timestamp.peeku()) == m.ts) {
        *frame = p.first;
        return true;
      }
    *frame = mPending.begin()->first;
    return true;
  }

  // A buffer to show, and where its planes are (nmem's layout of YV12).
  c2_status_t Fetch(std::shared_ptr<C2BlockPool>* pool, const nv_output& o,
                    std::shared_ptr<C2GraphicBlock>* block, nv_render* r, int* fd) {
    if (!*pool) {
      c2_status_t e = GetCodec2BlockPool(mImpl->Pool(), shared_from_this(), pool);
      if (e != C2_OK) {
        ALOGE("no output buffers (%d)", e);
        return e;
      }
    }
    // Rows of a multiple of 128 bytes, as AOSP's own decoders ask for
    uint32_t w = static_cast<uint32_t>(nmem::align(static_cast<uint64_t>(o.width), 128));
    uint32_t h = static_cast<uint32_t>(nmem::align(static_cast<uint64_t>(o.height), 2));
    C2MemoryUsage usage = {C2MemoryUsage::CPU_READ, C2MemoryUsage::CPU_WRITE};
    c2_status_t e;
    while ((e = (*pool)->fetchGraphicBlock(w, h, HAL_PIXEL_FORMAT_YV12, usage, block)) == C2_BLOCKING) {
      std::lock_guard<std::mutex> g(mLock);
      if (mState != RUNNING) return C2_BAD_STATE;
    }
    if (e != C2_OK || !*block) {
      ALOGE("no buffer for a %ux%u picture (%d)", w, h, e);
      return e == C2_OK ? C2_NO_MEMORY : e;
    }
    const C2Handle* handle = (*block)->handle();
    const nmem_ints* n = handle && handle->numFds >= 1 &&
                                 handle->numInts >= static_cast<int>(NMEM_NUM_INTS)
                             ? reinterpret_cast<const nmem_ints*>(handle->data + handle->numFds)
                             : nullptr;
    nmem::Layout l;
    if (!n || n->magic != NMEM_MAGIC ||
        !nmem::layout(n->real_format, nmem_u64(n->usage_lo, n->usage_hi), n->width, n->height, 1, &l) ||
        l.format != nmem::YV12) {
      ALOGE("a buffer that isn't nalloc's YV12");
      return C2_CORRUPTED;
    }
    *fd = handle->data[0];
    r->buffer = nmem_u64(n->id_lo, n->id_hi);
    r->map_size = nmem_u64(n->size_lo, n->size_hi);
    r->y = static_cast<uint32_t>(l.plane[0].offset);
    r->cr = static_cast<uint32_t>(l.plane[1].offset);
    r->cb = static_cast<uint32_t>(l.plane[2].offset);
    r->y_stride = static_cast<uint32_t>(l.plane[0].stride_bytes);
    r->c_stride = static_cast<uint32_t>(l.plane[1].stride_bytes);
    r->width = static_cast<uint32_t>(o.width);
    r->height = static_cast<uint32_t>(o.height);
    return C2_OK;
  }

  void Shown(const nv_msg& m, const nv_msg& d, uint64_t frame, const std::shared_ptr<C2GraphicBlock>& block) {
    std::vector<std::unique_ptr<C2Param>> news;
    Describe(m.output, &news);
    std::shared_ptr<C2Buffer> buffer = C2Buffer::CreateGraphicBuffer(
        block->share(C2Rect(static_cast<uint32_t>(m.output.width), static_cast<uint32_t>(m.output.height)),
                     ::C2Fence()));
    buffer->setInfo(mImpl->Aspects());
    std::unique_ptr<C2Work> w;
    std::vector<std::unique_ptr<C2Work>> none;  // those without a picture
    {
      std::lock_guard<std::mutex> g(mLock);
      if (m.gen != mGen) return;
      auto i = mPending.find(frame);
      if (i == mPending.end()) return;
      int64_t ts = m.ts;
      // Pictures come in the order of their times: what was sent earlier and
      // is for an earlier time gives none (it was damaged, or not for showing).
      for (auto j = mPending.begin(); j != mPending.end() && j->first < frame;) {
        bool late = static_cast<int64_t>(j->second->input.ordinal.timestamp.peeku()) < ts ||
                    j->first + mCodec.delay < frame;
        if (late && !(j->second->input.flags & C2FrameData::FLAG_END_OF_STREAM)) {
          none.push_back(std::move(j->second));
          j = mPending.erase(j);
        } else {
          ++j;
        }
      }
      if (i->second->input.flags & C2FrameData::FLAG_END_OF_STREAM) {
        // the last one sent isn't always the last one shown: its end comes later
        w = std::make_unique<C2Work>();
        w->input.ordinal = i->second->input.ordinal;
        w->worklets.emplace_back(new C2Worklet);
        Fill(w, C2FrameData::FLAG_INCOMPLETE);
      } else {
        w = std::move(i->second);
        mPending.erase(i);
        Fill(w, 0);
      }
    }
    for (auto& e : none) Empty(std::move(e));
    w->worklets.front()->output.buffers.push_back(buffer);
    for (auto& p : news) w->worklets.front()->output.configUpdate.push_back(std::move(p));
    Done(std::move(w));

    mStats.pictures++;
    mStats.copy_us += d.done.copy_us;
    mStats.decode_us += m.output.decode_us;
    mStats.slowest_us = std::max<int64_t>(mStats.slowest_us, m.output.decode_us);
    if (mStats.pictures == 30 || mStats.pictures % 600 == 0)
      ALOGI("%s: %lld pictures of %dx%d, decoded in %.1f ms (slowest %.1f), copied in %.1f ms",
            mCodec.name.c_str(), static_cast<long long>(mStats.pictures), m.output.width, m.output.height,
            mStats.decode_us / 1000. / mStats.pictures, mStats.slowest_us / 1000.,
            mStats.copy_us / 1000. / mStats.pictures);
  }

  // A picture's size and colours, if they are new.
  void Describe(const nv_output& o, std::vector<std::unique_ptr<C2Param>>* news) {
    std::vector<std::unique_ptr<C2SettingResult>> failures;
    if (o.width != mWidth || o.height != mHeight) {
      mWidth = o.width;
      mHeight = o.height;
      C2StreamPictureSizeInfo::output size(0u, static_cast<uint32_t>(o.width), static_cast<uint32_t>(o.height));
      if (mImpl->config({&size}, C2_MAY_BLOCK, &failures) == C2_OK) news->push_back(C2Param::Copy(size));
      mRange = -1;
    }
    if (o.range != mRange || o.standard != mStandard || o.transfer != mTransfer) {
      mRange = o.range;
      mStandard = o.standard;
      mTransfer = o.transfer;
      C2StreamColorAspectsInfo::input a(0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED,
                                        C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED);
      if (o.range) C2Mapper::map(o.range, &a.range);
      if (o.standard) C2Mapper::map(o.standard, &a.primaries, &a.matrix);
      if (o.transfer) C2Mapper::map(o.transfer, &a.transfer);
      mImpl->config({&a}, C2_MAY_BLOCK, &failures);
      news->push_back(C2Param::Copy(*mImpl->Aspects()));
    }
  }

  // All pictures are out: what is left had none.
  void Ended(uint32_t gen) {
    std::vector<std::unique_ptr<C2Work>> rest;
    bool again;
    nv_msg f = {};
    {
      std::lock_guard<std::mutex> g(mLock);
      if (gen != mGen || !mDraining) return;
      again = true;
      for (auto& p : mPending) {
        if (p.second->input.flags & C2FrameData::FLAG_END_OF_STREAM) again = false;
        rest.push_back(std::move(p.second));
      }
      mPending.clear();
      if (again) f.gen = ++mGen;
    }
    for (auto& w : rest) Empty(std::move(w));
    if (!again) return;  // after the end of a stream the client flushes
    f.type = NV_FLUSH;
    {
      std::lock_guard<std::mutex> s(mSend);
      nv_send(mSocket, f);
    }
    std::lock_guard<std::mutex> g(mLock);
    mDraining = false;
    mCv.notify_all();
  }

  const Codec mCodec;
  const std::shared_ptr<Intf> mImpl;
  const std::shared_ptr<C2ComponentInterface> mIntf;
  std::mutex mControl;  // start, stop, reset, release: one at a time
  std::mutex mSend;     // whole messages; taken before mLock
  std::mutex mLock;
  std::condition_variable mCv;
  State mState = STOPPED;
  std::shared_ptr<Listener> mListener;
  std::deque<std::unique_ptr<C2Work>> mQueue;  // nullptr: drain
  std::map<uint64_t, std::unique_ptr<C2Work>> mPending;
  uint32_t mGen = 0;
  bool mDraining = false;
  bool mWaiting = false;  // for the phone's decoder, and since when
  std::chrono::steady_clock::time_point mWaitingSince, mSentAt;
  int mSocket = -1;
  std::thread mThreads[2];
  // the receiving thread's
  int32_t mWidth = 0, mHeight = 0, mRange = -1, mStandard = -1, mTransfer = -1;
  Stats mStats = {};
};

// ---- the store -------------------------------------------------------------

class Store : public C2ComponentStore {
 public:
  explicit Store(std::vector<Codec> codecs)
      : mCodecs(std::move(codecs)), mHelper(std::make_shared<C2ReflectorHelper>()),
        mPlatform(android::GetCodec2PlatformComponentStore()) {}
  C2String getName() const override { return "c2phone"; }
  c2_status_t createComponent(C2String name, std::shared_ptr<C2Component>* const out) override {
    const Codec* c = Find(name);
    if (!c) return C2_NOT_FOUND;
    *out = std::make_shared<Decoder>(*c, mNextId++, std::make_shared<Intf>(mHelper, *c));
    return C2_OK;
  }
  c2_status_t createInterface(C2String name, std::shared_ptr<C2ComponentInterface>* const out) override {
    const Codec* c = Find(name);
    if (!c) return C2_NOT_FOUND;
    *out = std::make_shared<SimpleInterface<Intf>>(c->name.c_str(), mNextId++, std::make_shared<Intf>(mHelper, *c));
    return C2_OK;
  }
  std::vector<std::shared_ptr<const C2Component::Traits>> listComponents() override {
    std::vector<std::shared_ptr<const C2Component::Traits>> out;
    for (const Codec& c : mCodecs) {
      auto t = std::make_shared<C2Component::Traits>();
      t->name = c.name;
      t->domain = C2Component::DOMAIN_VIDEO;
      t->kind = C2Component::KIND_DECODER;
      t->mediaType = c.mime;
      t->rank = 0x80;  // before Android's own (0x200)
      out.push_back(t);
    }
    return out;
  }
  c2_status_t copyBuffer(std::shared_ptr<C2GraphicBuffer>, std::shared_ptr<C2GraphicBuffer>) override {
    return C2_OMITTED;
  }
  // The store's own settings: which memory to take buffers from. Every app asks
  // the first store it finds, this one, before it allocates: Android's answers.
  c2_status_t query_sm(const std::vector<C2Param*>& s, const std::vector<C2Param::Index>& h,
                       std::vector<std::unique_ptr<C2Param>>* const out) const override {
    return mPlatform->query_sm(s, h, out);
  }
  c2_status_t config_sm(const std::vector<C2Param*>& p,
                        std::vector<std::unique_ptr<C2SettingResult>>* const f) override {
    return mPlatform->config_sm(p, f);
  }
  std::shared_ptr<C2ParamReflector> getParamReflector() const override { return mHelper; }
  c2_status_t querySupportedParams_nb(std::vector<std::shared_ptr<C2ParamDescriptor>>* const p) const override {
    return mPlatform->querySupportedParams_nb(p);
  }
  c2_status_t querySupportedValues_sm(std::vector<C2FieldSupportedValuesQuery>& f) const override {
    return mPlatform->querySupportedValues_sm(f);
  }

 private:
  const Codec* Find(const C2String& name) const {
    for (const Codec& c : mCodecs)
      if (c.name == name) return &c;
    return nullptr;
  }
  const std::vector<Codec> mCodecs;
  const std::shared_ptr<C2ReflectorHelper> mHelper;
  const std::shared_ptr<C2ComponentStore> mPlatform;
  std::atomic<c2_node_id_t> mNextId{1};
};

std::vector<Codec> ReadConf() {
  std::vector<Codec> out;
  std::ifstream in(kConf);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream f(line);
    Codec c;
    std::string pairs, pair;
    if (!(f >> c.name >> c.phone >> c.mime >> c.max_w >> c.max_h >> c.delay >> pairs)) continue;
    auto mapper = C2Mapper::GetProfileLevelMapper(c.mime);
    std::istringstream ps(pairs);
    while (mapper && std::getline(ps, pair, ',')) {
      size_t colon = pair.find(':');
      if (colon == std::string::npos) continue;
      C2Config::profile_t p;
      C2Config::level_t l;
      if (!mapper->mapProfile(atoi(pair.c_str()), &p) || !mapper->mapLevel(atoi(pair.c_str() + colon + 1), &l))
        continue;
      c.profiles.push_back(p);
      c.levels.push_back(l);
    }
    if (!c.levels.empty()) c.levels = {*std::min_element(c.levels.begin(), c.levels.end())};
    if (c.profiles.empty() || c.max_w < 16 || c.max_h < 16) {
      ALOGW("%s: nothing this could say it decodes", c.name.c_str());
      continue;
    }
    out.push_back(c);
  }
  return out;
}

}  // namespace

int main() {
  signal(SIGPIPE, SIG_IGN);
  std::vector<Codec> codecs = ReadConf();
  ABinderProcess_setThreadPoolMaxThreadCount(8);
  ABinderProcess_startThreadPool();
  using ::aidl::android::hardware::media::c2::IComponentStore;
  auto store = ::ndk::SharedRefBase::make<::aidl::android::hardware::media::c2::utils::ComponentStore>(
      std::make_shared<Store>(codecs));
  std::string name = std::string(IComponentStore::descriptor) + "/default";
  binder_exception_t ex = AServiceManager_addService(store->asBinder().get(), name.c_str());
  if (ex != EX_NONE) {
    ALOGE("%s: %d", name.c_str(), ex);
    return 1;
  }
  for (const Codec& c : codecs)
    ALOGI("%s is the phone's %s, up to %ux%u", c.name.c_str(), c.phone.c_str(), c.max_w, c.max_h);
  ABinderProcess_joinThreadPool();
  return 1;
}
