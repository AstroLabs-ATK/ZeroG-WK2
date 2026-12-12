// ZERO-G CC REMOTE core: the Vita as a MIDI controller for the MPC. Portable (no Vita calls), tested on a PC.
//  * 25 mixer strips from the MPC template (ccmap_v4.h) x 7 functions (Volume, Pan, Mute, Send 1-4).
//  * Addresses: the template's own MIDI Learn mappings are used exactly as they are; everything else gets channel 2+function and a CC from a pool.
//  * A value is only sent when its 7-bit value changed (or on "send all"), round-robin so one busy fader cannot starve the others.
//  * MMC transport (Stop / Play / Record / Pause) as two USB-MIDI SysEx events.
// Nothing here has run on a Vita or an MPC.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "ccmap_v4.h"

namespace zerog {
namespace ccr {

enum Func : uint8_t { kVol, kPan, kMute, kSend1, kSend2, kSend3, kSend4, kNumFuncs };
constexpr const char* kFuncName[kNumFuncs] = {"VOLUME", "PAN", "MUTE", "SEND 1", "SEND 2", "SEND 3", "SEND 4"};
constexpr int kNumPages = kNumFuncs;   // one page per function

// CC numbers for new mappings: 16..63 without 32 (bank select LSB) and 38 (data entry LSB). One per strip.
constexpr uint8_t poolCc(int i) {
  int n = 0;
  for (int c = 16; c < 64; ++c) { if (c == 32 || c == 38) continue; if (n++ == i) return uint8_t(c); }
  return 0;
}

struct Addr { uint8_t ch0; uint8_t cc; };   // ch0 is 0..15 (MIDI wire value)

inline bool supports(int strip, int f) { return strip >= 0 && strip < kNumStrips && f >= 0 && f < kNumFuncs && ((kStrips[strip].funcMask >> f) & 1); }

// Where a control is sent. Returns false for a function the strip does not have.
inline bool addrFor(int strip, int f, Addr& a, bool useLegacy = true) {
  if (!supports(strip, f)) return false;
  if (useLegacy)
    for (int i = 0; i < kNumLegacy; ++i)
      if (kLegacy[i].strip == strip && kLegacy[i].func == f) { a.ch0 = uint8_t(kLegacy[i].ch - 1); a.cc = kLegacy[i].cc; return true; }
  a.ch0 = uint8_t(1 + f);   // channel 2 + function, shown as 1-based on the MPC
  a.cc = poolCc(strip);
  return true;
}

// One USB-MIDI event as the patched upstream plugin takes it: up to three bytes.
struct Msg { uint8_t len; uint8_t b[3]; };

enum Mmc : uint8_t { kMmcStop = 0x01, kMmcPlay = 0x02, kMmcRecord = 0x06, kMmcPause = 0x09 };

struct Config {
  bool mutePulse = false;   // false: Mute sends 127 (on) / 0 (off). true: every press sends 127 then 0 (for MPC mappings set to toggle on press).
  bool legacy = true;       // use the template's existing mappings where they exist
  int mmcDevice = 0x7f;     // MMC device id, 0x7f = all devices
};

// "key=value" lines; unknown keys and bad values are ignored. Keys: mute_pulse, legacy, mmc_device.
inline void parseConfig(const char* text, Config& c) {
  if (!text) return;
  const char* p = text;
  while (*p) {
    const char* e = p; while (*e && *e != '\n') ++e;
    char line[64]; size_t n = size_t(e - p); if (n >= sizeof line) n = sizeof line - 1; std::memcpy(line, p, n); line[n] = 0;
    char* eq = std::strchr(line, '=');
    if (eq) {
      *eq = 0; const char* k = line; const char* v = eq + 1; char* end = nullptr; const long x = std::strtol(v, &end, 10);
      if (end != v) {
        if (!std::strcmp(k, "mute_pulse")) c.mutePulse = x != 0;
        else if (!std::strcmp(k, "legacy")) c.legacy = x != 0;
        else if (!std::strcmp(k, "mmc_device") && x >= 0 && x <= 127) c.mmcDevice = int(x);
      }
    }
    p = *e ? e + 1 : e;
  }
}

class Remote {
 public:
  explicit Remote(const Config& c = Config()) : cfg_(c) { reset(); }

  void reset() {
    std::memset(sent_, 0xff, sizeof sent_); std::memset(muteOn_, 0, sizeof muteOn_); std::memset(pend_, 0, sizeof pend_);
    for (int s = 0; s < kNumStrips; ++s)
      for (int f = 0; f < kNumFuncs; ++f) val_[s][f] = f == kVol ? 90 : (f == kPan ? 64 : 0);   // 90 = the MPC's 0 dB; 64 = centre
    cursor_ = 0; mmcN_ = 0; sentCount_ = 0;
  }
  const Config& config() const { return cfg_; }

