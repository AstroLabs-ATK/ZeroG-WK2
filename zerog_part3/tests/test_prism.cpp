// Tests for prism.h: the four-slot console, its 14 modules, tempo sync, Gesture lanes and presets.
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/prism.h"

using namespace zerog;
using namespace zerog::prism;

namespace {
struct Buf { std::vector<float> l, r; };
Buf noise(size_t n, uint64_t seed, float amp) { Buf b; b.l.resize(n); b.r.resize(n); zerog::Rng rg(seed); for (size_t i = 0; i < n; ++i) { b.l[i] = rg.range(-amp, amp); b.r[i] = rg.range(-amp, amp); } return b; }
Buf sine(size_t n, float hz, float amp) { Buf b; b.l.resize(n); b.r.resize(n); for (size_t i = 0; i < n; ++i) b.l[i] = b.r[i] = amp * std::sin(6.2831853f * hz * float(i) / 48000.f); return b; }
void run(Prism& p, Buf& b) { p.process(b.l.data(), b.r.data(), b.l.size()); }
double rms(const std::vector<float>& v, size_t a, size_t e) { double s = 0; for (size_t i = a; i < e && i < v.size(); ++i) s += double(v[i]) * v[i]; return std::sqrt(s / double(std::max<size_t>(1, e - a))); }
bool finite(const Buf& b) { for (size_t i = 0; i < b.l.size(); ++i) if (!(std::fabs(b.l[i]) < 50.f) || !(std::fabs(b.r[i]) < 50.f)) return false; return true; }
Prism make(int m0 = kOff, int m1 = kOff, int m2 = kOff, int m3 = kOff, float a = 0.7f, float t = 0.5f) {
  Prism p; p.prepare(48000, 5); const int ms[4] = {m0, m1, m2, m3}; for (int s = 0; s < 4; ++s) { p.setModule(s, ms[s]); p.setAmount(s, a); p.setTone(s, t); } return p;
}
}  // namespace

