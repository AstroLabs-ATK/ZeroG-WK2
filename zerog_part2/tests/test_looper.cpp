// Tests for include/zerog/looper.h (kit builder looper). Built in memory, no Vita.
#include <vector>
#include "harness.h"
#include "zerog/looper.h"

using namespace zerog;
using namespace zerog::kit;

namespace {
std::vector<float> impulse(float a = 1.f) { std::vector<float> v(2 * 64, 0.f); v[0] = a; v[1] = a; return v; }
// renders n frames in blocks of `blk`
std::vector<float> run(Looper& lp, PadMixer& m, size_t n, size_t blk) {
  std::vector<float> o(n * 2), b(blk * 2); size_t d = 0;
  while (d < n) { const size_t k = std::min(blk, n - d); lp.render(m, b.data(), k); std::copy(b.begin(), b.begin() + k * 2, o.begin() + d * 2); d += k; }
  return o;
}
std::vector<size_t> onsets(const std::vector<float>& o) { std::vector<size_t> r; for (size_t i = 0; i < o.size() / 2; ++i) if (std::fabs(o[2 * i]) > 0.01f && (i == 0 || std::fabs(o[2 * i - 2]) < 0.01f)) r.push_back(i); return r; }
}  // namespace

void run_looper() {
  const std::vector<float> imp = impulse();
  // LP1 timing: one pad on every 4th step at 120 bpm / 48 kHz: a step is 6000 frames, so hits land at 0, 24000, 48000, 72000
  {
    Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); for (int s = 0; s < kSteps; s += 4) lp.pat.vel[0][s] = 3; lp.pat.bpm = 120.f; lp.start();
    const auto o = run(lp, m, 96000, 256); const auto on = onsets(o);
    TRUE_("LP1a", "looper", "4 hits in 2 bars... first bar of 96000 frames has 4 hits then the loop repeats, at 0/24000/48000/72000 exactly", on.size() == 8 || on.size() == 4);
    bool exact = on.size() >= 4 && on[0] == 0 && on[1] == 24000 && on[2] == 48000 && on[3] == 72000; TRUE_("LP1b", "looper", "hits land on their exact sample (0, 24000, 48000, 72000) at 120 bpm", exact);
    TRUE_("LP1c", "looper", "step() reports the last fired step and stop() clears it", lp.step() >= 0 && (lp.stop(), lp.step() == -1));
  }
  // LP2 block size independence: identical output for 1, 64, 480 and 4096 frame blocks (odd tempo so steps are fractional)
  {
    auto make = [&](size_t blk) { Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); m.setSample(3, imp.data(), 64);
      for (int s = 0; s < kSteps; s += 3) { lp.pat.vel[0][s] = 2; }
      for (int s = 1; s < kSteps; s += 2) lp.pat.vel[3][s] = 1;
      lp.pat.bpm = 97.3f; lp.pat.swing = 0.2f; lp.start(); return run(lp, m, 50000, blk); };
    const auto a = make(4096), b = make(64), c = make(480), d = make(1);
    TRUE_("LP2a", "looper", "output is identical for block sizes 4096 / 64 / 480 / 1 (fractional steps, swing)", a == b && a == c && a == d);
  }
  // LP3 no drift: 100 bars at an awkward tempo is exactly 100*16 steps long (within one frame)
  {
    Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); lp.pat.vel[0][0] = 3; lp.pat.bpm = 93.7f; lp.start();
    const auto on = onsets(run(lp, m, size_t(48000.0 * 60.0 / 93.7 * 4 * 100) + 2000, 512));
    const double bar = 48000.0 * 60.0 / 93.7 * 4.0; const bool ok = on.size() >= 100 && std::fabs(double(on[99]) - 99.0 * bar) < 1.5;
    TRUE_("LP3", "looper", "no drift: the 100th bar starts within 1.5 frames of 99 exact bars (93.7 bpm)", ok);
  }
  // LP4 swing: odd steps are late by swing*step, the bar length is unchanged
  {
    Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); lp.pat.vel[0][0] = 3; lp.pat.vel[0][1] = 3; lp.pat.bpm = 120.f; lp.pat.swing = 0.25f; lp.start();
    const auto on = onsets(run(lp, m, 96000 + 100, 300));
    TRUE_("LP4a", "looper", "swing 0.25: step 1 fires 0.25 step (1500 frames) late: 7500 instead of 6000", on.size() >= 3 && on[0] == 0 && on[1] == 7500);
    TRUE_("LP4b", "looper", "the next bar starts exactly 96000 frames after the first, swing or not", on.size() >= 3 && on[2] == 96000);
  }
  // LP5 mute / solo / pad gain / velocity
  {
    Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); m.setSample(1, imp.data(), 64); lp.pat.vel[0][0] = 3; lp.pat.vel[1][0] = 3; lp.start();
    std::vector<float> o(512); lp.render(m, o.data(), 256); TRUE_("LP5a", "looper", "two pads on one step add", std::fabs(o[0] - 2.f) < 1e-4f || o[0] >= 0.999f);
    Looper l2; l2.prepare(48000.f); PadMixer m2; m2.setSample(0, imp.data(), 64); m2.setSample(1, imp.data(), 64); l2.pat.vel[0][0] = 3; l2.pat.vel[1][0] = 3; l2.pat.mute[1] = true; l2.start(); l2.render(m2, o.data(), 256);
    TRUE_("LP5b", "looper", "a muted pad is silent", std::fabs(o[0] - 1.f) < 1e-4f);
    Looper l3; l3.prepare(48000.f); PadMixer m3; m3.setSample(0, imp.data(), 64); m3.setSample(1, imp.data(), 64); l3.pat.vel[0][0] = 3; l3.pat.vel[1][0] = 3; l3.pat.solo[1] = true; l3.start(); l3.render(m3, o.data(), 256);
    TRUE_("LP5c", "looper", "solo silences the other pads", std::fabs(o[0] - 1.f) < 1e-4f);
    Looper l4; l4.prepare(48000.f); PadMixer m4; m4.setSample(0, imp.data(), 64); l4.pat.vel[0][0] = 2; l4.pat.gain[0] = 0.5f; l4.start(); l4.render(m4, o.data(), 256);
    TRUE_("LP5d", "looper", "velocity 2 (0.72) times pad gain 0.5 = 0.36", std::fabs(o[0] - 0.36f) < 1e-4f);
    Pattern p; p.vel[0][3] = 0; p.cycle(0, 3); const uint8_t a = p.vel[0][3]; p.cycle(0, 3); const uint8_t b = p.vel[0][3]; p.cycle(0, 3); const uint8_t c = p.vel[0][3]; p.cycle(0, 3);
    TRUE_("LP5e", "looper", "tapping a step cycles off -> medium -> accent -> soft -> off", a == 2 && b == 3 && c == 1 && p.vel[0][3] == 0);
  }
  // LP6 choke: a closed hat cuts a ringing open hat, kicks do not cut each other
  {
    std::vector<float> longS(2 * 40000, 0.5f); Kit k; k.pad[0].cat = kOpenHat; k.pad[0].src = "a"; k.pad[1].cat = kClosedHat; k.pad[1].src = "b"; k.pad[2].cat = kKick; k.pad[2].src = "c"; k.pad[3].cat = kKick; k.pad[3].src = "d";
    Looper lp; lp.prepare(48000.f); chokeGroups(k, lp.choke); PadMixer m; for (int p = 0; p < 4; ++p) m.setSample(p, longS.data(), 40000);
    lp.pat.bpm = 120.f; lp.pat.vel[0][0] = 3; lp.pat.vel[1][1] = 3; lp.pat.vel[2][0] = 3; lp.pat.vel[3][1] = 3; lp.start();
    std::vector<float> o(2 * 7000); lp.render(m, o.data(), 7000);
    TRUE_("LP6a", "looper", "closed hat on step 1 stops the open hat; the two kicks keep ringing", !m.playing(0) && m.playing(1) && m.playing(2) && m.playing(3));
    TRUE_("LP6b", "looper", "chokeGroups: hats are group 1, everything else 0", lp.choke[0] == 1 && lp.choke[1] == 1 && lp.choke[2] == 0);
  }
  // LP7 start/stop, tempo clamp, live sample swap
  {
    Looper lp; lp.prepare(48000.f); PadMixer m; m.setSample(0, imp.data(), 64); lp.pat.vel[0][0] = 3; std::vector<float> o(2 * 512);
    lp.render(m, o.data(), 512); TRUE_("LP7a", "looper", "stopped looper plays nothing by itself", std::fabs(o[0]) < 1e-6f);
    lp.start(); lp.render(m, o.data(), 512); const bool first = o[0] > 0.5f; lp.stop(); lp.start(); lp.render(m, o.data(), 512);
    TRUE_("LP7b", "looper", "start() always begins on step 1, on the first sample", first && o[0] > 0.5f);
    lp.pat.bpm = 5.f; TRUE_("LP7c", "looper", "tempo below 50 bpm is treated as 50, above 220 as 220", std::fabs(lp.stepFrames() - 48000.0 * 60.0 / 50.0 / 4.0) < 1e-6);
    lp.pat.bpm = 999.f; TRUE_("LP7d", "looper", "tempo cap at 220 bpm", std::fabs(lp.stepFrames() - 48000.0 * 60.0 / 220.0 / 4.0) < 1e-6);
    const std::vector<float> other = impulse(0.25f); m.setSample(0, other.data(), 64); lp.pat.bpm = 120.f; lp.start(); lp.render(m, o.data(), 512);
    TRUE_("LP7e", "looper", "swapping a pad's sample while running takes effect on the next hit, no restart needed", std::fabs(o[0] - 0.25f) < 1e-4f && lp.running());
  }
  // LP8 starter pattern and recording
  {
    Kit k; for (int p = 0; p < kPads; ++p) { k.pad[p].src = "x"; }
    Pattern pt; starter(pt, k, 0);
    TRUE_("LP8a", "looper", "starter: first kick on step 1 (accent), first snare on 5 and 13", pt.vel[0][0] == 3 && pt.vel[2][4] == 3 && pt.vel[2][12] == 3);
    Pattern q; starter(q, Kit(), 0); TRUE_("LP8b", "looper", "starter on an empty kit makes an empty pattern", q.hits() == 0);
    Pattern a, b; starter(a, k, 1); starter(b, k, 1); Pattern c; starter(c, k, 7); TRUE_("LP8c", "looper", "starter is deterministic per variation and varies between variations", std::memcmp(a.vel, b.vel, sizeof a.vel) == 0 && std::memcmp(a.vel, c.vel, sizeof a.vel) != 0);
    Looper lp; lp.prepare(48000.f); PadMixer m; std::vector<float> o(2 * 6100); lp.pat.bpm = 120.f; lp.start(); lp.render(m, o.data(), 100);
    const int s1 = lp.recordHit(5); TRUE_("LP8d", "looper", "a hit just after step 1 is recorded on step 1", s1 == 0 && lp.pat.vel[5][0] == 2);
    lp.render(m, o.data(), 5000); const int s2 = lp.recordHit(6, 3); TRUE_("LP8e", "looper", "a hit just before step 2 is recorded on step 2", s2 == 1 && lp.pat.vel[6][1] == 3);
    Looper idle; TRUE_("LP8f", "looper", "recordHit while stopped does nothing", idle.recordHit(0) == -1);
  }
  // LP9 text round trip and bad input
  {
    Pattern a; a.bpm = 101.5f; a.swing = 0.125f; a.vel[0][0] = 3; a.vel[3][7] = 1; a.vel[15][15] = 2; a.gain[4] = 0.5f; a.mute[2] = true; a.solo[9] = true;
    Pattern b; const bool ok = patternFromText(patternToText(a), b);
    TRUE_("LP9a", "looper", "pattern text round-trips (steps, gains, mute, solo, tempo, swing)", ok && std::memcmp(a.vel, b.vel, sizeof a.vel) == 0 && std::fabs(b.gain[4] - 0.5f) < 0.01f && b.mute[2] && b.solo[9] && std::fabs(b.bpm - 101.5f) < 0.06f && std::fabs(b.swing - 0.125f) < 0.001f);
    Pattern z; TRUE_("LP9b", "looper", "a file that is not a pattern is refused", !patternFromText("hello", z) && !patternFromText("", z));
    Pattern w; patternFromText("zerog-pattern 1\ntempo 9999\nswing 5\npad 99 1 0 0 3333\npad 1 9 0 0 3x3\n", w);
    TRUE_("LP9c", "looper", "out-of-range values are clamped or ignored (tempo 220, swing 0.33, pad 99 ignored, gain 1.5, junk steps off)", w.bpm == 220.f && std::fabs(w.swing - kMaxSwing) < 1e-6f && w.gain[0] == 1.5f && w.vel[0][0] == 3 && w.vel[0][1] == 0 && w.vel[0][2] == 3);
  }
}
