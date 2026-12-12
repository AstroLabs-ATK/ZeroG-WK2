// Shared look for every ZERO-G app (include right after <vita2d.h>): bigger, shadowed text and a few drawing helpers (title bar, footer hint bar, cards, meters).
//
// Text: every vita2d_pgf_draw_text / _textf / text_width / text_height call in an app is routed through here, so one setting makes all text larger. The size comes from
// ux0:data/zerog/ui.txt, one line "textscale 1.25" (allowed 0.8 to 1.8, default 1.25); the file is read once at start. Each glyph run also gets a 1-pixel dark shadow so it stays
// readable on the coloured panels. Larger text can run into neighbouring text in screens that were laid out for the old size: that is checked by nobody until it is on a Vita, so the
// setting exists to be turned down (or to 1.0 for the old look) without a rebuild.
// Host syntax check only; never run on a Vita.
#pragma once
#include <vita2d.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "zerog/palette.h"
#include "zerog/ui.h"

namespace zgui {

constexpr float kDefaultScale = 1.25f, kMinScale = 0.8f, kMaxScale = 1.8f;
inline float& scaleRef() { static float s = -1.f; return s; }
inline float clampScale(float v) { return !(v == v) ? kDefaultScale : (v < kMinScale ? kMinScale : (v > kMaxScale ? kMaxScale : v)); }
// parses "textscale 1.25" (the whole file text); anything else gives the default
inline float parseScale(const char* t) {
  if (!t) return kDefaultScale;
  const char* p = strstr(t, "textscale");
  if (!p) return kDefaultScale;
  p += 9;
  while (*p == ' ' || *p == '\t' || *p == '=') ++p;
  float v = 0.f; int n = 0; if (sscanf(p, "%f%n", &v, &n) != 1 || n == 0) return kDefaultScale; return clampScale(v);
}
inline float textScale() {
  float& s = scaleRef();
  if (s < 0.f) {
    char buf[96]; buf[0] = 0;
    if (FILE* f = fopen("ux0:data/zerog/ui.txt", "r")) { const size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f); }
    s = parseScale(buf[0] ? buf : nullptr);
  }
  return s;
}
inline float scaled(float s) { return s * textScale(); }
constexpr uint32_t kShadow = 0xB0000000u;

// Keeps text on screen: if it would run past the right edge (x 954), it is first drawn up to 22 % smaller, and if that is still too
// wide it is cut and ends in "..". A larger text size in ui.txt therefore never pushes words off the screen. Returns the scale to use;
// `out` receives the (possibly shortened) text.
inline float fitText(vita2d_pgf* f, float x, float k, const char* t, char* out, size_t cap) {
  snprintf(out, cap, "%s", t);
  const float avail = 954.f - x;
  if (avail < 24.f || strchr(t, '\n')) return k;
  const int w = (vita2d_pgf_text_width)(f, k, out);
  if (float(w) <= avail) return k;
  const float k2 = k * avail / float(w);
  if (k2 >= k * 0.78f) return k2;
  k *= 0.78f;
  size_t n = strlen(out);
  while (n > 2) { out[n - 1] = 0; --n; char tmp[260]; snprintf(tmp, sizeof tmp, "%s..", out); if (float((vita2d_pgf_text_width)(f, k, tmp)) <= avail) { snprintf(out, cap, "%s", tmp); break; } }
  return k;
}
inline int drawText(vita2d_pgf* f, float x, float y, uint32_t c, float s, const char* t) {
  if (!t) return 0;
  char b[260]; const float k = fitText(f, x, scaled(s), t, b, sizeof b);
  (vita2d_pgf_draw_text)(f, int(x) + 1, int(y) + 1, kShadow, k, b); return (vita2d_pgf_draw_text)(f, int(x), int(y), c, k, b);
}
inline int drawTextf(vita2d_pgf* f, float x, float y, uint32_t c, float s, const char* fmt, ...) {
  char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); return drawText(f, x, y, c, s, b);
}
inline int textWidth(vita2d_pgf* f, float s, const char* t) { return (vita2d_pgf_text_width)(f, scaled(s), t); }
inline int textHeight(vita2d_pgf* f, float s, const char* t) { return (vita2d_pgf_text_height)(f, scaled(s), t); }

