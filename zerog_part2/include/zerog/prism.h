// ZERO-G PRISM CONSOLE core: four effect slots in series (you choose the order), 14 modules, tempo sync, a Gesture recorder that loops your knob moves, text presets.
// Original design (inspired by the idea of a "console" of rearrangeable effect modules; no code, names or artwork from any commercial product). Platform-free, no allocation in
// process(), tested on the PC (tests/test_prism.cpp). Every voicing number is a FIRST GUESS to tune by ear; nothing here has been judged by listening.
//
// Each slot holds one module; a module can sit in only one slot (picking one that is already used swaps the two). Every module has two knobs, Amount and Tone; what Tone means
// depends on the module (toneName()). A module with Amount below 0.02 is switched off (settled-off = bit-exact passthrough, 12 ms crossfade); a bypassed slot likewise.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "echoverb.h"
#include "texparams.h"
#include "texture.h"

namespace zerog {
namespace prism {

enum Module { kOff = 0, kChorus, kTremolo, kPhaser, kFilter, kDrive, kCrush, kWobble, kDropout, kWorn, kVinyl, kStutter, kHiss, kEcho, kSpace, kModules };
constexpr int kSlots = 4, kLanes = 2, kPointsPerBeat = 16, kMaxBars = 8, kMaxPts = kMaxBars * 4 * kPointsPerBeat;
inline const char* moduleName(int m) {
  static const char* n[kModules] = {"Off", "Chorus", "Tremolo", "Phaser", "Filter", "Drive", "Crush", "Wobble", "Dropout", "Worn", "Vinyl", "Stutter", "Hiss", "Echo", "Space"};
  return (m >= 0 && m < kModules) ? n[m] : "?";
}
inline const char* amountName(int m) {
  static const char* n[kModules] = {"-", "Depth", "Depth", "Depth", "Resonance", "Drive", "Crush", "Amount", "Amount", "Amount", "Amount", "Amount", "Level", "Mix", "Mix"};
  return (m >= 0 && m < kModules) ? n[m] : "?";
}
inline const char* toneName(int m) {
  static const char* n[kModules] = {"-", "Rate", "Rate", "Rate", "Cutoff", "Tone", "Rate hold", "Wow/Flutter", "Rate", "Corner", "Crackle", "Rate", "Type", "Time", "Decay"};
  return (m >= 0 && m < kModules) ? n[m] : "?";
}
// The two extra knobs of every slot ("detail A / B"), short names for the screen. 0.5 is the neutral position: it sounds like the module did before these existed.
inline const char* detailAName(int m) {
  static const char* n[kModules] = {"-", "Spread", "Shape", "Fdbk", "Mode", "Type", "Lopass", "Wow", "Depth", "-", "-", "Grain", "Level", "Fdbk", "Damp"};
  return (m >= 0 && m < kModules) ? n[m] : "?";
}
inline const char* detailBName(int m) {
  static const char* n[kModules] = {"-", "Delay", "Width", "Offset", "Drive", "Bias", "Dither", "Flutter", "Dens", "-", "-", "-", "Mode", "Damp", "PreDly"};
  return (m >= 0 && m < kModules) ? n[m] : "?";
}
inline float clamp01(float v) { return !(v == v) ? 0.f : (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)); }

namespace dsp {
// One crossfaded wrapper shared by the new modules: wet is computed only while the latch is not settled off.
struct Gate {
  tex::Latch latch; void prepare(double sr) { latch.prepare(sr); } void set(bool on) { latch.set(on); } bool active() const { return latch.active(); }
};
inline float flush(float x) { return std::fabs(x) < 1e-18f ? 0.f : x; }

class Chorus {
 public:
  void prepare(double sr) { sr_ = float(sr); size_t n = 1; while (n < size_t(sr * 0.06)) n <<= 1; for (auto& b : buf_) b.assign(n, 0.f); mask_ = n - 1; g_.prepare(sr); }
  // spread: how far apart the two channels' LFOs sit (0.5 = a quarter turn, as before); delay: the base delay, 4..20 ms (0.5 = 12 ms)
  void set(float amount, float hz, bool on, float spread = 0.5f, float delay = 0.5f) { depth_ = 0.0005f + 0.0045f * clamp01(amount); hz_ = hz; mix_ = 0.35f + 0.15f * clamp01(amount); off_ = 0.5f * clamp01(spread); base_ = 0.004f + 0.016f * clamp01(delay); g_.set(on); }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    buf_[0][w_ & mask_] = l; buf_[1][w_ & mask_] = r; ++w_; ph_ += hz_ / sr_; if (ph_ >= 1.f) ph_ -= 1.f;
    float out[2];
    for (int c = 0; c < 2; ++c) {
      const float s = std::sin(6.2831853f * (ph_ + off_ * float(c))); const float d = (base_ + depth_ * (0.5f + 0.5f * s)) * sr_;
      const float pos = float(w_) - 1.f - d; const size_t i0 = size_t(std::floor(pos)); const float fr = pos - std::floor(pos);
      out[c] = buf_[c][i0 & mask_] * (1.f - fr) + buf_[c][(i0 + 1) & mask_] * fr;
    }
    const float wl = l * (1.f - mix_) + out[0] * mix_, wr = r * (1.f - mix_) + out[1] * mix_; l += (wl - l) * g; r += (wr - r) * g;
  }
 private:
  Gate g_; std::vector<float> buf_[2]; size_t mask_ = 1, w_ = 0; float sr_ = 48000.f, depth_ = 0.002f, hz_ = 0.5f, mix_ = 0.4f, ph_ = 0.f, off_ = 0.25f, base_ = 0.012f;
};

class Tremolo {
 public:
  void prepare(double sr) { sr_ = float(sr); g_.prepare(sr); }
  // shape: 0 = triangle, 0.5 = sine (as before), 1 = near-square chop; width: offset between the channels' LFOs (0.5 = a quarter turn, 0 = mono, 1 = opposite)
  void set(float amount, float hz, bool on, float shape = 0.5f, float width = 0.5f) { depth_ = clamp01(amount); hz_ = hz; shape_ = clamp01(shape); off_ = 0.5f * clamp01(width); g_.set(on); }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    ph_ += hz_ / sr_; if (ph_ >= 1.f) ph_ -= 1.f;
    const float p2 = ph_ + off_;
    const float gl = 1.f - depth_ * lfo(ph_), gr = 1.f - depth_ * lfo(p2);
    l += (l * gl - l) * g; r += (r * gr - r) * g;
  }
 private:
  float lfo(float p) const {   // 0..1, 0 at phase 0
    const float u = 0.5f - 0.5f * std::cos(6.2831853f * p);
    if (shape_ < 0.5f) { const float w = (0.5f - shape_) * 2.f; const float pw = p - std::floor(p); const float tri = 1.f - std::fabs(2.f * pw - 1.f); return u + (tri - u) * w; }
    if (shape_ > 0.5f) { const float w = (shape_ - 0.5f) * 2.f; float t = (u - 0.35f) / 0.3f; t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t); const float sq = t * t * (3.f - 2.f * t); return u + (sq - u) * w; }
    return u;
  }
  Gate g_; float sr_ = 48000.f, depth_ = 0.5f, hz_ = 4.f, ph_ = 0.f, shape_ = 0.5f, off_ = 0.25f;
};

