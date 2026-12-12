// 1/3-octave analyzer for ZERO-G SUMMER's Meters page: 31 bands, centres 1000 * 10^(k/10) for k = -17..13 (about 20 Hz .. 20 kHz).
// Each band is two cascaded RBJ band-pass biquads (0 dB at centre, one-third-octave wide). The reading is the smoothed mean square of the
// band (125 ms one-pole) in dBFS RMS, so a full-scale sine reads -3.01 dB at its band centre. Display only: it never changes audio.
// Multirate: bands are grouped by octave and each group runs at half the sample rate of the group above it, behind a 19-tap half-band FIR
// decimator (flat within 0.01 dB up to 0.12 x its input rate, at least 65 dB of alias rejection above 0.38 x). Stage 0 (full rate) carries
// the top 6 bands (about 6.3-20 kHz), every deeper stage 3 bands. About 3x fewer filter operations than 31 full-rate bands (see
// workPerSecond()), in float (single precision is safe: every band sits at 0.1-0.21 of its stage rate, except the top three at stage 0).
// Default analyses the mono sum (L+R)/2 to save CPU (out-of-phase content cancels, by design); perChannel analyses both.
// Bands whose upper edge is above the Nyquist frequency are not analysed and read -120. No allocation after construction.
// Platform-free; tests: tests/test_summer_third.cpp. About 30 KB of state: keep one instance static, not on a small thread stack.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace zerog {
namespace third {

constexpr int kBands = 31;
constexpr float kFloorDb = -120.0f;
inline double centre(int band) { return 1000.0 * std::pow(10.0, double(band - 17) / 10.0); }

class Analyzer {
 public:
  static constexpr int kStages = 12;     // stage j runs at sr / 2^j
  static constexpr int kHalf = 9;        // half-band FIR half length: 2*kHalf+1 = 19 taps (10 of them nonzero)
  static constexpr size_t kChunk = 256;  // samples processed per inner block

