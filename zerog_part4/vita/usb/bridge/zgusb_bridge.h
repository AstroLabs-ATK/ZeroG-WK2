// ZERO-G USB bridge worker logic: portable state machine between the in-game audio hook and the upstream psvita-usb-audio-midi
// client API (MIT). The game's audio thread only touches the lock-free rings in usbtee.h; everything that can block or fail
// (loading the client, taking over MTP, USB writes) happens in service(), called every few ms from a worker thread.
//
// Behaviour:
//  * Nothing is loaded or taken over until the game actually pushes audio (the USB bridge switch is on AND a MAIN port is running).
//  * After kIdleUs without audio the bridge hands USB back (upstream restores MTP) and goes idle again.
//  * BUSY / USB_STATE / CONFLICT / NOT_READY while acquiring -> retry with 1 s, 2 s, 4 s, 8 s (max) back-off.
//  * Version mismatch or a failed client load -> Failed (sticky until retry()), the game's audio is never affected.
// Backend is the only platform seam. NOTHING here has run on a Vita; the Vita backend is zgusb_backend_vita.cpp.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "zerog/resample.h"
#include "zerog/usbtee.h"

namespace zerog {
namespace usb {

// Upstream error codes (psvita_usb_audio_midi.h), duplicated so the logic builds and is tested without the SDK.
constexpr int32_t kErrNotReady = int32_t(0x805d0001u), kErrVersion = int32_t(0x805d0002u), kErrFlags = int32_t(0x805d0003u),
                  kErrBusy = int32_t(0x805d0004u), kErrUsbState = int32_t(0x805d0005u), kErrConflict = int32_t(0x805d0006u),
                  kErrNotOwner = int32_t(0x805d0007u);
constexpr int kApiMajor = 3;   // PSVITA_USB_AUDIO_MIDI_API_VERSION 0x00030000
constexpr int kStreamChannels = 10, kMaxWriteFrames = 512, kMaxReadFrames = 512;

struct Backend {
  virtual ~Backend() {}
  virtual int load() = 0;                       // psvitaUsbAudioMidiClientLoad(path): >= 0 ok
  virtual int apiVersion() = 0;                 // psvitaUsbAudioMidiGetApiVersion()
  virtual int acquire() = 0;                    // psvitaUsbAudioMidiAcquire(REPLACE_MTP): >= 0 ok, else an error code
  virtual int release() = 0;
  virtual int setOutput(bool on) = 0;
  virtual int setInput(bool on) = 0;
  virtual int write10(const int16_t* interleaved10, uint32_t frames, uint32_t rate) = 0;   // frames accepted (may be < frames) or an error code (< 0); rate is 44100 or 48000
  virtual int inputRead(int16_t* stereo, uint32_t capFrames) = 0;           // frames read or an error code
  virtual uint64_t nowUs() = 0;
  // Optional extra lines (the kernel module's own counters) appended to the status text; return the length written, 0 if none.
  virtual int extraStatus(char* /*buf*/, size_t /*cap*/) { return 0; }
};

enum class State : uint8_t { Off, Loading, Acquiring, Active, Backoff, Failed };
enum class Fail : uint8_t { None, LoadFailed, VersionMismatch, AcquireRejected };

struct Info {
  State state = State::Off; Fail fail = Fail::None; int32_t lastError = 0;
  uint32_t acquireTries = 0; uint64_t framesSent = 0, shortWrites = 0, writeErrors = 0, framesReceived = 0;
};

class Bridge {
 public:
  static constexpr uint64_t kIdleUs = 1500000, kBackoffMinUs = 1000000, kBackoffMaxUs = 8000000;