class Phaser {
 public:
  void prepare(double sr) { sr_ = float(sr); g_.prepare(sr); reset(); }
  void reset() { for (auto& c : z_) for (float& v : c) v = 0.f; fb_[0] = fb_[1] = 0.f; }
  // feedback: scales the resonance (0.5 = as before, 1 = double, capped below self-oscillation); offset: LFO offset between channels (0.5 = as before)
  void set(float amount, float hz, bool on, float feedback = 0.5f, float offset = 0.5f) { a_ = clamp01(amount); hz_ = hz; fbk_ = std::min(0.92f, (0.3f + 0.4f * a_) * 2.f * clamp01(feedback)); off_ = 0.4f * clamp01(offset); g_.set(on); }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    ph_ += hz_ / sr_; if (ph_ >= 1.f) ph_ -= 1.f;
    float in[2] = {l, r}, out[2];
    for (int c = 0; c < 2; ++c) {
      const float s = 0.5f - 0.5f * std::cos(6.2831853f * (ph_ + off_ * float(c)));
      const float fc = 250.f * std::pow(10.f, (0.6f + 0.8f * a_) * s);   // sweep from 250 Hz up to between 1 kHz and 6 kHz
      const float t = std::tan(3.14159265f * std::min(fc, 0.45f * sr_) / sr_); const float k = (t - 1.f) / (t + 1.f);
      float x = in[c] + fb_[c] * fbk_;
      for (int st = 0; st < 4; ++st) { const float y = k * x + z_[c][st]; z_[c][st] = flush(x - k * y); x = y; }
      fb_[c] = flush(x); out[c] = 0.5f * (in[c] + x);
    }
    l += (out[0] - l) * g; r += (out[1] - r) * g;
  }
 private:
  Gate g_; float sr_ = 48000.f, a_ = 0.5f, hz_ = 0.4f, ph_ = 0.f, z_[2][4] = {}, fb_[2] = {}, fbk_ = 0.5f, off_ = 0.2f;
};

