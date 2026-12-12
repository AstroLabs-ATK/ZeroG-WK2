// ZERO-G PLAYER screens on the shared UI kit. Platform-free (previewed and tested on the PC).
// Browser: the XMB-style columns across the top, the selected column's tracks as rows (title, length, format chip), a now-playing strip.
// Player: drawn OVER the visualizer scene (no background of its own): title bar, cover space, transport bar with a glowing progress line.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include "zerog/ui.h"

namespace playerui {
namespace ui = ::zerog::ui;
namespace pal = ::zerog::pal;

struct Track { const char* title = ""; const char* length = ""; const char* tag = ""; bool bad = false; };
struct BrowserView {
  const char* const* cols = nullptr; int nCols = 0, col = 0; float colPos = 0.f;
  const Track* rows = nullptr; int nRows = 0, row = 0; float rowPos = 0.f;
  bool settings = false; const char* const* settingLabels = nullptr; const char* const* settingValues = nullptr; int nSettings = 0;
  const char* emptyText = nullptr;
  const char* nowTitle = nullptr; float nowProgress = 0.f; const char* nowTime = ""; int queueLen = 0;
  const char* toast = nullptr; float toastAge = 99.f; float quitHold = 0.f;
};
struct PlayerView {
  const char* title = ""; const char* time = ""; const char* tag = ""; float progress = 0.f; int queueLen = 0; bool paused = false;
  bool coverSpace = false; const char* coverNote = nullptr; int scene = 0;
  bool overlay = false; float peakDb = -90.f, rmsDb = -90.f, corr = 1.f, width = 0.f; bool mono = false;
};
constexpr float kCoverX = 794.f, kCoverY = 64.f, kCoverS = 150.f;   // where main.cpp draws the cover texture (inside the frame drawn here)

inline void drawBrowser(ui::Canvas& c, const BrowserView& v) {
  const ui::Theme& t = ui::T();
  c.clear(); ui::background(c);
  // columns: the selected one large in the column accent, neighbours dim, sliding with the menu spring
  const float colW = 180.f, cx0 = 120.f;
  c.rect(0, 0, ui::W, 92, pal::withAlpha(t.surface, 0.6f)); c.line(0, 92, ui::W, 92, t.hair);
  for (int i = 0; i < v.nCols; ++i) {
    const float x = cx0 + (float(i) - v.colPos) * colW; if (x < -140.f || x > 1060.f) continue; const bool sel = i == v.col;
    const uint32_t acc = t.accent[i % 5];
    if (sel) { c.rect(x - 4, 62, 140, 3, acc); if (t.glow) c.rect(x - 8, 58, 148, 11, pal::withAlpha(acc, 0.12f)); }
    c.print(x, 48, sel ? ui::kTitle : ui::kBody, sel ? t.text : t.dim, ui::Left, v.cols[i]);
  }
  c.print(ui::W - 16, 84, ui::kSmall, t.faint, ui::Right, "ZERO-G PLAYER");
  const uint32_t acc = t.accent[v.col % 5];
  // rows of the selected column, centred on the selection (spring position)
  const float rowH = 38.f, midY = 220.f, lx = 48.f, lw = 864.f;
  if (v.settings) {
    for (int i = 0; i < v.nSettings; ++i) {
      const float y = midY + (float(i) - v.rowPos) * rowH; if (y < 100.f || y > ui::H - 34 - 76) continue; const bool sel = i == v.row;
      if (sel) { c.rect(lx, y - 26, lw, rowH - 4, t.raised); c.rect(lx, y - 26, 3, rowH - 4, acc); }
      c.print(lx + 18, y, ui::kLabel, sel ? t.text : t.dim, ui::Left, v.settingLabels[i]);
      if (v.settingValues && v.settingValues[i]) c.print(lx + lw - 16, y, ui::kBody, sel ? t.value : t.dim, ui::Right, v.settingValues[i]);
    }
  } else {
    if (v.nRows == 0 && v.emptyText) c.print(lx + 18, midY, ui::kBody, t.dim, ui::Left, v.emptyText);
    for (int i = 0; i < v.nRows; ++i) {
      const float y = midY + (float(i) - v.rowPos) * rowH; if (y < 100.f || y > ui::H - 34 - 76) continue; const bool sel = i == v.row; const Track& r = v.rows[i];
      const float dist = std::fabs(float(i) - v.rowPos); const float fade = ui::c01(1.f - dist * 0.12f);
      if (sel) { c.rect(lx, y - 26, lw, rowH - 4, t.raised); c.rect(lx, y - 26, 3, rowH - 4, acc); if (t.glow) c.rect(lx - 3, y - 29, lw + 6, rowH + 2, pal::withAlpha(acc, 0.07f)); }
      char tl[72]; std::snprintf(tl, sizeof tl, "%.60s", r.title);
      c.print(lx + 18, y, ui::kLabel, r.bad ? t.bad : (sel ? t.text : pal::withAlpha(t.dim, 0.5f + 0.5f * fade)), ui::Left, tl);
      // format chip and length on the right
      const float cw = 7.2f * float(std::strlen(r.tag)) + 16.f, cx = lx + lw - 16 - cw;
      if (r.tag[0]) { c.rect(cx, y - 17, cw, 20, pal::withAlpha(r.bad ? t.bad : acc, sel ? 0.25f : 0.12f)); c.print(cx + cw / 2, y - 2, ui::kSmall, r.bad ? t.bad : (sel ? t.value : t.dim), ui::Centre, r.tag); }
      c.print(cx - 14, y, ui::kBody, sel ? t.value : t.dim, ui::Right, r.length);
    }
    ui::scrollbar(c, lx + lw + 10, 104, ui::H - 34 - 76 - 104, v.nRows, 9, v.rowPos - 4.f);
  }
  // now-playing strip
  const float sy = ui::H - 34 - 58;
  c.rect(0, sy, ui::W, 58, pal::withAlpha(t.surface, 0.92f)); c.line(0, sy, ui::W, sy, t.hair);
  if (v.nowTitle) {
    c.disc(26, sy + 22, 5, t.ok); char tl[80]; std::snprintf(tl, sizeof tl, "%.56s", v.nowTitle);
    c.print(42, sy + 27, ui::kBody, t.text, ui::Left, tl); c.print(ui::W - 16, sy + 27, ui::kSmall, t.dim, ui::Right, v.nowTime);
    c.rect(16, sy + 40, ui::W - 32, 3, t.track); ui::halo(c, 16, sy + 40, (ui::W - 32) * ui::c01(v.nowProgress), 3, acc); c.rect(16, sy + 40, (ui::W - 32) * ui::c01(v.nowProgress), 3, acc);
  } else c.print(26, sy + 33, ui::kSmall, t.faint, ui::Left, "nothing playing");
  if (v.queueLen > 0) { char q[32]; std::snprintf(q, sizeof q, "%d queued", v.queueLen); c.print(ui::W - 16, sy + 12, 0.6f, t.warn, ui::Right, q); }
  const ui::Hint h[] = {{ui::GLeftRight, "list"}, {ui::GUpDown, "track"}, {ui::GCross, "play"}, {ui::GSquare, "play next"}, {ui::GTriangle, "queue"}, {ui::GStart, "now playing"}};
  ui::footer(c, h, 6, "hold Circle: quit");
  ui::toast(c, v.toast, v.toastAge, acc);
  if (v.quitHold > 0.f) c.rect(0, ui::H - 4, ui::W * ui::c01(v.quitHold), 4, t.bad);
}

inline void drawPlayerOverlay(ui::Canvas& c, const PlayerView& v) {
  const ui::Theme& t = ui::T();
  c.clear();
  const uint32_t acc = t.accent[v.scene % 3 == 0 ? 0 : (v.scene % 3 == 1 ? 1 : 2)];
  // title bar
  c.rect(0, 0, ui::W, 56, pal::withAlpha(t.bg, 0.55f));
  char tl[80]; std::snprintf(tl, sizeof tl, "%.54s", v.title); c.print(24, 38, ui::kTitle, t.text, ui::Left, tl);
  if (v.coverSpace) { c.rect(kCoverX - 4, kCoverY - 4, kCoverS + 8, kCoverS + 8, pal::withAlpha(t.surface, 0.9f)); c.frame(kCoverX - 4, kCoverY - 4, kCoverS + 8, kCoverS + 8, t.hair); }
  else if (v.coverNote) c.print(24, 76, ui::kSmall, t.dim, ui::Left, v.coverNote);
  // sound check
  if (v.overlay) {
    ui::panel(c, 16, 236, 344, 170, "SOUND CHECK", acc);
    ui::meter(c, 30, 290, 316, 10, v.peakDb, v.peakDb, "PEAK dBFS");
    char b[64]; std::snprintf(b, sizeof b, "peak %.1f   rms %.1f dBFS", double(v.peakDb), double(v.rmsDb)); c.print(30, 330, ui::kSmall, t.text, ui::Left, b);
    std::snprintf(b, sizeof b, "correlation %+.2f   width %.2f", double(v.corr), double(v.width)); c.print(30, 352, ui::kSmall, v.mono ? t.bad : t.dim, ui::Left, b);
    // correlation bar: -1 .. +1 with the centre marked
    c.rect(30, 366, 316, 6, t.track); c.line(188, 362, 188, 376, t.faint); const float cx = 188.f + 158.f * (v.corr < -1.f ? -1.f : (v.corr > 1.f ? 1.f : v.corr));
    c.rect(cx - 2, 362, 4, 14, v.corr < 0.f ? t.bad : t.ok);
    if (v.mono) c.print(30, 394, ui::kSmall, t.bad, ui::Left, "MONO CHECK: out of phase");
  }
  if (v.paused) { c.rect(ui::W / 2 - 70, 248, 140, 44, pal::withAlpha(t.raised, 0.92f)); c.frame(ui::W / 2 - 70, 248, 140, 44, acc); c.print(ui::W / 2, 278, ui::kLabel, t.value, ui::Centre, "PAUSED"); }
  // transport bar
  const float by = ui::H - 34 - 64;
  c.rect(0, by, ui::W, 64, pal::withAlpha(t.bg, 0.6f));
  c.print(24, by + 28, ui::kLabel, t.value, ui::Left, v.time);
  if (v.tag[0]) { const float cw = 7.2f * float(std::strlen(v.tag)) + 16.f; c.rect(ui::W - 24 - cw, by + 10, cw, 22, pal::withAlpha(acc, 0.2f)); c.print(ui::W - 24 - cw / 2, by + 26, ui::kSmall, t.value, ui::Centre, v.tag); }
  if (v.queueLen > 0) { char q[32]; std::snprintf(q, sizeof q, "%d queued", v.queueLen); c.print(ui::W - 40 - 7.2f * float(std::strlen(v.tag)) - 16.f, by + 26, ui::kSmall, t.warn, ui::Right, q); }
  c.rect(24, by + 44, ui::W - 48, 4, t.track);
  if (t.glow) { const float w = (ui::W - 48) * ui::c01(v.progress); c.rect(24, by + 40, w, 12, pal::withAlpha(acc, 0.10f)); c.rect(24, by + 42, w, 8, pal::withAlpha(acc, 0.16f)); }
  c.rect(24, by + 44, (ui::W - 48) * ui::c01(v.progress), 4, acc);
  c.disc(24 + (ui::W - 48) * ui::c01(v.progress), by + 46, 5, t.value);
  const ui::Hint h[] = {{ui::GCross, "pause"}, {ui::GL, "prev / next"}, {ui::GLeftRight, "seek 10 s"}, {ui::GTriangle, "scene"}, {ui::GSquare, "sound check"}, {ui::GCircle, "back"}};
  ui::footer(c, h, 6, nullptr);
}

}  // namespace playerui
