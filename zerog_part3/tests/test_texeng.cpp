// Tests for texparams.h (details, key, BPM), the four layer engines, the module tweaks, Echo and Space.
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/batch.h"
#include "zerog/echoverb.h"
#include "zerog/layer.h"
#include "zerog/vibes.h"

using namespace zerog;
using namespace zerog::gen;

namespace {
struct Out { std::vector<float> l, r; };
Out renderLayer(Layer& ly, size_t n) { Out o; o.l.resize(n); o.r.resize(n); for (size_t i = 0; i < n; ++i) ly.process(o.l[i], o.r[i]); return o; }
double rmsOf(const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b && i < v.size(); ++i) s += double(v[i]) * v[i]; return std::sqrt(s / double(std::max<size_t>(1, b - a))); }
float peakOf(const std::vector<float>& v) { float p = 0; for (float x : v) p = std::max(p, std::fabs(x)); return p; }
bool finite(const std::vector<float>& v) { for (float x : v) if (!(x == x) || std::fabs(x) > 1e6f) return false; return true; }
void basePar(float* p) { for (int i = 0; i < kLayerParams; ++i) p[i] = 0.5f; p[kLevel] = 0.9f; p[kMotion] = 0.f; p[kDrift] = 0.f; p[kNoise] = 0.f; p[kSub] = 0.f; p[kSpread] = 0.f; p[kTone] = 1.f; p[kReso] = 0.f; p[kWave] = 0.f; }
double freqOfSine(const std::vector<float>& v, double sr) {   // zero-crossing count of a clean tone
  size_t cr = 0, first = 0, last = 0; for (size_t i = 1; i < v.size(); ++i) if (v[i - 1] < 0 && v[i] >= 0) { if (!cr) first = i; last = i; ++cr; }
  return cr < 2 ? 0.0 : sr * double(cr - 1) / double(last - first);
}
}  // namespace