class Filter {
 public:
  void prepare(double sr) { sr_ = float(sr); g_.prepare(sr); reset(); }
  void reset() { for (int c = 0; c < 2; ++c) ic1_[c] = ic2_[c] = 0.f; }
  // mode: below 0.25 high-pass, 0.25..0.75 low-pass (as before), above 0.75 band-pass; drive: how hard the output is pushed into the soft clipper (0.5 = as before)
  void set(float resonance, float tone, bool on, float mode = 0.5f, float drive = 0.5f) {
    const float fc = std::min(80.f * std::pow(150.f, clamp01(tone)), 0.45f * sr_); const float t = std::tan(3.14159265f * fc / sr_);
    k_ = 2.f - 1.9f * clamp01(resonance); a1_ = 1.f / (1.f + t * (t + k_)); a2_ = t * a1_; a3_ = t * a2_; g_.set(on);
    mode_ = mode < 0.25f ? 2 : (mode > 0.75f ? 1 : 0); sat_ = std::pow(4.f, (clamp01(drive) - 0.5f) * 2.f);
  }
  int mode() const { return mode_; }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    float* io[2] = {&l, &r};
    for (int c = 0; c < 2; ++c) {
      const float v0 = *io[c]; const float v3 = v0 - ic2_[c]; const float v1 = a1_ * ic1_[c] + a2_ * v3; const float v2 = ic2_[c] + a2_ * ic1_[c] + a3_ * v3;
      ic1_[c] = flush(2.f * v1 - ic1_[c]); ic2_[c] = flush(2.f * v2 - ic2_[c]);
      const float raw = mode_ == 0 ? v2 : (mode_ == 1 ? v1 * k_ : v0 - k_ * v1 - v2);
      const float q = 0.9f * sat_; const float y = tex::fx2::softClip(raw * q) / q; *io[c] = v0 + (y - v0) * g;
    }
  }
 private:
  Gate g_; float sr_ = 48000.f, k_ = 2.f, a1_ = 0.f, a2_ = 0.f, a3_ = 0.f, ic1_[2] = {}, ic2_[2] = {}, sat_ = 1.f; int mode_ = 0;
};

class Drive {
 public:
  void prepare(double sr) { sr_ = float(sr); g_.prepare(sr); lp_[0] = lp_[1] = 0.f; }
  // type: below 0.25 hard clip, 0.25..0.75 soft clip (as before), above 0.75 wave-fold; bias: asymmetry for even harmonics (0.5 = none)
  void set(float drive, float tone, bool on, float type = 0.5f, float bias = 0.5f) {
    gain_ = 1.f + 19.f * clamp01(drive); comp_ = 1.f / std::sqrt(gain_); c_ = tex::fx2::onePole(1500.0 * std::pow(8.0, double(clamp01(tone))), sr_); g_.set(on);
    type_ = type < 0.25f ? 0 : (type > 0.75f ? 2 : 1); bias_ = (clamp01(bias) - 0.5f) * 0.8f; shape0_ = shape(bias_);
  }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    float* io[2] = {&l, &r};
    for (int c = 0; c < 2; ++c) { const float x = *io[c]; float y = (shape(x * gain_ + bias_) - shape0_) * (0.7f + 0.3f * comp_); lp_[c] += (y - lp_[c]) * c_; y = lp_[c]; *io[c] = x + (y - x) * g; }
  }
 private:
  float shape(float z) const {
    if (type_ == 0) return z < -1.f ? -1.f : (z > 1.f ? 1.f : z);
    if (type_ == 2) { const float w = 0.25f * z + 0.25f; const float t = w - std::floor(w); return tex::fx2::softClip(1.f - 4.f * std::fabs(t - 0.5f)); }
    return tex::fx2::softClip(z);
  }
  Gate g_; float sr_ = 48000.f, gain_ = 1.f, comp_ = 1.f, c_ = 0.5f, lp_[2] = {}, bias_ = 0.f, shape0_ = 0.f; int type_ = 1;
};

class Crush {
 public:
  void prepare(double sr) { sr_ = float(sr); g_.prepare(sr); }
  // lowpass: below 0.5 a low-pass after the crusher softens the grit (0.5 and up = off, as before); dither: above 0.5, noise before the quantiser smooths its steps
  void set(float crush, float tone, bool on, float lowpass = 0.5f, float dither = 0.5f) {
    levels_ = std::pow(2.f, 16.f - 12.f * clamp01(crush)); hold_ = 1 + int(clamp01(tone) * 15.f); g_.set(on);
    lpOn_ = lowpass < 0.5f; if (lpOn_) c_ = tex::fx2::onePole(1200.0 * std::pow(16.0, double(clamp01(lowpass)) * 2.0), sr_);
    dith_ = dither > 0.5f ? (dither - 0.5f) * 2.f : 0.f;
  }
  void process(float& l, float& r) {
    const float g = g_.latch.next(); if (g <= 0.f) return;
    if (cnt_ <= 0) {
      const float st = 2.f / levels_; float nl = 0.f, nr = 0.f;
      if (dith_ > 0.f) { nl = (rnd() - 0.5f) * st * dith_; nr = (rnd() - 0.5f) * st * dith_; }
      sl_ = std::round((l + nl) * levels_ * 0.5f) / (levels_ * 0.5f); sr2_ = std::round((r + nr) * levels_ * 0.5f) / (levels_ * 0.5f); cnt_ = hold_;
    }
    --cnt_;
    float wl = sl_, wr = sr2_;
    if (lpOn_) { lp_[0] += (sl_ - lp_[0]) * c_; lp_[1] += (sr2_ - lp_[1]) * c_; wl = lp_[0]; wr = lp_[1]; }
    l += (wl - l) * g; r += (wr - r) * g;
  }
 private:
  float rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return float(rng_ >> 8) * (1.f / 16777216.f); }
  Gate g_; float sr_ = 48000.f, levels_ = 65536.f, sl_ = 0.f, sr2_ = 0.f, c_ = 0.5f, lp_[2] = {}, dith_ = 0.f; int hold_ = 1, cnt_ = 0; bool lpOn_ = false; uint32_t rng_ = 2463534242u;
};
}  // namespace dsp

