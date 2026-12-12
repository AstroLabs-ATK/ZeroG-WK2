// TEXGEN style book: every sound you keep is filed under a "style", a cluster of kept sounds whose settings sit close together.
// Over time this gives a handful of styles you can pick to generate from instead of fully random sounds. The book holds at most
// kMaxStyles styles; when a keep fits none of them and the book is full, the keep waits until you choose a style to discard.
//
// Each style remembers its last kMembers kept sounds and recomputes its centre and range from them, so an old keep is never pushed out
// by drift (the single learned range in vibes.h moves 30 % toward every new keep, which is why earlier keeps faded away).
//
// The compass: two character axes worked out from the settings (NOT from listening to the audio; they are a heuristic):
//   bright  = how high and open the sound is set (Tone, Pitch, Reso, and less Sub), 0 dark .. 1 bright
//   busy    = how much movement is set (Motion, Rate, Drift, and the Stutter, Dropout, Wobble modules), 0 calm .. 1 busy
// Every style sits somewhere on that compass. Pointing the compass picks the style in that direction, or, with no style there,
// leans fresh random sounds toward that corner. Platform-free, header-only, tested on PC (tests/test_stylebook.cpp).
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include "zerog/stream.h"
#include "zerog/vibes.h"

namespace zerog {
namespace gen {

struct Axes { float bright = 0.5f, busy = 0.5f; };
// Level-weighted over the two layers (a silent layer does not colour the result).
inline Axes axesOf(const float* v) {
  float wsum = 0.f, br = 0.f, bu = 0.f;
  for (int l = 0; l < kLayers; ++l) {
    const int b = layerBase(l); const float w = 0.15f + clamp01(v[b + kLevel]);
    br += w * (0.45f * v[b + kTone] + 0.25f * v[b + kPitch] + 0.15f * v[b + kReso] + 0.15f * (1.f - v[b + kSub]));
    bu += w * (0.30f * v[b + kMotion] + 0.20f * v[b + kRate] + 0.15f * v[b + kDrift]
             + 0.15f * v[slotIndex(l, 5)] + 0.10f * v[slotIndex(l, 1)] + 0.10f * v[slotIndex(l, 0)]);   // Stutter, Dropout, Wobble
    wsum += w;
  }
  Axes a; a.bright = clamp01(br / wsum); a.busy = clamp01(bu / wsum); return a;
}
inline Axes axesOf(const ParamSet& p) { return axesOf(p.v); }
// Compass angle of a point, radians: 0 = bright (east), pi/2 = busy (north), measured from the compass centre (0.5, 0.5).
inline float angleOf(const Axes& a) { return std::atan2(a.busy - 0.5f, a.bright - 0.5f); }
inline const char* characterWord(const Axes& a) {
  const float x = a.bright - 0.5f, y = a.busy - 0.5f;
  if (x * x + y * y < 0.0036f) return "balanced";
  static const char* w[8] = {"bright", "bright busy", "busy", "dark busy", "dark", "dark calm", "calm", "bright calm"};
  float ang = std::atan2(y, x); if (ang < 0) ang += 6.2831853f;
  return w[int(ang / 0.7853982f + 0.5f) % 8];
}

struct KeptStyle {
  static constexpr int kMembers = 16;
  float m[kMembers][kParams]; int n = 0, head = 0;   // ring of the latest kept sounds
  int total = 0;                                     // every keep ever filed here (shown to you)
  char name[32] = {0};
  float c[kParams], w[kParams];                      // recomputed from the members
  void recompute() {
    const int k = n < kMembers ? n : kMembers;
    for (int i = 0; i < kParams; ++i) {
      float s = 0.f; for (int j = 0; j < k; ++j) s += m[j][i]; c[i] = k ? s / float(k) : 0.5f;
      float d = 0.f; for (int j = 0; j < k; ++j) d = std::fmax(d, std::fabs(m[j][i] - c[i])); w[i] = clampf(d, Ranges::kMinHalf, 0.5f);
    }
  }
  void add(const float* v) { for (int i = 0; i < kParams; ++i) m[head][i] = clamp01(v[i]); head = (head + 1) % kMembers; if (n < kMembers) ++n; ++total; recompute(); }
  Axes axes() const { return axesOf(c); }
};

class StyleBook {
 public:
  static constexpr int kMaxStyles = 8;
  static constexpr float kJoin = 0.20f;   // RMS distance over the 34 dials below which a keep joins a style (two random sounds sit about 0.41 apart)
  enum Result { Joined, Created, Full };

