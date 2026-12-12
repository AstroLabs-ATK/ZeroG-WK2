// ZERO-G KIT BUILDER screen on the shared UI kit. Platform-free (previewed and tested on the PC). The geometry below is shared with
// main.cpp's touch handling, so a pad, step or button is always touched where it is drawn.
#pragma once
#include <cstdio>
#include <cstring>
#include "zerog/ui.h"

namespace kitui {
namespace ui = ::zerog::ui;
namespace pal = ::zerog::pal;

// ---- geometry (screen pixels), shared with the touch handling in main.cpp
constexpr int kRowH = 22, kListTop = 64, kRows = 18;
constexpr float kListX = 8.f, kListW = 470.f;
constexpr float kPadX = 492.f, kPadY = 60.f, kPadW = 114.f, kPadH = 78.f;
constexpr float kStepX = 492.f, kStepY = 380.f, kStepW = 28.f, kStepH = 24.f;
constexpr float kBtnY = 410.f, kBtnW = 104.f, kBtnH = 24.f, kBtnGap = 4.f;
constexpr float kBarX = 580.f, kBarW = 360.f, kTempoY = 440.f, kSwingY = 456.f, kGainY = 472.f, kBarH = 10.f;
constexpr float kSaveX = 830.f, kSaveY = 12.f, kSaveW = 116.f, kSaveH = 28.f, kUndoX = 682.f, kUndoW = 66.f, kFillX = 754.f, kFillW = 70.f;
constexpr int kPads = 16, kSteps = 16, kCats = 12;

// Category colours from the theme: kicks and 808 violet, snares/claps/rims cyan, hats/cymbals/shakers lemon, toms/perc mint, FX icy blue.
inline uint32_t catColour(int cat) {
  const ui::Theme& t = ui::T();
  static const int group[kCats] = {0, 1, 1, 4, 4, 2, 1, 2, 4, 4, 0, 3};          // Kick Snare Clap CHat OHat Tom Rim Perc Cymbal Shaker 808 FX
  static const float lift[kCats] = {0.f, 0.f, 0.25f, 0.f, 0.3f, 0.f, 0.45f, 0.3f, 0.5f, 0.65f, 0.35f, 0.f};   // lighter shades tell neighbours apart
  const int c = cat < 0 || cat >= kCats ? kCats - 1 : cat;
  return pal::mix(t.accent[group[c]], t.value, lift[c]);
}

struct Entry { const char* name = ""; bool dir = false; int cat = -1; };
struct Pad { int cat = 0; const char* label = ""; const char* catName = ""; bool assigned = false, playing = false, warn = false, mute = false, solo = false; };
enum Focus { kBrowser, kPadsFocus, kLoop };
struct View {
  const char* dir = ""; const char* kitName = ""; int padsUsed = 0; int battery = -1; bool charging = false;
  const Entry* list = nullptr; int nList = 0, sel = 0, top = 0; Focus focus = kBrowser;
  Pad pads[kPads]; int cur = 0;
  uint8_t steps[kSteps] = {0}; int playStep = -1, stepCur = 0; bool running = false, rec = false;
  float bpm = 90.f, bpmFrac = 0.5f, swingPct = 0.f, swingFrac = 0.f, gain = 1.f, gainFrac = 0.66f;
  const char* info = ""; const char* fileInfo = nullptr; const char* warnText = nullptr;
  float peak = 0.f; bool clip = false, undoEmpty = true;
  const char* msg = nullptr;
};

inline void drawKit(ui::Canvas& c, const View& v) {
  const ui::Theme& t = ui::T();
  c.clear(); ui::background(c);
  // header: title, folder, kit and battery; UNDO / FILL / SAVE KIT are touch buttons
  c.rect(0, 0, ui::W, 52, t.surface); c.line(0, 52, ui::W, 52, t.hair); c.rect(0, 0, 4, 52, t.accent[0]);
  c.print(18, 33, ui::kTitle, t.text, ui::Left, "KIT BUILDER");
  char b[160]; std::snprintf(b, sizeof b, "%.34s", v.dir); c.print(196, 24, ui::kSmall, t.dim, ui::Left, b);
  std::snprintf(b, sizeof b, "%s   %d/16 pads", v.kitName, v.padsUsed); c.print(196, 42, ui::kSmall, t.text, ui::Left, b);
  if (v.battery >= 0) { std::snprintf(b, sizeof b, "%d %%%s", v.battery, v.charging ? " +" : ""); c.print(668, 31, ui::kSmall, !v.charging && v.battery <= 20 ? t.bad : t.dim, ui::Right, b); }
  auto button = [&](float x, float w, const char* label, uint32_t col, bool hot) {
    c.rect(x, kSaveY, w, kSaveH, hot ? pal::withAlpha(col, 0.22f) : t.raised); c.frame(x, kSaveY, w, kSaveH, hot ? col : t.hair); c.print(x + w / 2, kSaveY + 19, ui::kSmall, col, ui::Centre, label); };
  button(kUndoX, kUndoW, "UNDO", v.undoEmpty ? t.faint : t.text, false);
  button(kFillX, kFillW, "FILL", t.text, false);
  button(kSaveX, kSaveW, "SAVE KIT", t.accent[0], true);

  // browser
  const bool bf = v.focus == kBrowser;
  ui::panel(c, kListX, 56, kListW, kRows * kRowH + 12, nullptr, t.accent[1]);
  if (bf) c.rect(kListX, 56, 3, kRows * kRowH + 12, t.accent[1]);
  if (v.nList == 0) c.print(kListX + 14, kListTop + 18, ui::kSmall, t.dim, ui::Left, "(no folders or .wav files here)");
  for (int r = 0; r < kRows; ++r) {
    const int i = v.top + r; if (i >= v.nList) break; const Entry& e = v.list[i]; const float y = float(kListTop + r * kRowH);
    if (i == v.sel) c.rect(kListX + 4, y, kListW - 8, float(kRowH - 2), bf ? pal::withAlpha(t.accent[1], 0.28f) : t.raised);
    if (e.dir) { c.frame(kListX + 12, y + 5, 12, 10, t.warn); c.rect(kListX + 12, y + 3, 6, 3, t.warn); }
    else if (e.cat >= 0) c.rect(kListX + 14, y + 6, 8, 8, catColour(e.cat));
    else c.rect(kListX + 16, y + 9, 4, 4, t.faint);
    char nm[64]; std::snprintf(nm, sizeof nm, "%.40s", e.name);
    c.print(kListX + 32, y + 15, 0.62f, e.dir ? t.warn : (i == v.sel ? t.value : t.text), ui::Left, nm);
  }
  ui::scrollbar(c, kListX + kListW - 6, kListTop, kRows * kRowH, v.nList, kRows, float(v.top));

  // pads
  const bool pf = v.focus == kPadsFocus;
  for (int i = 0; i < kPads; ++i) {
    const Pad& p = v.pads[i]; const float x = kPadX + float(i % 4) * kPadW + 3, y = kPadY + float(i / 4) * kPadH + 3, w = kPadW - 6, h = kPadH - 6;
    const uint32_t cc = catColour(p.cat);
    if (p.playing && t.glow) { c.rect(x - 4, y - 4, w + 8, h + 8, pal::withAlpha(cc, 0.18f)); }
    c.rect(x, y, w, h, p.playing ? pal::mix(t.raised, cc, 0.75f) : (p.assigned ? pal::mix(t.raised, cc, 0.18f) : t.track));
    c.rect(x, y, w, 3, p.assigned ? cc : pal::withAlpha(cc, 0.3f));
    if (i == v.cur) c.frame(x - 1, y - 1, w + 2, h + 2, pf ? t.value : t.dim);
    char n[8]; std::snprintf(n, sizeof n, "%d", i + 1); c.print(x + 7, y + 19, 0.55f, p.playing ? t.bg : t.faint, ui::Left, n);
    c.print(x + 7, y + 37, 0.58f, p.playing ? t.bg : cc, ui::Left, p.catName);
    if (p.warn) c.print(x + w - 8, y + 19, 0.6f, t.warn, ui::Right, "!");
    if (p.mute) c.print(x + w - 8, y + 37, 0.5f, t.bad, ui::Right, "M"); else if (p.solo) c.print(x + w - 8, y + 37, 0.5f, t.warn, ui::Right, "S");
    if (p.assigned) { char lb[24]; std::snprintf(lb, sizeof lb, "%.14s", p.label); c.print(x + 7, y + 60, 0.6f, p.playing ? t.bg : t.value, ui::Left, lb); }
  }

  // looper: the current pad's 16 steps
  const bool lf = v.focus == kLoop; const uint32_t sc = catColour(v.pads[v.cur].cat);
  for (int k = 0; k < kSteps; ++k) {
    const float x = kStepX + float(k) * kStepW + 1, w = kStepW - 2; const uint8_t vel = v.steps[k];
    c.rect(x, kStepY, w, kStepH, vel ? pal::mix(t.track, sc, 0.35f + 0.3f * float(vel)) : ((k / 4) % 2 ? t.raised : t.track));
    if (vel && t.glow) c.rect(x - 1, kStepY - 1, w + 2, kStepH + 2, pal::withAlpha(sc, 0.10f * float(vel)));
    if (k == v.playStep) c.rect(x, kStepY, w, 3, t.value);
    if (lf && k == v.stepCur) c.rect(x, kStepY + kStepH - 3, w, 3, t.warn);
  }
  const char* bl[4] = {v.running ? "STOP" : "PLAY", v.rec ? "REC ON" : "REC", "STARTER", "CLEAR"};
  for (int i = 0; i < 4; ++i) {
    const float x = kStepX + float(i) * (kBtnW + kBtnGap); const bool on = (i == 0 && v.running) || (i == 1 && v.rec); const uint32_t col = i == 1 ? t.bad : t.ok;
    c.rect(x, kBtnY, kBtnW, kBtnH, on ? pal::withAlpha(col, 0.8f) : t.raised); c.frame(x, kBtnY, kBtnW, kBtnH, on ? col : t.hair);
    c.print(x + kBtnW / 2, kBtnY + 17, ui::kSmall, on ? t.bg : t.text, ui::Centre, bl[i]);
  }
  auto slider = [&](float y, float frac, uint32_t col, const char* label) {
    c.print(kStepX, y + 9, 0.6f, t.text, ui::Left, label); c.rect(kBarX, y, kBarW, kBarH, t.track); ui::halo(c, kBarX, y, kBarW * ui::c01(frac), kBarH, col); c.rect(kBarX, y, kBarW * ui::c01(frac), kBarH, col); };
  std::snprintf(b, sizeof b, "%.0f BPM", double(v.bpm)); slider(kTempoY, v.bpmFrac, t.accent[1], b);
  std::snprintf(b, sizeof b, "swing %.0f %%", double(v.swingPct)); slider(kSwingY, v.swingFrac, t.accent[0], b);
  std::snprintf(b, sizeof b, "pad level %.0f %%", double(v.gain * 100.f)); slider(kGainY, v.gainFrac, t.accent[2], b);

  // output peak and pad / file info
  { float p = v.peak > 1.2f ? 1.2f : v.peak; c.rect(kPadX, 492, 452, 5, t.track); c.rect(kPadX, 492, 452 * (p / 1.2f), 5, p > 1.f ? t.bad : t.ok); }
  if (v.clip) c.print(944, 488, ui::kSmall, t.bad, ui::Right, "CLIP");
  c.print(14, 482, ui::kSmall, t.text, ui::Left, v.info);
  if (v.fileInfo) c.print(14, 500, 0.62f, t.accent[1], ui::Left, v.fileInfo);
  if (v.warnText) c.print(kPadX, 506, 0.62f, t.warn, ui::Left, v.warnText);

  // footer: the controls of the focused area
  if (v.focus == kBrowser) { const ui::Hint h[] = {{ui::GUpDown, "scroll"}, {ui::GCross, "play/open"}, {ui::GCircle, "up"}, {ui::GTriangle, "to pad"}, {ui::GSquare, "auto"}, {ui::GSelect, "next area"}, {ui::GStart, "save"}}; ui::footer(c, h, 7, "BROWSER", t.accent[1]); }
  else if (v.focus == kPadsFocus) { const ui::Hint h[] = {{ui::GUpDown, "move"}, {ui::GCross, "play"}, {ui::GSquare, "clear"}, {ui::GTriangle, "category"}, {ui::GSelect, "next area"}, {ui::GStart, "save"}}; ui::footer(c, h, 6, "PADS", t.value); }
  else { const ui::Hint h[] = {{ui::GLeftRight, "step"}, {ui::GCross, "on/accent"}, {ui::GTriangle, "play"}, {ui::GSquare, "mute"}, {ui::GCircle, "solo"}, {ui::GSelect, "next area"}}; ui::footer(c, h, 6, "LOOPER", t.warn); }
  if (v.msg) { c.rect(8, ui::H - 34 - 32, 944, 28, pal::withAlpha(t.raised, 0.96f)); c.rect(8, ui::H - 34 - 32, 3, 28, t.accent[0]); c.print(20, ui::H - 34 - 13, ui::kSmall, t.text, ui::Left, v.msg); }
}

}  // namespace kitui