struct SlotState { uint8_t module = kOff; float amount = 0.5f, tone = 0.5f; bool bypass = false; float mix = 1.f, a = 0.5f, b = 0.5f; };   // mix: wet share of this slot; a, b: the module-specific detail knobs (0.5 = as before)

struct Lane {
  bool has = false, rec = false; int slot = 0, which = 0;   // which: 0 = Amount, 1 = Tone
  int count = 0, last = 0; float pts[kMaxPts] = {};
};

class Prism {
 public:
  static constexpr int kBlock = 64;
  void prepare(double sr, uint64_t seed = 1) {
    sr_ = float(sr > 8000 ? sr : 48000); chorus_.prepare(sr_); trem_.prepare(sr_); phaser_.prepare(sr_); filter_.prepare(sr_); drive_.prepare(sr_); crush_.prepare(sr_);
    wobble_.prepare(sr_, seed + 1); dropout_.prepare(sr_, seed + 2); worn_.prepare(sr_, seed + 3); vinyl_.prepare(sr_, seed + 4); stutter_.prepare(sr_, seed + 5); hiss_.prepare(sr_, seed + 6);
    echo_.prepare(sr_); space_.prepare(sr_); for (int s = 0; s < kSlots; ++s) { sm_[s][0] = slot[s].amount; sm_[s][1] = slot[s].tone; lastA_[s] = lastT_[s] = -1.f; mixSm_[s] = clamp01(slot[s].mix); lastM_[s] = 255; }
  }
  // ---- settings (call from the thread that also calls process, or copy the whole object between threads like the other ZERO-G apps) ----
  SlotState slot[kSlots]; float bpm = 100.f; bool sync = false; float out = 1.f; float width = 1.f;   // width: 0 = mono, 1 = as is (the default, bit-exact), up to 2
  int loopBars = 2;
  Lane lane[kLanes];
  void setBpm(float b) { bpm = !(b == b) ? 100.f : std::min(220.f, std::max(50.f, b)); }
  void setModule(int s, int m) {
    if (s < 0 || s >= kSlots || m < 0 || m >= kModules) return;
    if (m != kOff) for (int o = 0; o < kSlots; ++o) if (o != s && slot[o].module == m) { slot[o].module = slot[s].module; std::swap(slot[o].amount, slot[s].amount); std::swap(slot[o].tone, slot[s].tone); }   // already used: swap, so no module is lost
    slot[s].module = uint8_t(m);
  }
  void swapSlots(int a, int b) { if (a < 0 || b < 0 || a >= kSlots || b >= kSlots || a == b) return; std::swap(slot[a], slot[b]); for (Lane& ln : lane) { if (ln.slot == a) ln.slot = b; else if (ln.slot == b) ln.slot = a; } }
  void setAmount(int s, float v) { if (s >= 0 && s < kSlots) slot[s].amount = clamp01(v); }
  void setTone(int s, float v) { if (s >= 0 && s < kSlots) slot[s].tone = clamp01(v); }
  void setMix(int s, float v) { if (s >= 0 && s < kSlots) slot[s].mix = clamp01(v); }
  void setDetailA(int s, float v) { if (s >= 0 && s < kSlots) slot[s].a = clamp01(v); }
  void setDetailB(int s, float v) { if (s >= 0 && s < kSlots) slot[s].b = clamp01(v); }
  void toggleBypass(int s) { if (s >= 0 && s < kSlots) slot[s].bypass = !slot[s].bypass; }
  void setLoopBars(int b) { const int v = b <= 1 ? 1 : (b <= 2 ? 2 : (b <= 4 ? 4 : 8)); if (v != loopBars) { loopBars = v; for (Lane& ln : lane) { ln.has = ln.rec = false; } } }
  void restart() { phase_ = 0.0; untilApply_ = 0; }
  float loopPhase() const { return float(phase_); }
  // ---- gesture ----
  void record(int l, int s, int which) {   // starts at once and stops after exactly one trip round the loop; the lane then plays back
    if (l < 0 || l >= kLanes || s < 0 || s >= kSlots) return;
    Lane& ln = lane[l]; ln.slot = s; ln.which = which ? 1 : 0; ln.rec = true; ln.has = false; ln.count = 0;
    const int n = pts(); const float v = ln.which ? slot[s].tone : slot[s].amount;
    for (int i = 0; i < n; ++i) ln.pts[i] = v;
    ln.last = int(phase_ * n) % n; ln.pts[ln.last] = v;
  }
  void clearLane(int l) { if (l >= 0 && l < kLanes) { lane[l].has = lane[l].rec = false; } }
  int pts() const { return loopBars * 4 * kPointsPerBeat; }
  // effective (what the audio uses) value of a slot knob right now, for the screen
  float effective(int s, int which) const { return ef_[s][which ? 1 : 0]; }