  int size() const { return n_; }
  const KeptStyle& style(int i) const { return s_[i]; }
  bool pending() const { return pending_; }
  int lastFiled() const { return last_; }

  // RMS distance between a sound and a style's centre.
  static float distance(const float* v, const KeptStyle& s) { float d = 0.f; for (int i = 0; i < kParams; ++i) { const float e = clamp01(v[i]) - s.c[i]; d += e * e; } return std::sqrt(d / float(kParams)); }
  int nearest(const float* v, float* dOut = nullptr) const {
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < n_; ++i) { const float d = distance(v, s_[i]); if (d < bd) { bd = d; best = i; } }
    if (dOut) *dOut = bd; return best;
  }
  // Files a kept sound. Full: the keep is held as pending until discard() or dropPending().
  Result keep(const ParamSet& p) {
    float d = 0.f; const int i = nearest(p.v, &d);
    if (i >= 0 && d < kJoin) { s_[i].add(p.v); last_ = i; return Joined; }
    if (n_ < kMaxStyles) { create(p.v); last_ = n_ - 1; return Created; }
    std::memcpy(pend_, p.v, sizeof pend_); pending_ = true; return Full;
  }
  // Removes style i. If a keep was waiting, it becomes a new style in the freed place. Returns false for a bad index.
  bool discard(int i) {
    if (i < 0 || i >= n_) return false;
    for (int k = i; k + 1 < n_; ++k) s_[k] = s_[k + 1];
    --n_;
    if (pending_) { create(pend_); pending_ = false; last_ = n_ - 1; }
    return true;
  }
  void dropPending() { pending_ = false; }
  // Puts the waiting keep into the nearest style even though it is far from it.
  bool mergePending() { if (!pending_ || n_ == 0) return false; const int i = nearest(pend_); s_[i].add(pend_); pending_ = false; last_ = i; return true; }

  // Ranges to generate from style i: its centre, its width times `widen` (1 = exactly what you kept, 1.5 = a bit wider).
  Ranges ranges(int i, float widen = 1.25f) const {
    Ranges r; if (i < 0 || i >= n_) return r;
    for (int k = 0; k < kParams; ++k) { r.c[k] = s_[i].c[k]; r.w[k] = clampf(s_[i].w[k] * widen, Ranges::kMinHalf, 0.5f); }
    r.keeps = s_[i].total; return r;
  }
  // The style closest to compass direction `angle` (radians), or -1 if no style lies within 50 degrees of it.
  int styleAt(float angle) const {
    int best = -1; float bd = 0.8727f;
    for (int i = 0; i < n_; ++i) { float d = std::fabs(std::remainder(angleOf(s_[i].axes()) - angle, 6.2831853f)); if (d < bd) { bd = d; best = i; } }
    return best;
  }

  // The other style closest to style a on the compass (by its bright/busy position), or -1 if there is only one.
  int neighbour(int a) const {
    if (a < 0 || a >= n_) return -1; const Axes A = s_[a].axes(); int best = -1; float bd = 1e9f;
    for (int i = 0; i < n_; ++i) { if (i == a) continue; const Axes B = s_[i].axes(); const float d = (A.bright - B.bright) * (A.bright - B.bright) + (A.busy - B.busy) * (A.busy - B.busy); if (d < bd) { bd = d; best = i; } }
    return best;
  }
  // Ranges for the overlap zone between style a and style b, like the middle of two overlapping circles: the centre sits `t` of the way
  // from a toward b (0 = a itself), and the width covers both a's own spread and the distance travelled, times `widen`.
  Ranges blend(int a, int b, float t, float widen) const {
    Ranges r = ranges(a, widen); if (b < 0 || b >= n_ || b == a) return r;
    t = clamp01(t);
    for (int k = 0; k < kParams; ++k) { const float ca = s_[a].c[k], cb = s_[b].c[k]; r.c[k] = ca + (cb - ca) * t;
      r.w[k] = clampf(std::fmax(s_[a].w[k] + (s_[b].w[k] - s_[a].w[k]) * t, std::fabs(cb - ca) * t) * widen, Ranges::kMinHalf, 0.5f); }
    return r;
  }
  // Style indices in compass order (anticlockwise from bright), so L/R can step through every style even when several point the same way.
  int ordered(int* out, int cap) const {
    int m = 0; for (int i = 0; i < n_ && m < cap; ++i) out[m++] = i;
    for (int i = 1; i < m; ++i) { const int v = out[i]; float av = angleOf(s_[v].axes()); if (av < 0) av += 6.2831853f; int j = i - 1;
      while (j >= 0) { float aj = angleOf(s_[out[j]].axes()); if (aj < 0) aj += 6.2831853f; if (aj <= av) break; out[j + 1] = out[j]; --j; } out[j + 1] = v; }
    return m;
  }