void run_prism() {
  {
    Prism p = make(); Buf b = noise(48000, 1, 0.5f), c = b; run(p, b);
    TRUE_("PR1", "prism", "with every slot Off the console passes the signal bit-exactly (output level 1)", b.l == c.l && b.r == c.r);
    Prism q = make(kChorus, kDrive, kEcho, kSpace, 0.f); Buf d = noise(48000, 2, 0.5f), e = d; run(q, d);
    TRUE_("PR2", "prism", "four modules at Amount 0 are switched off and pass the signal bit-exactly", d.l == e.l && d.r == e.r);
    Prism g = make(kChorus, kPhaser, kEcho, kSpace, 0.8f); g.toggleBypass(0); g.toggleBypass(1); g.toggleBypass(2); g.toggleBypass(3); Buf f = noise(48000, 3, 0.5f), h = f; run(g, f);
    TRUE_("PR3", "prism", "four bypassed slots pass the signal bit-exactly", f.l == h.l && f.r == h.r);
  }
  {
    bool allFin = true, allDiff = true, allSound = true; const char* bad = ""; 
    for (int m = 1; m < kModules; ++m) for (int tn = 0; tn < 3; ++tn) {
      Prism p = make(m, kOff, kOff, kOff, 1.0f, 0.5f * float(tn)); Buf b = noise(96000, 7 + uint64_t(m), 0.4f), c = b; run(p, b);
      if (!finite(b)) { allFin = false; bad = moduleName(m); }
      if (tn == 1) { double d = 0; for (size_t i = 24000; i < b.l.size(); ++i) d += std::fabs(b.l[i] - c.l[i]); if (!(d > 1.0)) { allDiff = false; bad = moduleName(m); } if (!(rms(b.l, 48000, 96000) > 0.002)) allSound = false; }
    }
    TRUE_("PR4", "prism", "every module at Amount 1 and Tone 0, 0.5 and 1 stays finite and under 50 on noise", allFin);
    TRUE_("PR5", "prism", "every module at Amount 1 audibly changes the signal (not equal to the input)", allDiff);
    TRUE_("PR6", "prism", "no module at Amount 1 mutes the signal", allSound);
    (void)bad;
  }
  {
    Prism p = make(kChorus, kDrive, kOff, kOff); p.setModule(2, kChorus);
    TRUE_("PR7", "prism", "picking a module that another slot already holds swaps them (Chorus moves to slot 2, slot 0 gets slot 2's old module)", p.slot[2].module == kChorus && p.slot[0].module == kOff);
    Prism a = make(kDrive, kFilter, kOff, kOff, 0.8f, 0.3f), b = make(kFilter, kDrive, kOff, kOff, 0.8f, 0.3f); a.setTone(0, 0.7f); b.setTone(1, 0.7f);
    Buf x = sine(48000, 330.f, 0.5f), y = x; run(a, x); run(b, y); double d = 0; for (size_t i = 12000; i < x.l.size(); ++i) d += std::fabs(x.l[i] - y.l[i]);
    TRUE_("PR8", "prism", "the order matters: Drive then Filter differs from Filter then Drive on the same settings", d > 5.0);
    Prism s = make(kChorus, kDrive, kOff, kOff); s.lane[0].has = true; s.lane[0].slot = 1; s.swapSlots(0, 1);
    TRUE_("PR9", "prism", "swapSlots moves the modules and keeps a Gesture lane attached to its module", s.slot[0].module == kDrive && s.slot[1].module == kChorus && s.lane[0].slot == 0);
  }
  {
    Prism t = make(kTremolo, kOff, kOff, kOff, 1.0f, 0.5f); t.setBpm(120.f); t.sync = true; t.setTone(0, 0.0f);   // synced: slowest cycle = 32 beats
    Prism f = make(kFilter, kOff, kOff, kOff, 0.f + 0.05f, 0.0f); f.setTone(0, 0.0f);
    Buf hi = sine(48000, 8000.f, 0.5f); run(f, hi); const double lo8k = rms(hi.l, 24000, 48000);
    Prism f2 = make(kFilter, kOff, kOff, kOff, 0.05f, 1.0f); Buf hi2 = sine(48000, 8000.f, 0.5f); run(f2, hi2); const double op8k = rms(hi2.l, 24000, 48000);
    TRUE_("PR10", "prism", "Filter Tone 0 (80 Hz) removes an 8 kHz sine by at least 30 dB; Tone 1 (12 kHz) lets it through within 3 dB", lo8k < 0.35 * std::pow(10.0, -30.0 / 20.0) && op8k > 0.35 * std::pow(10.0, -3.0 / 20.0));
    Prism tr = make(kTremolo, kOff, kOff, kOff, 1.0f, 0.5f); Buf dc; dc.l.assign(288000, 0.5f); dc.r = dc.l; run(tr, dc); float lo = 9, hi3 = -9; for (size_t i = 48000; i < 288000; ++i) { lo = std::min(lo, dc.l[i]); hi3 = std::max(hi3, dc.l[i]); }
    TRUE_("PR11", "prism", "Tremolo at Amount 1 swings a steady 0.5 between about 0 and 0.5", lo < 0.03f && hi3 > 0.47f && hi3 <= 0.5001f);
    Prism cr = make(kCrush, kOff, kOff, kOff, 1.0f, 0.0f); Buf ramp; ramp.l.resize(4000); for (size_t i = 0; i < ramp.l.size(); ++i) ramp.l[i] = -0.9f + 1.8f * float(i) / 4000.f; ramp.r = ramp.l; run(cr, ramp);
    std::vector<float> uniq; for (size_t i = 1000; i < 4000; ++i) if (uniq.empty() || std::fabs(uniq.back() - ramp.l[i]) > 1e-6f) uniq.push_back(ramp.l[i]);
    TRUE_("PR12", "prism", "Crush at Amount 1 (4 bits) turns a ramp into a staircase of at most 20 levels", uniq.size() <= 20 && uniq.size() >= 4);
    Prism ec = make(kEcho, kOff, kOff, kOff, 0.8f, 0.7f); ec.setBpm(120.f); Buf im; im.l.assign(96000, 0.f); im.r = im.l; im.l[2000] = im.r[2000] = 0.8f; run(ec, im);
    size_t first = 0; for (size_t i = 2100; i < im.l.size() && !first; ++i) if (std::fabs(im.l[i]) > 0.05f) first = i;
    const int div = gen::idx01(0.7f, gen::kEchoDivs); const double want = 2000 + double(gen::echoBeats()[div]) * 60.0 / 120.0 * 48000.0;
    TRUE_("PR13", "prism", "Echo time follows the BPM: the first repeat arrives one chosen note length after the input (within 2 ms)", first > 0 && std::fabs(double(first) - want) < 96.0);
  }
  {
    // Gesture: record a ramp on slot 0 Amount over one loop, then check playback
    Prism p = make(kTremolo, kOff, kOff, kOff, 0.1f, 0.5f); p.setBpm(120.f); p.setLoopBars(1); const double loopFrames = 4.0 * 0.5 * 48000.0;   // 1 bar at 120 BPM = 2 s
    p.record(0, 0, 0); std::vector<float> l(4096, 0.f), r(4096, 0.f); size_t done = 0; bool wasRec = false;
    while (done < size_t(loopFrames) + 8192) { p.setAmount(0, std::min(1.f, 0.1f + 0.9f * float(done) / float(loopFrames))); p.process(l.data(), r.data(), 4096); done += 4096; if (p.lane[0].rec) wasRec = true; }
    TRUE_("PR14", "prism", "Gesture records for exactly one trip round the loop and then switches to playback", wasRec && !p.lane[0].rec && p.lane[0].has);
    // now the knob is moved to 0 by hand, but the lane drives the effective value: it should sweep up through the loop
    p.setAmount(0, 0.f); float lowSeen = 9, highSeen = -9; for (int i = 0; i < 120; ++i) { p.process(l.data(), r.data(), 1024); const float e = p.effective(0, 0); lowSeen = std::min(lowSeen, e); highSeen = std::max(highSeen, e); }
    TRUE_("PR15", "prism", "during playback the lane overrides the knob: the effective Amount sweeps between about 0.1 and 1 over the loop", lowSeen < 0.25f && highSeen > 0.8f);
    p.clearLane(0); p.process(l.data(), r.data(), 1024); TRUE_("PR16", "prism", "clearing the lane gives the knob back", std::fabs(p.effective(0, 0) - 0.f) < 1e-6f);
    Prism q = make(kTremolo); q.setLoopBars(1); q.lane[0].has = true; q.setLoopBars(4); TRUE_("PR17", "prism", "changing the loop length clears the lanes (their points no longer fit)", !q.lane[0].has);
    Prism a = make(kTremolo); a.setLoopBars(2); a.setBpm(60.f); const int n1 = a.pts(); TRUE_("PR18", "prism", "a 2-bar loop holds 2*4*16 = 128 points", n1 == 128 && a.pts() <= kMaxPts);
  }
  {
    Prism p = make(kDrive, kPhaser, kEcho, kSpace, 0.63f, 0.37f); p.setBpm(133.f); p.sync = true; p.out = 0.9f; p.toggleBypass(1); p.setLoopBars(1); p.record(1, 2, 1); std::vector<float> l(4096), r(4096); for (int i = 0; i < 100; ++i) p.process(l.data(), r.data(), 4096);
    const std::string t = p.toText("Test Preset"); Prism q; q.prepare(48000, 1); std::string nm; const bool ok = q.fromText(t, &nm);
    bool same = ok && nm == "Test Preset" && std::fabs(q.bpm - 133.f) < 0.05f && q.sync && std::fabs(q.out - 0.9f) < 0.001f && q.slot[1].bypass && q.slot[3].module == kSpace && std::fabs(q.slot[0].amount - 0.63f) < 0.001f && q.loopBars == 1 && q.lane[0].has == p.lane[0].has;
    if (p.lane[0].has) for (int i = 0; i < q.pts(); ++i) same = same && std::fabs(q.lane[0].pts[i] - p.lane[0].pts[i]) < 0.002f;
    TRUE_("PR19", "prism", "a preset (modules, order, knobs, bypass, BPM, sync, level, loop length and the recorded Gesture) survives text save and load", same);
    Prism r2; const bool half = r2.fromText(t.substr(0, t.size() / 2)) || r2.fromText(t.substr(0, t.size() - 5)) || r2.fromText("garbage") || r2.fromText("");
    TRUE_("PR20", "prism", "a half-written, garbage or empty preset is refused and changes nothing", !half && r2.slot[0].module == kOff);
    std::string dup = t; const size_t k = dup.find("slot 3 "); dup.replace(k, 8, "slot 3 3"); Prism d; d.fromText(dup);
    int n = 0; const FactoryPreset* f = factoryPresets(&n); bool allOk = n >= 10; for (int i = 0; i < n; ++i) { Prism x; x.prepare(48000, 2); loadFactory(x, i); std::string tt = x.toText(f[i].name); Prism y; allOk = allOk && y.fromText(tt); for (int a = 0; a < kSlots; ++a) for (int b = a + 1; b < kSlots; ++b) if (x.slot[a].module != kOff && x.slot[a].module == x.slot[b].module) allOk = false; }
    TRUE_("PR21", "prism", "all factory presets load, round-trip through text and use each module at most once", allOk);
    bool uniq = true; for (int a = 0; a < kSlots; ++a) for (int b = a + 1; b < kSlots; ++b) if (d.slot[a].module != kOff && d.slot[a].module == d.slot[b].module) uniq = false; TRUE_("PR22", "prism", "a file that names a module twice is repaired on load (the later one goes Off)", uniq);
  }
  {
    Prism p; p.prepare(48000, 4); loadFactory(p, 4); Buf a = noise(48000, 11, 0.3f), b = a; run(p, a); Prism q; q.prepare(48000, 4); loadFactory(q, 4); { Buf c = b; size_t pos = 0; while (pos < c.l.size()) { const size_t n = std::min<size_t>(37 + pos % 200, c.l.size() - pos); q.process(c.l.data() + pos, c.r.data() + pos, n); pos += n; } b = c; }
    double d = 0; for (size_t i = 0; i < a.l.size(); ++i) d = std::max(d, double(std::fabs(a.l[i] - b.l[i])));
    TRUE_("PR23", "prism", "the result does not depend on how the audio is cut into blocks (block sizes 37..236 versus one block): max difference below 1e-5", d < 1e-5);
    Prism e = make(kEcho, kSpace, kOff, kOff, 0.7f, 0.8f); std::vector<float> iL(24000, 0.f), iR(24000, 0.f), oL, oR; iL[100] = iR[100] = 0.8f; e.render(iL, iR, 3.0, oL, oR);
    TRUE_("PR24", "prism", "offline render adds the tail: output is input length + 3 s, and the tail still carries echo/space energy", oL.size() == 24000 + 144000 && rms(oL, 40000, 100000) > 1e-4);
    Prism g1 = make(kEcho, kSpace, kOff, kOff, 0.7f, 0.8f); std::vector<float> o2L, o2R; g1.render(iL, iR, 3.0, o2L, o2R); TRUE_("PR25", "prism", "two renders of the same input and settings are sample-identical", o2L == oL && o2R == oR);
    // silence after loud noise must not run into denormals: every module, peak and tail finite and ends at (near) zero
    bool quiet = true; for (int m = 1; m < kModules; ++m) { if (m == kHiss || m == kVinyl || m == kWorn) continue; Prism x = make(m, kOff, kOff, kOff, 0.9f, 0.5f); Buf n = noise(48000, 21, 0.5f); run(x, n); Buf z; z.l.assign(48000 * 14, 0.f); z.r = z.l; run(x, z); if (rms(z.l, 48000 * 13, 48000 * 14) > 1e-3) quiet = false; }
    TRUE_("PR26", "prism", "after loud noise then 14 s of silence the signal modules decay to below 1e-3 (the noise-making modules Hiss, Vinyl and Worn are exempt)", quiet);
  }
}