  void process(float* l, float* r, size_t n) {
    size_t done = 0;   // parameters are updated on a fixed grid of kBlock samples that carries across calls, so the result does not depend on how the host cuts the audio
    while (done < n) {
      if (untilApply_ == 0) { advance(kBlock); applyAll(); untilApply_ = kBlock; }
      const size_t m = std::min<size_t>(untilApply_, n - done);
      for (size_t i = 0; i < m; ++i) {
        float a = l[done + i], b = r[done + i]; run(a, b);
        if (width != 1.f) { const float mid = 0.5f * (a + b), sd = 0.5f * (a - b) * width; a = mid + sd; b = mid - sd; }
        l[done + i] = a * out; r[done + i] = b * out;
      }
      done += m; untilApply_ -= m;
    }
  }
  // Offline render: the input, then `tailSec` of silence so echo and space ring out. Starts the Gesture loops from their beginning.
  void render(const std::vector<float>& inL, const std::vector<float>& inR, double tailSec, std::vector<float>& oL, std::vector<float>& oR) {
    restart(); const size_t tail = size_t(std::max(0.0, tailSec) * sr_), total = inL.size() + tail; oL.assign(total, 0.f); oR.assign(total, 0.f);
    for (size_t i = 0; i < inL.size(); ++i) { oL[i] = inL[i]; oR[i] = i < inR.size() ? inR[i] : inL[i]; }
    for (size_t pos = 0; pos < total; pos += 4096) process(oL.data() + pos, oR.data() + pos, std::min<size_t>(4096, total - pos));
  }

