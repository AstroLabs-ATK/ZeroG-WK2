// ZERO-G KIT BUILDER core: browse WAV one-shots, audition them together, lay them out in a 16-pad kit, and save the kit as a folder
// with the category sub-folders already in place:   <root>/<Kit>/Kick/ Snare/ ... and a flat <Kit>/_PADS/ with the 16 pads in order.
// Saved files are byte-for-byte COPIES of the originals (no resampling, no re-encoding). Portable (no Vita calls); tested on a PC.
// The Vita app (vita/kitbuilder/main.cpp) only does the file listing, copying, drawing and audio output. Nothing here has run on a Vita.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>
#include "zerog/resample.h"
#include "zerog/wav.h"

namespace zerog {
namespace kit {

// ---- categories ----------------------------------------------------------------------------------------------------------------------
enum Cat : uint8_t { kKick, kSnare, kClap, kClosedHat, kOpenHat, kTom, kRim, kPerc, kCymbal, kShaker, kBass808, kFx, kNumCats };
constexpr const char* kCatFolder[kNumCats] = {"Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Tom", "Rim", "Perc", "Cymbal", "Shaker", "808 Bass", "FX"};
constexpr int kPads = 16, kAudition = kPads, kVoices = kPads + 1;
// Default pad layout: two kicks, two snares, clap, rim, closed/closed/open hat, two toms, perc, perc, cymbal, shaker, 808.
constexpr Cat kDefaultPadCat[kPads] = {kKick, kKick, kSnare, kSnare, kClap, kRim, kClosedHat, kClosedHat, kOpenHat, kTom, kTom, kPerc, kPerc, kCymbal, kShaker, kBass808};

inline std::string lower(const std::string& s) { std::string o = s; for (char& c : o) c = char(std::tolower(static_cast<unsigned char>(c))); return o; }
inline bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

// Words of a file name: split at anything that is not a letter and at lower-to-UPPER changes ("OpenHat" -> open, hat), lower-cased.
inline std::vector<std::string> words(const std::string& name) {
  std::vector<std::string> w; std::string cur;
  for (size_t i = 0; i < name.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(name[i]);
    if (!std::isalpha(c)) { if (!cur.empty()) { w.push_back(cur); cur.clear(); } continue; }
    if (std::isupper(c) && !cur.empty() && std::islower(static_cast<unsigned char>(name[i - 1]))) { w.push_back(cur); cur.clear(); }
    cur += char(std::tolower(c));
  }
  if (!cur.empty()) w.push_back(cur);
  return w;
}
inline bool anyWord(const std::vector<std::string>& w, std::initializer_list<const char*> list) { for (const std::string& x : w) for (const char* l : list) if (x == l) return true; return false; }
inline bool anyPart(const std::vector<std::string>& w, std::initializer_list<const char*> list) { for (const std::string& x : w) for (const char* l : list) if (x.find(l) != std::string::npos) return true; return false; }

// Best guess of a category from a file name (and its folder), or -1 when nothing matches. Short words (hat, oh, bd, sd, sub, tom, rim, fx) must be
// whole words so "bottom" is not a tom and "that" is not a hat; long words (kick, snare, clap, cymbal, shaker...) match inside a word.
inline int guessCategory(const std::string& name) {
  const std::vector<std::string> w = words(name); const std::string n = lower(name);
  const bool hat = anyWord(w, {"hat", "hats", "hh", "hihat", "hihats", "chh", "ohh"}) || anyPart(w, {"hihat"}) || has(n, "hi-hat") || has(n, "hi hat") || has(n, "hi_hat");
  const bool open = anyWord(w, {"open", "oh", "ohat", "ohh", "openhat"}) || anyPart(w, {"openhat"});
  if (hat && open) return kOpenHat;
  if (anyWord(w, {"oh", "ohat", "ohh", "openhat"})) return kOpenHat;
  if (hat || anyWord(w, {"chat", "closed", "closedhat"})) return kClosedHat;
  if (anyPart(w, {"kick", "kik", "bassdrum"}) || anyWord(w, {"bd", "kck"}) || (anyWord(w, {"bass"}) && anyWord(w, {"drum"}))) return kKick;
  if (anyWord(w, {"808", "sub", "bass"}) || has(n, "808")) return kBass808;
  if (anyPart(w, {"snare"}) || anyWord(w, {"snr", "sd", "snares"})) return kSnare;
  if (anyPart(w, {"clap"}) || anyWord(w, {"clp", "claps"})) return kClap;
  if (anyWord(w, {"rim", "rimshot", "stick", "sidestick", "rm"})) return kRim;
  if (anyWord(w, {"tom", "toms"}) || anyPart(w, {"floortom"})) return kTom;
  if (anyPart(w, {"crash", "cymbal"}) || anyWord(w, {"ride", "cym", "splash", "china"})) return kCymbal;
  if (anyPart(w, {"shaker", "tamb", "maraca"}) || anyWord(w, {"shk"})) return kShaker;
  if (anyPart(w, {"perc", "conga", "bongo", "cowbell", "clave", "woodblock"}) || anyWord(w, {"block", "timbale"})) return kPerc;
  if (anyWord(w, {"fx", "sfx", "riser", "impact", "noise", "vinyl", "sweep", "texture"})) return kFx;
  return -1;
}

// ---- names ---------------------------------------------------------------------------------------------------------------------------
// File and folder names we write: letters, digits, space and . _ - only (safe on FAT/exFAT, the MPC and the SP-404). Anything else becomes "_".
// Non-ASCII bytes (UTF-8) are kept as "_" too. Leading/trailing dots and spaces are trimmed, and empty or reserved names become "Untitled".
inline std::string cleanName(const std::string& in, size_t maxLen = 48) {
  std::string o;
  for (unsigned char c : in) {
    if (std::isalnum(c) && c < 128) o += char(c);
    else if (c == ' ' || c == '.' || c == '_' || c == '-') o += char(c);
    else o += '_';
    if (o.size() >= maxLen) break;
  }
  size_t a = 0, b = o.size(); while (a < b && (o[a] == ' ' || o[a] == '.')) ++a; while (b > a && (o[b - 1] == ' ' || o[b - 1] == '.')) --b;
  o = o.substr(a, b - a);
  const std::string l = lower(o);
  if (o.empty() || l == "con" || l == "prn" || l == "aux" || l == "nul" || l == "." || l == "..") return "Untitled";
  return o;
}
inline std::string baseName(const std::string& path) { const size_t s = path.find_last_of("/:"); return s == std::string::npos ? path : path.substr(s + 1); }
inline std::string stem(const std::string& file) { const size_t d = file.find_last_of('.'); return d == std::string::npos || d == 0 ? file : file.substr(0, d); }
inline bool isWavName(const std::string& n) { const std::string l = lower(n); return l.size() > 4 && l.compare(l.size() - 4, 4, ".wav") == 0; }

// ---- kit ------------------------------------------------------------------------------------------------------------------------------
struct Pad {
  Cat cat = kKick;
  std::string src;          // full path of the source WAV, empty = unassigned
  std::string label;        // short display name
  uint32_t rate = 0; uint16_t bits = 0, channels = 0; double seconds = 0;   // of the source, for the screen
  bool assigned() const { return !src.empty(); }
};
struct Kit {
  Pad pad[kPads];
  Kit() { for (int i = 0; i < kPads; ++i) pad[i].cat = kDefaultPadCat[i]; }
  int count() const { int n = 0; for (const Pad& p : pad) n += p.assigned() ? 1 : 0; return n; }
  void clear(int i) { if (i >= 0 && i < kPads) { Pad p; p.cat = pad[i].cat; pad[i] = p; } }
  void swap(int a, int b) { if (a >= 0 && b >= 0 && a < kPads && b < kPads) std::swap(pad[a], pad[b]); }
};

struct CopyOp { std::string src, dst; };
struct SavePlan {
  bool ok = false; std::string error;
  std::string kitDir;                 // <root>/<Kit>
  std::vector<std::string> dirs;      // every folder to create, parents first (all categories, even empty ones, plus _PADS)
  std::vector<CopyOp> copies;         // file copies (category folders, then _PADS)
  std::string manifest;               // text of <Kit>/kit.txt
};

inline std::string two(int n) { char b[8]; std::snprintf(b, sizeof b, "%02d", n); return b; }

// Plans the whole save. `root` like "ux0:data/zerog_kits" (no trailing slash). Does not touch the disk. Refuses an empty kit.
// File names inside a category are "<pad number>_<cleaned original name>.wav", so two pads can never collide even with the same source.
inline SavePlan planSave(const Kit& k, const std::string& root, const std::string& kitName) {
  SavePlan p;
  if (k.count() == 0) { p.error = "the kit is empty"; return p; }
  const std::string name = cleanName(kitName);
  p.kitDir = root + "/" + name;
  p.dirs.push_back(root); p.dirs.push_back(p.kitDir);
  for (int c = 0; c < kNumCats; ++c) p.dirs.push_back(p.kitDir + "/" + kCatFolder[c]);
  p.dirs.push_back(p.kitDir + "/_PADS");
  p.manifest = "ZEROG-KIT 1\nname=" + name + "\n";
  for (int i = 0; i < kPads; ++i) {
    const Pad& pd = k.pad[i];
    if (!pd.assigned()) continue;
    std::string f = cleanName(stem(baseName(pd.src)), 40);
    const std::string file = two(i + 1) + "_" + f + ".wav";
    p.copies.push_back({pd.src, p.kitDir + "/" + kCatFolder[pd.cat] + "/" + file});
    p.copies.push_back({pd.src, p.kitDir + "/_PADS/" + file});
    p.manifest += "pad " + std::to_string(i + 1) + "|" + kCatFolder[pd.cat] + "|" + pd.src + "\n";
  }
  p.ok = true; return p;
}

// Reads a manifest written by planSave. Returns false for a wrong header. Unknown or bad lines are skipped.
inline bool parseManifest(const std::string& text, Kit& k, std::string* nameOut = nullptr) {
  if (text.compare(0, 11, "ZEROG-KIT 1") != 0) return false;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
    const std::string line = text.substr(pos, e - pos); pos = e + 1;
    if (line.compare(0, 5, "name=") == 0) { if (nameOut) *nameOut = line.substr(5); continue; }
    if (line.compare(0, 4, "pad ") != 0) continue;
    const size_t a = line.find('|'); const size_t b = a == std::string::npos ? a : line.find('|', a + 1); if (b == std::string::npos) continue;
    const int n = std::atoi(line.substr(4, a - 4).c_str()); if (n < 1 || n > kPads) continue;
    const std::string cat = line.substr(a + 1, b - a - 1); int ci = -1;
    for (int c = 0; c < kNumCats; ++c) if (cat == kCatFolder[c]) ci = c;
    if (ci < 0) continue;
    Pad& pd = k.pad[n - 1]; pd.cat = Cat(ci); pd.src = line.substr(b + 1); pd.label = stem(baseName(pd.src));
  }
  return true;
}

// Next free kit name "Kit 001", "Kit 002", ... given the folder names that exist.
inline std::string nextKitName(const std::vector<std::string>& existing) {
  for (int i = 1; i < 10000; ++i) { char b[16]; std::snprintf(b, sizeof b, "Kit %03d", i); bool used = false; for (const std::string& e : existing) if (lower(e) == lower(b)) used = true; if (!used) return b; }
  return "Kit";
}

// ---- file browser listing ----------------------------------------------------------------------------------------------------------
struct Entry { std::string name; bool dir = false; uint64_t size = 0; };
inline int cmpNatural(const std::string& a, const std::string& b) {   // case-insensitive, digit runs compared as numbers
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (std::isdigit(static_cast<unsigned char>(a[i])) && std::isdigit(static_cast<unsigned char>(b[j]))) {
      size_t i2 = i, j2 = j; while (i2 < a.size() && std::isdigit(static_cast<unsigned char>(a[i2]))) ++i2; while (j2 < b.size() && std::isdigit(static_cast<unsigned char>(b[j2]))) ++j2;
      while (i < i2 - 1 && a[i] == '0') ++i;   // leading zeros do not count
      while (j < j2 - 1 && b[j] == '0') ++j;
      const size_t la = i2 - i, lb = j2 - j; if (la != lb) return la < lb ? -1 : 1;
      const int c = a.compare(i, la, b, j, lb); if (c) return c < 0 ? -1 : 1;
      i = i2; j = j2; continue;
    }
    const int x = std::tolower(static_cast<unsigned char>(a[i])), y = std::tolower(static_cast<unsigned char>(b[j]));
    if (x != y) return x < y ? -1 : 1;
    ++i; ++j;
  }
  return i < a.size() ? 1 : (j < b.size() ? -1 : 0);
}
// Folders first, then natural name order. Keeps folders, .wav files and a kit manifest named exactly "kit.txt".
inline void sortAndFilter(std::vector<Entry>& v) {
  v.erase(std::remove_if(v.begin(), v.end(), [](const Entry& e) { return !e.dir && !isWavName(e.name) && e.name != "kit.txt"; }), v.end());
  std::stable_sort(v.begin(), v.end(), [](const Entry& a, const Entry& b) { if (a.dir != b.dir) return a.dir; return cmpNatural(a.name, b.name) < 0; });
}
inline std::string parentOf(const std::string& dir) {   // "ux0:data/a/b" -> "ux0:data/a", "ux0:data" -> "ux0:", "ux0:" -> ""
  std::string d = dir; while (d.size() > 1 && d.back() == '/') d.pop_back();
  const size_t s = d.find_last_of('/'); if (s != std::string::npos) return d.substr(0, s);
  const size_t c = d.find(':'); return (c != std::string::npos && c + 1 < d.size()) ? d.substr(0, c + 1) : std::string();
}
inline std::string joinPath(const std::string& dir, const std::string& name) { return (!dir.empty() && dir.back() == ':') ? dir + name : dir + "/" + name; }