  void prepare(double sr, bool perChannel = false) {
    sr_ = sr > 8000.0 ? sr : 48000.0; per_ = perChannel;
    const double w = 3.14159265358979323846;
    top_ = 0; for (int j = 0; j < kStages; ++j) nb_[j] = 0;
    for (int b = 0; b < kBands; ++b) {
      const double fc = centre(b); active_[b] = fc * std::pow(2.0, 1.0 / 6.0) < 0.5 * sr_; stage_[b] = -1;
      if (!active_[b]) continue;
      int j = 0; while (j + 1 < kStages && fc * double(1 << (j + 1)) / sr_ <= 0.2105) ++j;   // deepest stage that keeps the band at or below 0.21 of its rate
      stage_[b] = j; slot_[j][nb_[j]++] = b; top_ = std::max(top_, j);
      const double srj = sr_ / double(1 << j), w0 = 2.0 * w * fc / srj, s = std::sin(w0);
      const double bwOct = 1.0 / 3.0, q = 1.0 / (2.0 * std::sinh(0.34657359027997264 * bwOct * w0 / (s > 1e-9 ? s : 1e-9)));
      const double alpha = s / (2.0 * q), a0 = 1.0 + alpha;
      Bq& c = coef_[b]; c.b0 = float(alpha / a0); c.b2 = float(-alpha / a0); c.a1 = float(-2.0 * std::cos(w0) / a0); c.a2 = float((1.0 - alpha) / a0);
      smooth_[b] = 1.0 - std::exp(-1.0 / (0.125 * srj));
    }
    // half-band low-pass, Kaiser window (beta 6): h[k] = sin(pi k / 2) / (pi k) for odd k, 0.5 at k = 0, zero at even k
    double h[kHalf + 1], sum = 0.0; const double beta = 6.0, i0b = bessel0(beta);
    for (int k = 0; k <= kHalf; ++k) {
      const double ideal = k == 0 ? 0.5 : std::sin(w * double(k) * 0.5) / (w * double(k));
      h[k] = ideal * bessel0(beta * std::sqrt(1.0 - double(k) * double(k) / (double(kHalf) * double(kHalf)))) / i0b; sum += k == 0 ? h[k] : 2.0 * h[k];
    }
    for (int k = 0; k <= kHalf; ++k) tap_[k] = float(h[k] / sum);
    reset();
  }
  void reset() {
    for (int b = 0; b < kBands; ++b) { hold_[b] = 0.0; holdAge_[b] = 0.0; for (int c = 0; c < 2; ++c) { ms_[b][c] = 0.0; st_[b][c][0][0] = st_[b][c][0][1] = st_[b][c][1][0] = st_[b][c][1][1] = 0.f; } }
    for (int j = 0; j < kStages; ++j) for (int c = 0; c < 2; ++c) { std::memset(buf_[j][c], 0, sizeof buf_[j][c]); phase_[j][c] = 0; }
    elapsed_ = 0.0;
  }
  void feed(const float* l, const float* r, size_t n) {
    if (sr_ == 0.0) prepare(48000.0);
    const int chans = per_ ? 2 : 1;
    for (size_t off = 0; off < n; off += kChunk) {
      const size_t m = std::min(kChunk, n - off);
      for (int c = 0; c < chans; ++c) {
        float* in0 = buf_[0][c] + kPad;
        for (size_t i = 0; i < m; ++i) {
          double x0 = l ? double(l[off + i]) : 0.0, x1 = r ? double(r[off + i]) : 0.0;
          if (!(x0 == x0) || std::fabs(x0) > 1e6) x0 = 0.0;
          if (!(x1 == x1) || std::fabs(x1) > 1e6) x1 = 0.0;
          in0[i] = float(per_ ? (c == 0 ? x0 : x1) : 0.5 * (x0 + x1));
        }
        size_t cnt = m;
        for (int j = 0; j <= top_; ++j) {
          float* in = buf_[j][c] + kPad;
          for (int s = 0; s < nb_[j]; ++s) runBand(slot_[j][s], c, in, cnt);
          if (j < top_) cnt = decimate(j, c, cnt);
        }
      }
    }
    elapsed_ += double(n) / sr_;
    updateHold(double(n) / sr_);
  }
  // dbOut[kBands]: smoothed band level in dBFS RMS (-120 floor).
  void read(float* dbOut) const { for (int b = 0; b < kBands; ++b) dbOut[b] = toDb(level(b)); }
  // Peak-hold of the smoothed levels: holds 1 s, then falls 15 dB per second.
  void readHold(float* dbOut) const { for (int b = 0; b < kBands; ++b) dbOut[b] = toDb(hold_[b]); }
  bool bandActive(int b) const { return b >= 0 && b < kBands && active_[b]; }
  // Filter work per second of audio (one biquad section or one FIR multiply-add each), for cost checks. A bank of 31 full-rate bands is 62 * sr.
  double workPerSecond() const {
    double w = 0.0; const int chans = per_ ? 2 : 1;
    for (int j = 0; j <= top_; ++j) { const double rate = sr_ / double(1 << j); w += double(nb_[j]) * 2.0 * rate; if (j < top_) w += rate * 0.5 * double(1 + (kHalf + 1) / 2); }
    return w * double(chans);
  }
  int stageOf(int b) const { return b >= 0 && b < kBands ? stage_[b] : -1; }
 private:
  struct Bq { float b0 = 0, b2 = 0, a1 = 0, a2 = 0; };   // b1 is always 0 for a band-pass
  static constexpr size_t kPad = 2 * kHalf;              // carried input history in front of each stage buffer
  static double bessel0(double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; }
  static float toDb(double ms) { return ms > 1e-12 ? std::max(kFloorDb, float(10.0 * std::log10(ms))) : kFloorDb; }
  double level(int b) const { return per_ ? 0.5 * (ms_[b][0] + ms_[b][1]) : ms_[b][0]; }
  void runBand(int b, int c, const float* x, size_t m) {
    const Bq q = coef_[b]; float* s = &st_[b][c][0][0]; float s00 = s[0], s01 = s[1], s10 = s[2], s11 = s[3];
    const double a = smooth_[b]; double ms = ms_[b][c];
    for (size_t i = 0; i < m; ++i) {
      const float xi = x[i] + 1e-25f;
      float y = q.b0 * xi + s00; s00 = -q.a1 * y + s01; s01 = q.b2 * xi - q.a2 * y;
      const float y2 = q.b0 * y + s10; s10 = -q.a1 * y2 + s11; s11 = q.b2 * y - q.a2 * y2;
      const double p = double(y2) * double(y2); ms += a * (p - ms);
    }
    if (ms < 1e-30) ms = 0.0;
    s[0] = s00; s[1] = s01; s[2] = s10; s[3] = s11; ms_[b][c] = ms;
  }
  // Half-band decimate stage j's m new samples into stage j+1's buffer; returns the number of outputs. Keeps the last 2*kHalf inputs as history.
  size_t decimate(int j, int c, size_t m) {
    float* x = buf_[j][c]; float* out = buf_[j + 1][c] + kPad; size_t no = 0; int ph = phase_[j][c];
    for (size_t i = 0; i < m; ++i) {
      if (ph == 0) {
        const float* ctr = x + kPad + i - kHalf;   // centre tap of the 19-tap window ending at the newest sample
        float acc = tap_[0] * ctr[0];
        for (int k = 1; k <= kHalf; k += 2) acc += tap_[k] * (ctr[-k] + ctr[k]);
        out[no++] = acc;
      }
      ph ^= 1;
    }
    phase_[j][c] = ph;
    std::memmove(x, x + m, kPad * sizeof(float));   // history = the last kPad samples of [old history | new samples]
    return no;
  }
  void updateHold(double dt) {
    const double fall = std::pow(10.0, -15.0 * dt / 10.0);   // power factor for 15 dB per second
    for (int b = 0; b < kBands; ++b) {
      const double v = level(b);
      if (v >= hold_[b]) { hold_[b] = v; holdAge_[b] = 0.0; }
      else { holdAge_[b] += dt; if (holdAge_[b] > 1.0) hold_[b] *= fall; if (hold_[b] < 1e-30) hold_[b] = 0.0; }
    }
  }
  double sr_ = 0.0, elapsed_ = 0.0; bool per_ = false; int top_ = 0;
  bool active_[kBands] = {}; int stage_[kBands] = {}; int nb_[kStages] = {}; int slot_[kStages][kBands] = {}; int phase_[kStages][2] = {};
  float tap_[kHalf + 1] = {}; Bq coef_[kBands]; double smooth_[kBands] = {};
  float st_[kBands][2][2][2] = {}; double ms_[kBands][2] = {}, hold_[kBands] = {}, holdAge_[kBands] = {};
  float buf_[kStages][2][kPad + kChunk] = {};   // stage input: kPad history + up to kChunk new samples (deeper stages use fewer)
};

}  // namespace third
}  // namespace zerog