  // ---- text presets ----
  std::string toText(const std::string& name) const {
    std::string o = "zerog-prism 1\nname " + name + "\n"; char b[160];
    snprintf(b, sizeof b, "bpm %.1f\nsync %d\nout %.3f\nbars %d\n", double(bpm), sync ? 1 : 0, double(out), loopBars); o += b;
    for (int s = 0; s < kSlots; ++s) { snprintf(b, sizeof b, "slot %d %d %.4f %.4f %d\n", s, int(slot[s].module), double(slot[s].amount), double(slot[s].tone), slot[s].bypass ? 1 : 0); o += b; }
    snprintf(b, sizeof b, "width %.3f\n", double(width)); if (width != 1.f) o += b;
    for (int s = 0; s < kSlots; ++s) if (slot[s].mix != 1.f || slot[s].a != 0.5f || slot[s].b != 0.5f) { snprintf(b, sizeof b, "xslot %d %.4f %.4f %.4f\n", s, double(slot[s].mix), double(slot[s].a), double(slot[s].b)); o += b; }
    for (int l = 0; l < kLanes; ++l) if (lane[l].has) { snprintf(b, sizeof b, "lane %d %d %d", l, lane[l].slot, lane[l].which); o += b; for (int i = 0; i < pts(); ++i) { snprintf(b, sizeof b, " %d", int(lane[l].pts[i] * 1000.f + 0.5f)); o += b; } o += "\n"; }
    return o + "end\n";
  }
  // Returns false (and changes nothing) for anything damaged. name receives the preset's name.
  bool fromText(const std::string& t, std::string* name = nullptr) {
    if (t.compare(0, 13, "zerog-prism 1") != 0 || t.size() < 20 || t.size() > 40000) return false;
    if (t.size() < 4 || t.compare(t.size() - 4, 4, "end\n") != 0) return false;
    Prism p; p.setBpm(100.f); std::string nm; int slotsSeen = 0; size_t pos = 0; bool ok = true;
    while (pos < t.size() && ok) {
      size_t e = t.find('\n', pos); if (e == std::string::npos) break; const std::string line = t.substr(pos, e - pos); pos = e + 1; const char* c = line.c_str(); int n = 0;
      if (!strncmp(c, "name ", 5)) nm = line.substr(5, 40);
      else if (!strncmp(c, "bpm ", 4)) { float v; if (sscanf(c + 4, "%f", &v) == 1) p.setBpm(v); else ok = false; }
      else if (!strncmp(c, "sync ", 5)) { int v; if (sscanf(c + 5, "%d", &v) == 1) p.sync = v != 0; else ok = false; }
      else if (!strncmp(c, "out ", 4)) { float v; if (sscanf(c + 4, "%f", &v) == 1) p.out = std::min(1.5f, std::max(0.f, v)); else ok = false; }
      else if (!strncmp(c, "bars ", 5)) { int v; if (sscanf(c + 5, "%d", &v) == 1) p.loopBars = v <= 1 ? 1 : (v <= 2 ? 2 : (v <= 4 ? 4 : 8)); else ok = false; }
      else if (!strncmp(c, "slot ", 5)) { int s, m, by; float a, tn; if (sscanf(c + 5, "%d %d %f %f %d", &s, &m, &a, &tn, &by) == 5 && s >= 0 && s < kSlots && m >= 0 && m < kModules) { p.slot[s].module = uint8_t(m); p.slot[s].amount = clamp01(a); p.slot[s].tone = clamp01(tn); p.slot[s].bypass = by != 0; ++slotsSeen; p.slot[s].mix = 1.f; p.slot[s].a = p.slot[s].b = 0.5f; } else ok = false; }
      else if (!strncmp(c, "width ", 6)) { float v; if (sscanf(c + 6, "%f", &v) == 1) p.width = std::min(2.f, std::max(0.f, v)); else ok = false; }
      else if (!strncmp(c, "xslot ", 6)) { int s; float mx, da, db; if (sscanf(c + 6, "%d %f %f %f", &s, &mx, &da, &db) == 4 && s >= 0 && s < kSlots) { p.slot[s].mix = clamp01(mx); p.slot[s].a = clamp01(da); p.slot[s].b = clamp01(db); } else ok = false; }
      else if (!strncmp(c, "lane ", 5)) {
        int l, s, w; if (sscanf(c + 5, "%d %d %d%n", &l, &s, &w, &n) < 3 || l < 0 || l >= kLanes || s < 0 || s >= kSlots) { ok = false; continue; }
        const char* q = c + 5 + n; int cnt = 0; const int need = p.loopBars * 4 * kPointsPerBeat; Lane& ln = p.lane[l]; ln.slot = s; ln.which = w ? 1 : 0;
        while (*q && cnt < need) { char* en; const long v = strtol(q, &en, 10); if (en == q) break; ln.pts[cnt++] = clamp01(float(v) / 1000.f); q = en; }
        if (cnt != need) ok = false; else ln.has = true;
      } else if (!strcmp(c, "end") || !strncmp(c, "zerog-prism", 11)) {} else ok = false;
    }
    if (!ok || slotsSeen != kSlots) return false;
    // unique modules: a duplicate in a file is repaired by switching the later one off
    for (int a = 0; a < kSlots; ++a) for (int b = a + 1; b < kSlots; ++b) if (p.slot[a].module != kOff && p.slot[a].module == p.slot[b].module) p.slot[b].module = kOff;
    for (int s = 0; s < kSlots; ++s) slot[s] = p.slot[s];
    bpm = p.bpm; sync = p.sync; out = p.out; width = p.width; loopBars = p.loopBars; for (int l = 0; l < kLanes; ++l) lane[l] = p.lane[l]; if (name) *name = nm; return true;
  }

