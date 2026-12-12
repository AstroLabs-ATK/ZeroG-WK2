// ZERO-G KIT BUILDER looper: a 16-step, one-bar pattern that plays the kit's pads through PadMixer, so a kit can be tried as a groove
// while samples are swapped. Portable core: no Vita calls, no allocation after construction. Tested on a PC (tests/test_looper.cpp).
// Timing: sample-accurate. A step fires at its exact sample inside the render block (blocks are split at step boundaries), the
// fractional remainder is carried, so a bar is exactly 16 steps long at any tempo and the result does not depend on the block size.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "kitbuilder.h"

namespace zerog {
namespace kit {

constexpr int kSteps = 16;
constexpr float kMinBpm = 50.f, kMaxBpm = 220.f, kMaxSwing = 0.33f;   // swing = how far the odd (off-beat) steps are pushed, in steps

struct Pattern {
  uint8_t vel[kPads][kSteps];   // 0 off, 1 soft, 2 medium, 3 accent
  float gain[kPads];            // 0..1.5 per pad, a playback level only (saved files are never changed)
  bool mute[kPads], solo[kPads];
  float bpm = 95.f, swing = 0.f;
  Pattern() { clear(); for (int p = 0; p < kPads; ++p) { gain[p] = 1.f; mute[p] = solo[p] = false; } }
  void clear() { std::memset(vel, 0, sizeof vel); }
  void clearPad(int p) { if (p >= 0 && p < kPads) std::memset(vel[p], 0, kSteps); }
  int hits() const { int n = 0; for (int p = 0; p < kPads; ++p) for (int s = 0; s < kSteps; ++s) n += vel[p][s] ? 1 : 0; return n; }
  bool anySolo() const { for (int p = 0; p < kPads; ++p) if (solo[p]) return true; return false; }
  bool audible(int p) const { return !mute[p] && (!anySolo() || solo[p]); }
  // Cycles a step: off -> medium -> accent -> soft -> off.
  void cycle(int p, int s) { if (p < 0 || p >= kPads || s < 0 || s >= kSteps) return; static const uint8_t nx[4] = {2, 0, 3, 1}; vel[p][s] = nx[vel[p][s] & 3]; }
};

inline float velScale(uint8_t v) { return v >= 3 ? 1.f : (v == 2 ? 0.72f : (v == 1 ? 0.45f : 0.f)); }

// Hats choke each other (closed cuts an open hat); everything else rings out. Returns a group id per pad (0 = none).
inline void chokeGroups(const Kit& k, uint8_t* g) { for (int p = 0; p < kPads; ++p) g[p] = (k.pad[p].cat == kClosedHat || k.pad[p].cat == kOpenHat) ? 1 : 0; }

// A simple, musical starting pattern from the pad categories (by the kit's own categories, so swapping a sample never moves it).
// variation 0..: changes which ghost notes and hat accents are used, deterministic.
inline void starter(Pattern& pt, const Kit& k, uint32_t variation = 0) {
  pt.clear(); uint32_t r = variation * 2654435761u + 12345u; auto rnd = [&]() { r = r * 1664525u + 1013904223u; return (r >> 16) & 0x7fff; };
  bool seenKick = false, seenSnare = false;
  for (int p = 0; p < kPads; ++p) {
    if (!k.pad[p].assigned()) continue;
    uint8_t* v = pt.vel[p];
    switch (k.pad[p].cat) {
      case kKick:
        if (!seenKick) { v[0] = 3; v[10] = 2; if (rnd() % 2) { v[7] = 1; } if (rnd() % 3 == 0) { v[13] = 1; } seenKick = true; }
        else { v[6] = 2; v[11] = 1; if (rnd() % 2) { v[15] = 1; } }
        break;
      case kSnare: if (!seenSnare) { v[4] = 3; v[12] = 3; if (rnd() % 3 == 0) { v[15] = 1; } seenSnare = true; } else { v[4] = 2; v[12] = 2; v[9] = 1; } break;
      case kClap: v[4] = 2; v[12] = 2; break;
      case kClosedHat: for (int s = 0; s < kSteps; s += 2) v[s] = (s % 4 == 0) ? 2 : 1;
        if (rnd() % 2) { v[15] = 1; }
        if (rnd() % 2) { v[7] = 1; }
        break;
      case kOpenHat: v[14] = 2; break;
      case kRim: v[7] = 1; v[15] = 1; break;
      case kShaker: for (int s = 1; s < kSteps; s += 2) v[s] = 1; break;
      case kPerc: v[3] = 1; v[11] = 2; break;
      case kTom: v[13] = 1; v[14] = 1; v[15] = 2; break;
      case kCymbal: v[0] = 2; break;
      case kBass808: v[0] = 3; v[10] = 2; break;
      default: break;
    }
  }
}

// ---- text form (appended to a kit folder as pattern.txt) ---------------------------------------------------------------------------------
inline std::string patternToText(const Pattern& pt) {
  char b[160]; std::string o; std::snprintf(b, sizeof b, "zerog-pattern 1\ntempo %.1f\nswing %.3f\n", pt.bpm, pt.swing); o += b;
  for (int p = 0; p < kPads; ++p) {
    std::snprintf(b, sizeof b, "pad %d %.2f %d %d ", p + 1, pt.gain[p], pt.mute[p] ? 1 : 0, pt.solo[p] ? 1 : 0); o += b;
    for (int s = 0; s < kSteps; ++s) o += char(pt.vel[p][s] ? '0' + (pt.vel[p][s] & 3) : '.');
    o += '\n';
  }
  return o;
}
inline bool patternFromText(const std::string& t, Pattern& out) {
  if (t.compare(0, 14, "zerog-pattern ") != 0) return false;
  Pattern pt; size_t pos = 0;
  while (pos < t.size()) {
    size_t e = t.find('\n', pos); if (e == std::string::npos) e = t.size(); std::string line = t.substr(pos, e - pos); pos = e + 1;
    float f = 0; int p = 0, m = 0, so = 0; char st[64] = {0};
    if (std::sscanf(line.c_str(), "tempo %f", &f) == 1) pt.bpm = std::min(kMaxBpm, std::max(kMinBpm, f));
    else if (std::sscanf(line.c_str(), "swing %f", &f) == 1) pt.swing = std::min(kMaxSwing, std::max(0.f, f));
    else if (std::sscanf(line.c_str(), "pad %d %f %d %d %63s", &p, &f, &m, &so, st) == 5 && p >= 1 && p <= kPads) {
      pt.gain[p - 1] = std::min(1.5f, std::max(0.f, f)); pt.mute[p - 1] = m != 0; pt.solo[p - 1] = so != 0;
      for (int s = 0; s < kSteps && st[s]; ++s) pt.vel[p - 1][s] = (st[s] >= '1' && st[s] <= '3') ? uint8_t(st[s] - '0') : 0;
    }
  }
  out = pt; return true;
}

// ---- the sequencer ---------------------------------------------------------------------------------------------------------------------
class Looper {
 public:
  Pattern pat; uint8_t choke[kPads] = {0};
  void prepare(float sampleRate) { sr_ = sampleRate; }
  void start() { running_ = true; next_ = 0; cur_ = -1; countdown_ = 0.0; }   // the first step fires on the very next sample
  void stop() { running_ = false; cur_ = -1; }
  bool running() const { return running_; }
  int step() const { return cur_; }   // the step that fired last, -1 when stopped
  double stepFrames() const { return double(sr_) * 60.0 / double(clampBpm(pat.bpm)) / 4.0; }
  // Quantised live recording: put a hit for this pad on the nearest step (the one that just fired, or the next if it is closer).
  int recordHit(int pad, uint8_t v = 2) {
    if (!running_ || pad < 0 || pad >= kPads || cur_ < 0) return -1;
    const double half = stepFrames() * 0.5; const int s = (countdown_ < half) ? next_ : cur_; pat.vel[pad][s] = v; return s;
  }
  // Writes `frames` of stereo into out (overwritten), firing steps at their exact samples.
  void render(PadMixer& m, float* out, size_t frames) {
    size_t done = 0;
    while (done < frames) {
      if (!running_) { m.render(out + done * 2, frames - done); return; }
      while (countdown_ <= 0.0) { fire(m, next_); cur_ = next_; countdown_ += interval(next_); next_ = (next_ + 1) % kSteps; }
      const size_t until = size_t(std::ceil(countdown_)); const size_t n = std::min(frames - done, std::max<size_t>(1, until));
      m.render(out + done * 2, n); countdown_ -= double(n); done += n;
    }
  }
 private:
  static float clampBpm(float b) { return std::min(kMaxBpm, std::max(kMinBpm, b)); }
  double interval(int step) const {   // time from this step to the next: odd steps are pushed late, so even->odd is longer and odd->even shorter
    const double L = stepFrames(); const double sw = std::min<double>(kMaxSwing, std::max<double>(0.0, pat.swing));
    return (step % 2 == 0) ? L * (1.0 + sw) : L * (1.0 - sw);
  }
  void fire(PadMixer& m, int s) {
    for (int p = 0; p < kPads; ++p) {
      const uint8_t v = pat.vel[p][s]; if (!v || !pat.audible(p)) continue;
      if (choke[p]) for (int q = 0; q < kPads; ++q) if (q != p && choke[q] == choke[p]) m.stop(q);
      m.trigger(p, velScale(v) * pat.gain[p]);
    }
  }
  float sr_ = 48000.f; bool running_ = false; int next_ = 0, cur_ = -1; double countdown_ = 0.0;
};

}  // namespace kit
}  // namespace zerog
