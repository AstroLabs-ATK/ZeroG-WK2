// ZERO-G FX settings screen, drawn with the shared UI kit (include/zerog/ui.h). Platform-free: the Vita app renders the canvas with
// vita2d, tests/test_ui.cpp checks it, and tools/ui_preview renders it to a PNG on the PC.
// Layout: header with five tabs (L/R), the tab's parameter list on the left, a context panel on the right that shows what the list
// means (the EQ curve the plugin applies, the selected stage as a knob with its measured CPU cost, live meters), footer with button hints.
#pragma once
#include <cstring>
#include "appmodel.h"
#include "zerog/ui.h"

namespace zgfxapp {
namespace ui = ::zerog::ui;
namespace pal = ::zerog::pal;

enum Tab { T_MAIN, T_EQ, T_CHAR, T_STEREO, T_SYSTEM, T_COUNT };
inline const char* const* tabNames() { static const char* const n[T_COUNT] = {"MAIN", "EQ", "CHARACTER", "STEREO", "SYSTEM"}; return n; }
inline uint32_t tabAccent(int t) {
  return ui::T().accent[t < 0 || t >= T_COUNT ? 0 : t];
}
// Rows of each tab, in display order. Every row id appears in exactly one tab (tested).
inline int tabRows(int t, const int** out) {
  static const int main_[] = {R_ENABLE, R_PRESET, R_TRIM, R_OUT, R_LIMITER, R_DITHER, R_SAVE};
  static const int eq[] = {R_B0G, R_B0F, R_B1G, R_B1F, R_B2G, R_B2F, R_B3G, R_B3F, R_B4G, R_B4F};
  static const int chr[] = {R_LEV_ON, R_LEV_AMT, R_TUBE_ON, R_TUBE_AMT, R_TUBE_COLOUR, R_TUBE_MODE, R_IRON_ON, R_IRON_AMT, R_TAPE_ON, R_TAPE_AMT, R_COMP_ON, R_COMP_AMT, R_COMP_CHAR};
  static const int st[] = {R_WIDTH, R_MONO, R_XFEED};
  static const int sys[] = {R_GOVERNOR, R_BUDGET, R_USB};
  switch (t) {
    case T_MAIN: *out = main_; return int(sizeof main_ / sizeof main_[0]);
    case T_EQ: *out = eq; return int(sizeof eq / sizeof eq[0]);
    case T_CHAR: *out = chr; return int(sizeof chr / sizeof chr[0]);
    case T_STEREO: *out = st; return int(sizeof st / sizeof st[0]);
    default: *out = sys; return int(sizeof sys / sizeof sys[0]);
  }
}
// Stage (0..4 = Leveler, Tube, Iron, Tape, Comp) a character row belongs to, or -1.
inline int stageOf(int id) {
  switch (id) {
    case R_LEV_ON: case R_LEV_AMT: return 0;
    case R_TUBE_ON: case R_TUBE_AMT: case R_TUBE_COLOUR: case R_TUBE_MODE: return 1;
    case R_IRON_ON: case R_IRON_AMT: return 2;
    case R_TAPE_ON: case R_TAPE_AMT: return 3;
    case R_COMP_ON: case R_COMP_AMT: case R_COMP_CHAR: return 4;
    default: return -1;
  }
}
inline const char* stageName(int s) { static const char* n[5] = {"Leveler", "Tube", "Iron", "Tape", "Compressor"}; return n[s < 0 ? 0 : (s > 4 ? 4 : s)]; }
// Tube cost per quality mode, % of one core at 444 MHz: measured on a PCH-1000 by the M1 app on 2026-12-11.
inline float tubeCostPct(int mode) { static const float c[6] = {2.57f, 5.95f, 5.63f, 9.03f, 9.48f, 17.93f}; return c[mode < 0 ? 0 : (mode > 5 ? 5 : mode)]; }

// Label without the unit (the value carries it) and a formatted value with its unit.
inline void prettyLabel(int id, char* b, size_t n) {
  std::snprintf(b, n, "%s", kRows[id].name);
  const size_t l = std::strlen(b);
  if (l > 3 && (std::strcmp(b + l - 3, " dB") == 0 || std::strcmp(b + l - 3, " Hz") == 0)) b[l - 3] = 0;
  switch (id) {   // the EQ tab groups rows by band, so the band name is in the section heading
    case R_B0G: case R_B1G: case R_B2G: case R_B3G: case R_B4G: std::snprintf(b, n, "Gain"); break;
    case R_B0F: case R_B1F: case R_B2F: case R_B3F: case R_B4F: std::snprintf(b, n, "Frequency"); break;
    case R_LEV_AMT: case R_TUBE_AMT: case R_IRON_AMT: case R_TAPE_AMT: case R_COMP_AMT: std::snprintf(b, n, "Amount"); break;
    case R_LEV_ON: case R_TUBE_ON: case R_IRON_ON: case R_TAPE_ON: case R_COMP_ON: std::snprintf(b, n, "Active"); break;
    case R_TUBE_COLOUR: std::snprintf(b, n, "Colour"); break;
    case R_TUBE_MODE: std::snprintf(b, n, "Quality"); break;
    case R_COMP_CHAR: std::snprintf(b, n, "Character"); break;
    case R_USB: std::snprintf(b, n, "USB bridge"); break;
    case R_SAVE: std::snprintf(b, n, "Save as boot default (edits are already live)"); break;
    default: break;
  }
}
inline void prettyValue(const fx::Params& p, int id, char* b, size_t n) {
  const float v = get(p, id);
  switch (id) {
    case R_TRIM: case R_OUT: case R_B0G: case R_B1G: case R_B2G: case R_B3G: case R_B4G: ui::fmtDb(b, n, v); return;
    case R_B0F: case R_B1F: case R_B2F: case R_B3F: case R_B4F: ui::fmtHz(b, n, v); return;
    case R_LEV_AMT: case R_TUBE_AMT: case R_IRON_AMT: case R_TAPE_AMT: case R_COMP_AMT: ui::fmtPct(b, n, v); return;
    case R_WIDTH: std::snprintf(b, n, "%.0f %%", double(v * 100.f)); return;
    case R_XFEED: std::snprintf(b, n, "%.0f %%", double(v * 200.f)); return;   // 0..0.5 shown as 0..100 % of the maximum
    case R_BUDGET: std::snprintf(b, n, "%.0f %% of a block", double(v * 100.f)); return;
    case R_SAVE: std::snprintf(b, n, "press X"); return;
    default: valueText(p, id, b, n); return;
  }
}
inline float normOf(const fx::Params& p, int id) {
  const Row& r = kRows[id]; const float v = get(p, id);
  if (r.kind == Toggle) return v != 0 ? 1.f : 0.f;
  if (r.kind != Slider || r.hi <= r.lo) return 0.f;
  if (id == R_B0F || id == R_B1F || id == R_B2F || id == R_B3F || id == R_B4F)   // frequency bars are logarithmic, like the graph
    return ui::c01(std::log(v / r.lo) / std::log(r.hi / r.lo));
  return ui::c01((v - r.lo) / (r.hi - r.lo));
}
inline bool isBipolar(int id) { const Row& r = kRows[id]; return r.kind == Slider && r.lo < 0.f && r.hi > 0.f; }
inline bool rowDisabled(const fx::Params& p, int id) {
  const int s = stageOf(id);
  if (s >= 0 && kRows[id].kind != Toggle && !p.modOn[s]) return true;
  if (id == R_BUDGET && !p.governor) return true;
  return false;
}
// EQ band (0..4) of a row, or -1.
inline int bandOf(int id) { return (id >= R_B0G && id <= R_B4F) ? (id - R_B0G) / 2 : -1; }

struct StatusView {   // what the app knows about the in-game plugin (from ZgfxStatusBlob)
  bool valid = false; unsigned ports = 0, shed = 0, late = 0;
  float load = 0, worst = 0, predictedPct = 0, peakDb = -90, reductionDb = 0;
};
struct ScreenState {
  int tab = T_MAIN; int sel[T_COUNT] = {0, 0, 0, 0, 0};
  bool fine = false;
  const char* toast = nullptr; float toastAge = 99.f; uint32_t toastCol = pal::aquamarine;
};
inline int selectedId(const ScreenState& s) { const int* r; const int n = tabRows(s.tab, &r); int i = s.sel[s.tab]; i = i < 0 ? 0 : (i >= n ? n - 1 : i); return r[i]; }

inline void drawFx(ui::Canvas& c, const fx::Params& p, const ScreenState& s, const StatusView& st) {
  c.clear(); ui::background(c);
  const uint32_t acc = tabAccent(s.tab);
  char load[24]; std::snprintf(load, sizeof load, st.valid ? "DSP %.0f %%" : "DSP --", double(st.load * 100.f));
  const ui::Chip chips[2] = {{load, !st.valid ? ui::T().faint : (st.load > 0.85f ? ui::T().bad : (st.load > 0.6f ? ui::T().warn : ui::T().ok))}, {p.enabled ? "FX ON" : "BYPASS", p.enabled ? ui::T().accent[0] : ui::T().dim}};
  ui::header(c, "ZERO-G FX", tabNames(), T_COUNT, s.tab, chips, 2, acc);

  // ---- parameter list (left)
  const float lx = 16, ly = 64, lw = 540;
  const int* rows; const int n = tabRows(s.tab, &rows);
  const int sel = s.sel[s.tab];
  // Lay the list out first (section headings take space too), then scroll by pixels so the selected row is always fully on screen.
  // (Scrolling by row count ignored the headings, so the last Compressor rows could never be reached.)
  static const char* bands[5] = {"BAND 1  LOW SHELF", "BAND 2  PEAK", "BAND 3  PEAK", "BAND 4  PEAK", "BAND 5  HIGH SHELF"};
  static const char* stages[5] = {"LEVELER", "TUBE", "IRON", "TAPE", "COMPRESSOR"};
  float rowY[32], headY[32]; int headOf[32]; float total = 0.f; int prevGroup = -2;
  for (int i = 0; i < n && i < 32; ++i) {
    const int id = rows[i]; const int group = s.tab == T_EQ ? bandOf(id) : (s.tab == T_CHAR ? stageOf(id) : -1);
    headOf[i] = (group != prevGroup && group >= 0) ? group : -1; prevGroup = group;
    if (headOf[i] >= 0) { headY[i] = total; total += 24.f; }
    rowY[i] = total; total += ui::kRowH;
  }
  const float viewH = ui::H - 34.f - ly - 6.f; const int si = sel < 0 ? 0 : (sel >= n ? n - 1 : sel);
  float scroll = rowY[si] + ui::kRowH * 0.5f - viewH * 0.5f;
  if (scroll > total - viewH) scroll = total - viewH; if (scroll < 0.f) scroll = 0.f;
  for (int i = 0; i < n && i < 32; ++i) {
    const int id = rows[i];
    if (headOf[i] >= 0) { const float hy = headY[i] - scroll; if (hy >= -1.f && hy + 24.f <= viewH + 1.f) ui::section(c, lx, ly + hy, lw, s.tab == T_EQ ? bands[headOf[i]] : stages[headOf[i]], acc); }
    const float y = rowY[i] - scroll; if (y < -1.f || y + ui::kRowH > viewH + 1.f) continue;
    char lab[48], val[40]; prettyLabel(id, lab, sizeof lab); prettyValue(p, id, val, sizeof val);
    const Row& r = kRows[id];
    ui::RowSpec rs{lab, val, r.kind == Toggle ? ui::RToggle : (r.kind == Slider ? ui::RSlider : (r.kind == Choice ? ui::RChoice : ui::RAction)),
                   normOf(p, id), isBipolar(id), -1.f, i == sel, s.fine, rowDisabled(p, id)};
    if (r.kind == Slider) { const fx::Params d = fx::defaults(); rs.defNorm = normOf(d, id); if (rs.bipolar) rs.zeroNorm = (0.f - r.lo) / (r.hi - r.lo); }
    ui::row(c, lx, ly + y, lw, rs, acc);
  }
  if (total > viewH) { const float tbh = viewH * viewH / total, ty = ly + (viewH - tbh) * (scroll / (total - viewH)); c.rect(lx + lw + 4, ly, 3, viewH, ui::T().track); c.rect(lx + lw + 4, ty, 3, tbh, ui::T().dim); }

  // ---- context panel (right)
  const float px = 580, py = 64, pw = 364, ph = ui::H - 34 - 64 - 12;
  const int id = selectedId(s);
  switch (s.tab) {
    case T_EQ: {
      ui::panel(c, px, py, pw, ph, "RESPONSE  (what the plugin applies)", acc);
      float marks[fx::kBands][2];
      for (int b = 0; b < fx::kBands; ++b) { marks[b][0] = p.eq[b].hz; marks[b][1] = p.eq[b].gainDb; }
      auto mag = [&](float hz) { double d = 0; for (int b = 0; b < fx::kBands; ++b) if (p.eq[b].gainDb != 0.f) d += fx::bandMagDb(48000.0, fx::bandDesign(48000.0, b, p.eq[b].hz, p.eq[b].gainDb, p.eq[b].q), hz); return float(d); };
      ui::responseGraph(c, px + 12, py + 38, pw - 24, 230, 12.f, mag, marks, fx::kBands, bandOf(id), acc);
      const int b = bandOf(id);
      char g[16], f[16]; ui::fmtDb(g, sizeof g, p.eq[b].gainDb); ui::fmtHz(f, sizeof f, p.eq[b].hz);
      c.printf(px + 14, py + 300, ui::kBody, ui::T().text, ui::Left, "Band %d   %s at %s", b + 1, g, f);
      c.print(px + 14, py + 324, ui::kSmall, ui::T().dim, ui::Left, p.eq[b].gainDb == 0.f ? "0 dB = band bypassed (costs nothing)" : (b == 0 || b == 4 ? "shelf: lifts or cuts everything past the corner" : "peak: bell around the frequency"));
      c.print(px + 14, py + 346, ui::kSmall, ui::T().dim, ui::Left, "hold Square for fine steps");
      break; }
    case T_CHAR: {
      const int stg = stageOf(id);
      static const char* up[5] = {"LEVELER", "TUBE", "IRON", "TAPE", "COMPRESSOR"}; const char* t = up[stg];
      ui::panel(c, px, py, pw, ph, t, acc);
      char v[16]; ui::fmtPct(v, sizeof v, p.modAmt[stg]);
      ui::knob(c, px + pw / 2, py + 120, 62, p.modAmt[stg], false, p.modOn[stg] ? acc : ui::T().faint, "AMOUNT", p.modOn[stg] ? v : "off");
      float yy = py + 250;
      if (stg == 1) {
        c.printf(px + 14, yy, ui::kBody, ui::T().text, ui::Left, "%s, %s", tubeColourName(p.modSel[1]), tubeModeName(p.tubeMode)); yy += 24;
        const float pct = tubeCostPct(p.tubeMode);
        c.printf(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "Tube cost %.1f %% of a core at 444 MHz (measured)", double(pct)); yy += 14;
        c.rect(px + 14, yy, pw - 28, 6, ui::T().track); c.rect(px + 14, yy, (pw - 28) * ui::c01(pct / 20.f), 6, pct > 12.f ? ui::T().warn : acc); yy += 22;
        c.print(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "Under load the guard steps 4x > 2x > ADAA first.");
      } else if (stg == 4) {
        c.printf(px + 14, yy, ui::kBody, ui::T().text, ui::Left, "Character: %s", compCharName(p.modSel[4])); yy += 24;
        char gr[16]; ui::fmtDb(gr, sizeof gr, st.valid ? -st.reductionDb : 0.f);
        c.printf(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "gain reduction now %s", st.valid ? gr : "-- (start a game)");
      } else {
        static const char* blurb[5] = {"Rides the level towards a steady loudness.", "", "Transformer weight: low-end saturation.", "Tape: soft saturation and a gentle top roll-off.", ""};
        c.print(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, blurb[stg]);
      }
      break; }
    case T_STEREO: {
      ui::panel(c, px, py, pw, ph, "STEREO FIELD", acc);
      const float cx = px + pw / 2, cy = py + 170, r = 110;
      c.ring(cx, cy, r, 1.f, ui::T().hair); c.line(cx, cy - r, cx, cy + r, ui::T().hair); c.line(cx - r, cy, cx + r, cy, ui::T().hair);
      const float wv = p.mono ? 0.f : ui::c01(p.width / 2.f), spread = r * (0.15f + 0.85f * wv);
      for (int k = 0; k < 24; ++k) { const float t = float(k) / 23.f - 0.5f; c.disc(cx + t * 2.f * spread, cy - 30.f + 60.f * std::fabs(std::sin(float(k) * 1.7f)) * 0.5f, 3.f, pal::withAlpha(acc, 0.85f)); }
      c.print(cx - r, cy + r + 22, ui::kSmall, ui::T().dim, ui::Left, "L"); c.print(cx + r, cy + r + 22, ui::kSmall, ui::T().dim, ui::Right, "R");
      c.print(px + 14, py + ph - 20, ui::kSmall, ui::T().dim, ui::Left, p.mono ? "Mono: both sides summed" : (p.width > 1.f ? "Wider than the source" : (p.width < 1.f ? "Narrower than the source" : "Unchanged width")));
      break; }
    case T_SYSTEM: {
      ui::panel(c, px, py, pw, ph, "IN-GAME PLUGIN", acc);
      if (!st.valid) { c.print(px + 14, py + 60, ui::kBody, ui::T().dim, ui::Left, "No status yet."); c.print(px + 14, py + 84, ui::kSmall, ui::T().dim, ui::Left, "Start a game: the plugin reports every 250 ms."); break; }
      float yy = py + 50;
      c.printf(px + 14, yy, ui::kBody, ui::T().text, ui::Left, "%u audio port(s)", st.ports); yy += 30;
      c.print(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "load (smoothed / worst block)"); yy += 10;
      c.rect(px + 14, yy, pw - 28, 10, ui::T().track); c.rect(px + 14, yy, (pw - 28) * ui::c01(st.load), 10, st.load > 0.85f ? ui::T().bad : acc);
      c.rect(px + 14 + (pw - 28) * ui::c01(st.worst) - 1, yy - 3, 2, 16, ui::T().value);
      c.rect(px + 14 + (pw - 28) * ui::c01(p.budget) - 1, yy - 3, 2, 16, ui::T().warn); yy += 30;
      c.printf(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "%.0f %% now, %.0f %% worst, budget %.0f %% (amber)", double(st.load * 100), double(st.worst * 100), double(p.budget * 100)); yy += 22;
      c.printf(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, "predicted %.1f %% of a core", double(st.predictedPct)); yy += 22;
      c.printf(px + 14, yy, ui::kSmall, st.shed ? ui::T().warn : ui::T().dim, ui::Left, "guard steps taken: %u   late blocks: %u", st.shed, st.late); yy += 30;
      c.print(px + 14, yy, ui::kSmall, ui::T().dim, ui::Left, p.usb ? "USB bridge on: status in ux0:data/zerog/usb_status.txt" : "USB bridge off");
      break; }
    default: {
      ui::panel(c, px, py, pw, ph, "OUTPUT", acc);
      ui::meter(c, px + 14, py + 62, pw - 28, 12, st.valid ? st.peakDb : -90.f, st.valid ? st.peakDb : -90.f, "PEAK  dBFS");
      const float gr = st.valid ? ui::c01(st.reductionDb / 12.f) : 0.f;
      c.print(px + 14, py + 104, ui::kSmall, ui::T().dim, ui::Left, "GAIN REDUCTION");
      c.rect(px + 14, py + 110, pw - 28, 12, ui::T().track); c.rect(px + 14 + (pw - 28) * (1.f - gr), py + 110, (pw - 28) * gr, 12, ui::T().reduction);
      char b[48]; std::snprintf(b, sizeof b, st.valid ? "%.1f dBFS peak   %.1f dB reduction" : "start a game to see levels", double(st.peakDb), double(st.reductionDb));
      c.print(px + 14, py + 146, ui::kSmall, ui::T().text, ui::Left, b);
      c.printf(px + 14, py + 190, ui::kBody, ui::T().text, ui::Left, "Preset: %s", fx::presetName(p.preset));
      c.print(px + 14, py + 214, ui::kSmall, ui::T().dim, ui::Left, "Changing the preset keeps the USB switch.");
      c.print(px + 14, py + 250, ui::kSmall, ui::T().dim, ui::Left, "Triangle toggles bypass for a quick A/B.");
      break; }
  }
  // ---- footer
  const ui::Hint hints[] = {{ui::GL, "tab"}, {ui::GUpDown, "row"}, {ui::GLeftRight, "change"}, {ui::GSquare, "fine"}, {ui::GTriangle, "A/B"}, {ui::GStart, "save for reboot"}, {ui::GSelect, "reset"}, {ui::GCircle, "exit"}};
  char status[64]; std::snprintf(status, sizeof status, "%s", st.valid ? (st.shed ? "guard is stepping down to stay on time" : "plugin running") : "plugin idle");
  ui::footer(c, hints, 8, status, st.valid && st.shed ? ui::T().warn : ui::T().dim);
  ui::toast(c, s.toast, s.toastAge, s.toastCol);
}

}  // namespace zgfxapp