 private:
  void advance(size_t m) {
    const double loopFrames = double(loopBars) * 4.0 * 60.0 / double(bpm) * double(sr_); const double before = phase_; phase_ += double(m) / loopFrames; bool wrapped = false; if (phase_ >= 1.0) { phase_ -= std::floor(phase_); wrapped = true; } (void)before; (void)wrapped;
    const int N = pts(); const int idx = std::min(N - 1, int(phase_ * N));
    for (int l = 0; l < kLanes; ++l) {
      Lane& ln = lane[l]; if (!ln.rec) continue; const float v = ln.which ? slot[ln.slot].tone : slot[ln.slot].amount;
      const int delta = (idx - ln.last + N) % N; for (int k = 1; k <= delta; ++k) ln.pts[(ln.last + k) % N] = v; ln.count += delta; ln.last = idx;
      if (ln.count >= N) { ln.rec = false; ln.has = true; }
    }
  }
  float laneValue(const Lane& ln) const { const int N = pts(); const float f = float(phase_) * float(N); const int i0 = std::min(N - 1, int(f)); const float fr = f - float(i0); return ln.pts[i0] * (1.f - fr) + ln.pts[(i0 + 1) % N] * fr; }
  void applyAll() {
    for (int s = 0; s < kSlots; ++s) { ef_[s][0] = slot[s].amount; ef_[s][1] = slot[s].tone; }
    for (int l = 0; l < kLanes; ++l) if (lane[l].has && !lane[l].rec) ef_[lane[l].slot][lane[l].which] = laneValue(lane[l]);
    for (int s = 0; s < kSlots; ++s) {
      sm_[s][0] = ef_[s][0]; sm_[s][1] = ef_[s][1];
      const int m = slot[s].module; const bool on = m != kOff && !slot[s].bypass && sm_[s][0] > 0.02f;
      mixSm_[s] += (clamp01(slot[s].mix) - mixSm_[s]) * 0.35f; if (std::fabs(mixSm_[s] - slot[s].mix) < 0.002f) mixSm_[s] = clamp01(slot[s].mix);
      applyModule(s, m, sm_[s][0], sm_[s][1], on, clamp01(slot[s].a), clamp01(slot[s].b));
    }
  }
  void applyModule(int s, int m, float a, float t, bool on, float da, float db) {
    // modules that must not be re-tuned every block unless something moved
    const bool moved = std::fabs(a - lastA_[s]) > 0.001f || std::fabs(t - lastT_[s]) > 0.001f || lastM_[s] != m || lastOn_[s] != on || lastBpm_[s] != bpm || lastSync_[s] != sync || lastD_[s][0] != da || lastD_[s][1] != db;
    if (!moved) return;
    lastA_[s] = a; lastT_[s] = t; lastM_[s] = uint8_t(m); lastOn_[s] = on; lastBpm_[s] = bpm; lastSync_[s] = sync; lastD_[s][0] = da; lastD_[s][1] = db;
    const float hz = gen::lfoHz(t, bpm, sync);
    switch (m) {
      case kChorus: chorus_.set(a, hz, on, da, db); break; case kTremolo: trem_.set(a, hz, on, da, db); break; case kPhaser: phaser_.set(a, hz, on, da, db); break;
      case kFilter: filter_.set(a, t, on, da, db); break; case kDrive: drive_.set(a, t, on, da, db); break; case kCrush: crush_.set(a, t, on, da, db); break;
      case kWobble: wobble_.setBalance((t < 0.5f ? 1.f : 2.f * (1.f - t)) * 2.f * da, (t < 0.5f ? 2.f * t : 1.f) * 2.f * db); wobble_.setAmount(a); wobble_.setEnabled(on); break;
      case kDropout: dropout_.setShape(0.25f * std::pow(12.f, t) * std::pow(2.f, (db - 0.5f) * 2.f), std::pow(2.f, (da - 0.5f) * 4.f)); dropout_.setAmount(a); dropout_.setEnabled(on); break;
      case kWorn: worn_.setCornerMul(0.5f * std::pow(4.f, t)); worn_.setAmount(a); worn_.setEnabled(on); break;
      case kVinyl: vinyl_.setCrackleMul(0.25f * std::pow(12.f, t)); vinyl_.setAmount(a); vinyl_.setEnabled(on); break;
      case kStutter: stutter_.setRateMul(0.25f * std::pow(12.f, t)); stutter_.setSize(da < 0.25f ? 0 : (da > 0.75f ? 2 : 1)); stutter_.setAmount(a); stutter_.setEnabled(on); break;
      case kHiss: hiss_.setType(gen::idx01(t, 3)); hiss_.setTrimDb((da - 0.5f) * 24.f); hiss_.setMode(db < 0.25f ? 1 : (db > 0.75f ? 2 : 0)); hiss_.setAmount(a); hiss_.setEnabled(on); break;
      case kEcho: echo_.set(a, gen::echoBeats()[gen::idx01(t, gen::kEchoDivs)], bpm, da, 250.f * std::pow(256.f, db), 0.5f, 0.f); echo_.setEnabled(on); break;
      case kSpace: space_.set(a, 0.3f * std::pow(40.f, t), 1500.f * std::pow(16.f, da), 80.f * db * db); space_.setEnabled(on); break;
      default: break;
    }
    // a module that left its slot (or a slot that went off) must fade out
    for (int k = 1; k < kModules; ++k) { bool used = false; for (int o = 0; o < kSlots; ++o) if (slot[o].module == k && lastOn_[o]) used = true; if (!used) fadeOut(k); }
  }
  void fadeOut(int k) {
    switch (k) { case kChorus: chorus_.set(0.f, 1.f, false); break; case kTremolo: trem_.set(0.f, 1.f, false); break; case kPhaser: phaser_.set(0.f, 1.f, false); break; case kFilter: filter_.set(0.f, 0.5f, false); break;
      case kDrive: drive_.set(0.f, 0.5f, false); break; case kCrush: crush_.set(0.f, 0.f, false); break; case kWobble: wobble_.setEnabled(false); break; case kDropout: dropout_.setEnabled(false); break;
      case kWorn: worn_.setEnabled(false); break; case kVinyl: vinyl_.setEnabled(false); break; case kStutter: stutter_.setEnabled(false); break; case kHiss: hiss_.setEnabled(false); break;
      case kEcho: echo_.setEnabled(false); break; case kSpace: space_.setEnabled(false); break; default: break; }
  }
  void run(float& l, float& r) {
    for (int s = 0; s < kSlots; ++s) {
      const float dl = l, dr = r;
      switch (slot[s].module) {
        case kChorus: chorus_.process(l, r); break; case kTremolo: trem_.process(l, r); break; case kPhaser: phaser_.process(l, r); break; case kFilter: filter_.process(l, r); break;
        case kDrive: drive_.process(l, r); break; case kCrush: crush_.process(l, r); break; case kWobble: wobble_.process(l, r); break; case kDropout: dropout_.process(l, r); break;
        case kWorn: worn_.process(l, r); break; case kVinyl: vinyl_.process(l, r); break; case kStutter: stutter_.process(l, r); break; case kHiss: hiss_.process(l, r); break;
        case kEcho: echo_.process(l, r); break; case kSpace: space_.process(l, r); break; default: break;
      }
      if (mixSm_[s] < 1.f) { l = dl + (l - dl) * mixSm_[s]; r = dr + (r - dr) * mixSm_[s]; }
    }
  }
  float sr_ = 48000.f; double phase_ = 0.0; size_t untilApply_ = 0; float sm_[kSlots][2] = {}, ef_[kSlots][2] = {}, lastA_[kSlots] = {}, lastT_[kSlots] = {}, lastBpm_[kSlots] = {}, lastD_[kSlots][2] = {}, mixSm_[kSlots] = {1.f, 1.f, 1.f, 1.f}; uint8_t lastM_[kSlots] = {}; bool lastOn_[kSlots] = {}, lastSync_[kSlots] = {};
  dsp::Chorus chorus_; dsp::Tremolo trem_; dsp::Phaser phaser_; dsp::Filter filter_; dsp::Drive drive_; dsp::Crush crush_;
  tex::Wobble wobble_; tex::Dropout dropout_; tex::Worn worn_; tex::Vinyl vinyl_; tex::GrainStutter stutter_; tex::NoiseBed hiss_; tex::Echo echo_; tex::Space space_;
};