// ---- shapes ------------------------------------------------------------------------------------------------------------------------------------------------
// Colours come from the UI theme (include/zerog/ui.h; pick it in ux0:data/zerog/ui.txt with "theme haze|nebula|graphite"), so the apps that draw
// with these helpers match the ones drawn on the canvas kit.
namespace pal = zerog::pal;
inline const zerog::ui::Theme& th() { return zerog::ui::T(); }
// Reads the theme choice once; call after vita2d_init().
inline void loadTheme() {
  char buf[256]; buf[0] = 0;
  if (FILE* fp = fopen("ux0:data/zerog/ui.txt", "r")) { const size_t n = fread(buf, 1, sizeof buf - 1, fp); buf[n] = 0; fclose(fp); }
  zerog::ui::setTheme(zerog::ui::themeFromText(buf)); vita2d_set_clear_color(th().bg);
}
// Full-screen theme background (vertical fade and, for themes that have it, a faint fixed star field). Call right after vita2d_clear_screen().
inline void background() {
  const zerog::ui::Theme& t = th();
  if (t.bgTop != t.bg) for (int i = 0; i < 16; ++i) vita2d_draw_rectangle(0, 544.f * float(i) / 16.f, 960, 544.f / 16.f + 1.f, pal::mix(t.bgTop, t.bg, float(i) / 15.f));
  if (t.stars) for (uint32_t i = 0; i < 70; ++i) {
    const uint32_t h = zerog::ui::hashU(i * 2654435761u + 17u); const float x = float(h % 960u), y = float((h >> 10) % 544u), b = float((h >> 20) % 100u) / 100.f;
    vita2d_draw_rectangle(x, y, b > 0.85f ? 2.f : 1.f, b > 0.85f ? 2.f : 1.f, pal::withAlpha(b > 0.6f ? t.accent[1] : t.text, 0.12f + 0.38f * b));
  }
}
// a filled card with a coloured edge on the left
inline void card(float x, float y, float w, float h, uint32_t accent = 0, bool hot = false) {
  const zerog::ui::Theme& t = th(); if (!accent) accent = t.accent[0];
  vita2d_draw_rectangle(x, y, w, h, hot ? pal::mix(t.raised, accent, 0.18f) : t.surface);
  vita2d_draw_rectangle(x, y, w, 1, t.hair); vita2d_draw_rectangle(x, y + h - 1, w, 1, t.hair); vita2d_draw_rectangle(x + w - 1, y, 1, h, t.hair);
  vita2d_draw_rectangle(x, y, 3, h, hot ? accent : pal::withAlpha(accent, 0.6f));
}
// top bar: title on the left, a short status on the right, an accent strip on the left edge
inline void header(vita2d_pgf* f, const char* title, const char* status, uint32_t accent = 0) {
  const zerog::ui::Theme& t = th(); if (!accent) accent = t.accent[0];
  vita2d_draw_rectangle(0, 0, 960, 48, t.surface); vita2d_draw_rectangle(0, 48, 960, 1, t.hair); vita2d_draw_rectangle(0, 0, 4, 48, accent);
  drawText(f, 18, 32, t.text, 0.9f, title); if (status && status[0]) { const int w = textWidth(f, 0.6f, status); drawText(f, 944.f - float(w), 30, t.dim, 0.6f, status); }
}
// bottom bar of button hints; two lines max
inline void footer(vita2d_pgf* f, const char* l1, const char* l2 = nullptr) {
  const zerog::ui::Theme& t = th();
  const float h = l2 ? 56.f : 34.f; const float y0 = 544.f - h; vita2d_draw_rectangle(0, y0, 960, h, t.surface); vita2d_draw_rectangle(0, y0, 960, 1, t.hair);
  drawText(f, 16, y0 + 22, t.dim, 0.6f, l1); if (l2) drawText(f, 16, y0 + 46, t.dim, 0.6f, l2);
}
// one line of hints on a slim bar at the very bottom (for screens laid out down to y 518)
inline void footerLine(vita2d_pgf* f, const char* l, float scale = 0.62f) {
  const zerog::ui::Theme& t = th(); vita2d_draw_rectangle(0, 520, 960, 24, t.surface); vita2d_draw_rectangle(0, 520, 960, 1, t.hair); drawText(f, 16, 537, t.dim, scale, l);
}
// horizontal meter, v 0..1 (a soft halo on themes with glow)
inline void meter(float x, float y, float w, float h, float v, uint32_t col) {
  const zerog::ui::Theme& t = th();
  v = v < 0.f ? 0.f : (v > 1.f ? 1.f : (v == v ? v : 0.f)); vita2d_draw_rectangle(x, y, w, h, t.track);
  if (t.glow && v > 0.f) vita2d_draw_rectangle(x - 2, y - 2, w * v + 4, h + 4, pal::withAlpha(col, 0.14f));
  vita2d_draw_rectangle(x, y, w * v, h, col);
}
// a small coloured tab; the active one is lit
inline void tab(vita2d_pgf* f, float x, float y, float w, const char* label, bool active, uint32_t accent) {
  const zerog::ui::Theme& t = th();
  vita2d_draw_rectangle(x, y, w, 30, active ? pal::mix(t.raised, accent, 0.3f) : t.track); vita2d_draw_rectangle(x, y + 28, w, 2, active ? accent : pal::withAlpha(accent, 0.2f));
  const int tw = textWidth(f, 0.6f, label); drawText(f, x + (w - float(tw)) * 0.5f, y + 22, active ? t.value : t.dim, 0.6f, label);
}

}  // namespace zgui

// Route every text call of the including app through zgui. (zgui itself called the real functions above, before these macros existed.)
#define vita2d_pgf_draw_text(f, x, y, c, s, t) zgui::drawText((f), (x), (y), (c), (s), (t))
#define vita2d_pgf_draw_textf(f, x, y, c, s, ...) zgui::drawTextf((f), (x), (y), (c), (s), __VA_ARGS__)
#define vita2d_pgf_text_width(f, s, t) zgui::textWidth((f), (s), (t))
#define vita2d_pgf_text_height(f, s, t) zgui::textHeight((f), (s), (t))
