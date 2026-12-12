// Tests for include/zerog/thirdoct.h: TO1-TO13.
#include <cmath>
#include <vector>
#include "harness.h"
#include "zerog/thirdoct.h"
#include "thirdoct_ref.h"
using namespace zerog;

static std::vector<float> sine(double sr, double f, double dbfs, double secs, double phase = 0.0) {
  std::vector<float> x(size_t(sr * secs)); const double a = std::pow(10.0, dbfs / 20.0);
  for (size_t i = 0; i < x.size(); ++i) { x[i] = float(a * std::sin(2.0 * 3.14159265358979323846 * f * double(i) / sr + phase)); }
  return x;
}
static uint32_t gs = 12345u;
static float rnd() { gs ^= gs << 13; gs ^= gs >> 17; gs ^= gs << 5; return float(gs >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }

void run_summer_third() {
  const double sr = 48000.0;
  // TO1 a sine at each band centre reads highest in that band and well above bands two away
  {
    bool ok = true; double worstMargin = 1e9, worstAll = 1e9;
    for (int b = 2; b < third::kBands - 2; ++b) {
      third::Analyzer a; a.prepare(sr); if (!a.bandActive(b)) continue;
      auto x = sine(sr, third::centre(b), -20.0, 3.0); a.feed(x.data(), x.data(), x.size()); float db[third::kBands]; a.read(db);
      int top = 0; for (int k = 1; k < third::kBands; ++k) if (db[k] > db[top]) top = k;
      ok = ok && top == b;
      const double m = double(db[b] - std::max(db[b - 2], db[std::min(b + 2, third::kBands - 1)]));
      worstAll = std::min(worstAll, m);
      if (third::centre(b) <= 10000.0) worstMargin = std::min(worstMargin, m);
    }
    TRUE_("TO1a", "summer_third", "a sine at each band centre peaks in that band", ok);
    MIN_("TO1b", "summer_third", "centre band is at least 20 dB above the bands two steps away (bands up to 10 kHz at 48 kHz)", worstMargin, 20.0, "dB");
    // Above 10 kHz the bilinear transform squeezes the upper skirt toward Nyquist, so the margin shrinks (measured about 17 dB at 12.6 kHz).
    MIN_("TO1c", "summer_third", "centre band is at least 15 dB above the bands two steps away (all bands, warp near Nyquist allowed)", worstAll, 15.0, "dB");
  }
  // TO2 level reads the sine's RMS at the band centre (-20 dBFS peak = -23.01 dBFS RMS)
  {
    double worst = 0;
    for (int b = 3; b < 28; b += 3) {
      third::Analyzer a; a.prepare(sr); auto x = sine(sr, third::centre(b), -20.0, 4.0); a.feed(x.data(), x.data(), x.size()); float db[third::kBands]; a.read(db);
      worst = std::max(worst, std::fabs(double(db[b]) - (-20.0 - 3.0103)));
    }
    MAX_("TO2", "summer_third", "sine at a band centre reads its RMS level within 1 dB (worst of 9 bands)", worst, 1.0, "dB");
  }
  // TO3 white noise slopes up 3 dB per octave (equal energy per Hz)
  {
    third::Analyzer a; a.prepare(sr); std::vector<float> n(size_t(sr * 0.5)); double acc[third::kBands] = {}; int reads = 0;
    for (int blk = 0; blk < 40; ++blk) { for (auto& v : n) v = 0.3f * rnd(); a.feed(n.data(), n.data(), n.size()); if (blk >= 10) { float db[third::kBands]; a.read(db); for (int b = 0; b < third::kBands; ++b) acc[b] += std::pow(10.0, db[b] / 10.0); ++reads; } }
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
    for (int b = 7; b <= 26; ++b) { const double x = std::log2(third::centre(b)), y = 10.0 * std::log10(acc[b] / reads); sx += x; sy += y; sxx += x * x; sxy += x * y; ++cnt; }
    const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
    NEAR_("TO3", "summer_third", "white noise: fitted slope across 100 Hz..10 kHz is +3 dB per octave", slope, 3.0103, 0.5, "dB/oct");
  }
  // TO4 silence reads the floor, no NaN; and silence after noise decays to the floor
  {
    third::Analyzer a; a.prepare(sr); std::vector<float> z(size_t(sr), 0.f); a.feed(z.data(), z.data(), z.size()); float db[third::kBands]; a.read(db);
    bool ok = true; for (int b = 0; b < third::kBands; ++b) ok = ok && db[b] <= -119.9f && db[b] == db[b];
    std::vector<float> n(size_t(sr * 0.5)); for (auto& v : n) v = 0.5f * rnd(); a.feed(n.data(), n.data(), n.size());
    for (int k = 0; k < 12; ++k) a.feed(z.data(), z.data(), z.size());
    a.read(db); bool decayed = true; for (int b = 0; b < third::kBands; ++b) decayed = decayed && db[b] <= -119.9f;
    TRUE_("TO4a", "summer_third", "silence reads the -120 dB floor, never NaN", ok);
    TRUE_("TO4b", "summer_third", "12 s of silence after noise returns every band to the floor (no denormal tail)", decayed);
  }
  // TO5 same readings at 44.1 and 96 kHz (bands below the 44.1 kHz limit)
  {
    double worst = 0;
    for (int b : {5, 12, 20, 26}) {
      float v[3]; const double rates[3] = {44100.0, 48000.0, 96000.0};
      for (int k = 0; k < 3; ++k) { third::Analyzer a; a.prepare(rates[k]); auto x = sine(rates[k], third::centre(b), -20.0, 4.0); a.feed(x.data(), x.data(), x.size()); float db[third::kBands]; a.read(db); v[k] = db[b]; }
      worst = std::max(worst, double(std::max({v[0], v[1], v[2]}) - std::min({v[0], v[1], v[2]})));
    }
    MAX_("TO5", "summer_third", "same sine reads the same at 44.1, 48 and 96 kHz (worst spread over 4 bands)", worst, 1.0, "dB");
  }
  // TO6 NaN/Inf do not poison later readings
  {
    third::Analyzer a; a.prepare(sr); auto x = sine(sr, 1000.0, -20.0, 1.0); x[100] = NAN; x[200] = INFINITY; a.feed(x.data(), x.data(), x.size());
    auto y = sine(sr, 1000.0, -20.0, 4.0); a.feed(y.data(), y.data(), y.size()); float db[third::kBands]; a.read(db);
    bool ok = true; for (int b = 0; b < third::kBands; ++b) ok = ok && db[b] == db[b] && std::isfinite(db[b]);
    NEAR_("TO6", "summer_third", "after NaN and Inf in the input, a 1 kHz band still reads the right level", db[17], -20.0 - 3.0103, 1.0, "dB");
    TRUE_("TO6b", "summer_third", "all bands finite after NaN and Inf", ok);
  }
  // TO7 documented limitation: the default mono sum cancels out-of-phase content, perChannel keeps it
  {
    auto l = sine(sr, 1000.0, -20.0, 3.0), r = sine(sr, 1000.0, -20.0, 3.0, 3.14159265358979323846);
    third::Analyzer m; m.prepare(sr, false); m.feed(l.data(), r.data(), l.size()); float dm[third::kBands]; m.read(dm);
    third::Analyzer c; c.prepare(sr, true); c.feed(l.data(), r.data(), l.size()); float dc[third::kBands]; c.read(dc);
    TRUE_("TO7", "summer_third", "mono-sum mode cancels an out-of-phase sine; per-channel mode reads it", dm[17] < -100.0f && std::fabs(dc[17] - (-23.0103f)) < 1.0f);
  }
  // TO8 peak hold holds then falls
  {
    third::Analyzer a; a.prepare(sr); auto x = sine(sr, 1000.0, -10.0, 1.0); a.feed(x.data(), x.data(), x.size()); float h0[third::kBands]; a.readHold(h0);
    std::vector<float> z(size_t(sr), 0.f); a.feed(z.data(), z.data(), size_t(sr * 0.5)); float h1[third::kBands]; a.readHold(h1);
    for (int k = 0; k < 4; ++k) { a.feed(z.data(), z.data(), size_t(sr)); } float h2[third::kBands], now[third::kBands]; a.readHold(h2); a.read(now);
    TRUE_("TO8", "summer_third", "hold stays 0.5 s after the signal ends, then falls below it; the live reading is already lower", std::fabs(h1[17] - h0[17]) < 0.01f && h2[17] < h0[17] - 6.f && now[17] < h2[17]);
  }

  // TO9 the multirate analyser reads like the original direct bank (kept in tests/thirdoct_ref.h): sines at every band centre and pink-ish noise
  {
    double worstSine = 0, worstNoise = 0;
    for (int b = 0; b < third::kBands; ++b) {
      third::Analyzer a; a.prepare(sr); third_ref::Analyzer r; r.prepare(sr); if (!a.bandActive(b)) continue;
      auto x = sine(sr, third::centre(b), -20.0, 4.0); a.feed(x.data(), x.data(), x.size()); r.feed(x.data(), x.data(), x.size());
      float da[third::kBands], dr[third::kBands]; a.read(da); r.read(dr); worstSine = std::max(worstSine, std::fabs(double(da[b] - dr[b])));
    }
    third::Analyzer a; a.prepare(sr); third_ref::Analyzer r; r.prepare(sr); std::vector<float> n(size_t(sr * 0.5)); double sa[third::kBands] = {}, sr2[third::kBands] = {}; int reads = 0;
    for (int blk = 0; blk < 24; ++blk) { for (auto& v : n) v = 0.3f * rnd(); a.feed(n.data(), n.data(), n.size()); r.feed(n.data(), n.data(), n.size()); if (blk >= 8) { float da[third::kBands], dr[third::kBands]; a.read(da); r.read(dr); for (int b = 0; b < third::kBands; ++b) { sa[b] += std::pow(10.0, da[b] / 10.0); sr2[b] += std::pow(10.0, dr[b] / 10.0); } ++reads; } }
    for (int b = 0; b < third::kBands; ++b) if (a.bandActive(b)) worstNoise = std::max(worstNoise, std::fabs(10.0 * std::log10(sa[b] / sr2[b])));
    MAX_("TO9a", "summer_third", "centre-frequency sine: multirate reading matches the direct bank within 0.5 dB (worst of 31 bands)", worstSine, 0.5, "dB");
    MAX_("TO9b", "summer_third", "white noise averaged over 8 s: multirate matches the direct bank within 0.5 dB in every band", worstNoise, 0.5, "dB");
  }
  // TO10 alias rejection: a loud tone near Nyquist must not leave a ghost in the low bands that are analysed at a lower rate
  {
    double worst = -200.0;
    for (double f : {20000.0, 18500.0, 17000.0, 15000.0}) {
      third::Analyzer a; a.prepare(sr); auto x = sine(sr, f, -6.0, 3.0); a.feed(x.data(), x.data(), x.size()); float db[third::kBands]; a.read(db);
      int own = 0; for (int b = 1; b < third::kBands; ++b) if (std::fabs(std::log(third::centre(b) / f)) < std::fabs(std::log(third::centre(own) / f))) own = b;
      for (int b = 0; b < third::kBands; ++b) if (std::abs(b - own) >= 3 && a.stageOf(b) >= 1) worst = std::max(worst, double(db[b]) - double(db[own]));   // stage 0 bands are the same filters as the direct bank (skirt leakage near Nyquist, see TO1c)
    }
    MAX_("TO10", "summer_third", "a loud 15-20 kHz tone leaves no alias ghost: every decimated-stage band 3+ steps away reads at least 55 dB below the tone's own band", worst, -55.0, "dB");
  }
  // TO11 feeding in odd-sized pieces gives the same readings as one big feed (decimator phase and history carry across calls)
  {
    third::Analyzer a, c; a.prepare(sr); c.prepare(sr); std::vector<float> x(size_t(sr * 3.0)); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.2f * rnd() + 0.2f * float(std::sin(2.0 * 3.14159265358979323846 * 440.0 * double(i) / sr));
    a.feed(x.data(), x.data(), x.size()); const size_t piece[5] = {1, 7, 255, 300, 1031}; size_t pos = 0; int k = 0;
    while (pos < x.size()) { const size_t m = std::min(piece[k++ % 5], x.size() - pos); c.feed(x.data() + pos, x.data() + pos, m); pos += m; }
    float da[third::kBands], dc[third::kBands]; a.read(da); c.read(dc); double worst = 0; for (int b = 0; b < third::kBands; ++b) worst = std::max(worst, std::fabs(double(da[b] - dc[b])));
    MAX_("TO11", "summer_third", "odd-sized feeds (1, 7, 255, 300, 1031 samples) read the same as one feed, within 0.05 dB", worst, 0.05, "dB");
  }
  // TO12 cost: filter work per second is under 40% of a 31-band full-rate bank (62 x sr), mono and per-channel
  {
    third::Analyzer a; a.prepare(sr); third::Analyzer p; p.prepare(sr, true); const double full = 62.0 * sr;
    MAX_("TO12a", "summer_third", "mono-sum filter work is under 40% of a 31-band full-rate bank", a.workPerSecond() / full, 0.40, "ratio");
    MAX_("TO12b", "summer_third", "per-channel work is exactly twice the mono work", std::fabs(p.workPerSecond() - 2.0 * a.workPerSecond()) / full, 1e-9, "ratio");
  }
  // TO13 band assignment: top bands full rate, deeper octaves at half rate each, every active band assigned, lowest band at least 7 halvings down
  {
    third::Analyzer a; a.prepare(sr); bool ok = true; for (int b = 0; b < third::kBands; ++b) ok = ok && a.stageOf(b) >= 0 && (b == third::kBands - 1 || a.stageOf(b) >= a.stageOf(b + 1));
    TRUE_("TO13a", "summer_third", "stage index never rises with frequency and every band at 48 kHz is assigned", ok);
    TRUE_("TO13b", "summer_third", "bands 25..30 run at full rate, the 20 Hz band at 1/256 rate", a.stageOf(30) == 0 && a.stageOf(25) == 0 && a.stageOf(0) == 8);
  }
}