// ---- factory presets ----------------------------------------------------------------------------------------------------------------------------------------
struct FactoryPreset { const char* name; float bpm; bool sync; SlotState s[kSlots]; };
inline const FactoryPreset* factoryPresets(int* n) {
  static const FactoryPreset p[] = {
    {"Dusty Tape", 90.f, false, {{kWobble, 0.45f, 0.4f, false}, {kWorn, 0.5f, 0.5f, false}, {kVinyl, 0.3f, 0.5f, false}, {kOff, 0.f, 0.5f, false}}},
    {"Slow Shimmer", 80.f, true, {{kChorus, 0.6f, 0.2f, false}, {kPhaser, 0.4f, 0.2f, false}, {kEcho, 0.35f, 0.7f, false}, {kSpace, 0.45f, 0.7f, false}}},
    {"Broken Radio", 100.f, false, {{kFilter, 0.5f, 0.45f, false}, {kCrush, 0.4f, 0.3f, false}, {kDropout, 0.5f, 0.5f, false}, {kHiss, 0.3f, 0.2f, false}}},
    {"Pumping Gate", 110.f, true, {{kTremolo, 0.9f, 0.55f, false}, {kDrive, 0.3f, 0.5f, false}, {kOff, 0.f, 0.5f, false}, {kOff, 0.f, 0.5f, false}}},
    {"Glitch Garden", 120.f, true, {{kStutter, 0.55f, 0.5f, false}, {kCrush, 0.25f, 0.2f, false}, {kEcho, 0.3f, 0.45f, false}, {kSpace, 0.3f, 0.5f, false}}},
    {"Warm Drive", 95.f, false, {{kDrive, 0.5f, 0.35f, false}, {kFilter, 0.2f, 0.8f, false}, {kWorn, 0.25f, 0.6f, false}, {kOff, 0.f, 0.5f, false}}},
    {"Seasick", 70.f, false, {{kWobble, 0.8f, 0.7f, false}, {kChorus, 0.7f, 0.1f, false}, {kPhaser, 0.5f, 0.1f, false}, {kSpace, 0.3f, 0.6f, false}}},
    {"Cave Drums", 100.f, false, {{kDrive, 0.2f, 0.5f, false}, {kEcho, 0.25f, 0.55f, false}, {kSpace, 0.6f, 0.9f, false}, {kOff, 0.f, 0.5f, false}}},
    {"Old Record", 85.f, false, {{kVinyl, 0.55f, 0.5f, false}, {kWorn, 0.55f, 0.35f, false}, {kHiss, 0.35f, 0.5f, false}, {kWobble, 0.3f, 0.3f, false}}},
    {"Phase Walk", 105.f, true, {{kPhaser, 0.8f, 0.3f, false}, {kFilter, 0.45f, 0.6f, false}, {kEcho, 0.2f, 0.45f, false}, {kOff, 0.f, 0.5f, false}}},
  };
  if (n) *n = int(sizeof p / sizeof p[0]);
  return p;
}
inline void loadFactory(Prism& pr, int i) {
  int n = 0; const FactoryPreset* f = factoryPresets(&n); if (i < 0 || i >= n) return;
  for (int s = 0; s < kSlots; ++s) pr.slot[s] = f[i].s[s];
  pr.setBpm(f[i].bpm); pr.sync = f[i].sync; for (Lane& l : pr.lane) l.has = l.rec = false;
}

}  // namespace prism
}  // namespace zerog
