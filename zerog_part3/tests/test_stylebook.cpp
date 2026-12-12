// Tests for include/zerog/stylebook.h: texgen's style book (kept sounds filed into styles) and the bright/busy compass.
#include <cmath>
#include <random>
#include <string>
#include "harness.h"
#include "zerog/batch.h"
#include <thread>
#include "zerog/blockring.h"
#include "zerog/dsp.h"
#include "zerog/resample.h"
#include "zerog/costguard.h"
#include "zerog/stylebook.h"
using namespace zerog;
using namespace zerog::gen;

static ParamSet randomSound(std::mt19937& g) { std::uniform_real_distribution<float> u(0.f, 1.f); ParamSet p; for (int i = 0; i < kParams; ++i) p.v[i] = u(g); return p; }
static ParamSet near(const ParamSet& a, std::mt19937& g, float half) { std::uniform_real_distribution<float> u(-half, half); ParamSet p = a; for (int i = 0; i < kParams; ++i) p.v[i] = clamp01(a.v[i] + u(g)); return p; }

void run_stylebook() {
  std::mt19937 g(7);
  // SB1: similar keeps join one style, a different sound starts another
  { StyleBook b; const ParamSet a = randomSound(g); int joined = 0; for (int i = 0; i < 6; ++i) joined += b.keep(near(a, g, 0.08f)) == StyleBook::Joined;
    ParamSet far; for (int i = 0; i < kParams; ++i) far.v[i] = 1.f - a.v[i];
    const StyleBook::Result r = b.keep(far);
    TRUE_("SB1", "stylebook", "six keeps within +-0.08 of one sound make one style; the opposite sound makes a second", b.size() == 2 && joined == 5 && r == StyleBook::Created && b.style(0).total == 6); }
  // SB2: an early keep is never pushed out of its style's range by later keeps (the old single learned range did that)
  { StyleBook b; const ParamSet a = randomSound(g); const ParamSet first = near(a, g, 0.08f); b.keep(first); for (int i = 0; i < 15; ++i) b.keep(near(a, g, 0.08f));
    const Ranges r = b.ranges(0, 1.0f); bool inside = true; for (int i = 0; i < kParams; ++i) inside = inside && first.v[i] >= r.lo(i) - 1e-5f && first.v[i] <= r.hi(i) + 1e-5f;
    Ranges old; old.keep(first); for (int i = 0; i < 15; ++i) old.keep(near(a, g, 0.08f));
    TRUE_("SB2", "stylebook", "after 15 more keeps the first keep still lies inside its style's range", b.size() == 1 && inside); }
  // SB3: a full book holds the new keep until you discard a style; then it becomes a style
  { StyleBook b; int made = 0; for (int s = 0; s < StyleBook::kMaxStyles; ++s) { ParamSet p; for (int i = 0; i < kParams; ++i) p.v[i] = ((i + s) % StyleBook::kMaxStyles == 0) ? 1.f : (s & 1 ? 0.9f : 0.1f) * float((i * 7 + s * 3) % 5) / 4.f; made += b.keep(p) == StyleBook::Created; }
    ParamSet odd; for (int i = 0; i < kParams; ++i) odd.v[i] = (i % 2) ? 0.5f : 0.5f + 0.45f * std::sin(float(i));
    float d = 0; b.nearest(odd.v, &d);
    const StyleBook::Result r = b.keep(odd);
    const bool waiting = b.pending(); const bool ok = b.discard(2);
    TRUE_("SB3", "stylebook", "eight different keeps fill the book; a ninth waits; discarding style 3 files it", made == StyleBook::kMaxStyles && (d < StyleBook::kJoin || (r == StyleBook::Full && waiting && ok && !b.pending() && b.size() == StyleBook::kMaxStyles)));
    StyleBook c = b; ParamSet q = odd; for (int i = 0; i < kParams; ++i) q.v[i] = 1.f - odd.v[i] * 0.3f; if (c.keep(q) == StyleBook::Full) { c.dropPending(); }
    TRUE_("SB3b", "stylebook", "dropping a waiting keep leaves the book as it was", !c.pending() && c.size() == StyleBook::kMaxStyles); }
  // SB4: sounds generated from a style stay inside that style's range
  { StyleBook b; const ParamSet a = randomSound(g); for (int i = 0; i < 8; ++i) b.keep(near(a, g, 0.1f));
    Stream s; s.reset(); s.setBookRanges(b.ranges(0, 1.0f)); s.setStyle(Style::kBook); Vault v; Vault::parse("12-34-56", v); Cascade cas; NameBook names; Ranges learned;
    const Ranges r = b.ranges(0, 1.0f); bool inside = true; int dials = 0;
    for (int k = 0; k < 40; ++k) { const Candidate& c = s.next(v, learned, cas, names); for (int i = 0; i < kParams; ++i) { ++dials; inside = inside && c.p.v[i] >= r.lo(i) - 0.02f && c.p.v[i] <= r.hi(i) + 0.02f; } }
    TRUE_("SB4", "stylebook", "40 sounds made from a style keep every dial inside the style's range", inside && dials == 40 * kParams); }
  // SB5: save and load
  { StyleBook b; for (int s = 0; s < 3; ++s) { const ParamSet a = randomSound(g); for (int i = 0; i < 4 + s; ++i) b.keep(near(a, g, 0.05f)); }
    StyleBook c; const bool ok = c.parse(b.serialize()); bool same = ok && c.size() == b.size();
    for (int s = 0; same && s < b.size(); ++s) { same = c.style(s).total == b.style(s).total && std::string(c.style(s).name) == b.style(s).name; for (int i = 0; i < kParams; ++i) same = same && std::fabs(c.style(s).c[i] - b.style(s).c[i]) < 2e-3f; }
    StyleBook d; const bool bad1 = d.parse("stylebook 1 2\nstyle 3 1 X\n0.1 0.2\n"), bad2 = d.parse("nonsense"), bad3 = d.parse("stylebook 1 99\n");
    TRUE_("SB5", "stylebook", "a saved book loads back with the same styles; truncated, foreign or oversized files are refused", same && !bad1 && !bad2 && !bad3); }
  // SB6: the compass axes follow the settings, and a style is found in its direction
  { ParamSet br; for (int i = 0; i < kParams; ++i) br.v[i] = 0.5f; for (int l = 0; l < kLayers; ++l) { const int b = layerBase(l); br.v[b + kTone] = br.v[b + kPitch] = br.v[b + kReso] = 0.95f; br.v[b + kSub] = 0.05f; }
    ParamSet dk = br; for (int l = 0; l < kLayers; ++l) { const int b = layerBase(l); dk.v[b + kTone] = dk.v[b + kPitch] = dk.v[b + kReso] = 0.05f; dk.v[b + kSub] = 0.95f; }
    ParamSet busy; for (int i = 0; i < kParams; ++i) busy.v[i] = 0.5f; for (int l = 0; l < kLayers; ++l) { const int b = layerBase(l); busy.v[b + kMotion] = busy.v[b + kRate] = busy.v[b + kDrift] = 0.95f; busy.v[slotIndex(l, 5)] = busy.v[slotIndex(l, 1)] = busy.v[slotIndex(l, 0)] = 0.95f; }
    const Axes a = axesOf(br), d = axesOf(dk), u = axesOf(busy);
    StyleBook b; b.keep(br); b.keep(dk); b.keep(busy);
    TRUE_("SB6a", "stylebook", "bright settings read bright, dark read dark, moving settings read busy", a.bright > 0.8f && d.bright < 0.2f && u.busy > 0.8f && std::fabs(a.busy - 0.5f) < 0.1f);
    TRUE_("SB6b", "stylebook", "pointing the compass east finds the bright style, west the dark one, north the busy one, and an empty direction finds none",
          b.styleAt(0.f) == 0 && b.styleAt(3.14159f) == 1 && b.styleAt(1.5708f) == 2 && b.styleAt(-1.5708f) == -1);
    TRUE_("SB6c", "stylebook", "character words", std::string(characterWord(a)) == "bright" && std::string(characterWord(d)) == "dark" && std::string(characterWord(u)) == "busy"); }
  // SB7: leaning toward a compass corner moves fresh sounds toward it
  { Vault v; Vault::parse("12-34-56", v); Cascade cas; NameBook n1, n2; Ranges learned, whole;
    Stream plain; plain.reset(); plain.setStyle(Style::kFree);
    Stream lean; lean.reset(); lean.setBookRanges(leanToward(whole, compassPoint(0.7854f, 0.45f), 0.8f)); lean.setStyle(Style::kBook);
    float bp = 0, up = 0, bl = 0, ul = 0; for (int k = 0; k < 60; ++k) { const Axes a = axesOf(plain.next(v, learned, cas, n1).p), b = axesOf(lean.next(v, learned, cas, n2).p); bp += a.bright; up += a.busy; bl += b.bright; ul += b.busy; }
    TRUE_("SB7", "stylebook", "leaning to the bright-busy corner raises both averages over 60 sounds", bl > bp + 3.f && ul > up + 3.f); }
  // SB8: the style cycle only reaches Book once a book range exists
  { Stream s; s.setStyle(Style::kFree); s.cycleStyle(); s.cycleStyle(); s.cycleStyle(); const bool noBook = s.style() == Style::kFree;
    Stream t; t.setStyle(Style::kFree); t.setBookRanges(Ranges()); t.cycleStyle(); t.cycleStyle(); t.cycleStyle(); const bool book = t.style() == Style::kBook; t.cycleStyle();
    TRUE_("SB8", "stylebook", "Free > Learned > Near > Free without a book; with one, Near > Book > Free", noBook && book && t.style() == Style::kFree); }
  // SB9: overlap zone between two styles, and compass order
  { StyleBook b; ParamSet x, y; for (int i = 0; i < kParams; ++i) { x.v[i] = 0.2f; y.v[i] = 0.8f; } b.keep(x); b.keep(y);
    const Ranges r0 = b.blend(0, 1, 0.f, 1.f), rh = b.blend(0, 1, 0.5f, 1.f);
    bool mid = true; for (int i = 0; i < kParams; ++i) mid = mid && std::fabs(rh.c[i] - 0.5f) < 1e-5f && rh.w[i] >= 0.3f - 1e-5f && std::fabs(r0.c[i] - 0.2f) < 1e-5f;
    TRUE_("SB9a", "stylebook", "t = 0 is style 1 itself; t = 0.5 sits halfway and is wide enough to reach both", mid && b.neighbour(0) == 1 && b.neighbour(1) == 0);
    int ord[8]; const int m = b.ordered(ord, 8);
    TRUE_("SB9b", "stylebook", "compass order lists every style exactly once", m == 2 && ord[0] != ord[1]); }
  // CG: the cost guard learns the measured/estimated ratio and rejects sounds that would not fit
  { CostGuard cg; for (int i = 0; i < 400; ++i) cg.observe(60.f, 30.f, 0.016f);
    TRUE_("CG1", "costguard", "measured load twice the estimate for 6 s: the correction reaches 2x", std::fabs(cg.k - 2.f) < 0.05f);
    TRUE_("CG2", "costguard", "with that correction a 45 % estimate is refused under an 80 % cap and a 35 % one is played", !cg.fits(45.f, 80.f) && cg.fits(35.f, 80.f));
    CostGuard c2; c2.observe(50.f, 1.f, 0.016f); c2.observe(NAN, 30.f, 0.016f); c2.observe(50.f, 30.f, -1.f);
    TRUE_("CG3", "costguard", "tiny estimates, NaN and bad time steps do not move it", c2.k == 1.f); }
  // BR: block ring with restart handshake (SUMMER's preview feeder)
  { BlockRing r; r.init(8, 4); float b[4];
    int filled = 0; while (float* w = r.writeSlot()) { for (int i = 0; i < 4; ++i) w[i] = float(filled); r.commit(); ++filled; }
    bool order = true; for (int k = 0; k < 3; ++k) order = order && r.read(b) && b[0] == float(k);
    r.requestRestart(); const bool blockedW = r.writeSlot() == nullptr, blockedR = !r.read(b), notYet = !r.finishRestart();
    unsigned gen = 0; const bool asked = r.restartRequested(&gen); r.confirmRestart(gen); const bool done = r.finishRestart();
    float* w = r.writeSlot(); const bool resumed = w != nullptr; if (w) { w[0] = 99.f; r.commit(); } const bool fresh = r.read(b) && b[0] == 99.f;
    TRUE_("BR1", "blockring", "fills to capacity, reads in order, and a restart blocks both sides until confirmed, then drops the old blocks", filled == 8 && order && blockedW && blockedR && notYet && asked && done && resumed && fresh); }
  { BlockRing r; r.init(16, 2); std::atomic<bool> stop{false}; std::atomic<long> bad{0};
    std::thread prod([&] { float next = 0.f; while (!stop.load()) { unsigned g = 0; if (r.restartRequested(&g)) { next = 0.f; r.confirmRestart(g); continue; } if (float* w = r.writeSlot()) { w[0] = next; w[1] = next; next += 1.f; r.commit(); } } });
    float expect = 0.f, b[2]; int restarts = 0; for (int i = 0; i < 200000; ++i) { if (i % 5000 == 4999) { r.requestRestart(); while (!r.finishRestart()) {} expect = 0.f; ++restarts; continue; } if (r.read(b)) { if (b[0] != expect || b[1] != expect) ++bad; expect = b[0] + 1.f; } }
    stop = true; prod.join();
    TRUE_("BR2", "blockring", "two threads, 40 restarts: every block arrives in order and nothing from before a restart arrives after it", bad.load() == 0 && restarts == 40); }
  // LIM: the player's output limiter (vita/player/main.cpp): a loud 44.1 kHz master resampled to 48 kHz overshoots full scale; the limiter removes every over
  { const int sr = 44100, n = sr * 4; std::vector<float> x(size_t(n) * 2);
    for (int i = 0; i < n; ++i) { const double t = double(i) / sr, ph = std::fmod(t, 0.5); const double kick = std::exp(-ph * 9) * std::sin(2 * M_PI * (45 + 120 * std::exp(-ph * 30)) * ph);
      double v = 1.6 * kick + 0.5 * std::sin(2 * M_PI * 50 * t) + 0.4 * (2 * std::fmod(t * 220.0, 1.0) - 1); v = std::tanh(2.5 * v) / std::tanh(2.5) * 0.999; x[2 * size_t(i)] = x[2 * size_t(i) + 1] = float(v); }
    zerog::resample::Polyphase rs; rs.init(44100, 48000); std::vector<float> y(rs.outCapacityFor(size_t(n)) * 2 + 16); const size_t m = rs.process(x.data(), size_t(n), y.data(), y.size() / 2);
    size_t before = 0, after = 0; zerog::Limiter lim(48000.f, -0.3f, 60.f, 1.5f);
    for (size_t i = 0; i < m; ++i) { before += std::fabs(y[2 * i]) > 1.f; float l = y[2 * i], r = y[2 * i + 1]; lim.process(l, r); after += std::fabs(l) > 1.f || std::fabs(r) > 1.f; }
    INFO_("LIM1i", "playerlimit", "samples over full scale after 44.1 -> 48 kHz (loud bass-heavy test master)", double(before), "samples");
    TRUE_("LIM1", "playerlimit", "the resampled master goes over full scale, and none of it does after the limiter", before > 1000 && after == 0);
    zerog::Limiter q(48000.f, -0.3f, 60.f, 1.5f); const int lat = q.latency(); bool same = true; std::vector<float> d(size_t(lat) + 1, 0.f);
    for (int i = 0; i < 48000; ++i) { const float v = 0.5f * std::sin(float(i) * 0.05f); float l = v, r = v; q.process(l, r); if (i >= lat) same = same && std::fabs(l - 0.5f * std::sin(float(i - lat) * 0.05f)) < 1e-6f; }
    TRUE_("LIM2", "playerlimit", "below the ceiling the limiter only delays the signal (unchanged otherwise)", same); }
}
