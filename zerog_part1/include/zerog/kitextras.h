// ZERO-G KIT BUILDER extras that suit a handheld: tell the user about a sample before it goes on a pad, fill a kit from a folder in one go, undo, shake-to-pick, and a session file so a kit
// survives the app being closed, the battery dying or the Vita going to sleep. Platform-free; tested on the PC (tests/test_kitextras.cpp). The motion units on a real Vita are UNVERIFIED:
// the shake detector only uses the ratio to the gravity it measures at rest.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "looper.h"

namespace zerog {
namespace kit {

// ---- what is this sample? -----------------------------------------------------------------------------------------------------------------
struct SampleStats { float peakDb = -120.f, rmsDb = -120.f, dcPct = 0.f; float leadMs = 0.f, seconds = 0.f; bool clip = false, quiet = false, longOne = false, dc = false, late = false, silent = false; };
// st48 = interleaved stereo float at 48 kHz (what the audition loader makes). One-shots for a kit: peak near -1..-6 dBFS, starts at once, shorter than a few seconds.
inline SampleStats sampleStats(const float* st48, size_t frames) {
  SampleStats s; if (!st48 || frames == 0) { s.silent = true; return s; }
  double sum = 0.0, dc = 0.0; float pk = 0.f; size_t first = frames;
  for (size_t i = 0; i < frames; ++i) { const float a = 0.5f * (st48[2 * i] + st48[2 * i + 1]); const float m = std::max(std::fabs(st48[2 * i]), std::fabs(st48[2 * i + 1]));
    pk = std::max(pk, m); sum += double(a) * double(a); dc += double(a); if (first == frames && m > 0.00316f) first = i; }   // 0.00316 = -50 dBFS
  auto db = [](double x) { return x <= 1e-6 ? -120.f : float(20.0 * std::log10(x)); };
  s.peakDb = db(double(pk)); s.rmsDb = db(std::sqrt(sum / double(frames))); s.dcPct = float(100.0 * std::fabs(dc / double(frames)) / std::max(1e-9, double(pk)));
  s.seconds = float(double(frames) / 48000.0); s.leadMs = first == frames ? s.seconds * 1000.f : float(double(first) / 48.0);
  s.silent = pk < 0.00316f; s.clip = pk >= 0.999f; s.quiet = !s.silent && s.peakDb < -18.f; s.longOne = s.seconds > 4.f; s.dc = s.dcPct > 5.f; s.late = !s.silent && s.leadMs > 25.f;
  return s;
}
// A short line for the pad info, "" when nothing is worth saying.
inline std::string statsWarning(const SampleStats& s) {
  std::string o; auto add = [&](const char* w) { if (!o.empty()) o += " "; o += w; };
  if (s.silent) add("SILENT");
  if (s.clip) add("CLIPS");
  if (s.quiet) add("QUIET");
  if (s.dc) add("DC");
  if (s.late) add("LATE-START");
  if (s.longOne) add("LONG");
  return o;
}

// ---- fill a kit from a folder ------------------------------------------------------------------------------------------------------------
struct Fill { int pad; std::string file; };
// Gives each file a pad of its guessed category first (free pads only, in pad order), then spreads the rest over the remaining free pads. Pads that already hold a sample are never touched.
inline std::vector<Fill> planAutoFill(const Kit& k, const std::vector<std::string>& files) {
  std::vector<Fill> out; bool used[kPads]; for (int p = 0; p < kPads; ++p) used[p] = k.pad[p].assigned();
  std::vector<std::string> rest;
  for (const std::string& f : files) {
    if (!isWavName(f)) continue; const int g = guessCategory(baseName(f)); int found = -1;
    if (g >= 0) { for (int p = 0; p < kPads && found < 0; ++p) { if (!used[p] && k.pad[p].cat == g) found = p; } }
    if (found >= 0) { used[found] = true; out.push_back({found, f}); } else rest.push_back(f);
  }
  for (const std::string& f : rest) { int found = -1; for (int p = 0; p < kPads && found < 0; ++p) if (!used[p]) found = p; if (found < 0) break; used[found] = true; out.push_back({found, f}); }
  std::sort(out.begin(), out.end(), [](const Fill& a, const Fill& b) { return a.pad < b.pad; }); return out;
}

// ---- undo ---------------------------------------------------------------------------------------------------------------------------------
struct UndoEntry { enum Kind { kAssign, kSwap } kind = kAssign; int pad = 0, other = 0; Pad before; };
class UndoLog {
 public:
  static constexpr int kDepth = 16;
  void push(int pad, const Pad& before) { UndoEntry e; e.kind = UndoEntry::kAssign; e.pad = pad; e.before = before; add(e); }   // a pad is about to be assigned or cleared
  void pushSwap(int a, int b) { UndoEntry e; e.kind = UndoEntry::kSwap; e.pad = a; e.other = b; add(e); }
  bool empty() const { return n_ == 0; }
  int size() const { return n_; }
  bool pop(UndoEntry& e) { if (!n_) return false; e = ring_[(head_ + kDepth - 1) % kDepth]; head_ = (head_ + kDepth - 1) % kDepth; --n_; return true; }
  void clear() { n_ = 0; }
 private:
  void add(const UndoEntry& e) { ring_[head_] = e; head_ = (head_ + 1) % kDepth; if (n_ < kDepth) ++n_; }
  UndoEntry ring_[kDepth]; int head_ = 0, n_ = 0;
};

// ---- shake ---------------------------------------------------------------------------------------------------------------------------------
// Feed the accelerometer vector every frame. A shake is a jolt well above the gravity measured at rest, then a refractory time so one shake gives one event.
class ShakeDetector {
 public:
  bool feed(float ax, float ay, float az, float dt) {
    const float m = std::sqrt(ax * ax + ay * ay + az * az); if (!(m == m)) return false;
    if (!init_) { base_ = m; init_ = true; }
    cool_ = std::max(0.f, cool_ - dt);
    const float over = m - base_; base_ += (m - base_) * std::min(1.f, dt * 1.5f);   // gravity estimate follows slow changes (tilting), not jolts
    if (base_ < 0.2f) return false;                                                   // the sensor does not report gravity: stay quiet rather than guess
    if (std::fabs(over) > 0.8f * base_ && cool_ <= 0.f) { cool_ = 0.8f; return true; }
    return false;
  }
 private:
  float base_ = 1.f, cool_ = 0.f; bool init_ = false;
};

// ---- session file (survives closing the app) -----------------------------------------------------------------------------------------------
inline std::string sessionToText(const Kit& k, const Pattern& pt, int cur) {
  std::string o = "zerog-session 1\ncur " + std::to_string(cur) + "\n"; char b[64];
  for (int i = 0; i < kPads; ++i) { std::snprintf(b, sizeof b, "pad %d %d\n", i + 1, int(k.pad[i].cat)); o += b; if (k.pad[i].assigned()) o += "src " + std::to_string(i + 1) + " " + k.pad[i].src + "\n"; }
  o += "---\n" + patternToText(pt); return o;
}
inline bool sessionFromText(const std::string& t, Kit& k, Pattern& pt, int& cur) {
  if (t.compare(0, 15, "zerog-session 1") != 0) return false;
  Kit nk; Pattern np; int c = 0; size_t pos = 0; const size_t dash = t.find("\n---\n");
  const std::string head = dash == std::string::npos ? t : t.substr(0, dash);
  while (pos < head.size()) {
    size_t e = head.find('\n', pos); if (e == std::string::npos) e = head.size(); const std::string line = head.substr(pos, e - pos); pos = e + 1;
    int a = 0, b = 0; if (std::sscanf(line.c_str(), "cur %d", &a) == 1) c = std::max(0, std::min(kPads - 1, a));
    else if (std::sscanf(line.c_str(), "pad %d %d", &a, &b) == 2 && a >= 1 && a <= kPads && b >= 0 && b < kNumCats) nk.pad[a - 1].cat = Cat(b);
    else if (line.compare(0, 4, "src ") == 0) { const size_t sp = line.find(' ', 4); if (sp != std::string::npos) { a = std::atoi(line.c_str() + 4); if (a >= 1 && a <= kPads) { nk.pad[a - 1].src = line.substr(sp + 1); nk.pad[a - 1].label = stem(baseName(nk.pad[a - 1].src)); } } }
  }
  if (dash != std::string::npos) patternFromText(t.substr(dash + 5), np);
  k = nk; pt = np; cur = c; return true;
}

// ---- battery ---------------------------------------------------------------------------------------------------------------------------------
// 0 fine, 1 low (save soon), 2 critical (save now).
inline int batteryLevel(int percent, bool charging) { if (charging || percent < 0) return 0; return percent <= 8 ? 2 : (percent <= 20 ? 1 : 0); }

}  // namespace kit
}  // namespace zerog