  std::string serialize() const {
    std::string o = "stylebook 1 " + std::to_string(n_) + "\n"; char b[32];
    for (int i = 0; i < n_; ++i) {
      const KeptStyle& s = s_[i]; const int k = s.n < KeptStyle::kMembers ? s.n : KeptStyle::kMembers;
      o += "style " + std::to_string(s.total) + " " + std::to_string(k) + " " + (s.name[0] ? s.name : "-") + "\n";
      for (int j = 0; j < k; ++j) { for (int p = 0; p < kParams; ++p) { std::snprintf(b, sizeof b, p ? " %.3f" : "%.3f", double(s.m[j][p])); o += b; } o += "\n"; }
    }
    return o;
  }
  bool parse(const std::string& t) {
    StyleBook nb; const char* p = t.c_str(); int ver = 0, cnt = 0, used = 0;
    if (std::sscanf(p, "stylebook %d %d\n%n", &ver, &cnt, &used) != 2 || used <= 0 || ver != 1 || cnt < 0 || cnt > kMaxStyles) return false;
    p += used;
    for (int i = 0; i < cnt; ++i) {
      int total = 0, k = 0; char nm[32] = {0}; used = 0;
      if (std::sscanf(p, "style %d %d %31s\n%n", &total, &k, nm, &used) != 3 || used <= 0 || k < 1 || k > KeptStyle::kMembers) return false;
      p += used; KeptStyle& s = nb.s_[i]; s.n = 0; s.head = 0; s.total = 0;
      for (int j = 0; j < k; ++j) { float v[kParams]; for (int q = 0; q < kParams; ++q) { int u = 0; if (std::sscanf(p, " %f%n", &v[q], &u) != 1 || u <= 0 || !(v[q] == v[q])) return false; p += u; } s.add(v); }
      s.total = total > k ? total : k; std::snprintf(s.name, sizeof s.name, "%s", std::strcmp(nm, "-") == 0 ? "" : nm);
      while (*p == '\n' || *p == ' ' || *p == '\r') ++p;
      nb.n_ = i + 1;
    }
    *this = nb; return true;
  }

 private:
  void create(const float* v) { KeptStyle& s = s_[n_++]; s = KeptStyle(); s.add(v); std::snprintf(s.name, sizeof s.name, "Style%d", ++made_); }
  KeptStyle s_[kMaxStyles]; int n_ = 0, last_ = -1, made_ = 0; bool pending_ = false; float pend_[kParams] = {0};
};

// Leans a range toward a compass point (bright, busy in 0..1): the dials that make up each axis are pulled toward that corner by `amount`.
inline Ranges leanToward(Ranges r, Axes target, float amount) {
  const float a = clamp01(amount);
  for (int l = 0; l < kLayers; ++l) {
    const int b = layerBase(l);
    const int brightDials[3] = {b + kTone, b + kPitch, b + kReso};
    const int busyDials[6] = {b + kMotion, b + kRate, b + kDrift, slotIndex(l, 5), slotIndex(l, 1), slotIndex(l, 0)};
    for (int i : brightDials) r.c[i] = clamp01(r.c[i] + (target.bright - r.c[i]) * a);
    r.c[b + kSub] = clamp01(r.c[b + kSub] + ((1.f - target.bright) - r.c[b + kSub]) * a);
    for (int i : busyDials) r.c[i] = clamp01(r.c[i] + (target.busy - r.c[i]) * a);
  }
  return r;
}
// Compass point at `angle` and `radius` (0..0.5 from the centre).
inline Axes compassPoint(float angle, float radius) { Axes a; a.bright = clamp01(0.5f + radius * std::cos(angle)); a.busy = clamp01(0.5f + radius * std::sin(angle)); return a; }

}  // namespace gen
}  // namespace zerog
