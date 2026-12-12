// ZERO-G texture generator: two more per-layer effects that sit after the six texture modules: Echo (a BPM-locked stereo delay with feedback, damping, ping-pong and tape wobble)
// and Space (a feedback-delay-network reverb with four types). Both are additive sends (dry untouched), crossfade in 12 ms, and a bypassed one passes the signal bit-exactly and costs
// nothing. Platform-free, no allocation after prepare(), tested on the PC (tests/test_texeng.cpp). All voicing numbers are FIRST GUESSES to tune by ear.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "texture.h"

namespace zerog {
namespace tex {

namespace fx2 {
inline float softClip(float x) { x = x > 3.f ? 3.f : (x < -3.f ? -3.f : x); return x * (27.f + x * x) / (27.f + 9.f * x * x); }   // Pade tanh, exact enough, bounded to +-1
inline float onePole(double hz, double sr) { return float(1.0 - std::exp(-2.0 * M_PI * hz / sr)); }
}  // namespace fx2

class Echo {
 public:
  static constexpr float kMaxSeconds = 2.0f;
  void prepare(double sr) {
    sr_ = float(sr); size_t n = 1; while (double(n) < sr * (kMaxSeconds + 0.05)) n <<= 1;
    for (int c = 0; c < 2; ++c) buf_[c].assign(n, 0.f);
    mask_ = n - 1; latch_.prepare(sr); wobAng_ = 0.f; reset();
  }
  void reset() { for (int c = 0; c < 2; ++c) { std::fill(buf_[c].begin(), buf_[c].end(), 0.f); lp_[c] = 0.f; } w_ = 0; delay_ = target_; wobAng_ = 0.f; latch_.snap(latch_.wanted()); }
  void setEnabled(bool on) { if (on && !latch_.active()) { for (int c = 0; c < 2; ++c) { std::fill(buf_[c].begin(), buf_[c].end(), 0.f); lp_[c] = 0.f; } delay_ = target_; } latch_.set(on); }
  bool active() const { return latch_.active(); }
  // beats: length of one echo in beats (see echoBeats()); a time longer than 2 s is halved until it fits.
  void set(float mix, float beats, float bpm, float feedback, float dampHz, float pingpong, float wobble) {
    mix_ = clamp01(mix); fb_ = std::min(0.95f, std::max(0.f, feedback)); ping_ = clamp01(pingpong); wob_ = clamp01(wobble);
    double sec = double(beats) * 60.0 / double(std::max(20.f, bpm)); while (sec > double(kMaxSeconds) && sec > 0.01) sec *= 0.5;
    target_ = std::max(64.f, float(sec * sr_)); lpC_ = fx2::onePole(std::min(dampHz, 0.45f * sr_), sr_);
  }
  float delaySamples() const { return delay_; }
  void process(float& l, float& r) {
    const float g = latch_.next(); if (g <= 0.f) return;    // settled off: untouched
    delay_ += (target_ - delay_) * 0.0004f;                 // about 50 ms to follow a tempo change, like a tape delay's glide
    wobAng_ += 6.2831853f * 0.6f / sr_; if (wobAng_ > 6.2831853f) wobAng_ -= 6.2831853f;
    const float mod = wob_ * 0.0012f * sr_ * (std::sin(wobAng_) + 0.3f * std::sin(wobAng_ * 9.1f));   // up to about 1.2 ms
    float d = delay_ + mod; d = std::min(d, float(mask_) - 4.f); d = std::max(d, 8.f);
    float wl = read(0, d), wr = read(1, d);
    const float fl = fb_ * ((1.f - ping_) * wl + ping_ * wr), fr = fb_ * ((1.f - ping_) * wr + ping_ * wl);
    lp_[0] += lpC_ * (fx2::softClip(fl) + kAntiDenormal - lp_[0]); lp_[1] += lpC_ * (fx2::softClip(fr) + kAntiDenormal - lp_[1]);
    const float mid = 0.5f * (l + r); const float inL = l + ping_ * (mid - l), inR = r * (1.f - ping_);   // ping-pong: the dry signal is sent to the left side only, then bounces
    buf_[0][w_ & mask_] = flush(inL + lp_[0]); buf_[1][w_ & mask_] = flush(inR + lp_[1]); ++w_;
    const float k = mix_ * g; l += wl * k; r += wr * k;
  }
 private:
  float read(int c, float d) const {
    const float pos = float(w_) - d; const long i = long(std::floor(pos)); const float f = pos - float(i);
    const float a = buf_[c][size_t(i) & mask_], b = buf_[c][size_t(i + 1) & mask_]; return a + (b - a) * f;
  }
  float sr_ = 48000.f, mix_ = 0, fb_ = 0.45f, ping_ = 0, wob_ = 0, target_ = 24000.f, delay_ = 24000.f, lpC_ = 0.4f, wobAng_ = 0; float lp_[2] = {0, 0};
  std::vector<float> buf_[2]; size_t mask_ = 0, w_ = 0; Latch latch_;
};

class Space {
 public:
  static constexpr int kLines = 8, kTypes = 4;
  void prepare(double sr) {
    sr_ = float(sr); size_t n = 1; while (double(n) < sr * 0.32) n <<= 1;
    for (int i = 0; i < kLines; ++i) buf_[i].assign(n, 0.f);
    lmask_ = n - 1; size_t m = 1; while (double(m) < sr * 0.13) m <<= 1; for (int c = 0; c < 2; ++c) pre_[c].assign(m, 0.f); pmask_ = m - 1;
    for (int c = 0; c < 2; ++c) for (int a = 0; a < 2; ++a) ap_[c][a].assign(size_t(sr * 0.02) + 8, 0.f);
    latch_.prepare(sr); reset(); setType(1, 0.5f);
  }
  void reset() {
    for (int i = 0; i < kLines; ++i) { std::fill(buf_[i].begin(), buf_[i].end(), 0.f); lp_[i] = 0.f; len_[i] = tgt_[i]; }
    for (int c = 0; c < 2; ++c) { std::fill(pre_[c].begin(), pre_[c].end(), 0.f); for (int a = 0; a < 2; ++a) { std::fill(ap_[c][a].begin(), ap_[c][a].end(), 0.f); apw_[c][a] = 0; } }
    w_ = 0; pw_ = 0; latch_.snap(latch_.wanted());
  }
  void setEnabled(bool on) { if (on && !latch_.active()) { const float tl[kLines] = {}; (void)tl; for (int i = 0; i < kLines; ++i) { std::fill(buf_[i].begin(), buf_[i].end(), 0.f); lp_[i] = 0.f; len_[i] = tgt_[i]; } for (int c = 0; c < 2; ++c) std::fill(pre_[c].begin(), pre_[c].end(), 0.f); } latch_.set(on); }
  bool active() const { return latch_.active(); }
  // type 0 Room, 1 Hall, 2 Plate, 3 Cave; size 0..1 scales the line lengths (0.6x..1.6x)
  void setType(int type, float size) {
    static const float base[kTypes][kLines] = {{11.3f, 13.7f, 17.9f, 19.9f, 23.3f, 29.1f, 31.7f, 37.1f}, {31.f, 37.f, 43.f, 51.f, 59.f, 67.f, 79.f, 89.f},
                                               {7.9f, 9.7f, 11.3f, 13.1f, 15.3f, 17.9f, 19.7f, 23.1f}, {47.f, 59.f, 71.f, 83.f, 97.f, 109.f, 127.f, 149.f}};
    type_ = type < 0 ? 0 : (type >= kTypes ? kTypes - 1 : type); const float sc = 0.6f + 1.0f * clamp01(size);
    for (int i = 0; i < kLines; ++i) tgt_[i] = std::min(float(lmask_) - 4.f, std::max(16.f, base[type_][i] * 0.001f * sr_ * sc));
    recompute();
  }
  void set(float mix, float decaySec, float dampHz, float preMs) {
    mix_ = clamp01(mix); decay_ = std::min(12.f, std::max(0.2f, decaySec)); damp_ = dampHz; preSamp_ = std::min(float(pmask_) - 4.f, std::max(0.f, preMs * 0.001f * sr_)); recompute();
  }
  void process(float& l, float& r) {
    const float g = latch_.next(); if (g <= 0.f) return;
    pre_[0][pw_ & pmask_] = l; pre_[1][pw_ & pmask_] = r; const size_t pr = pw_ - size_t(preSamp_); float xl = pre_[0][pr & pmask_], xr = pre_[1][pr & pmask_]; ++pw_;
    xl = allpass(0, 0, xl, 0.6f, apLen_[0]); xl = allpass(0, 1, xl, 0.6f, apLen_[1]); xr = allpass(1, 0, xr, 0.6f, apLen_[2]); xr = allpass(1, 1, xr, 0.6f, apLen_[3]);
    float d[kLines]; float sum = 0.f;
    for (int i = 0; i < kLines; ++i) {
      len_[i] += std::max(-0.05f, std::min(0.05f, tgt_[i] - len_[i]));   // lengths glide, so changing type or size does not click
      const float pos = float(w_) - len_[i]; const long k = long(std::floor(pos)); const float f = pos - float(k);
      const float a = buf_[i][size_t(k) & lmask_], b = buf_[i][size_t(k + 1) & lmask_]; float v = a + (b - a) * f;
      lp_[i] += dampC_ * (v + kAntiDenormal - lp_[i]); d[i] = lp_[i] * gain_[i]; sum += d[i];
    }
    const float h = sum * (2.f / float(kLines)); float wl = 0.f, wr = 0.f;
    for (int i = 0; i < kLines; ++i) {
      const float in = (i & 1) ? xr : xl; const float sgn = (i & 2) ? -1.f : 1.f;
      buf_[i][w_ & lmask_] = flush(in * 0.35f * sgn + (d[i] - h));
      if (i & 1) wr += d[i] * ((i & 2) ? -1.f : 1.f); else wl += d[i] * ((i & 2) ? -1.f : 1.f);
    }
    ++w_; const float k = mix_ * g * 0.5f; l += wl * k; r += wr * k;
  }
  float lineSeconds(int i) const { return tgt_[i] / sr_; }
 private:
  void recompute() {
    static const float dampMul[kTypes] = {1.f, 0.9f, 1.4f, 0.6f};
    const float hz = std::min(0.45f * sr_, std::max(300.f, damp_ * dampMul[type_])); dampC_ = fx2::onePole(hz, sr_);
    for (int i = 0; i < kLines; ++i) gain_[i] = std::pow(10.f, -3.f * (tgt_[i] / sr_) / decay_);
    static const float apMs[4] = {5.3f, 8.1f, 5.9f, 7.3f}; for (int a = 0; a < 4; ++a) apLen_[a] = size_t(std::min<float>(float(ap_[0][0].size()) - 2.f, apMs[a] * 0.001f * sr_));
  }
  float allpass(int c, int a, float x, float g, size_t len) { std::vector<float>& b = ap_[c][a]; size_t& w = apw_[c][a]; const size_t rd = (w + b.size() - len) % b.size(); const float z = b[rd]; const float v = x - g * z; b[w] = flush(v); w = (w + 1) % b.size(); return z + g * v; }
  float sr_ = 48000.f, mix_ = 0, decay_ = 2.5f, damp_ = 6000.f, preSamp_ = 0, dampC_ = 0.3f; int type_ = 1;
  float tgt_[kLines] = {}, len_[kLines] = {}, gain_[kLines] = {}, lp_[kLines] = {}; size_t apLen_[4] = {100, 100, 100, 100};
  std::vector<float> buf_[kLines], pre_[2], ap_[2][2]; size_t apw_[2][2] = {{0, 0}, {0, 0}}; size_t lmask_ = 0, pmask_ = 0, w_ = 0, pw_ = 0; Latch latch_;
};

}  // namespace tex
}  // namespace zerog