  // ---- inputs ----
  void setNorm(int s, int f, float v) {
    if (!supports(s, f) || f == kMute) return;
    v = v != v ? 0.f : (v < 0.f ? 0.f : (v > 1.f ? 1.f : v));
    val_[s][f] = uint8_t(v * 127.f + 0.5f);
  }
  void nudge(int s, int f, int steps) {
    if (!supports(s, f) || f == kMute) return;
    int v = int(val_[s][f]) + steps; v = v < 0 ? 0 : (v > 127 ? 127 : v); val_[s][f] = uint8_t(v);
  }
  void centrePan(int s) { if (supports(s, kPan)) val_[s][kPan] = 64; }
  void toggleMute(int s) { setMute(s, !muteOn_[s]); }
  void setMute(int s, bool on) {
    if (!supports(s, kMute)) return;
    muteOn_[s] = on;
    if (cfg_.mutePulse) { if (pend_[s] < 4) ++pend_[s]; }   // every press is one 127-then-0 pulse (counted, so two quick presses stay two)
    else val_[s][kMute] = on ? 127 : 0;
  }
  void sendTransport(Mmc c) {
    if (mmcN_ + 2 > kMaxMmc) return;
    mmc_[mmcN_++] = Msg{3, {0xF0, 0x7F, uint8_t(cfg_.mmcDevice)}};
    mmc_[mmcN_++] = Msg{3, {0x06, uint8_t(c), 0xF7}};
  }
  // After MIDI Learn on the MPC, or after the cable was plugged in: send every current value once.
  void sendAll() { std::memset(sent_, 0xff, sizeof sent_); }

  // ---- reads ----
  float norm(int s, int f) const { return supports(s, f) ? float(val_[s][f]) / 127.f : 0.f; }
  int val7(int s, int f) const { return supports(s, f) ? val_[s][f] : 0; }
  bool muted(int s) const { return s >= 0 && s < kNumStrips && muteOn_[s]; }

  // Messages to send now, at most cap. MMC first, then mute pulses, then changed values round-robin. Returns the count.
  int drain(Msg* out, int cap) {
    int n = 0;
    const int take = mmcN_ < cap ? mmcN_ : cap;
    for (int i = 0; i < take; ++i) out[n++] = mmc_[i];
    if (take) { std::memmove(mmc_, mmc_ + take, size_t(mmcN_ - take) * sizeof(Msg)); mmcN_ -= take; }
    for (int s = 0; s < kNumStrips && cfg_.mutePulse; ++s) {
      if (!pend_[s]) continue;
      Addr a; if (!addrFor(s, kMute, a, cfg_.legacy)) { pend_[s] = 0; continue; }
      while (pend_[s] && n + 2 <= cap) {
        out[n++] = Msg{3, {uint8_t(0xB0 | a.ch0), a.cc, 127}}; out[n++] = Msg{3, {uint8_t(0xB0 | a.ch0), a.cc, 0}}; --pend_[s]; ++sentCount_;
      }
    }
    const int total = kNumStrips * kNumFuncs, start = cursor_; int last = -1;
    for (int k = 0; k < total && n < cap; ++k) {
      const int idx = (start + k) % total; const int s = idx / kNumFuncs, f = idx % kNumFuncs;
      if (f == kMute && cfg_.mutePulse) continue;
      if (!supports(s, f) || sent_[s][f] == val_[s][f]) continue;
      Addr a; if (!addrFor(s, f, a, cfg_.legacy)) continue;
      out[n++] = Msg{3, {uint8_t(0xB0 | a.ch0), a.cc, val_[s][f]}}; sent_[s][f] = val_[s][f]; ++sentCount_; last = idx;
    }
    if (last >= 0) cursor_ = (last + 1) % total;   // the next call starts after the last one sent, so every control gets its turn
    return n;
  }
  uint32_t sentCount() const { return sentCount_; }

 private:
  static constexpr int kMaxMmc = 8;
  Config cfg_;
  uint8_t val_[kNumStrips][kNumFuncs]; uint8_t sent_[kNumStrips][kNumFuncs]; bool muteOn_[kNumStrips]; uint8_t pend_[kNumStrips];
  Msg mmc_[kMaxMmc]; int mmcN_ = 0, cursor_ = 0; uint32_t sentCount_ = 0;
};

// ---- screen layout (960 x 544) ----
struct Rect { float x, y, w, h; };
constexpr int kCols = 13, kRows = 2, kSlots = kCols * kRows;
constexpr float kTop = 44.f, kBottom = 76.f, kScreenW = 960.f, kScreenH = 544.f;

// The strips shown on a page, in order. Returns the count and writes strip numbers to out (needs kNumStrips entries).
inline int stripsOnPage(int page, int* out) {
  int n = 0;
  for (int s = 0; s < kNumStrips; ++s) if (supports(s, page)) out[n++] = s;
  return n;
}
inline Rect slotRect(int slot) {
  const float cw = kScreenW / kCols, rh = (kScreenH - kTop - kBottom) / kRows;
  const int c = slot % kCols, r = slot / kCols;
  return Rect{c * cw + 2.f, kTop + r * rh + 2.f, cw - 4.f, rh - 4.f};
}
// Slot under a point, or -1.
inline int slotAt(float x, float y) {
  for (int i = 0; i < kSlots; ++i) { const Rect r = slotRect(i); if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i; }
  return -1;
}
// The fader track inside a slot: the part between the name label (top) and the value readout (bottom).
inline Rect faderRect(int slot) { const Rect r = slotRect(slot); return Rect{r.x, r.y + 30.f, r.w, r.h - 30.f - 26.f}; }
// 0 at the bottom of the fader track, 1 at the top, clamped.
inline float faderValue(int slot, float y) {
  const Rect f = faderRect(slot); float v = 1.f - (y - f.y) / f.h; return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

// The Vita's touch panel is 1920 x 1088 reported; the screen is 960 x 544.
inline float touchToScreenX(int tx) { return float(tx) * 0.5f; }
inline float touchToScreenY(int ty) { return float(ty) * 0.5f; }

}  // namespace ccr
}  // namespace zerog