  // Allocates the rings (once, at plugin start). Not real-time safe.
  // rate: the USB device's rate. It must match the kernel module build (44100 with vita/usb/patches/0001-rate-44100.patch, else 48000).
  // Game audio is always 48 kHz; at 44.1 kHz the outgoing stream is converted 48->44.1 and host audio is converted 44.1->48.
  void prepare(Backend* be, Rate rate = Rate48) {
    be_ = be; rate_ = rate; tee.prepare(8192, 1024); inj.prepare(8192); tee.setRate(rate);
    if (rate != Rate48) { up_.init(44100, 48000); inF_.assign(size_t(kMaxReadFrames) * 2, 0.f); outF_.assign(size_t(kMaxReadFrames + kMaxReadFrames / 8 + 32) * 2, 0.f); }   // 44.1 -> 48 grows the stream by 8.8 %, hence the headroom
    st_ = State::Off; info_ = Info{}; pendingN_ = 0; lastPushed_ = 0; lastActiveUs_ = 0; backoffUs_ = kBackoffMinUs; loaded_ = false;
  }
  // Worker thread, every ~2-5 ms.
  void service() {
    const uint64_t now = be_->nowUs();
    const uint64_t pushed = tee.stats().pushed;
    if (pushed != lastPushed_) { lastPushed_ = pushed; lastActiveUs_ = now ? now : 1; }
    const bool wanted = lastActiveUs_ != 0 && now - lastActiveUs_ < kIdleUs;
    switch (st_) {
      case State::Off:
        if (wanted) st_ = State::Loading;
        break;
      case State::Loading:
        if (!loaded_) {
          if (be_->load() < 0) { fail(Fail::LoadFailed, 0); break; }
          loaded_ = true;
        }
        if (((be_->apiVersion() >> 16) & 0xffff) != kApiMajor) { fail(Fail::VersionMismatch, be_->apiVersion()); break; }
        st_ = State::Acquiring;
        break;
      case State::Acquiring: acquire(now, wanted); break;
      case State::Backoff:
        if (!wanted) { st_ = State::Off; backoffUs_ = kBackoffMinUs; }
        else if (now >= retryAtUs_) st_ = State::Acquiring;
        break;
      case State::Active:
        if (!wanted) { teardown(); st_ = State::Off; break; }
        pumpOut(); pumpIn();
        break;
      case State::Failed: break;
    }
    info_.state = st_;
  }
  // Leaves USB in a clean state (restores MTP). Call on plugin unload / process exit path where possible.
  void shutdown() { if (st_ == State::Active) teardown(); st_ = State::Off; info_.state = st_; }
  void retry() { if (st_ == State::Failed) { st_ = State::Off; info_.fail = Fail::None; loaded_ = false; backoffUs_ = kBackoffMinUs; } }
  // Human-readable status for ux0:data/zerog/usb_status.txt (the Test Suite report includes it). Worker thread only.
  int statusText(char* buf, size_t cap) {
    static const char* const names[] = {"Off", "Loading", "Acquiring", "Active", "Backoff", "Failed"};
    static const char* const fails[] = {"none", "client load failed", "client API version mismatch", "acquire rejected"};
    const TeeStats ts = tee.stats();
    int n = std::snprintf(buf, cap,
      "ZERO-G USB bridge status\nrate=%u Hz  state=%s  fail=%s  lastError=0x%08X\nacquireTries=%u  framesSentToUsb=%llu  shortWrites=%llu  writeErrors=%llu  framesFromHost=%llu\n"
      "gameFramesPushed=%llu  gameFramesDropped=%llu  hostUnderrunFrames=%llu  hostFramesBuffered=%llu\n",
      unsigned(rate_), names[unsigned(st_) < 6 ? unsigned(st_) : 0], fails[unsigned(info_.fail) < 4 ? unsigned(info_.fail) : 0], unsigned(info_.lastError),
      info_.acquireTries, (unsigned long long)info_.framesSent, (unsigned long long)info_.shortWrites, (unsigned long long)info_.writeErrors, (unsigned long long)info_.framesReceived,
      (unsigned long long)ts.pushed, (unsigned long long)ts.dropped, (unsigned long long)inj.underrunFrames(), (unsigned long long)inj.readableFrames());
    if (n < 0) return 0;
    if (size_t(n) >= cap) return int(cap) - 1;
    if (st_ == State::Active) n += be_->extraStatus(buf + n, cap - size_t(n));
    return n;
  }
  const Info& info() const { return info_; }
  State state() const { return st_; }

  TeeOut tee;      // game audio thread pushes, worker pumps
  InjectIn inj;    // worker feeds, game audio thread mixes

