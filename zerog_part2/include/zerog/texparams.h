// ZERO-G texture generator: everything you can set by hand besides the 34 cascade dials. Platform-free, tested on the PC (tests/test_texeng.cpp).
//  * Musical settings for the whole track: key, scale, BPM, "snap pitch to the key", "sync rates to the BPM".
//  * An engine per layer (4 algorithms) that reads the same 11 dials differently.
//  * 28 per-layer DETAILS, each with a real range, a unit and (for choices) a list of names. They are stored 0..1 like the dials; detailValue() turns them into the real number.
// All defaults reproduce the previous sound exactly (so the older tests still hold); every range here is a FIRST GUESS to tune by ear.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace zerog {
namespace gen {

constexpr int kEngines = 4;
inline const char* engineName(int e) { static const char* n[kEngines] = {"Osc", "Cloud", "Bells", "Drone"}; return (e >= 0 && e < kEngines) ? n[e] : "?"; }
inline const char* engineHint(int e) {
  static const char* n[kEngines] = {"oscillator morph + sub + noise through a state-variable filter, slow motion",
                                    "granular cloud: short windowed grains scattered over the key's notes",
                                    "FM bells: notes from the key played as a pattern, inharmonic ratio, decays",
                                    "drone choir: detuned saw voices on a chord, vowel formant filter"};
  return (e >= 0 && e < kEngines) ? n[e] : "?";
}

// ---- musical ----------------------------------------------------------------------------------------------------------------------------
constexpr int kScales = 8;
inline const char* keyName(int k) { static const char* n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; return n[((k % 12) + 12) % 12]; }
inline const char* scaleName(int s) { static const char* n[kScales] = {"Major", "Minor", "Dorian", "Phrygian", "Minor pent", "Major pent", "Whole tone", "Chromatic"}; return (s >= 0 && s < kScales) ? n[s] : "?"; }
inline int scaleSize(int s) { static const int n[kScales] = {7, 7, 7, 7, 5, 5, 6, 12}; return (s >= 0 && s < kScales) ? n[s] : 12; }
inline const int* scaleSteps(int s) {
  static const int t[kScales][12] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10}, {0, 3, 5, 7, 10}, {0, 2, 4, 7, 9}, {0, 2, 4, 6, 8, 10}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}};
  return t[(s >= 0 && s < kScales) ? s : 7];
}
struct Musical {
  uint8_t key = 0, scale = 1;       // C minor by default
  float bpm = 90.f;                 // 50..220
  bool snap = false;                // snap each layer's Pitch dial to the nearest note of the key (default off: the old continuous pitch)
  bool sync = false;                // rates (LFO, grains, bell notes) lock to the BPM (default off: the old free Hz)
};
constexpr float kMinBpm2 = 50.f, kMaxBpm2 = 220.f;
inline float clampBpm2(float b) { return !(b == b) ? 90.f : (b < kMinBpm2 ? kMinBpm2 : (b > kMaxBpm2 ? kMaxBpm2 : b)); }
inline float midiToHz(float m) { return 440.f * std::pow(2.f, (m - 69.f) / 12.f); }
inline float hzToMidi(float hz) { return 69.f + 12.f * std::log2((hz > 1e-3f ? hz : 1e-3f) / 440.f); }
inline bool inScale(int midi, int key, int scale) { const int pc = (((midi - key) % 12) + 12) % 12; const int* st = scaleSteps(scale); for (int i = 0; i < scaleSize(scale); ++i) if (st[i] == pc) return true; return false; }
// The nearest note of the key (ties go down), as a frequency.
inline float snapHz(float hz, int key, int scale) {
  const float m = hzToMidi(hz); const int c = int(std::lround(m)); int best = c; float bd = 1e9f;
  for (int d = -7; d <= 7; ++d) { const int n = c + d; if (!inScale(n, key, scale)) continue; const float dist = std::fabs(float(n) - m); if (dist < bd - 1e-6f) { bd = dist; best = n; } }
  return midiToHz(float(best));
}
// The note `degree` steps above `rootMidi` in the scale (degree 0 = the root; it wraps up by octaves; negative degrees go down).
inline float scaleDegreeHz(float rootMidi, int degree, int scale) {
  const int n = scaleSize(scale); const int oct = degree >= 0 ? degree / n : -((-degree + n - 1) / n); const int idx = degree - oct * n; return midiToHz(rootMidi + 12.f * float(oct) + float(scaleSteps(scale)[idx]));
}
// Walks the key's scale: `midiNote` should be a note of the scale (e.g. from snapHz); returns the note `deg` scale steps above it (negative = below), as a frequency.
inline float scaleWalkHz(float midiNote, int deg, int key, int scale) {
  const int n = scaleSize(scale); const int* st = scaleSteps(scale); const int m = int(std::lround(midiNote)); const int pc = (((m - key) % 12) + 12) % 12;
  int idx0 = 0, bd = 99; for (int i = 0; i < n; ++i) { const int d = std::abs(st[i] - pc); if (d < bd) { bd = d; idx0 = i; } }
  const int tot = idx0 + deg; const int oct = tot >= 0 ? tot / n : -((-tot + n - 1) / n); const int idx = tot - oct * n;
  return midiToHz(float(m - pc + 12 * oct + st[idx]));
}
// Tempo-locked rates. A table index comes from a 0..1 dial.
constexpr int kLfoCycles = 11; constexpr int kPerBeat = 8; constexpr int kEchoDivs = 8;
inline const float* lfoCycleBeats() { static const float t[kLfoCycles] = {32.f, 16.f, 8.f, 4.f, 3.f, 2.f, 1.5f, 1.f, 0.75f, 0.5f, 0.25f}; return t; }
inline const float* eventsPerBeat() { static const float t[kPerBeat] = {0.25f, 0.5f, 1.f, 1.5f, 2.f, 3.f, 4.f, 8.f}; return t; }
inline const float* echoBeats() { static const float t[kEchoDivs] = {0.25f, 1.f / 3.f, 0.5f, 0.75f, 2.f / 3.f, 1.f, 1.5f, 2.f}; return t; }
inline const char* echoDivName(int i) { static const char* n[kEchoDivs] = {"1/16", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2"}; return (i >= 0 && i < kEchoDivs) ? n[i] : "?"; }
inline int idx01(float v, int n) { const int i = int(v * float(n)); return i < 0 ? 0 : (i >= n ? n - 1 : i); }
inline float lfoHz(float rate01, float bpm, bool sync) { return sync ? clampBpm2(bpm) / 60.f / lfoCycleBeats()[idx01(rate01, kLfoCycles)] : 0.05f * std::pow(160.f, rate01); }
inline float eventsPerSec(float rate01, float bpm, bool sync, float freeLo, float freeHi) { return sync ? clampBpm2(bpm) / 60.f * eventsPerBeat()[idx01(rate01, kPerBeat)] : freeLo * std::pow(freeHi / freeLo, rate01); }

// ---- details ----------------------------------------------------------------------------------------------------------------------------
enum DetailId {
  kDetE1 = 0, kDetE2, kDetE3, kDetE4,                                   // engine details: meaning depends on the engine (see engineDetail)
  kDetWow, kDetFlutter,                                                 // Wobble
  kDetDropRate, kDetDropDepth,                                          // Dropout
  kDetBedType, kDetBedMode, kDetBedTrim,                                // NoiseBed
  kDetWornCorner,                                                       // Worn
  kDetVinylSpeed, kDetCrackle,                                          // Vinyl
  kDetStutSize, kDetStutRate,                                           // Stutter
  kDetEchoMix, kDetEchoDiv, kDetEchoFb, kDetEchoDamp, kDetEchoPing, kDetEchoMod,   // Echo (tempo-locked delay)
  kDetSpaceMix, kDetSpaceType, kDetSpaceSize, kDetSpaceDecay, kDetSpaceDamp, kDetSpacePre,   // Space (reverb)
  kDetails
};
enum Kind : uint8_t { kLin, kLog, kEnum, kInt };
struct DetailDef { const char* name; const char* group; Kind kind; float lo, hi, def; const char* unit; int nEnum; const char* const* labels; };
namespace det {
inline constexpr const char* const kBedType[] = {"Hiss", "Tape", "Dust"};
inline constexpr const char* const kBedMode[] = {"Static", "Follow", "Duck"};
inline constexpr const char* const kRpm[] = {"33 1/3", "45"};
inline constexpr const char* const kStutSize[] = {"40 ms", "80 ms", "160 ms"};
inline constexpr const char* const kSpace[] = {"Room", "Hall", "Plate", "Cave"};
inline constexpr const char* const kLfoShape[] = {"Sine", "Triangle", "Square", "Sample+hold"};
inline constexpr const char* const kFilt[] = {"Low-pass", "Band-pass", "High-pass"};
inline constexpr const char* const kSub[] = {"-1 oct", "-2 oct"};
inline constexpr const char* const kWindow[] = {"Hann", "Triangle", "Pluck", "Swell"};
inline constexpr const char* const kPool[] = {"Scale", "Octaves", "5ths+8ves", "Free"};
inline constexpr const char* const kRatio[] = {"0.5", "1", "1.5", "2", "3", "3.5", "5", "7.1"};
inline constexpr const char* const kPattern[] = {"Up", "Down", "Up-down", "Random"};
inline constexpr const char* const kChord[] = {"Octaves", "Triad", "Stacked 5ths", "Cluster"};
inline constexpr const char* const kEchoDiv[] = {"1/16", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2"};
}  // namespace det
// Per-engine meaning of the four engine details.
inline DetailDef engineDetail(int engine, int k) {
  using namespace det;
  static const DetailDef t[kEngines][4] = {
    {{"Fold", "Osc", kLin, 0.f, 1.f, 0.f, "", 0, nullptr}, {"Filter", "Osc", kEnum, 0, 3, 0, "", 3, kFilt}, {"LFO shape", "Osc", kEnum, 0, 4, 0, "", 4, kLfoShape}, {"Sub", "Osc", kEnum, 0, 2, 0, "", 2, kSub}},
    {{"Grain", "Cloud", kLog, 10.f, 400.f, 90.f, "ms", 0, nullptr}, {"Scatter", "Cloud", kInt, 0.f, 24.f, 7.f, "semi", 0, nullptr}, {"Window", "Cloud", kEnum, 0, 4, 0, "", 4, kWindow}, {"Pitch pool", "Cloud", kEnum, 0, 4, 0, "", 4, kPool}},
    {{"FM ratio", "Bells", kEnum, 0, 8, 3, "", 8, kRatio}, {"Decay", "Bells", kLog, 0.1f, 6.f, 1.4f, "s", 0, nullptr}, {"Pattern", "Bells", kEnum, 0, 4, 0, "", 4, kPattern}, {"Notes", "Bells", kInt, 1.f, 8.f, 4.f, "", 0, nullptr}},
    {{"Voices", "Drone", kInt, 2.f, 7.f, 5.f, "", 0, nullptr}, {"Detune", "Drone", kLin, 0.f, 50.f, 14.f, "cents", 0, nullptr}, {"Chord", "Drone", kEnum, 0, 4, 1, "", 4, kChord}, {"Vowel", "Drone", kLin, 0.f, 1.f, 0.f, "", 0, nullptr}},
  };
  return t[(engine >= 0 && engine < kEngines) ? engine : 0][(k >= 0 && k < 4) ? k : 0];
}
inline DetailDef detailDef(int id, int engine = 0) {
  using namespace det;
  static const DetailDef t[kDetails] = {
    {}, {}, {}, {},   // engine details come from engineDetail
    {"Wow depth", "Wobble", kLin, 0.f, 2.f, 1.f, "x", 0, nullptr}, {"Flutter depth", "Wobble", kLin, 0.f, 2.f, 1.f, "x", 0, nullptr},
    {"Rate", "Dropout", kLog, 0.25f, 3.f, 1.f, "x", 0, nullptr}, {"Depth", "Dropout", kLin, 0.5f, 2.f, 1.f, "x", 0, nullptr},
    {"Type", "NoiseBed", kEnum, 0, 3, 0, "", 3, kBedType}, {"Mode", "NoiseBed", kEnum, 0, 3, 0, "", 3, kBedMode}, {"Level trim", "NoiseBed", kLin, -12.f, 12.f, 0.f, "dB", 0, nullptr},
    {"Corner", "Worn", kLog, 0.5f, 2.f, 1.f, "x", 0, nullptr},
    {"Speed", "Vinyl", kEnum, 0, 2, 0, "rpm", 2, kRpm}, {"Crackle", "Vinyl", kLog, 0.25f, 3.f, 1.f, "x", 0, nullptr},
    {"Size", "Stutter", kEnum, 0, 3, 1, "", 3, kStutSize}, {"Rate", "Stutter", kLog, 0.25f, 3.f, 1.f, "x", 0, nullptr},
    {"Mix", "Echo", kLin, 0.f, 1.f, 0.f, "", 0, nullptr}, {"Time", "Echo", kEnum, 0, 8, 5, "of a beat", 8, kEchoDiv}, {"Feedback", "Echo", kLin, 0.f, 0.95f, 0.45f, "", 0, nullptr},
    {"Damping", "Echo", kLog, 500.f, 12000.f, 4000.f, "Hz", 0, nullptr}, {"Ping-pong", "Echo", kLin, 0.f, 1.f, 0.5f, "", 0, nullptr}, {"Tape wobble", "Echo", kLin, 0.f, 1.f, 0.f, "", 0, nullptr},
    {"Mix", "Space", kLin, 0.f, 1.f, 0.f, "", 0, nullptr}, {"Type", "Space", kEnum, 0, 4, 1, "", 4, kSpace}, {"Size", "Space", kLin, 0.f, 1.f, 0.5f, "", 0, nullptr},
    {"Decay", "Space", kLog, 0.3f, 12.f, 2.5f, "s", 0, nullptr}, {"Damping", "Space", kLog, 1500.f, 16000.f, 6000.f, "Hz", 0, nullptr}, {"Pre-delay", "Space", kLin, 0.f, 120.f, 20.f, "ms", 0, nullptr},
  };
  if (id >= kDetE1 && id <= kDetE4) return engineDetail(engine, id - kDetE1);
  return t[(id >= 0 && id < kDetails) ? id : 0];
}
inline float detailDefaultNorm(int id, int engine = 0);
// 0..1 -> the real value (an enum or int gives its index / integer).
inline float detailValue(const DetailDef& d, float n) {
  n = n < 0.f ? 0.f : (n > 1.f ? 1.f : n);
  switch (d.kind) {
    case kEnum: { int i = int(n * float(d.nEnum)); if (i >= d.nEnum) i = d.nEnum - 1; return float(i); }
    case kInt: return std::round(d.lo + (d.hi - d.lo) * n);
    case kLog: return d.lo * std::pow(d.hi / d.lo, n);
    default: return d.lo + (d.hi - d.lo) * n;
  }
}
// The 0..1 position that gives this real value (for enums: the centre of the index).
inline float detailNorm(const DetailDef& d, float v) {
  switch (d.kind) {
    case kEnum: return (v + 0.5f) / float(d.nEnum);
    case kInt: { const float r = d.hi - d.lo; return r <= 0.f ? 0.f : (v - d.lo) / r; }
    case kLog: return std::log(v / d.lo) / std::log(d.hi / d.lo);
    default: { const float r = d.hi - d.lo; return r <= 0.f ? 0.f : (v - d.lo) / r; }
  }
}
inline float detailDefaultNorm(int id, int engine) { const DetailDef d = detailDef(id, engine); return d.name ? detailNorm(d, d.def) : 0.5f; }
inline int detailSteps(const DetailDef& d) { return d.kind == kEnum ? d.nEnum : (d.kind == kInt ? int(d.hi - d.lo) + 1 : 0); }   // choices for stepped kinds, 0 = continuous
inline std::string detailText(const DetailDef& d, float n) {
  char b[48]; const float v = detailValue(d, n);
  if (d.kind == kEnum) return d.labels ? d.labels[int(v)] : "?";
  if (d.kind == kInt) std::snprintf(b, sizeof b, "%d %s", int(v), d.unit);
  else if (d.hi >= 100.f) std::snprintf(b, sizeof b, "%.0f %s", v, d.unit);
  else std::snprintf(b, sizeof b, "%.2f %s", v, d.unit);
  return b;
}

}  // namespace gen
}  // namespace zerog