// ---- sample loading (audition only: converted to 48 kHz stereo float; the saved file is the untouched original) ------------------------
// `file` is the whole file in memory. Returns false and fills err when it cannot be read. Audio longer than maxSeconds is cut.
struct Loaded { wav::Info info; std::vector<float> st48; double seconds = 0; bool cut = false; };
inline bool loadForAudition(const uint8_t* file, size_t size, Loaded& out, double maxSeconds = 12.0) {
  out = Loaded();
  out.info = wav::parse(file, size < 65536 ? size : 65536, size);
  if (!out.info.ok) return false;
  const wav::Info& in = out.info;
  if (in.dataOffset > size || in.blockAlign == 0) { out.info.ok = false; std::snprintf(out.info.error, sizeof out.info.error, "bad data offset"); return false; }
  uint64_t frames = in.frames; const uint64_t avail = (size - in.dataOffset) / in.blockAlign; if (frames > avail) frames = avail;
  const uint64_t cap = uint64_t(maxSeconds * double(in.sampleRate)); if (frames > cap) { frames = cap; out.cut = true; }
  if (frames == 0) { out.info.ok = false; std::snprintf(out.info.error, sizeof out.info.error, "no audio data"); return false; }
  std::vector<float> src(size_t(frames) * 2);
  wav::decode(in, file + in.dataOffset, size_t(frames), src.data());
  if (in.sampleRate == 48000) out.st48.swap(src);
  else {
    resample::Polyphase rs; rs.init(in.sampleRate, 48000, 32);
    std::vector<float> o(rs.outCapacityFor(size_t(frames)) * 2 + 4096);
    size_t n = rs.process(src.data(), size_t(frames), o.data(), o.size() / 2);
    n += rs.flush(o.data() + n * 2, o.size() / 2 - n);
    size_t skip = size_t(double(rs.taps() / 2) * 48000.0 / double(in.sampleRate) + 0.5); if (skip > n) skip = 0;   // the filter's delay: start on the transient
    out.st48.assign(o.begin() + long(skip * 2), o.begin() + long(n * 2));
  }
  out.seconds = double(out.st48.size() / 2) / 48000.0;
  return !out.st48.empty();
}