 private:
  void fail(Fail f, int32_t err) { st_ = State::Failed; info_.fail = f; info_.lastError = err; }
  void acquire(uint64_t now, bool wanted) {
    if (!wanted) { st_ = State::Off; return; }
    ++info_.acquireTries;
    const int r = be_->acquire();
    if (r >= 0) {
      be_->setOutput(true); be_->setInput(true);
      tee.flush(); pendingN_ = 0; inj.setEnabled(true);
      backoffUs_ = kBackoffMinUs; st_ = State::Active; return;
    }
    info_.lastError = r;
    if (r == kErrBusy || r == kErrUsbState || r == kErrConflict || r == kErrNotReady) {
      retryAtUs_ = now + backoffUs_;
      backoffUs_ = backoffUs_ * 2 > kBackoffMaxUs ? kBackoffMaxUs : backoffUs_ * 2;
      st_ = State::Backoff;
    } else {
      fail(Fail::AcquireRejected, r);
    }
  }
  void teardown() {
    inj.setEnabled(false);
    be_->setOutput(false); be_->setInput(false); be_->release();
    tee.flush(); pendingN_ = 0;
  }
  void lost(int32_t err) {   // the lease went away under us (cable pulled, other app took USB): clean up and retry later
    info_.lastError = err; ++info_.writeErrors;
    inj.setEnabled(false); tee.flush(); pendingN_ = 0;
    be_->release();
    retryAtUs_ = be_->nowUs() + backoffUs_; st_ = State::Backoff;
  }
  void sendPending() {
    if (!pendingN_) return;
    for (uint32_t i = 0; i < pendingN_; ++i) {
      wide_[i * 10 + 0] = pending_[i * 2]; wide_[i * 10 + 1] = pending_[i * 2 + 1];
      for (int c = 2; c < kStreamChannels; ++c) wide_[i * 10 + c] = 0;
    }
    const int r = be_->write10(wide_, pendingN_, uint32_t(rate_));
    if (r < 0) { if (r == kErrNotOwner || r == kErrUsbState) lost(r); else { info_.lastError = r; ++info_.writeErrors; pendingN_ = 0; } return; }
    const uint32_t took = uint32_t(r) > pendingN_ ? pendingN_ : uint32_t(r);
    info_.framesSent += took;
    if (took < pendingN_) {
      ++info_.shortWrites;
      std::memmove(pending_, pending_ + size_t(took) * 2, size_t(pendingN_ - took) * 4);
    }
    pendingN_ -= took;
  }
  void pumpOut() {
    for (int guard = 0; guard < 4 && st_ == State::Active; ++guard) {
      sendPending();
      if (pendingN_ || st_ != State::Active) return;   // backend is full: leave the rest in the ring (the game side drops, never blocks)
      const size_t n = tee.pump(pending_, kMaxWriteFrames);
      if (!n) return;
      pendingN_ = uint32_t(n);
    }
  }
  void pumpIn() {
    if (st_ != State::Active) return;
    int16_t buf[kMaxReadFrames * 2];
    const int r = be_->inputRead(buf, kMaxReadFrames);
    if (r > 0) {
      info_.framesReceived += uint64_t(r);
      if (rate_ == Rate48) inj.feed(buf, size_t(r));
      else {   // host sends 44.1 kHz; the game runs at 48 kHz
        for (int i = 0; i < r * 2; ++i) inF_[size_t(i)] = float(buf[i]) * (1.0f / 32768.0f);
        const size_t n = up_.process(inF_.data(), size_t(r), outF_.data(), outF_.size() / 2);
        int16_t up16[(kMaxReadFrames + kMaxReadFrames / 8 + 32) * 2];
        for (size_t i = 0; i < n * 2; ++i) { float v = outF_[i] * 32768.0f; v = v > 32767.f ? 32767.f : v < -32768.f ? -32768.f : v; up16[i] = int16_t(v < 0 ? v - 0.5f : v + 0.5f); }
        inj.feed(up16, n);
      }
    }
    else if (r == kErrNotOwner) lost(r);
  }

  Rate rate_ = Rate48; resample::Polyphase up_; std::vector<float> inF_, outF_;
  Backend* be_ = nullptr; State st_ = State::Off; Info info_;
  uint64_t lastPushed_ = 0, lastActiveUs_ = 0, retryAtUs_ = 0, backoffUs_ = kBackoffMinUs; bool loaded_ = false;
  int16_t pending_[kMaxWriteFrames * 2]; uint32_t pendingN_ = 0;
  int16_t wide_[kMaxWriteFrames * kStreamChannels];
};

}  // namespace usb
}  // namespace zerog
