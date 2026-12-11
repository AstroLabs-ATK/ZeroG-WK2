// ZERO-G texture generator: one synth layer (oscillator morph, sub, noise, state-variable filter, slow motion and drift) and the mixer that sums
// tracks of two layers each, every layer through its own texture rack (fixed order, see tex::Rack::process), with bypass switches per module, per rack and per layer. No allocation while processing. Platform-free, tested on the PC.
// Cost on the Vita is an ESTIMATE until measured (kLayerCostPct444 below).
#pragma once
#include "cascade.h"
#include "echoverb.h"
#include "engine.h"
#include "texture.h"

namespace zerog {
namespace gen {

constexpr float kLayerCostPct444 = 2.0f;   // ESTIMATE, % of one core at 444 MHz for the Osc engine. Measure with an M1-style run.
// ESTIMATES, not measured on a Vita: Cloud (up to 24 grains), Bells (8 FM voices), Drone (7 saw-ish voices + 3 formant filters per channel), the Echo and the Space (8-line network).
constexpr float kEngineCostPct444[kEngines] = {2.0f, 3.5f, 3.0f, 4.5f}; constexpr float kEchoCostPct444 = 0.8f, kSpaceCostPct444 = 3.0f;

// Four engines read the same 11 dials differently (texparams.h):
//   0 Osc   : oscillator morph (Wave), Sub, Noise, state-variable filter (Tone/Reso), Motion LFO, Drift detune, Spread L/R detune. Level/Pitch as the dial names say.
//   1 Cloud : grains. Pitch = centre note, Rate = grains per second (or per beat), Motion = density swing, Drift = how far the grains scatter (times the Scatter detail),
//             Wave = grain shape, Sub = chance of an octave-down grain, Noise = chance of a noise grain, Spread = pan scatter, Tone/Reso = filter.
//   2 Bells : FM notes walked up/down the key's scale from Pitch at Rate (notes per second, or per beat). Wave = FM index, Reso = modulator feedback, Tone = filter,
//             Drift = detune per note, Sub = octave-down sine, Noise = attack click, Motion = tremolo, Spread = pan scatter.
//   3 Drone : up to 7 detuned voices on a chord of the key, through vowel formant filters. Wave = voice shape, Spread = detune and width, Motion = vowel wobble,
//             Reso = formant sharpness, Tone = brightness, Sub = octave-down, Noise = breath.
// Engine 0 with the default details reproduces the earlier Layer sample for sample. A change of engine fades the old one out and the new one in over 12 ms.
class Layer {
 public:
  static constexpr int kGrains = 24, kBells = 8, kDroneVoices = 7;
  void prepare(double sr, uint64_t seed) { sr_ = float(sr > 8000 ? sr : 48000); rng_ = Rng(seed); reset(); }
  void reset() {
    phL_ = phR_ = phSub_ = lfo_ = 0.f; ic1_ = ic2_ = ic1r_ = ic2r_ = 0.f; drift_ = driftT_ = 0.f; driftCount_ = 0; shVal_ = lfSm_ = 0.f;
    engine_ = pend_; xf_ = 0; xg_ = 1.f; for (int k = 0; k < 4; ++k) ev_[k] = evNew_[k]; startEngine();
  }
  // p points at kLayerParams values in 0..1; det = the layer's kDetails values (0..1) or null for the defaults; mus = key, scale, BPM, snap, sync or null.
  void set(const float* p, int engine = 0, const float* det = nullptr, const Musical* mus = nullptr) {
    const Musical m = mus ? *mus : Musical(); mus_ = m;
    level_ = clamp01(p[kLevel]); level_ *= level_;
    float f = 27.5f * std::pow(2.f, 7.f * clamp01(p[kPitch]));                 // 27.5 Hz .. 3520 Hz
    if (m.snap) f = snapHz(f, m.key, m.scale);
    freq_ = f;
    wave_ = clamp01(p[kWave]); cutoff_ = 80.f * std::pow(150.f, clamp01(p[kTone])); reso_ = clamp01(p[kReso]);   // 80 Hz .. 12 kHz
    motion_ = clamp01(p[kMotion]); rate01_ = clamp01(p[kRate]); rate_ = lfoHz(rate01_, m.bpm, m.sync);   // free: 0.05 .. 8 Hz; synced: a whole number of beats per cycle
    driftAmt_ = clamp01(p[kDrift]); sub_ = clamp01(p[kSub]); noise_ = clamp01(p[kNoise]); spread_ = clamp01(p[kSpread]);
    const int e = engine < 0 ? 0 : (engine >= kEngines ? kEngines - 1 : engine);
    for (int k = 0; k < 4; ++k) evNew_[k] = detailValue(engineDetail(e, k), det ? det[kDetE1 + k] : detailDefaultNorm(kDetE1 + k, e));
    if (!started_) { engine_ = pend_ = e; }
    else if (e != pend_) { pend_ = e; if (xf_ == 0 && pend_ != engine_) xf_ = 1; }
    if (xf_ == 0 && pend_ == engine_) for (int k = 0; k < 4; ++k) ev_[k] = evNew_[k];   // while one engine fades out it keeps its own four details; the new ones take over when it starts
    if (engine_ == 3) chord();
  }
  int engine() const { return engine_; }
  // for tests and the screen: what the engines last did
  float lastGrainHz() const { return lastGrainHz_; } long grainCount() const { return nGrains_; } float lastBellHz() const { return lastBellHz_; } long bellCount() const { return nBells_; }
  int droneVoices() const { return nv_; } float droneVoiceHz(int i) const { return (i >= 0 && i < nv_) ? vf_[i] : 0.f; }
  void process(float& l, float& r) {
    if (level_ <= 1e-6f) { l = r = 0.f; return; }
    started_ = true; float xg = 1.f;
    if (xf_ == 1) { xg_ -= 1.f / (0.006f * sr_); if (xg_ <= 0.f) { xg_ = 0.f; engine_ = pend_; for (int k = 0; k < 4; ++k) ev_[k] = evNew_[k]; startEngine(); xf_ = 2; } xg = xg_; }
    else if (xf_ == 2) { xg_ += 1.f / (0.006f * sr_); if (xg_ >= 1.f) { xg_ = 1.f; xf_ = 0; } xg = xg_; }
    const int shape = engine_ == 0 ? int(ev_[2]) : 0;
    lfo_ += rate_ / sr_; if (lfo_ >= 1.f) { lfo_ -= 1.f; if (shape == 3) shVal_ = rng_.range(-1.f, 1.f); }
    float lf;
    switch (shape) {
      case 1: lf = lfo_ < 0.25f ? 4.f * lfo_ : (lfo_ < 0.75f ? 2.f - 4.f * lfo_ : 4.f * lfo_ - 4.f); break;
      case 2: lfSm_ += 0.01f * ((lfo_ < 0.5f ? 1.f : -1.f) - lfSm_); lf = lfSm_; break;
      case 3: lfSm_ += 0.002f * (shVal_ - lfSm_); lf = lfSm_; break;
      default: lf = std::sin(2.f * kPi * lfo_); break;
    }
    if (++driftCount_ >= int(sr_ / 8.f)) { driftCount_ = 0; driftT_ = rng_.gauss() * 0.33f; }   // a new slow target eight times a second
    drift_ += (driftT_ - drift_) * (1.f / (sr_ * 0.25f)); const float cents = driftAmt_ * 40.f * drift_;
    float xl = 0.f, xr = 0.f;
    switch (engine_) {
      case 1: cloud(lf, xl, xr); break;
      case 2: bells(lf, cents, xl, xr); break;
      case 3: drone(lf, cents, xl, xr); break;
      default: osc0(cents, xl, xr); break;
    }
    float ol, orr; filterAmp(xl, xr, lf, engine_ == 0 ? int(ev_[1]) : 0, ol, orr);
    l = ol * xg; r = orr * xg;
  }
 private:
  float osc(float ph) const {   // sine -> triangle -> saw as Wave goes 0..2/3, then toward louder noise-like saw stack is left to the Noise dial
    const float s = std::sin(2.f * kPi * ph), t = 4.f * std::fabs(ph - 0.5f) - 1.f, w = 2.f * ph - 1.f;
    const float x = wave_ * 2.f; return x < 1.f ? lerpf(s, t, x) : lerpf(t, w, std::min(1.f, x - 1.f));
  }
  struct Svf3 { float lp, bp, hp; };
  static Svf3 svf(float x, float k, float a1, float a2, float a3, float& ic1, float& ic2) {   // TPT state-variable filter, stable for any cutoff
    const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2; return {v2, v1 * k, x - k * v1 - v2};
  }
  void filterAmp(float xl, float xr, float lf, int ftype, float& l, float& r) {
    const float fc = clampf(cutoff_ * std::pow(2.f, motion_ * 1.5f * lf), 40.f, 0.45f * sr_);
    const float g = std::tan(kPi * fc / sr_), k = 2.f - 1.95f * reso_, a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const float amp = level_ * (1.f - 0.5f * motion_ * (0.5f - 0.5f * lf)) * 0.5f;
    const Svf3 a = svf(xl, k, a1, a2, a3, ic1_, ic2_), b = svf(xr, k, a1, a2, a3, ic1r_, ic2r_);
    l = (ftype == 1 ? a.bp : (ftype == 2 ? a.hp : a.lp)) * amp; r = (ftype == 1 ? b.bp : (ftype == 2 ? b.hp : b.lp)) * amp;
  }
  // ---- engine 0: oscillator ----
  void osc0(float cents, float& xl, float& xr) {
    const float f = freq_ * std::pow(2.f, cents / 1200.f);
    phL_ += f / sr_; if (phL_ >= 1.f) phL_ -= 1.f; phR_ += f * (1.f + spread_ * 0.012f) / sr_; if (phR_ >= 1.f) phR_ -= 1.f; phSub_ += (ev_[3] >= 1.f ? 0.25f : 0.5f) * f / sr_; if (phSub_ >= 1.f) phSub_ -= 1.f;
    const float nl = rng_.range(-1.f, 1.f), nr = rng_.range(-1.f, 1.f), sb = std::sin(2.f * kPi * phSub_) * sub_;
    float ol = osc(phL_) + sb, orr = osc(phR_) + sb; const float fold = ev_[0];
    if (fold > 0.f) { ol = ol + fold * (std::sin(kPi * 0.5f * ol * (1.f + fold * 4.f)) - ol); orr = orr + fold * (std::sin(kPi * 0.5f * orr * (1.f + fold * 4.f)) - orr); }
    xl = ol * (1.f - 0.6f * noise_) + nl * noise_ * 0.8f; xr = orr * (1.f - 0.6f * noise_) + nr * noise_ * 0.8f;
  }
  // ---- engine 1: cloud of grains ----
  struct Grain { bool on = false; float ph = 0, inc = 0, t = 0, dt = 0, pl = 0.7f, pr = 0.7f, amp = 0; bool noise = false; int win = 0; };
  static float grainWin(float t, int win) {
    switch (win) { case 1: return 1.f - std::fabs(2.f * t - 1.f); case 2: return t < 0.02f ? t / 0.02f : (1.f - t) * (1.f - t); case 3: return t < 0.98f ? t * t : (1.f - t) / 0.02f * 0.96f; default: return 0.5f - 0.5f * std::cos(2.f * kPi * t); }
  }
  void spawnGrain(float dens) {
    Grain* g = nullptr; for (Grain& x : gr_) if (!x.on) { g = &x; break; } if (!g) return;
    float f = freq_; const float scatter = ev_[1] * driftAmt_; const int pool = int(ev_[3]);
    if (scatter > 0.01f) {
      const float m0 = hzToMidi(f); const int S = int(scatter);
      if (pool == 0) { int c[49]; int n = 0; const int ci = int(std::lround(m0)); for (int d = -S; d <= S; ++d) if (inScale(ci + d, mus_.key, mus_.scale)) c[n++] = d; if (n) f = midiToHz(m0 + float(c[rng_.next() % uint64_t(n)])); }
      else if (pool == 1) { const int o = S / 12; if (o > 0) f *= std::pow(2.f, float(int(rng_.next() % uint64_t(2 * o + 1)) - o)); }
      else if (pool == 2) { static const int iv[8] = {0, 7, 12, -12, -5, 19, 24, -17}; int c[8]; int n = 0; for (int v : iv) if (std::abs(v) <= S) c[n++] = v; if (n) f *= std::pow(2.f, float(c[rng_.next() % uint64_t(n)]) / 12.f); }
      else f *= std::pow(2.f, rng_.range(-scatter, scatter) / 12.f);
    }
    if (rng_.uniform() < sub_ * 0.6f) f *= 0.5f;
    const float lenS = std::max(0.005f, ev_[0] * 0.001f);
    lastGrainHz_ = f; ++nGrains_; g->on = true; g->ph = rng_.uniform(); g->inc = f / sr_; g->t = 0.f; g->dt = 1.f / (lenS * sr_); g->noise = rng_.uniform() < noise_ * 0.7f; g->win = int(ev_[2]);
    g->amp = 0.8f / std::sqrt(1.f + dens * lenS); const float pan = spread_ * rng_.range(-1.f, 1.f), a = (pan + 1.f) * 0.25f * kPi; g->pl = std::cos(a); g->pr = std::sin(a);
  }
  void cloud(float lf, float& xl, float& xr) {
    const float dens = std::max(0.1f, eventsPerSec(rate01_, mus_.bpm, mus_.sync, 2.f, 120.f) * (1.f + 0.8f * motion_ * lf));
    spawn_ += dens / sr_; if (spawn_ >= nextSpawn_) { spawn_ = 0.f; nextSpawn_ = 0.5f + rng_.uniform(); spawnGrain(dens); }   // jittered: on average one grain per 1/dens
    float l = 0.f, r = 0.f;
    for (Grain& g : gr_) {
      if (!g.on) continue;
      const float x = g.noise ? rng_.range(-1.f, 1.f) : osc(g.ph); g.ph += g.inc; if (g.ph >= 1.f) g.ph -= 1.f;
      const float w = grainWin(g.t, g.win) * g.amp; g.t += g.dt; if (g.t >= 1.f) g.on = false;
      l += x * w * g.pl; r += x * w * g.pr;
    }
    xl = l; xr = r;
  }
  // ---- engine 2: FM bells ----
  struct Bell { bool on = false; float pc = 0, pm = 0, ps = 0, ic = 0, im = 0, env = 0, envStep = 1.f, amp = 0, pl = 0.7f, pr = 0.7f, fb = 0, age = 0, nz = 0; };
  void triggerBell() {
    Bell* v = nullptr; for (Bell& b : bells_) if (!b.on) { v = &b; break; } if (!v) { v = &bells_[0]; for (Bell& b : bells_) if (b.env < v->env) v = &b; }
    const float rootMidi = hzToMidi(snapHz(freq_, mus_.key, mus_.scale)); const int N = std::max(1, int(ev_[3])); const int pat = int(ev_[2]); const int st = seq_++;
    int idx; if (pat == 1) idx = N - 1 - st % N; else if (pat == 2) { const int cyc = std::max(1, 2 * N - 2); const int k = st % cyc; idx = k < N ? k : cyc - k; } else if (pat == 3) idx = int(rng_.next() % uint64_t(N)); else idx = st % N;
    float f = scaleWalkHz(rootMidi, idx, mus_.key, mus_.scale); f *= std::pow(2.f, driftAmt_ * rng_.range(-15.f, 15.f) / 1200.f);
    static const float ratio[8] = {0.5f, 1.f, 1.5f, 2.f, 3.f, 3.5f, 5.f, 7.1f}; const float rt = ratio[std::min(7, std::max(0, int(ev_[0])))];
    lastBellHz_ = f; ++nBells_; v->on = true; v->pc = v->pm = v->ps = 0.f; v->ic = f / sr_; v->im = f * rt / sr_; v->env = 1.f; v->envStep = std::exp(-6.9078f / (std::max(0.05f, ev_[1]) * sr_)); v->fb = 0.f; v->age = 0.f; v->nz = 1.f;
    v->amp = (idx == 0 ? 1.f : 0.75f) * rng_.range(0.8f, 1.f); const float pan = spread_ * rng_.range(-1.f, 1.f), a = (pan + 1.f) * 0.25f * kPi; v->pl = std::cos(a); v->pr = std::sin(a);
  }
  void bells(float lf, float cents, float& xl, float& xr) {
    (void)lf; (void)cents;
    spawn_ += eventsPerSec(rate01_, mus_.bpm, mus_.sync, 0.3f, 8.f) / sr_; if (spawn_ >= 1.f) { spawn_ -= 1.f; triggerBell(); }
    float l = 0.f, r = 0.f; const float nzStep = std::exp(-1.f / (0.002f * sr_)), atk = 1.f / (0.002f * sr_);
    for (Bell& b : bells_) {
      if (!b.on) continue;
      b.pm += b.im; if (b.pm >= 1.f) b.pm -= 1.f; b.pc += b.ic; if (b.pc >= 1.f) b.pc -= 1.f; b.ps += 0.5f * b.ic; if (b.ps >= 1.f) b.ps -= 1.f;
      const float m = std::sin(2.f * kPi * b.pm + reso_ * 1.2f * b.fb); b.fb = m;
      const float idx = wave_ * 6.f * (0.25f + 0.75f * b.env);
      float x = std::sin(2.f * kPi * b.pc + idx * m) + sub_ * 0.6f * std::sin(2.f * kPi * b.ps);
      b.nz *= nzStep; x += noise_ * b.nz * rng_.range(-1.f, 1.f);
      b.age += atk; const float e = b.env * std::min(1.f, b.age); b.env *= b.envStep; if (b.env < 1e-4f) b.on = false;
      x *= e * b.amp * 0.35f; l += x * b.pl; r += x * b.pr;
    }
    xl = l; xr = r;
  }
  // ---- engine 3: drone choir ----
  void chord() {   // voice frequencies from the key; recomputed whenever the settings change
    const int nv = std::max(2, std::min(kDroneVoices, int(ev_[0]))); nv_ = nv; const float rootHz = snapHz(freq_, mus_.key, mus_.scale); const float rootMidi = hzToMidi(rootHz); const int n = scaleSize(mus_.scale);
    const int chordT = int(ev_[2]); const float det = ev_[1] * (0.25f + 0.75f * spread_);
    static const float off[kDroneVoices] = {0.f, 1.f, -1.f, 0.6f, -0.6f, 0.3f, -0.3f};
    for (int i = 0; i < nv; ++i) {
      float f;
      if (chordT == 0) f = rootHz * std::pow(2.f, float((i % 2 ? 1 : -1) * ((i + 1) / 2)));   // root, +8ve, -8ve, +2 8ves ...
      else if (chordT == 1) { const int deg[kDroneVoices] = {0, 2, 4, n, n + 2, n + 4, -n}; f = scaleWalkHz(rootMidi, deg[i], mus_.key, mus_.scale); }
      else if (chordT == 2) { static const int sem[kDroneVoices] = {0, 7, 14, -5, -12, 19, 26}; f = snapHz(rootHz * std::pow(2.f, float(sem[i]) / 12.f), mus_.key, mus_.scale); }
      else { const int deg[kDroneVoices] = {0, 1, 2, -1, 3, -2, 4}; f = scaleWalkHz(rootMidi, deg[i], mus_.key, mus_.scale); }
      vf_[i] = clampf(f * std::pow(2.f, det * off[i] / 1200.f), 20.f, 0.4f * sr_);
      const float pan = spread_ * ((i % 2) ? 1.f : -1.f) * float((i + 1) / 2) / 3.f, a = (clampf(pan, -1.f, 1.f) + 1.f) * 0.25f * kPi; vpl_[i] = std::cos(a); vpr_[i] = std::sin(a);
    }
  }
  struct Bp { float ic1 = 0, ic2 = 0; };
  void formants(float v) {   // vowel A E I O U, formants F1 F2 F3 in Hz, interpolated
    static const float F[5][3] = {{800.f, 1150.f, 2800.f}, {400.f, 1600.f, 2700.f}, {350.f, 1700.f, 2700.f}, {450.f, 800.f, 2830.f}, {325.f, 700.f, 2700.f}};
    const float x = clamp01(v) * 4.f; const int i = std::min(3, int(x)); const float f = x - float(i); const float k = 1.f / (3.f + reso_ * 15.f);
    for (int j = 0; j < 3; ++j) { const float fc = clampf(lerpf(F[i][j], F[i + 1][j], f), 80.f, 0.45f * sr_); const float g = std::tan(kPi * fc / sr_); fk_[j] = k; fa1_[j] = 1.f / (1.f + g * (g + k)); fa2_[j] = g * fa1_[j]; }
  }
  void drone(float lf, float cents, float& xl, float& xr) {
    const float dm = std::pow(2.f, cents / 1200.f); float l = 0.f, r = 0.f;
    for (int i = 0; i < nv_; ++i) { vph_[i] += vf_[i] * dm / sr_; if (vph_[i] >= 1.f) vph_[i] -= 1.f; const float x = osc(vph_[i]); l += x * vpl_[i]; r += x * vpr_[i]; }
    const float norm = 1.f / std::sqrt(float(nv_)); l *= norm; r *= norm;
    phSub_ += 0.5f * vf_[0] / sr_; if (phSub_ >= 1.f) phSub_ -= 1.f; const float sb = std::sin(2.f * kPi * phSub_) * sub_; l += sb; r += sb;
    l += noise_ * 0.5f * rng_.range(-1.f, 1.f); r += noise_ * 0.5f * rng_.range(-1.f, 1.f);
    if ((++fctr_ & 15) == 1) formants(ev_[3] + motion_ * 0.25f * lf);
    float yl = 0.3f * l, yr = 0.3f * r; static const float mix[3] = {1.0f, 0.7f, 0.3f};
    for (int j = 0; j < 3; ++j) {
      const float a1 = fa1_[j], a2 = fa2_[j], a3 = a2 * (a2 / std::max(1e-9f, a1)), k = fk_[j];   // a3 = g*a2 = g*g*a1
      { const float v3 = l - bpL_[j].ic2, v1 = a1 * bpL_[j].ic1 + a2 * v3, v2 = bpL_[j].ic2 + a2 * bpL_[j].ic1 + a3 * v3; bpL_[j].ic1 = 2.f * v1 - bpL_[j].ic1; bpL_[j].ic2 = 2.f * v2 - bpL_[j].ic2; yl += v1 * k * mix[j]; }
      { const float v3 = r - bpR_[j].ic2, v1 = a1 * bpR_[j].ic1 + a2 * v3, v2 = bpR_[j].ic2 + a2 * bpR_[j].ic1 + a3 * v3; bpR_[j].ic1 = 2.f * v1 - bpR_[j].ic1; bpR_[j].ic2 = 2.f * v2 - bpR_[j].ic2; yr += v1 * k * mix[j]; }
    }
    xl = yl * 1.6f; xr = yr * 1.6f;
  }
  void startEngine() {
    for (Grain& g : gr_) { g.on = false; }
    for (Bell& b : bells_) { b.on = false; }
    spawn_ = engine_ == 2 ? 1.f : 0.f; nextSpawn_ = 1.f; seq_ = 0;
    for (int i = 0; i < kDroneVoices; ++i) { vph_[i] = float(i) * 0.137f; }
    for (int j = 0; j < 3; ++j) { bpL_[j] = Bp(); bpR_[j] = Bp(); }
    fctr_ = 0; ic1_ = ic2_ = ic1r_ = ic2r_ = 0.f; if (engine_ == 3) chord();
  }
  float sr_ = 48000.f, level_ = 0, freq_ = 110, wave_ = 0, cutoff_ = 2000, reso_ = 0, motion_ = 0, rate_ = 1, rate01_ = 0.5f, driftAmt_ = 0, sub_ = 0, noise_ = 0, spread_ = 0;
  float phL_ = 0, phR_ = 0, phSub_ = 0, lfo_ = 0, ic1_ = 0, ic2_ = 0, ic1r_ = 0, ic2r_ = 0, drift_ = 0, driftT_ = 0, shVal_ = 0, lfSm_ = 0; int driftCount_ = 0; Rng rng_{1};
  Musical mus_; float ev_[4] = {0.f, 0.f, 0.f, 4.f}, evNew_[4] = {0.f, 0.f, 0.f, 4.f}; int engine_ = 0, pend_ = 0, xf_ = 0; float xg_ = 1.f; bool started_ = false;
  float lastGrainHz_ = 0.f, lastBellHz_ = 0.f; long nGrains_ = 0, nBells_ = 0;
  Grain gr_[kGrains]; Bell bells_[kBells]; float spawn_ = 0.f, nextSpawn_ = 1.f; int seq_ = 0;
  int nv_ = 5; float vf_[kDroneVoices] = {}, vph_[kDroneVoices] = {}, vpl_[kDroneVoices] = {}, vpr_[kDroneVoices] = {}; Bp bpL_[3], bpR_[3]; float fk_[3] = {}, fa1_[3] = {}, fa2_[3] = {}; int fctr_ = 0;
};

constexpr int kMaxTracks = 4;

struct Track {
  Layer layer[kLayers]; tex::Rack rack[kLayers]; tex::Echo echo[kLayers]; tex::Space space[kLayers]; tex::Latch on[kLayers]; float gain = 0.8f, pan = 0.5f; bool mute = false;   // on[]: 12 ms fade when a layer is switched off or on
};

class Mixer {
 public:
  void prepare(double sr, uint64_t seed, int tracks = kMaxTracks) {   // tracks: how many to allocate (each layer holds an echo and a reverb buffer, about 1.6 MB)
    nPrep_ = std::max(1, std::min(kMaxTracks, tracks));
    for (int t = 0; t < nPrep_; ++t) for (int l = 0; l < kLayers; ++l) { Track& k = trk_[t]; k.layer[l].prepare(sr, seed + 101u * t + 1 + l); k.rack[l].prepare(sr, seed + 977u * t + 313u * l); k.echo[l].prepare(sr); k.space[l].prepare(sr); k.on[l].prepare(sr); k.on[l].snap(true); }
    active_ = 1;
  }
  void setActive(int n) { active_ = std::max(0, std::min(nPrep_, n)); }   // the governor lowers this when the CPU runs short
  int active() const { return active_; }
  void setTrack(int t, const ParamSet& p) {
    if (t < 0 || t >= nPrep_) return;
    Track& k = trk_[t];
    for (int l = 0; l < kLayers; ++l) {
      k.layer[l].set(p.v + layerBase(l), p.engine[l], p.det[l], &p.mus); k.on[l].set(p.layerOn(l));
      k.rack[l].apply(tweaksOf(p, l)); applyFx2(k, p, l);
      for (int s = 0; s < kSlots; ++s) { k.rack[l].amount(s, clamp01(p.v[slotIndex(l, s)])); k.rack[l].enable(s, p.slotActive(l, s)); }   // a bypassed module fades out and then passes the signal untouched
    }
  }
  void setMix(int t, float gain, float pan, bool mute) { if (t < 0 || t >= kMaxTracks) return; trk_[t].gain = clamp01(gain); trk_[t].pan = clamp01(pan); trk_[t].mute = mute; }
  void process(float* l, float* r, int n) {
    for (int i = 0; i < n; ++i) { float sl = 0, sr = 0;
      for (int t = 0; t < active_; ++t) { Track& k = trk_[t]; if (k.mute) continue; float x = 0.f, y = 0.f;
        for (int l = 0; l < kLayers; ++l) {   // each layer: synth, then its own rack; a layer that is off (settled) costs nothing
          if (!k.on[l].active()) continue;
          float a, b; k.layer[l].process(a, b); k.rack[l].process(a, b); if (k.echo[l].active()) k.echo[l].process(a, b); if (k.space[l].active()) k.space[l].process(a, b); const float g = k.on[l].next(); x += a * g; y += b * g; }
        const float pl = std::cos(k.pan * 0.5f * kPi), pr = std::sin(k.pan * 0.5f * kPi); sl += x * k.gain * pl * 1.4142f; sr += y * k.gain * pr * 1.4142f; }
      l[i] = sl; r[i] = sr; }
  }
  // % of one core at 444 MHz for the active tracks: the layer estimate plus the measured cost of every texture module that is switched on (full cost, so on the safe side).
  float costPct444(const ParamSet* sets, int nSets) const;
  static int maxTracksFor(float budgetPct, const ParamSet* sets, int nSets);
 private:
  static tex::Rack::Tweaks tweaksOf(const ParamSet& p, int l) {
    tex::Rack::Tweaks t; t.wow = p.detailReal(l, kDetWow); t.flutter = p.detailReal(l, kDetFlutter); t.dropRate = p.detailReal(l, kDetDropRate); t.dropDepth = p.detailReal(l, kDetDropDepth);
    t.bedType = int(p.detailReal(l, kDetBedType)); t.bedMode = int(p.detailReal(l, kDetBedMode)); t.bedTrimDb = p.detailReal(l, kDetBedTrim); t.cornerMul = p.detailReal(l, kDetWornCorner);
    t.rpm = int(p.detailReal(l, kDetVinylSpeed)); t.crackle = p.detailReal(l, kDetCrackle); t.stutSize = int(p.detailReal(l, kDetStutSize)); t.stutRate = p.detailReal(l, kDetStutRate); return t;
  }
  static void applyFx2(Track& k, const ParamSet& p, int l) {
    k.echo[l].set(p.detailReal(l, kDetEchoMix), echoBeats()[int(p.detailReal(l, kDetEchoDiv))], p.mus.bpm, p.detailReal(l, kDetEchoFb), p.detailReal(l, kDetEchoDamp), p.detailReal(l, kDetEchoPing), p.detailReal(l, kDetEchoMod));
    k.echo[l].setEnabled(p.echoActive(l));
    k.space[l].setType(int(p.detailReal(l, kDetSpaceType)), p.detailReal(l, kDetSpaceSize)); k.space[l].set(p.detailReal(l, kDetSpaceMix), p.detailReal(l, kDetSpaceDecay), p.detailReal(l, kDetSpaceDamp), p.detailReal(l, kDetSpacePre));
    k.space[l].setEnabled(p.spaceActive(l));
  }
  Track trk_[kMaxTracks]; int active_ = 1, nPrep_ = kMaxTracks;
};


// ---- who is heard, and who gets suspended when the CPU runs short -------------------------------------------------------------------------
// Solo wins over everything except a dropped track; mute, drop and an automatic CPU suspension silence a track.
inline bool trackAudible(bool mute, bool solo, bool dropped, bool suspended, bool anySolo) { return !mute && !dropped && !suspended && (!anySolo || solo); }
// Cost of one track in % of a core at 444 MHz (ESTIMATE): for each layer that is on, the layer, its rack's base and every texture module that is really processing
// (a bypassed module, a bypassed rack and a switched-off layer cost nothing beyond that).
inline float trackCostPct444(const ParamSet& p) {
  float c = 0; for (int l = 0; l < kLayers; ++l) { if (!p.layerOn(l)) continue; c += kEngineCostPct444[p.engine[l] < kEngines ? p.engine[l] : 0] + eng::cost::kBaseTex + (p.echoActive(l) ? kEchoCostPct444 : 0.f) + (p.spaceActive(l) ? kSpaceCostPct444 : 0.f); for (int s = 0; s < kSlots; ++s) if (p.slotActive(l, s)) c += eng::cost::kTex[s].pct444; }
  return c;
}
inline float Mixer::costPct444(const ParamSet* sets, int nSets) const { float c = 0; for (int t = 0; t < active_ && t < nSets; ++t) c += trackCostPct444(sets[t]); return c; }
inline int Mixer::maxTracksFor(float budgetPct, const ParamSet* sets, int nSets) {   // most tracks (of the first nSets) that fit the budget
  float c = 0; int n = 0; for (int t = 0; t < nSets && t < kMaxTracks; ++t) { const float tc = trackCostPct444(sets[t]); if (c + tc > budgetPct) break; c += tc; ++n; }
  return n;
}
// Which audible track to suspend for now: the most expensive one, and only when at least two are audible (a single track is never suspended). -1 = none.
inline int pickSuspend(const bool* audible, const float* cost, int n) {
  int cnt = 0, best = -1; for (int t = 0; t < n; ++t) if (audible[t]) { ++cnt; if (best < 0 || cost[t] > cost[best]) best = t; }
  return cnt >= 2 ? best : -1;
}

}  // namespace gen
}  // namespace zerog