// One line for the screen: "44.1k 24b stereo 0.42s"
inline void describe(const wav::Info& i, double seconds, char* buf, size_t cap) {
  if (!i.ok) { std::snprintf(buf, cap, "unreadable"); return; }
  const double k = double(i.sampleRate) / 1000.0;
  std::snprintf(buf, cap, "%.*gk %db%s %s %.2fs", (i.sampleRate % 1000) ? 3 : 2, k, int(i.bits), i.isFloat ? "f" : "", i.channels == 1 ? "mono" : "stereo", seconds);
}

// ---- pad mixer: plays the kit's pads together ------------------------------------------------------------------------------------------
// Each pad owns one voice (retrigger restarts it), plus one extra voice (index kAudition) for previewing a file from the browser.
// Samples are borrowed pointers to 48 kHz stereo float; the owner keeps them alive while a voice plays.
class PadMixer {
 public:
  void setSample(int pad, const float* st48, size_t frames) { if (ok(pad)) { v_[pad].data = st48; v_[pad].frames = frames; v_[pad].pos = frames; } }
  void trigger(int pad, float gain = 1.f) { if (ok(pad) && v_[pad].data && v_[pad].frames) { v_[pad].pos = 0; v_[pad].gain = gain; } }
  void stop(int pad) { if (ok(pad)) v_[pad].pos = v_[pad].frames; }
  void stopAll() { for (Voice& v : v_) v.pos = v.frames; }
  bool playing(int pad) const { return ok(pad) && v_[pad].data && v_[pad].pos < v_[pad].frames; }
  int active() const { int n = 0; for (int i = 0; i < kVoices; ++i) n += playing(i) ? 1 : 0; return n; }
  // Adds all voices into out (interleaved stereo, overwritten). Real-time safe: no allocation. clipped() reports whether the sum went past full scale.
  void render(float* out, size_t frames) {
    std::memset(out, 0, frames * 2 * sizeof(float));
    for (Voice& v : v_) {
      if (!v.data || v.pos >= v.frames) continue;
      const size_t n = std::min(frames, v.frames - v.pos); const float* s = v.data + v.pos * 2;
      for (size_t i = 0; i < n * 2; ++i) out[i] += s[i] * v.gain;
      v.pos += n;
    }
    for (size_t i = 0; i < frames * 2; ++i) { const float a = std::fabs(out[i]); if (a > peak_) peak_ = a; if (a > 1.f) { clip_ = true; out[i] = out[i] > 0 ? 1.f : -1.f; } }
  }
  bool clipped() const { return clip_; }
  float takePeak() { const float p = peak_; peak_ = 0.f; return p; }
  void clearClip() { clip_ = false; }
 private:
  struct Voice { const float* data = nullptr; size_t frames = 0, pos = 0; float gain = 1.f; };
  static bool ok(int p) { return p >= 0 && p < kVoices; }
  Voice v_[kVoices]; bool clip_ = false; float peak_ = 0.f;
};

}  // namespace kit
}  // namespace zerog
