// ZERO-G UI kit: the shared look of the non-test Vita apps (FX settings, player, setup, HUD settings; Summer and Kit Builder can adopt it).
// Design: an instrument panel, not a phone app. Dark graphite surfaces, thin hairlines, one jewel accent per section, values always shown
// as numbers with units, and a bar or arc that shows where the value sits in its range (centre detent for +/- parameters, a tick at the default).
// Like vis.h this draws nothing itself: widgets emit primitives and text into a Canvas, the app renders it with vita2d
// (vita/common/ui_vita2d.h) and tools/ui_preview.py renders the same canvas to a PNG on the PC. Header-only, platform-free, tested on PC.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "zerog/palette.h"
#include "zerog/vis.h"

namespace zerog {
namespace ui {

constexpr float W = 960.f, H = 544.f;

// ---------------------------------------------------------------- themes
// A theme is every colour the kit uses. Two ship: GRAPHITE (dark grey with jewel accents) and NEBULA (deep indigo space, soft glows,
// airy cyan-to-pink highs) and PURPLE HAZE (saturated electric violet). Pick one in ux0:data/zerog/ui.txt with a line "theme haze",
// "theme nebula" or "theme graphite"; the default is haze.
struct Theme {
  const char* name;
  uint32_t bg, bgTop, surface, raised, hair, track, text, dim, faint, ok, warn, bad, value;
  uint32_t cross, circle, square, triangle;   // face-button glyphs
  uint32_t accent[5];                         // per section: main, EQ, character, stereo, system
  uint32_t meterLo, meterMid, meterHi, reduction;
  bool stars, glow;                           // a faint star field behind everything; soft halos around lit bars, arcs and curves
};
inline const Theme& graphite() {
  static const Theme t = {"graphite",
    pal::rgb(0x14, 0x15, 0x19), pal::rgb(0x14, 0x15, 0x19), pal::rgb(0x1C, 0x1E, 0x23), pal::rgb(0x25, 0x28, 0x2F), pal::rgb(0x34, 0x37, 0x40), pal::rgb(0x0E, 0x0F, 0x12),
    pal::text, pal::dim, pal::rgb(0x55, 0x59, 0x62), pal::emerald, pal::citrine, pal::ruby, pal::moonstone,
    pal::rgb(0x7C, 0xB2, 0xE8), pal::rgb(0xFF, 0x66, 0x66), pal::rgb(0xE8, 0x8E, 0xC8), pal::rgb(0x40, 0xE2, 0xA0),
    {pal::rubellite, pal::sapphire, pal::aquamarine, pal::amethyst, pal::emerald},
    pal::aquamarine, pal::citrine, pal::ruby, pal::rubellite,
    false, false};
  return t;
}
inline const Theme& nebula() {
  static const Theme t = {"nebula",
    pal::rgb(0x08, 0x07, 0x14), pal::rgb(0x1A, 0x12, 0x3A), pal::withAlpha(pal::rgb(0x16, 0x13, 0x30), 0.88f), pal::withAlpha(pal::rgb(0x26, 0x1F, 0x4C), 0.92f),
    pal::rgb(0x34, 0x2C, 0x63), pal::rgb(0x07, 0x06, 0x12),
    pal::rgb(0xE8, 0xE4, 0xF8), pal::rgb(0x92, 0x8B, 0xBE), pal::rgb(0x5A, 0x53, 0x86), pal::rgb(0x6F, 0xE3, 0xC1), pal::rgb(0xF2, 0xD4, 0x86), pal::rgb(0xFF, 0x6B, 0x92), pal::rgb(0xF6, 0xF3, 0xFF),
    pal::rgb(0x8F, 0xC4, 0xFF), pal::rgb(0xFF, 0x7A, 0x9C), pal::rgb(0xF0, 0x9A, 0xE0), pal::rgb(0x6F, 0xF0, 0xC0),
    {pal::rgb(0xB8, 0x86, 0xFF), pal::rgb(0x5E, 0xDC, 0xF4), pal::rgb(0xFF, 0x96, 0xD0), pal::rgb(0x86, 0x96, 0xFF), pal::rgb(0x72, 0xE8, 0xC8)},
    pal::rgb(0x5E, 0xDC, 0xF4), pal::rgb(0xC6, 0xA6, 0xFF), pal::rgb(0xFF, 0x80, 0xB0), pal::rgb(0xFF, 0x96, 0xD0),
    true, true};
  return t;
}
// PURPLE HAZE: the electric violet (#A855F7) carries the screen; everything beside it is chosen to stand off it: mint, cyan, icy blue
// and lemon (violet's complement side), on aubergine-black with a deep plum glow. Red is kept only for clipping and errors.
inline const Theme& haze() {
  static const Theme t = {"haze",
    pal::rgb(0x0B, 0x04, 0x10), pal::rgb(0x2E, 0x0B, 0x46), pal::withAlpha(pal::rgb(0x1C, 0x0B, 0x2C), 0.88f), pal::withAlpha(pal::rgb(0x31, 0x14, 0x4C), 0.92f),
    pal::rgb(0x45, 0x22, 0x66), pal::rgb(0x07, 0x02, 0x0C),
    pal::rgb(0xF3, 0xEE, 0xFF), pal::rgb(0xA8, 0x9A, 0xC9), pal::rgb(0x66, 0x56, 0x86), pal::rgb(0x5E, 0xF2, 0xC2), pal::rgb(0xF2, 0xE8, 0x6A), pal::rgb(0xFF, 0x5D, 0x6C), pal::rgb(0xFF, 0xFF, 0xFF),
    pal::rgb(0x8C, 0xC8, 0xFF), pal::rgb(0xFF, 0x6E, 0x7A), pal::rgb(0xC0, 0xA8, 0xFF), pal::rgb(0x5E, 0xF2, 0xC2),
    {pal::rgb(0xA8, 0x55, 0xF7), pal::rgb(0x4F, 0xD8, 0xF0), pal::rgb(0x5E, 0xF2, 0xC2), pal::rgb(0x8A, 0xB4, 0xFF), pal::rgb(0xF2, 0xE8, 0x6A)},
    pal::rgb(0x5E, 0xF2, 0xC2), pal::rgb(0xF2, 0xE8, 0x6A), pal::rgb(0xFF, 0x5D, 0x6C), pal::rgb(0x4F, 0xD8, 0xF0),
    true, true};
  return t;
}
inline const Theme*& themeSlot() { static const Theme* t = &haze(); return t; }
inline const Theme& T() { return *themeSlot(); }
inline void setTheme(const Theme& t) { themeSlot() = &t; }
// "theme <name>" in the settings text picks that theme; missing or unknown names give the default, haze.
inline const Theme& themeFromText(const char* txt) {
  if (!txt) return haze();
  const char* p = std::strstr(txt, "theme");
  if (!p) return haze();
  p += 5; while (*p == ' ' || *p == '\t' || *p == '=') ++p;
  if (std::strncmp(p, "haze", 4) == 0) return haze();
  if (std::strncmp(p, "nebula", 6) == 0) return nebula();
  return std::strncmp(p, "graphite", 8) == 0 ? graphite() : haze();
}

enum Align : uint8_t { Left = 0, Centre = 1, Right = 2 };
// Text sizes, in vita2d_pgf scale (1.0 = the system font at about 17 px).
constexpr float kSmall = 0.72f, kBody = 0.9f, kLabel = 1.0f, kTitle = 1.25f, kBig = 1.6f;

struct Text { float x, y, size; uint32_t col; uint8_t align; char s[160]; };

class Canvas {
 public:
  static constexpr int kMaxText = 200;
  vis::PrimList prims;
  void clear() { prims.clear(); nt_ = 0; }
  int textCount() const { return nt_; }
  const Text& text(int i) const { return t_[i]; }
  // y is the text baseline, as in vita2d_pgf_draw_text.
  bool print(float x, float y, float size, uint32_t col, Align a, const char* s) {
    if (nt_ >= kMaxText || !s) return false;
    Text& t = t_[nt_++]; t.x = x; t.y = y; t.size = size; t.col = col; t.align = a;
    std::strncpy(t.s, s, sizeof t.s - 1); t.s[sizeof t.s - 1] = 0; return true;
  }
  bool printf(float x, float y, float size, uint32_t col, Align a, const char* fmt, ...) __attribute__((format(printf, 7, 8))) {
    char b[160]; va_list ap; va_start(ap, fmt); std::vsnprintf(b, sizeof b, fmt, ap); va_end(ap); return print(x, y, size, col, a, b);
  }
  void rect(float x, float y, float w, float h, uint32_t c) { if (w > 0 && h > 0) prims.add(vis::Rect, x, y, x + w, y + h, c); }
  void line(float x0, float y0, float x1, float y1, uint32_t c) { prims.add(vis::Line, x0, y0, x1, y1, c); }
  void frame(float x, float y, float w, float h, uint32_t c) { line(x, y, x + w, y, c); line(x + w, y, x + w, y + h, c); line(x + w, y + h, x, y + h, c); line(x, y + h, x, y, c); }
  void disc(float x, float y, float r, uint32_t c) { prims.add(vis::Disc, x, y, r, 0, c); }
  void ring(float x, float y, float r, float thick, uint32_t c) { prims.add(vis::Ring, x, y, r, thick, c); }
 private:
  Text t_[kMaxText]; int nt_ = 0;
};

inline float c01(float v) { return v == v ? (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) : 0.f; }
inline uint32_t hashU(uint32_t x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16; return x; }
// Full-screen background: a vertical fade from bgTop to bg and, for themes with stars, a fixed faint star field (1-2 px specks).
inline void background(Canvas& c) {
  const Theme& t = T();
  if (t.bgTop == t.bg) c.rect(0, 0, W, H, t.bg);
  else for (int i = 0; i < 16; ++i) c.rect(0, H * float(i) / 16.f, W, H / 16.f + 1.f, pal::mix(t.bgTop, t.bg, float(i) / 15.f));
  if (t.stars) for (uint32_t i = 0; i < 70; ++i) {
    const uint32_t h = hashU(i * 2654435761u + 17u); const float x = float(h % 960u), y = float((h >> 10) % 544u), b = float((h >> 20) % 100u) / 100.f;
    c.rect(x, y, b > 0.85f ? 2.f : 1.f, b > 0.85f ? 2.f : 1.f, pal::withAlpha(b > 0.6f ? t.accent[1] : t.text, 0.12f + 0.38f * b));
  }
}
// A soft halo behind a lit bar (themes with glow only).
inline void halo(Canvas& c, float x, float y, float w, float h, uint32_t col) {
  if (!T().glow || w <= 0.f) return;
  c.rect(x - 4.f, y - 4.f, w + 8.f, h + 8.f, pal::withAlpha(col, 0.08f)); c.rect(x - 2.f, y - 2.f, w + 4.f, h + 4.f, pal::withAlpha(col, 0.14f));
}
// Short, consistent number formatting for readouts.
inline void fmtDb(char* b, size_t n, float db) { std::snprintf(b, n, "%+.1f dB", double(std::fabs(db) < 0.05f ? 0.f : db)); }
inline void fmtHz(char* b, size_t n, float hz) { if (hz >= 1000.f) std::snprintf(b, n, "%.2g kHz", double(hz / 1000.f)); else std::snprintf(b, n, "%.0f Hz", double(hz)); }
inline void fmtPct(char* b, size_t n, float v01) { std::snprintf(b, n, "%.0f %%", double(c01(v01) * 100.f)); }

// ---------------------------------------------------------------- button glyphs
enum Glyph { GCross, GCircle, GSquare, GTriangle, GL, GR, GStart, GSelect, GUpDown, GLeftRight };
// Draws a glyph centred at (x, y) and returns its width.
inline float glyph(Canvas& c, Glyph g, float x, float y) {
  const float r = 7.f;
  switch (g) {
    case GCross: c.line(x - 5, y - 5, x + 5, y + 5, T().cross); c.line(x - 5, y + 5, x + 5, y - 5, T().cross); return 2 * r;
    case GCircle: c.ring(x, y, 5.5f, 2.f, T().circle); return 2 * r;
    case GSquare: c.frame(x - 5, y - 5, 10, 10, T().square); return 2 * r;
    case GTriangle: c.line(x, y - 6, x + 6, y + 5, T().triangle); c.line(x + 6, y + 5, x - 6, y + 5, T().triangle); c.line(x - 6, y + 5, x, y - 6, T().triangle); return 2 * r;
    case GUpDown: c.line(x - 4, y - 2, x, y - 7, T().text); c.line(x, y - 7, x + 4, y - 2, T().text); c.line(x - 4, y + 2, x, y + 7, T().text); c.line(x, y + 7, x + 4, y + 2, T().text); return 2 * r;
    case GLeftRight: c.line(x - 2, y - 4, x - 7, y, T().text); c.line(x - 7, y, x - 2, y + 4, T().text); c.line(x + 2, y - 4, x + 7, y, T().text); c.line(x + 7, y, x + 2, y + 4, T().text); return 2 * r;
    default: {
      const char* s = g == GL ? "L" : g == GR ? "R" : g == GStart ? "START" : "SELECT";
      const float w = g == GL || g == GR ? 16.f : (g == GStart ? 40.f : 46.f);
      c.frame(x - w / 2, y - 8, w, 16, T().faint); c.print(x, y + 5, 0.6f, T().text, Centre, s); return w;
    }
  }
}
struct Hint { Glyph g; const char* what; };
// Footer: an optional status line on the left, button hints from the right edge.
inline void footer(Canvas& c, const Hint* h, int n, const char* status = nullptr, uint32_t statusCol = T().dim) {
  c.rect(0, H - 34, W, 34, T().surface); c.line(0, H - 34, W, H - 34, T().hair);
  if (status && *status) c.print(16, H - 12, kSmall, statusCol, Left, status);
  // Laid out right-aligned: [glyph] text  [glyph] text ... ending 16 px from the right edge. Widths are estimates of the system font.
  auto textW = [](const char* t) { return 6.4f * float(std::strlen(t)); };
  auto glyphW = [](Glyph g) { return g == GStart ? 40.f : (g == GSelect ? 46.f : (g == GL || g == GR ? 16.f : 14.f)); };
  float total = 0.f;
  for (int i = 0; i < n; ++i) total += glyphW(h[i].g) + 6.f + textW(h[i].what) + (i ? 20.f : 0.f);
  float x = W - 16.f - total;
  for (int i = 0; i < n; ++i) {
    if (i) x += 20.f;
    const float gw = glyphW(h[i].g); glyph(c, h[i].g, x + gw / 2, H - 17.f); x += gw + 6.f;
    c.print(x, H - 12, kSmall, T().text, Left, h[i].what); x += textW(h[i].what);
  }
}

// ---------------------------------------------------------------- header with tabs and status chips
struct Chip { const char* text; uint32_t col; };
inline void header(Canvas& c, const char* app, const char* const* tabs, int nTabs, int active, const Chip* chips, int nChips, uint32_t accent, bool compact = false) {
  c.rect(0, 0, W, 52, T().surface); c.line(0, 52, W, 52, T().hair);
  c.rect(0, 0, 4, 52, accent);
  c.print(18, 33, kTitle, T().text, Left, app);
  float x = 18.f + 13.4f * float(std::strlen(app)) + 30.f;
  if (nTabs > 0) {
    glyph(c, GL, x, 27.f); x += 18.f;
    for (int i = 0; i < nTabs; ++i) {
      const bool on = i == active; const float tw = (compact ? 6.4f : 8.4f) * float(std::strlen(tabs[i])) + (compact ? 14.f : 20.f);   // compact: many tabs (Summer has nine)
      if (on) { c.rect(x, 44, tw, 3, accent); }
      c.print(x + tw / 2, 32, compact ? kSmall : kBody, on ? T().text : T().dim, Centre, tabs[i]); x += tw + (compact ? 2.f : 4.f);
    }
    glyph(c, GR, x + 8.f, 27.f);
  }
  float rx = W - 14.f;
  for (int i = nChips - 1; i >= 0; --i) {
    const float tw = 7.2f * float(std::strlen(chips[i].text)) + 18.f;
    rx -= tw; c.rect(rx, 15, tw, 22, pal::withAlpha(chips[i].col, 0.16f)); c.frame(rx, 15, tw, 22, pal::withAlpha(chips[i].col, 0.7f));
    c.print(rx + tw / 2, 31, kSmall, chips[i].col, Centre, chips[i].text); rx -= 8.f;
  }
}

// ---------------------------------------------------------------- parameter rows
enum RowStyle { RToggle, RSlider, RChoice, RAction };
struct RowSpec {
  const char* label; const char* value;   // value already formatted, with unit
  RowStyle style; float norm;              // slider: position 0..1; toggle: 0/1
  bool bipolar; float defNorm;             // bipolar: bar grows from zeroNorm (the 0 dB point); defNorm < 0 hides the default tick
  bool selected, fine, disabled;           // fine: R held (smaller steps); disabled: greyed (e.g. a stage that is off)
  float zeroNorm = 0.5f;
};
constexpr float kRowH = 34.f;
inline void row(Canvas& c, float x, float y, float w, const RowSpec& r, uint32_t accent) {
  const uint32_t lab = r.disabled ? T().faint : (r.selected ? T().text : T().dim);
  if (r.selected) { c.rect(x, y, w, kRowH - 2, T().raised); c.rect(x, y, 3, kRowH - 2, accent); }
  c.print(x + 14, y + 22, kBody, lab, Left, r.label);
  const float bx = x + w * 0.46f, bw = w * 0.30f, by = y + 13.f, vx = x + w - 12.f;
  const uint32_t acc = r.disabled ? T().faint : accent;
  switch (r.style) {
    case RSlider: {
      const float n = c01(r.norm);
      c.rect(bx, by, bw, 6, T().track);
      if (r.bipolar) { const float m = bx + bw * c01(r.zeroNorm), p = bx + bw * n; if (!r.disabled) halo(c, p < m ? p : m, by, std::fabs(p - m), 6, acc); c.rect(p < m ? p : m, by, std::fabs(p - m), 6, acc); c.line(m, by - 3, m, by + 9, T().faint); }
      else { if (!r.disabled) halo(c, bx, by, bw * n, 6, acc); c.rect(bx, by, bw * n, 6, acc); }
      if (r.defNorm >= 0.f) { const float d = bx + bw * c01(r.defNorm); c.line(d, by + 8, d, by + 11, T().faint); }
      if (r.selected) { const float p = bx + bw * n; c.rect(p - 2, by - 4, 4, 14, r.fine ? T().warn : T().value); }
      break; }
    case RToggle: {
      const bool on = r.norm > 0.5f;
      c.rect(bx, by - 4, 34, 14, on ? pal::withAlpha(acc, 0.85f) : T().track); c.frame(bx, by - 4, 34, 14, on ? acc : T().hair);
      c.rect(on ? bx + 20 : bx + 2, by - 2, 12, 10, on ? T().value : T().faint);
      break; }
    case RChoice:
      if (r.selected) glyph(c, GLeftRight, bx + 10, by + 3);
      break;
    case RAction: break;
  }
  c.print(vx, y + 22, kBody, r.disabled ? T().faint : (r.style == RAction ? accent : (r.selected ? (r.fine ? T().warn : T().value) : T().text)), Right, r.value);
}
// Section label inside a list: small caps-style heading with a hairline.
inline void section(Canvas& c, float x, float y, float w, const char* name, uint32_t accent) {
  c.rect(x, y + 10, 8, 8, accent); c.print(x + 16, y + 19, kSmall, T().dim, Left, name); c.line(x + 24 + 7.f * float(std::strlen(name)), y + 14, x + w, y + 14, T().hair);
}
// Scroll position indicator for a list of `total` rows showing `visible` from `first`.
inline void scrollbar(Canvas& c, float x, float y, float h, int total, int visible, float first) {
  if (total <= visible || total <= 0) return;
  c.rect(x, y, 3, h, T().track);
  const float th_ = h * float(visible) / float(total), ty = y + (h - th_) * c01(first / float(total - visible));
  c.rect(x, ty, 3, th_, T().dim);
}

// ---------------------------------------------------------------- knob, meter, panel
// MPC-style arc knob: 270 degree track, filled arc to the value (from the centre if bipolar), pointer line, value under it.
inline void knob(Canvas& c, float cx, float cy, float r, float norm, bool bipolar, uint32_t accent, const char* label, const char* value) {
  const float a0 = 2.356194f, sweep = 4.712389f; const int seg = 36;   // start at 135 degrees (lower left), sweep clockwise 270
  auto pt = [&](float t, float rr, float& x, float& y) { const float a = a0 + sweep * t; x = cx + std::cos(a) * rr; y = cy + std::sin(a) * rr; };
  float px, py, qx, qy;
  for (int i = 0; i < seg; ++i) { pt(float(i) / seg, r, px, py); pt(float(i + 1) / seg, r, qx, qy); c.line(px, py, qx, qy, T().hair); }
  const float n = c01(norm), from = bipolar ? 0.5f : 0.f, lo = n < from ? n : from, hi = n < from ? from : n;
  const int s0 = int(lo * seg), s1 = int(std::ceil(hi * seg));
  for (int k = 0; k < 3; ++k)   // three passes give a 3 px arc
    for (int i = s0; i < s1; ++i) { const float t0 = std::fmax(lo, float(i) / seg), t1 = std::fmin(hi, float(i + 1) / seg); pt(t0, r - 1.f - float(k), px, py); pt(t1, r - 1.f - float(k), qx, qy); c.line(px, py, qx, qy, accent); }
  c.disc(cx, cy, r * 0.62f, T().raised); c.ring(cx, cy, r * 0.62f, 1.f, T().hair);
  pt(n, r * 0.18f, px, py); pt(n, r * 0.56f, qx, qy); c.line(px, py, qx, qy, T().value);
  if (label) c.print(cx, cy + r + 18.f, kSmall, T().dim, Centre, label);
  if (value) c.print(cx, cy + r + 38.f, kLabel, T().value, Centre, value);
}
// Horizontal segmented meter, -60..0 dBFS, with a peak-hold tick. Colours follow the usual green/amber/red split at -12 and -3 dBFS.
inline void meter(Canvas& c, float x, float y, float w, float h, float db, float holdDb, const char* label) {
  const int segs = 40; const float sw = w / float(segs), lit = c01((db + 60.f) / 60.f) * float(segs);
  for (int i = 0; i < segs; ++i) {
    const float d = -60.f + 60.f * (float(i) + 0.5f) / float(segs);
    const uint32_t col = d < -12.f ? T().meterLo : (d < -3.f ? T().meterMid : T().meterHi);
    c.rect(x + float(i) * sw, y, sw - 1.f, h, float(i) + 0.5f <= lit ? col : pal::withAlpha(col, 0.12f));
  }
  if (holdDb > -60.f) { const float hx = x + w * c01((holdDb + 60.f) / 60.f); c.rect(hx - 1.f, y - 2.f, 2.f, h + 4.f, T().value); }
  if (label) c.print(x, y - 6.f, kSmall, T().dim, Left, label);
}
// A titled panel with a hairline frame.
inline void panel(Canvas& c, float x, float y, float w, float h, const char* title, uint32_t accent) {
  c.rect(x, y, w, h, T().surface); c.frame(x, y, w, h, T().hair);
  if (title) { c.rect(x, y, w, 26, T().raised); c.rect(x, y, 3, 26, accent); c.print(x + 12, y + 18, kSmall, T().text, Left, title); }
}
// Toast: a short message that slides up above the footer and fades. age = seconds since shown; returns false once gone.
inline bool toast(Canvas& c, const char* msg, float age, uint32_t col, float life = 2.5f) {
  if (!msg || !(age >= 0.f) || age > life) return false;
  const float in = c01(age / 0.15f), out = c01((life - age) / 0.3f), a = in < out ? in : out;
  const float tw = 8.2f * float(std::strlen(msg)) + 40.f, x = (W - tw) * 0.5f, y = H - 34.f - 52.f + (1.f - in) * 14.f;
  c.rect(x, y, tw, 36, pal::withAlpha(T().raised, 0.96f * a)); c.rect(x, y, 3, 36, pal::withAlpha(col, a));
  c.print(x + tw / 2 + 2, y + 24, kBody, pal::withAlpha(T().text, a), Centre, msg);
  return true;
}

// ---------------------------------------------------------------- frequency-response graph
// Log-frequency graph 20 Hz..20 kHz, +/- range dB. `magDb(hz)` gives the response; marks[] are the band handles (hz, gainDb).
template <class F>
inline void responseGraph(Canvas& c, float x, float y, float w, float h, float rangeDb, F magDb, const float (*marks)[2], int nMarks, int selMark, uint32_t accent) {
  c.rect(x, y, w, h, T().track);
  const float lf0 = std::log10(20.f), lf1 = std::log10(20000.f);
  auto fx_ = [&](float hz) { return x + w * (std::log10(hz) - lf0) / (lf1 - lf0); };
  auto fy = [&](float db) { const float d = db > rangeDb ? rangeDb : (db < -rangeDb ? -rangeDb : db); return y + h * 0.5f - (h * 0.5f) * d / rangeDb; };
  const float grid[] = {100.f, 1000.f, 10000.f};
  for (float g : grid) c.line(fx_(g), y, fx_(g), y + h, T().hair);
  const float minor[] = {50.f, 200.f, 500.f, 2000.f, 5000.f};
  for (float g : minor) c.line(fx_(g), y, fx_(g), y + h, pal::withAlpha(T().hair, 0.45f));
  for (float d = -rangeDb; d <= rangeDb + 0.1f; d += rangeDb / 2.f) c.line(x, fy(d), x + w, fy(d), d == 0.f ? T().faint : pal::withAlpha(T().hair, 0.6f));
  c.print(fx_(100.f) + 3, y + h - 5, 0.6f, T().faint, Left, "100");
  c.print(fx_(1000.f) + 3, y + h - 5, 0.6f, T().faint, Left, "1k");
  c.print(fx_(10000.f) + 3, y + h - 5, 0.6f, T().faint, Left, "10k");
  char b[16]; std::snprintf(b, sizeof b, "+%.0f", double(rangeDb)); c.print(x + 4, y + 13, 0.6f, T().faint, Left, b);
  std::snprintf(b, sizeof b, "-%.0f", double(rangeDb)); c.print(x + 4, y + h - 18, 0.6f, T().faint, Left, b);
  const int n = 96; float px = 0, py = 0;
  for (int i = 0; i <= n; ++i) {
    const float lf = lf0 + (lf1 - lf0) * float(i) / float(n), hz = std::pow(10.f, lf), X = x + w * float(i) / float(n), Y = fy(float(magDb(hz)));
    if (i) { if (T().glow) { for (int g = 2; g <= 5; ++g) { c.line(px, py - float(g), X, Y - float(g), pal::withAlpha(accent, 0.05f * float(6 - g))); c.line(px, py + float(g), X, Y + float(g), pal::withAlpha(accent, 0.05f * float(6 - g))); } }
      c.line(px, py, X, Y, accent); c.line(px, py + 1, X, Y + 1, pal::withAlpha(accent, 0.5f)); }
    px = X; py = Y;
  }
  for (int i = 0; i < nMarks; ++i) {
    const float mx = fx_(marks[i][0]), my = fy(marks[i][1]);
    if (i == selMark) { c.line(mx, y, mx, y + h, pal::withAlpha(accent, 0.35f)); c.disc(mx, my, 7.f, T().value); c.ring(mx, my, 10.f, 2.f, accent); }
    else { c.disc(mx, my, 5.f, accent); }
    char s[12]; std::snprintf(s, sizeof s, "%d", i + 1); c.print(mx, my - 12.f, 0.6f, i == selMark ? T().value : T().dim, Centre, s);
  }
}

}  // namespace ui
}  // namespace zerog