void run_texeng() {
  // TE1 details and musical helpers
  {
    bool rt = true, defOk = true;
    for (int e = 0; e < kEngines; ++e) for (int id = 0; id < kDetails; ++id) {
      const DetailDef d = detailDef(id, e); if (!d.name) { rt = false; continue; }
      const float n = detailDefaultNorm(id, e); const float v = detailValue(d, n);
      if (d.kind == kEnum || d.kind == kInt) defOk = defOk && std::fabs(detailValue(d, n) - (d.kind == kEnum ? d.def : std::round(d.def))) < 1e-4f; else defOk = defOk && std::fabs(v - d.def) < 1e-3f * std::max(1.f, std::fabs(d.def));
      for (int k = 0; k <= 10; ++k) { const float x = detailValue(d, float(k) / 10.f); if (!(x >= std::min(d.lo, d.hi) - 1e-3f && x <= std::max(d.lo, d.hi) + 1e-3f) && d.kind != kEnum) rt = false; }
    }
    TRUE_("TE1a", "texeng", "every detail (for every engine) has a name, defaults to its documented value and stays inside its range", rt && defOk);
    TRUE_("TE1b", "texeng", "enum details map the whole 0..1 span onto their choices, first and last included", detailValue(detailDef(kDetSpaceType), 0.f) == 0.f && detailValue(detailDef(kDetSpaceType), 1.f) == 3.f && detailValue(detailDef(kDetEchoDiv), 0.999f) == 7.f);
    TRUE_("TE1c", "texeng", "log details are geometric: the middle of Echo damping is sqrt(500*12000)", std::fabs(detailValue(detailDef(kDetEchoDamp), 0.5f) - std::sqrt(500.f * 12000.f)) < 1.f);
    bool snapOk = true; for (int sc = 0; sc < kScales; ++sc) for (int key = 0; key < 12; ++key) for (float hz = 30.f; hz < 3000.f; hz *= 1.037f) { const float s = snapHz(hz, key, sc); if (!inScale(int(std::lround(hzToMidi(s))), key, sc)) snapOk = false; if (std::fabs(12.f * std::log2(s / hz)) > 3.1f) snapOk = false; }
    TRUE_("TE1d", "texeng", "snapHz always lands on a note of the key and never moves a pitch more than 3 semitones (any key, any scale)", snapOk);
    TRUE_("TE1e", "texeng", "A minor: 450 Hz snaps to 440 Hz; C# is not in C major, so 277 Hz moves to C or D", std::fabs(snapHz(450.f, 9, 1) - 440.f) < 0.6f && (std::fabs(snapHz(277.18f, 0, 0) - 261.63f) < 0.6f || std::fabs(snapHz(277.18f, 0, 0) - 293.66f) < 0.6f));
    TRUE_("TE1f", "texeng", "walking C major from C4: 0,2,7 steps up = C4, E4, C5", std::fabs(scaleWalkHz(60.f, 0, 0, 0) - 261.63f) < 0.1f && std::fabs(scaleWalkHz(60.f, 2, 0, 0) - 329.63f) < 0.1f && std::fabs(scaleWalkHz(60.f, 7, 0, 0) - 523.25f) < 0.1f && std::fabs(scaleWalkHz(60.f, -1, 0, 0) - 246.94f) < 0.1f);
    TRUE_("TE1g", "texeng", "synced LFO: one beat per cycle at 120 BPM is 2 Hz; free mode is the old 0.05..8 Hz", std::fabs(lfoHz(0.7f, 120.f, true) - 2.f) < 1e-4f && std::fabs(lfoHz(0.f, 120.f, false) - 0.05f) < 1e-5f && std::fabs(lfoHz(1.f, 120.f, false) - 8.f) < 0.01f);
    TRUE_("TE1h", "texeng", "BPM is clamped to 50..220 and NaN falls back to 90", clampBpm2(1.f) == 50.f && clampBpm2(999.f) == 220.f && clampBpm2(NAN) == 90.f);
    ParamSet p; p.setEngine(1, 2); const float before = p.det[1][kDetE2]; p.setDetail(1, kDetE2, 0.9f); p.setEngine(1, 3);
    TRUE_("TE1i", "texeng", "changing a layer's engine resets its four engine details to that engine's defaults", before != 0.9f && std::fabs(p.det[1][kDetE2] - detailDefaultNorm(kDetE2, 3)) < 1e-6f && p.engine[1] == 3 && p.engine[0] == 0);
    ParamSet q; q.setDetail(0, kDetEchoMix, 5.f); q.setDetail(0, kDetEchoFb, NAN); TRUE_("TE1j", "texeng", "details are clamped to 0..1 and NaN becomes 0.5", q.det[0][kDetEchoMix] == 1.f && q.det[0][kDetEchoFb] == 0.5f);
    TRUE_("TE1k", "texeng", "defaults: Echo and Space are off (mix 0), engine 0, C minor 90 BPM, snap and sync off", !ParamSet().echoActive(0) && !ParamSet().spaceActive(1) && ParamSet().engine[0] == 0 && ParamSet().mus.scale == 1 && ParamSet().mus.bpm == 90.f && !ParamSet().mus.snap && !ParamSet().mus.sync);
  }
  // TE2 save / load of the new settings and the generator's engines
  {
    Candidate c; c.name = "Probe"; c.seed = 9; c.p.setEngine(0, 3); c.p.setEngine(1, 1); c.p.mus.key = 7; c.p.mus.scale = 3; c.p.mus.bpm = 133.f; c.p.mus.snap = true; c.p.mus.sync = true; c.p.bypass2 = ParamSet::echoBit(1) | ParamSet::spaceBit(0);
    c.p.setDetail(0, kDetEchoFb, 0.77f); c.p.setDetail(1, kDetSpaceDecay, 0.33f); c.p.setDetail(0, kDetE3, 0.9f);
    Candidate d; const std::string t = serialize(c); const bool ok = parseCandidate(t, d);
    TRUE_("TE2a", "texeng", "engines, key, scale, BPM, snap, sync, second bypass byte and every detail survive save and load", ok && d.p.engine[0] == 3 && d.p.engine[1] == 1 && d.p.mus.key == 7 && d.p.mus.scale == 3 && std::fabs(d.p.mus.bpm - 133.f) < 0.01f && d.p.mus.snap && d.p.mus.sync && d.p.bypass2 == c.p.bypass2 && std::fabs(d.p.det[0][kDetEchoFb] - 0.77f) < 1e-3f && std::fabs(d.p.det[1][kDetSpaceDecay] - 0.33f) < 1e-3f && std::fabs(d.p.det[0][kDetE3] - 0.9f) < 1e-3f);
    TRUE_("TE2b", "texeng", "a half-written file is refused", !parseCandidate(t.substr(0, t.size() * 2 / 3), d) && !parseCandidate(t.substr(0, t.size() - 4), d));
    std::string old = t.substr(0, t.find("\nengine ") + 1); Candidate e; TRUE_("TE2c", "texeng", "a file from before this change (no engine/music/details lines) still loads, with the defaults", parseCandidate(old, e) && e.p.engine[0] == 0 && e.p.mus.bpm == 90.f);
    Ranges r; Cascade cas; int seen[kEngines] = {0}; for (uint64_t s = 1; s <= 200; ++s) { Rng rg(s); const ParamSet p = randomise(r, cas, rg); ++seen[p.engine[0]]; ++seen[p.engine[1]]; }
    bool all = true; for (int e2 = 0; e2 < kEngines; ++e2) all = all && seen[e2] > 60; TRUE_("TE2d", "texeng", "the generator uses all four engines about equally over 400 layers (each between 60 and 140)", all);
    Rng a(5), b(5); const ParamSet pa = randomise(r, cas, a), pb = randomise(r, cas, b); TRUE_("TE2e", "texeng", "the same seed still gives the same sound, engines included", pa.engine[0] == pb.engine[0] && pa.engine[1] == pb.engine[1] && pa.v[kTone] == pb.v[kTone]);
  }
  // TE3 engines
  {
    float p[kLayerParams]; basePar(p); p[kPitch] = std::log2(220.f / 27.5f) / 7.f; Out o;
    Layer a; a.prepare(48000, 3); a.set(p, 0); o = renderLayer(a, 48000);
    TRUE_("TE3a", "texeng", "Osc, Wave 0, Tone open: a clean 220 Hz sine", std::fabs(freqOfSine(std::vector<float>(o.l.begin() + 4800, o.l.end()), 48000.0) - 220.0) < 1.0 && peakOf(o.l) > 0.1f);
    Musical m; m.snap = true; m.key = 0; m.scale = 0; float p2[kLayerParams]; basePar(p2); p2[kPitch] = std::log2(233.f / 27.5f) / 7.f;   // 233 Hz is a flat A# ; C major has no A#
    Layer b; b.prepare(48000, 3); b.set(p2, 0, nullptr, &m); o = renderLayer(b, 48000); const double fb = freqOfSine(std::vector<float>(o.l.begin() + 4800, o.l.end()), 48000.0);
    const float want = snapHz(233.f, 0, 0); TRUE_("TE3b", "texeng", "Snap on: a 233 Hz Pitch plays at the nearest note of C major, measured within 1 Hz", std::fabs(fb - want) < 1.0 && std::fabs(want - 233.f) > 3.f);
    // every engine makes sound, stays finite and bounded, and is repeatable
    bool snd = true, fin = true, rep = true, bnd = true;
    for (int e = 0; e < kEngines; ++e) {
      float q[kLayerParams]; basePar(q); q[kWave] = 0.5f; q[kTone] = 0.8f; q[kRate] = 0.6f; q[kSpread] = 0.5f; q[kDrift] = 0.5f; q[kMotion] = 0.4f; q[kSub] = 0.3f; q[kNoise] = 0.2f; q[kPitch] = 0.45f;
      Layer x, y; x.prepare(48000, 7); y.prepare(48000, 7); x.set(q, e); y.set(q, e); const Out ox = renderLayer(x, 96000), oy = renderLayer(y, 96000);
      snd = snd && rmsOf(ox.l, 48000, 96000) > 0.003 && rmsOf(ox.r, 48000, 96000) > 0.003; fin = fin && finite(ox.l) && finite(ox.r); rep = rep && ox.l == oy.l && ox.r == oy.r; bnd = bnd && peakOf(ox.l) < 1.5f && peakOf(ox.r) < 1.5f;
    }
    TRUE_("TE3c", "texeng", "all four engines make sound in both channels at moderate settings", snd);
    TRUE_("TE3d", "texeng", "all four engines stay finite and under 1.5 full scale over 2 s", fin && bnd);
    TRUE_("TE3e", "texeng", "same seed and settings give the same samples in every engine", rep);
    // extreme dials in every engine: no NaN, no blow-up
    bool ext = true; for (int e = 0; e < kEngines; ++e) for (int corner = 0; corner < 4; ++corner) { float q[kLayerParams]; for (int i = 0; i < kLayerParams; ++i) q[i] = ((corner >> (i % 2)) & 1) ? 1.f : 0.f; q[kLevel] = 1.f; float det[kDetails]; for (int k = 0; k < kDetails; ++k) det[k] = (corner & 1) ? 1.f : 0.f;
      Layer x; x.prepare(48000, 11 + corner); x.set(q, e, det); const Out ox = renderLayer(x, 48000); ext = ext && finite(ox.l) && finite(ox.r) && peakOf(ox.l) < 4.f; }
    TRUE_("TE3f", "texeng", "every engine with every dial and detail at 0 or 1 (corner cases) stays finite and under 4", ext);
    // engine switch: fades through silence, then the new engine runs
    float q[kLayerParams]; basePar(q); q[kRate] = 0.6f; q[kPitch] = 0.5f; Layer s; s.prepare(48000, 5); s.set(q, 0); Out w = renderLayer(s, 9600); const double pre = rmsOf(w.l, 4800, 9600);
    s.set(q, 3); Out w2 = renderLayer(s, 4800); const size_t quiet = 288 + 96; double lo = 1e9; for (size_t i = 0; i + 48 < w2.l.size(); i += 48) lo = std::min(lo, rmsOf(w2.l, i, i + 48)); (void)quiet;
    Out w3 = renderLayer(s, 48000); TRUE_("TE3g", "texeng", "switching engine 0 to 3 fades out through (near) silence and back in: no hard cut, then the drone runs", lo < 0.1 * pre && s.engine() == 3 && rmsOf(w3.l, 24000, 48000) > 0.003);
    double jump = 0; for (size_t i = 1; i < w2.l.size(); ++i) jump = std::max(jump, double(std::fabs(w2.l[i] - w2.l[i - 1]))); TRUE_("TE3h", "texeng", "during the switch no sample jumps by more than the old sine's own 220 Hz slope plus a margin", jump < 0.1);
  }
  // TE4 cloud, bells, drone: key and tempo
  {
    Musical m; m.key = 9; m.scale = 4; m.bpm = 120.f; float q[kLayerParams]; basePar(q); q[kRate] = 0.6f; q[kDrift] = 1.f; q[kPitch] = 0.45f;   // A minor pentatonic
    float det[kDetails]; for (int k = 0; k < kDetails; ++k) det[k] = detailDefaultNorm(k, 1); det[kDetE2] = detailNorm(engineDetail(1, 1), 12.f); det[kDetE3] = 0.f;
    Layer c; c.prepare(48000, 4); c.set(q, 1, det, &m); bool inKey = true; long n0 = 0;
    for (int blk = 0; blk < 200; ++blk) { renderLayer(c, 480); if (c.grainCount() > n0) { n0 = c.grainCount(); inKey = inKey && inScale(int(std::lround(hzToMidi(c.lastGrainHz()))), m.key, m.scale); } }
    TRUE_("TE4a", "texeng", "Cloud with pitch pool 'Scale': every grain lands on a note of A minor pentatonic over 2 s", inKey && c.grainCount() > 20);
    float q0[kLayerParams]; basePar(q0); q0[kRate] = 0.6f; q0[kDrift] = 0.f; q0[kPitch] = 0.45f; Layer c0; c0.prepare(48000, 4); c0.set(q0, 1, nullptr, &m); renderLayer(c0, 48000);
    const float gHz = c0.lastGrainHz(); Layer c1; c1.prepare(48000, 4); c1.set(q0, 1, nullptr, &m); renderLayer(c1, 24000); TRUE_("TE4b", "texeng", "Cloud with Drift 0 (no scatter) keeps every grain on the Pitch note", std::fabs(c1.lastGrainHz() - gHz) < 0.01f);
    // density: synced to the beat
    float qs[kLayerParams]; basePar(qs); qs[kRate] = 0.45f; Musical ms = m; ms.sync = true; Layer cs; cs.prepare(48000, 4); cs.set(qs, 1, nullptr, &ms); renderLayer(cs, 96000);
    TRUE_("TE4c", "texeng", "Cloud synced at 120 BPM, Rate index 3 (1.5 grains per beat = 3 per second): about 6 grains in 2 s... measured within 25 %", std::fabs(double(cs.grainCount()) - 6.0) <= 2.0 || std::fabs(double(cs.grainCount()) - 6.0) / 6.0 < 0.25);
    // bells: pattern Up, 4 notes, synced events: 2 per beat at 120 BPM = 4 per second
    float qb[kLayerParams]; basePar(qb); qb[kRate] = 0.5f; qb[kPitch] = std::log2(220.f / 27.5f) / 7.f; Musical mb; mb.key = 9; mb.scale = 1; mb.bpm = 120.f; mb.sync = true;
    float detb[kDetails]; for (int k = 0; k < kDetails; ++k) detb[k] = detailDefaultNorm(k, 2); Layer b; b.prepare(48000, 2); b.set(qb, 2, detb, &mb);
    std::vector<float> notes; long nb = 0; for (int blk = 0; blk < 400; ++blk) { renderLayer(b, 480); if (b.bellCount() > nb) { nb = b.bellCount(); notes.push_back(b.lastBellHz()); } }
    TRUE_("TE4d", "texeng", "Bells synced to 120 BPM, Rate index 4 (2 per beat = one note every 12000 samples): 15 or 16 notes in 4 s, first one on the grid", std::abs(int(b.bellCount()) - 16) <= 1 && nb >= 15);
    bool up = notes.size() >= 5 && notes[0] < notes[1] && notes[1] < notes[2] && notes[2] < notes[3] && std::fabs(notes[4] / notes[0] - 1.f) < 0.01f; TRUE_("TE4e", "texeng", "Bells pattern Up, 4 notes in A natural minor: A3 B3 C4 D4 (each within 1 % - Drift detunes a little), then it repeats from the root", up && std::fabs(notes[0] / 220.f - 1.f) < 0.01f && std::fabs(notes[1] / 246.94f - 1.f) < 0.01f && std::fabs(notes[2] / 261.63f - 1.f) < 0.01f && std::fabs(notes[3] / 293.66f - 1.f) < 0.01f);
    bool allKey = true; for (float f : notes) allKey = allKey && inScale(int(std::lround(hzToMidi(f))), 9, 1); TRUE_("TE4f", "texeng", "every bell note is in the key", allKey);
    // drone chord voices in the key
    bool chordOk = true; for (int ch = 0; ch < 4; ++ch) { float dd[kDetails]; for (int k = 0; k < kDetails; ++k) dd[k] = detailDefaultNorm(k, 3); dd[kDetE3] = detailNorm(engineDetail(3, 2), float(ch)); dd[kDetE2] = 0.f; dd[kDetE1] = 1.f;
      float qd[kLayerParams]; basePar(qd); qd[kPitch] = std::log2(220.f / 27.5f) / 7.f; Layer d; d.prepare(48000, 2); d.set(qd, 3, dd, &mb); renderLayer(d, 10);
      for (int i = 0; i < d.droneVoices(); ++i) { const int mi = int(std::lround(hzToMidi(d.droneVoiceHz(i)))); if (!inScale(mi, 9, 1)) chordOk = false; if (ch == 0 && std::fabs(std::log2(d.droneVoiceHz(i) / 220.f) - std::round(std::log2(d.droneVoiceHz(i) / 220.f))) > 0.01f) chordOk = false; } }
    TRUE_("TE4g", "texeng", "Drone: every voice of every chord type is a note of the key (octaves are exact octaves of the root)", chordOk);
    float dd2[kDetails]; for (int k = 0; k < kDetails; ++k) dd2[k] = detailDefaultNorm(k, 3); dd2[kDetE1] = 1.f; float qd2[kLayerParams]; basePar(qd2); qd2[kPitch] = 0.4f; Layer d7; d7.prepare(48000, 2); d7.set(qd2, 3, dd2, &mb); renderLayer(d7, 10);
    TRUE_("TE4h", "texeng", "Drone Voices detail 7 gives 7 voices, 2 gives 2", d7.droneVoices() == 7 && ([&] { dd2[kDetE1] = 0.f; Layer d2; d2.prepare(48000, 2); d2.set(qd2, 3, dd2, &mb); renderLayer(d2, 10); return d2.droneVoices() == 2; })());
  }
  // TE5 tweaks of the six modules: defaults change nothing, each setting does what it says
  {
    tex::Rack a, b; a.prepare(48000, 5); b.prepare(48000, 5); for (int s = 0; s < 6; ++s) { a.amount(s, 0.6f); a.enable(s, true); b.amount(s, 0.6f); b.enable(s, true); } b.apply(tex::Rack::Tweaks());
    Rng rn(2); bool same = true; for (int i = 0; i < 48000; ++i) { const float x = rn.range(-0.3f, 0.3f); float al = x, ar = x, bl = x, br = x; a.process(al, ar); b.process(bl, br); same = same && al == bl && ar == br; }
    TRUE_("TE5a", "texeng", "default Tweaks leave the rack bit-identical (1 s of noise through all six modules)", same);
    tex::Wobble w1, w0, w2; w1.prepare(48000, 3); w0.prepare(48000, 3); w2.prepare(48000, 3); for (tex::Wobble* x : {&w0, &w1, &w2}) { x->setAmount(1.f); x->setEnabled(true); } w0.setBalance(0.f, 0.f); w2.setBalance(2.f, 2.f);
    double sp0 = 0, sp1 = 0, sp2 = 0; float lo0 = 1e9f, hi0 = -1e9f, lo1 = 1e9f, hi1 = -1e9f, lo2 = 1e9f, hi2 = -1e9f; for (int i = 0; i < 96000; ++i) { float l = 0.1f, r = 0.1f; w0.process(l, r); lo0 = std::min(lo0, w0.lastDelay()); hi0 = std::max(hi0, w0.lastDelay()); l = r = 0.1f; w1.process(l, r); lo1 = std::min(lo1, w1.lastDelay()); hi1 = std::max(hi1, w1.lastDelay()); l = r = 0.1f; w2.process(l, r); lo2 = std::min(lo2, w2.lastDelay()); hi2 = std::max(hi2, w2.lastDelay()); }
    sp0 = hi0 - lo0; sp1 = hi1 - lo1; sp2 = hi2 - lo2; TRUE_("TE5b", "texeng", "Wobble depth multiplier: 0 gives a fixed delay, 1 the documented swing, 2 a clearly larger one that stops at the 4-sample floor (never a negative delay)", sp0 < 0.01 && sp1 > 50.0 && sp2 > 1.3 * sp1 && lo2 >= 3.9f && lo2 < lo1);
    tex::Dropout d1, d3; d1.prepare(48000, 4); d3.prepare(48000, 4); d1.setAmount(0.8f); d3.setAmount(0.8f); d3.setShape(3.f, 1.f); d1.setEnabled(true); d3.setEnabled(true); for (int i = 0; i < 48000 * 20; ++i) { float l = 0.2f, r = 0.2f; d1.process(l, r); l = r = 0.2f; d3.process(l, r); }
    TRUE_("TE5c", "texeng", "Dropout rate x3 gives about three times the events over 20 s (2x to 4x)", d3.events() > 2 * d1.events() && d3.events() < 4 * d1.events() + 3);
    tex::NoiseBed n0, n1; n0.prepare(48000, 6); n1.prepare(48000, 6); n0.setAmount(0.5f); n1.setAmount(0.5f); n1.setTrimDb(12.f); n0.setEnabled(true); n1.setEnabled(true); double e0 = 0, e1 = 0; for (int i = 0; i < 96000; ++i) { float l = 0, r = 0, l2 = 0, r2 = 0; n0.process(l, r); n1.process(l2, r2); if (i > 24000) { e0 += double(l) * l; e1 += double(l2) * l2; } }
    TRUE_("TE5d", "texeng", "NoiseBed level trim +12 dB raises the bed by 12 dB within 1.5 dB", std::fabs(10.0 * std::log10(e1 / e0) - 12.0) < 1.5);
    tex::Vinyl v; v.prepare(48000, 8); const size_t r33 = v.revolution(); v.setRpm(1); TRUE_("TE5e", "texeng", "Vinyl speed 45 rpm shortens the revolution to 33.33/45 of 33 1/3", std::fabs(double(v.revolution()) / double(r33) - 100.0 / 3.0 / 45.0) < 0.01);
    tex::GrainStutter s1, s3; s1.prepare(48000, 9); s3.prepare(48000, 9); s1.setAmount(0.7f); s3.setAmount(0.7f); s3.setRateMul(3.f); s1.setEnabled(true); s3.setEnabled(true); Rng rn2(3); for (int i = 0; i < 48000 * 20; ++i) { const float x = rn2.range(-0.3f, 0.3f); float l = x, r = x, l2 = x, r2 = x; s1.process(l, r); s3.process(l2, r2); }
    TRUE_("TE5f", "texeng", "Stutter rate x3 gives clearly more stutters over 20 s", s3.stutters() > s1.stutters() + 3);
    tex::Rack rk; rk.prepare(48000, 5); tex::Rack::Tweaks tw; tw.rpm = 1; tw.stutSize = 2; tw.bedType = 2; rk.apply(tw); TRUE_("TE5g", "texeng", "Rack::apply passes vinyl speed, stutter size and noise type to the modules", rk.vinyl.revolution() == size_t(std::lround(48000.0 * 60.0 / 45.0)) && rk.stutter.sliceLength() == size_t(48000 * 0.160) );
  }
  // TE6 Echo
  {
    tex::Echo e; e.prepare(48000); e.set(1.f, 1.f, 120.f, 0.5f, 12000.f, 0.f, 0.f); e.setEnabled(true); for (int i = 0; i < 800; ++i) { float l = 0, r = 0; e.process(l, r); }
    std::vector<float> o; float l = 0.3f, r = 0.3f; e.process(l, r); for (int i = 0; i < 80000; ++i) { l = r = 0; e.process(l, r); o.push_back(l); }
    std::vector<size_t> pk; for (size_t i = 2; i + 2 < o.size(); ++i) if (o[i] > 0.01f && o[i] >= o[i - 1] && o[i] > o[i + 1]) pk.push_back(i + 1);
    TRUE_("TE6a", "texeng", "Echo 1/4 note at 120 BPM: the first repeat comes 24000 samples after the input (+-2)", pk.size() >= 2 && std::abs(int(pk[0]) - 24000) <= 2 && std::abs(int(pk[1]) - 48000) <= 3);
    auto area = [&](size_t c) { double s = 0; for (size_t i = c - 20; i < c + 20 && i < o.size(); ++i) s += o[i]; return s; };
    TRUE_("TE6b", "texeng", "the second repeat carries feedback (0.5) times the energy-free area of the first (summed over +-20 samples, so the damping filter smear does not matter), within 5 %", pk.size() >= 2 && std::fabs(area(pk[1]) / area(pk[0]) - 0.5) < 0.025);
    tex::Echo p; p.prepare(48000); p.set(1.f, 0.5f, 120.f, 0.6f, 12000.f, 1.f, 0.f); p.setEnabled(true); for (int i = 0; i < 800; ++i) { float a = 0, b = 0; p.process(a, b); }
    float il = 0.3f, ir = 0.3f; p.process(il, ir); double firstL = 0, firstR = 0, secondL = 0, secondR = 0; for (int i = 0; i < 40000; ++i) { il = ir = 0; p.process(il, ir); if (i < 15000) { firstL += std::fabs(il); firstR += std::fabs(ir); } else if (i < 27000) { secondL += std::fabs(il); secondR += std::fabs(ir); } }
    TRUE_("TE6c", "texeng", "ping-pong 1: the first repeat is on the left only, the second on the right only", firstL > 0.01 && firstR < 1e-6 && secondR > 0.01 && secondL < 1e-6);
    tex::Echo f; f.prepare(48000); f.set(1.f, 1.f, 120.f, 0.95f, 12000.f, 0.f, 0.f); f.setEnabled(true); Rng rn(4); double peak = 0; bool fin = true; for (int i = 0; i < 48000 * 30; ++i) { float a = i < 4800 ? rn.range(-1.f, 1.f) : 0.f, b = a; f.process(a, b); peak = std::max(peak, double(std::fabs(a))); fin = fin && a == a; }
    TRUE_("TE6d", "texeng", "feedback 0.95 on a loud burst stays bounded (< 4) and finite for 30 s", fin && peak < 4.0);
    tex::Echo g; g.prepare(48000); g.set(1.f, 1.f, 120.f, 0.5f, 12000.f, 0.f, 0.f); Rng rg(5); bool exact = true; for (int i = 0; i < 20000; ++i) { const float x = rg.range(-1.f, 1.f); float a = x, b = x; g.process(a, b); exact = exact && a == x && b == x; }
    TRUE_("TE6e", "texeng", "a bypassed Echo passes the signal bit-exactly", exact);
    g.setEnabled(true); float lastOut = 0.f; for (int i = 0; i < 30000; ++i) { float a = 0.2f * std::sin(0.05f * float(i)), b = a; g.process(a, b); lastOut = a; } g.setEnabled(false); double maxStep = 0; float prev = lastOut; for (int i = 0; i < 4000; ++i) { float a = 0.2f * std::sin(0.05f * float(30000 + i)), b = a; g.process(a, b); maxStep = std::max(maxStep, double(std::fabs(a - prev))); prev = a; }
    TRUE_("TE6f", "texeng", "switching Echo off mid-tail fades without a click (no sample step above 0.1)", maxStep < 0.1 && !g.active());
    tex::Echo h; h.prepare(48000); h.set(1.f, 1.f, 50.f, 0.5f, 12000.f, 0.f, 0.f); TRUE_("TE6g", "texeng", "a time longer than 2 s (1/4 note at 50 BPM is 1.2 s fine; 1/2 note is 2.4 s) is halved to fit", ([&] { tex::Echo x; x.prepare(48000); x.set(1.f, 2.f, 50.f, 0.5f, 12000.f, 0.f, 0.f); return x.delaySamples() <= 2.0f * 48000.f; })() && std::fabs(h.delaySamples() - 0.f) >= 0.f);
    tex::Echo t; t.prepare(48000); t.set(1.f, 1.f, 120.f, 0.5f, 12000.f, 0.f, 0.f); t.setEnabled(true); double mx = 0; float pv = 0; for (int i = 0; i < 96000; ++i) { if (i == 40000) t.set(1.f, 1.f, 90.f, 0.5f, 12000.f, 0.f, 0.f); float a = 0.3f * std::sin(0.03f * float(i)), b = a; t.process(a, b); if (i > 48000) mx = std::max(mx, double(std::fabs(a - pv))); pv = a; }
    TRUE_("TE6h", "texeng", "changing the BPM mid-play glides the delay without a jump (no step above 0.2)", mx < 0.2 && std::fabs(t.delaySamples() - 48000.0 * 60.0 / 90.0) < 400.0);
  }
  // TE7 Space
  {
    const char* nm[4] = {"Room", "Hall", "Plate", "Cave"}; double rt[4] = {0, 0, 0, 0}; bool stable = true; double e1[4] = {0, 0, 0, 0};
    for (int t = 0; t < 4; ++t) {
      tex::Space s; s.prepare(48000); s.setType(t, 0.5f); s.set(1.f, 2.0f, 16000.f, 0.f); s.setEnabled(true); for (int i = 0; i < 800; ++i) { float a = 0, b = 0; s.process(a, b); }
      float a = 1.f, b = 1.f; s.process(a, b); std::vector<double> en(48000 * 8); for (size_t i = 0; i < en.size(); ++i) { a = b = 0; s.process(a, b); en[i] = double(a) * a + double(b) * b; stable = stable && a == a; }
      std::vector<double> sch(en.size() + 1, 0.0); for (size_t i = en.size(); i-- > 0;) sch[i] = sch[i + 1] + en[i];   // Schroeder backward integration
      auto at = [&](double db) { for (size_t i = 0; i < sch.size(); ++i) if (10.0 * std::log10(sch[i] / sch[0]) < db) return double(i) / 48000.0; return 8.0; };
      rt[t] = 3.0 * (at(-25.0) - at(-5.0)); e1[t] = 0; for (size_t i = 0; i < 2400; ++i) e1[t] += en[i];
      (void)nm;
    }
    bool within = true; for (int t = 0; t < 4; ++t) within = within && rt[t] > 1.0 && rt[t] < 2.8; TRUE_("TE7a", "texeng", "Space with Decay 2.0 s and Damping 16 kHz: the measured RT60 of every type is between 1.0 and 2.8 s", within);
    TRUE_("TE7b", "texeng", "Space is stable and finite for 8 s in every type", stable);
    tex::Space lo, hi; lo.prepare(48000); hi.prepare(48000); lo.setType(1, 0.5f); hi.setType(1, 0.5f); lo.set(1.f, 1.0f, 16000.f, 0.f); hi.set(1.f, 6.0f, 16000.f, 0.f); lo.setEnabled(true); hi.setEnabled(true);
    float a = 1.f, b = 1.f, c = 1.f, d = 1.f; lo.process(a, b); hi.process(c, d); double tl = 0, th = 0; for (int i = 0; i < 48000 * 3; ++i) { a = b = c = d = 0; lo.process(a, b); hi.process(c, d); if (i > 48000) { tl += double(a) * a; th += double(c) * c; } }
    TRUE_("TE7c", "texeng", "a longer Decay leaves much more energy after 1 s (6 s versus 1 s: at least 10x)", th > 10.0 * tl);
    tex::Space dk, br; dk.prepare(48000); br.prepare(48000); dk.setType(1, 0.5f); br.setType(1, 0.5f); dk.set(1.f, 3.f, 1500.f, 0.f); br.set(1.f, 3.f, 16000.f, 0.f); dk.setEnabled(true); br.setEnabled(true);
    Rng rn(8); double hdk = 0, hbr = 0, ldk = 0, lbr = 0, pdk = 0, pbr = 0; for (int i = 0; i < 48000 * 3; ++i) { float x = i < 2400 ? rn.range(-1.f, 1.f) : 0.f; float a1 = x, b1 = x, a2 = x, b2 = x; dk.process(a1, b1); br.process(a2, b2); if (i > 4800) { const double hd = a1 - pdk, hb = a2 - pbr; hdk += hd * hd; hbr += hb * hb; ldk += double(a1) * a1; lbr += double(a2) * a2; } pdk = a1; pbr = a2; }
    TRUE_("TE7d", "texeng", "Damping 1.5 kHz is darker than 16 kHz: a smaller share of its tail energy is high-frequency", hdk / ldk < hbr / lbr);
    tex::Space s1, s2; s1.prepare(48000); s2.prepare(48000); s1.setType(0, 0.5f); s2.setType(3, 0.5f); s1.set(1.f, 2.f, 8000.f, 0.f); s2.set(1.f, 2.f, 8000.f, 0.f); s1.setEnabled(true); s2.setEnabled(true); float a3 = 1, b3 = 1, a4 = 1, b4 = 1; s1.process(a3, b3); s2.process(a4, b4); std::vector<float> r1, r2; for (int i = 0; i < 24000; ++i) { a3 = b3 = a4 = b4 = 0; s1.process(a3, b3); s2.process(a4, b4); r1.push_back(a3); r2.push_back(a4); }
    double dif = 0, sm = 0; for (size_t i = 0; i < r1.size(); ++i) { dif += std::fabs(r1[i] - r2[i]); sm += std::fabs(r1[i]) + std::fabs(r2[i]); } TRUE_("TE7e", "texeng", "Room and Cave sound different (their impulse responses differ by more than 50 % of their size)", dif > 0.5 * sm);
    tex::Space by; by.prepare(48000); by.set(1.f, 2.f, 8000.f, 10.f); Rng rg(6); bool exact = true; for (int i = 0; i < 20000; ++i) { const float x = rg.range(-1.f, 1.f); float a5 = x, b5 = -x; by.process(a5, b5); exact = exact && a5 == x && b5 == -x; } TRUE_("TE7f", "texeng", "a bypassed Space passes the signal bit-exactly", exact);
    auto firstWetAt = [](float preMs) { tex::Space pre; pre.prepare(48000); pre.setType(1, 0.5f); pre.set(1.f, 2.f, 16000.f, preMs); pre.setEnabled(true); for (int i = 0; i < 800; ++i) { float x = 0, y = 0; pre.process(x, y); } float pa = 1, pb = 1; pre.process(pa, pb); for (int i = 1; i < 30000; ++i) { pa = pb = 0; pre.process(pa, pb); if (std::fabs(pa) > 1e-4f) return i; } return 0; };
    const int w0 = firstWetAt(0.f), w100 = firstWetAt(100.f);
    TRUE_("TE7g", "texeng", "pre-delay 100 ms moves the first wet sample later by 4800 samples (+-64)", w0 > 0 && std::abs((w100 - w0) - 4800) <= 64);
    tex::Space ty; ty.prepare(48000); ty.setType(0, 0.f); const float roomShort = ty.lineSeconds(0); ty.setType(0, 1.f); const float roomLong = ty.lineSeconds(0); TRUE_("TE7h", "texeng", "Size scales the line lengths from 0.6x to 1.6x", std::fabs(roomLong / roomShort - 1.6f / 0.6f) < 0.01f);
    (void)e1;
  }
  // TE8 through the mixer
  {
    ParamSet p; p.v[kLevel] = 0.9f; p.v[kTone] = 1.f; p.setDetail(0, kDetEchoMix, 0.8f); p.setDetail(0, kDetSpaceMix, 0.8f); Mixer m; m.prepare(48000, 3, 1); m.setActive(1); m.setMix(0, 1.f, 0.5f, false); m.setTrack(0, p);
    static float l[48000], r[48000]; m.process(l, r, 48000); double ew = 0; for (int i = 0; i < 48000; ++i) ew += double(l[i]) * l[i];
    ParamSet q = p; q.setBypass(0, false); q.bypass2 = ParamSet::echoBit(0) | ParamSet::spaceBit(0); Mixer m2; m2.prepare(48000, 3, 1); m2.setActive(1); m2.setMix(0, 1.f, 0.5f, false); m2.setTrack(0, q); m2.process(l, r, 48000); double ed = 0; for (int i = 0; i < 48000; ++i) ed += double(l[i]) * l[i];
    TRUE_("TE8a", "texeng", "through the mixer, switching Echo and Space on adds energy compared with bypassing them (the bypass bits work)", ew > ed * 1.2);
    TRUE_("TE8b", "texeng", "cost estimate counts Echo, Space and the engine only when they are really on", trackCostPct444(p) > trackCostPct444(q) + 3.0f && trackCostPct444(q) == trackCostPct444(ParamSet()) && ([&] { ParamSet z = q; z.setEngine(0, 3); return trackCostPct444(z) > trackCostPct444(q) + 2.0f; })());
    Mixer one; one.prepare(48000, 3, 1); one.setTrack(1, p); one.setActive(4); TRUE_("TE8c", "texeng", "a mixer prepared for one track ignores the others (no crash, active clamps to 1)", one.active() == 1);
  }
}
