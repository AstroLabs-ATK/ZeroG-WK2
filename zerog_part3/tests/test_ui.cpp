// Tests for include/zerog/ui.h and the FX settings screen (vita/fx/app/fxscreen.h).
#include <cmath>
#include <set>
#include <string>
#include "harness.h"
#include "../vita/fx/app/fxscreen.h"
using namespace zgfxapp;
namespace ui = zerog::ui;

static bool onScreen(const ui::Canvas& c) {
  for (int i = 0; i < c.prims.size(); ++i) { const auto& p = c.prims.at(i); if (!std::isfinite(p.x0) || !std::isfinite(p.y0)) return false;
    if (p.kind != zerog::vis::Disc && p.kind != zerog::vis::Ring && (p.x0 < -1 || p.x1 > ui::W + 1 || p.y0 < -1 || p.y1 > ui::H + 1)) return false; }
  for (int i = 0; i < c.textCount(); ++i) { const auto& t = c.text(i); if (t.x < 0 || t.x > ui::W || t.y < 8 || t.y > ui::H) return false; }
  return true;
}

void run_ui() {
  // UI1: every settings row is on exactly one tab
  { std::multiset<int> seen; for (int t = 0; t < T_COUNT; ++t) { const int* r; const int n = tabRows(t, &r); for (int i = 0; i < n; ++i) seen.insert(r[i]); }
    bool once = true; for (int id = 0; id < R_COUNT; ++id) once = once && seen.count(id) == 1;
    TRUE_("UI1", "fxscreen", "every one of the settings rows appears on exactly one tab", once && int(seen.size()) == R_COUNT); }
  // UI2: every tab, every selected row, with and without plugin status: drawn inside the screen and inside the canvas caps
  { static ui::Canvas c; fx::Params p = fx::defaults(); StatusView live; live.valid = true; live.load = 0.9f; live.worst = 1.2f; live.peakDb = 3.f; live.reductionDb = 30.f; live.shed = 2;
    bool ok = true; int maxP = 0, maxT = 0;
    for (int th = 0; th < 3; ++th) { ui::setTheme(th == 2 ? ui::haze() : (th ? ui::nebula() : ui::graphite()));
    for (int t = 0; t < T_COUNT; ++t) { const int* r; const int n = tabRows(t, &r);
      for (int s = 0; s < n; ++s) for (int v = 0; v < 2; ++v) { ScreenState ss; ss.tab = t; ss.sel[t] = s; ss.fine = v; ss.toast = "Saved"; ss.toastAge = 0.5f;
        drawFx(c, p, ss, v ? live : StatusView()); ok = ok && onScreen(c); maxP = std::max(maxP, c.prims.size()); maxT = std::max(maxT, c.textCount()); } } }
    ui::setTheme(ui::haze());
    TRUE_("UI2", "fxscreen", "all tabs and rows, in both themes, draw inside the 960x544 screen", ok);
    MAX_("UI2b", "fxscreen", "primitives per frame stay well under the 1500 cap", maxP, 1200, "prims");
    MAX_("UI2c", "fxscreen", "text items per frame stay under the 200 cap", maxT, 190, "texts"); }
  // UI2d: every row of every tab can be scrolled into view (its label is drawn when it is selected), section headings included
  { static ui::Canvas c; fx::Params p = fx::defaults(); bool all = true; std::string miss;
    for (int t = 0; t < T_COUNT; ++t) { const int* r; const int n = tabRows(t, &r);
      for (int s2 = 0; s2 < n; ++s2) { ScreenState ss; ss.tab = t; ss.sel[t] = s2; drawFx(c, p, ss, StatusView()); char lab[48]; prettyLabel(r[s2], lab, sizeof lab); bool found = false;
        for (int k = 0; k < c.textCount(); ++k) if (std::string(c.text(k).s) == lab && c.text(k).y < ui::H - 34) found = true;
        if (!found) { all = false; miss = lab; } } }
    TRUE_("UI2d", "fxscreen", "every row on every tab is reachable by scrolling (the Compressor rows too)", all); if (!all) std::printf("  not reachable: %s\n", miss.c_str()); }
  // UI3: bars: a bipolar 0 dB value draws no fill; frequency bars are logarithmic
  { fx::Params p = fx::defaults(); p.trimDb = 0.f; const float n = normOf(p, R_TRIM); const float z = (0.f - kRows[R_TRIM].lo) / (kRows[R_TRIM].hi - kRows[R_TRIM].lo);
    fx::Params q = p; q.eq[2].hz = std::sqrt(kRows[R_B2F].lo * kRows[R_B2F].hi);
    TRUE_("UI3", "fxscreen", "0 dB sits at the zero point of its bar, and the geometric middle of a frequency range sits mid-bar", std::fabs(n - z) < 1e-5f && std::fabs(normOf(q, R_B2F) - 0.5f) < 0.01f); }
  // UI4: the EQ graph the screen draws matches the plugin's own filter maths
  { fx::Params p = fx::defaults(); p.eq[1].gainDb = 6.f; p.eq[1].hz = 1000.f; const fx::BandCo co = fx::bandDesign(48000.0, 1, 1000.0, 6.0, p.eq[1].q);
    TRUE_("UI4", "fxscreen", "a +6 dB peak at 1 kHz reads +6 dB at 1 kHz and about 0 dB two decades away", std::fabs(fx::bandMagDb(48000.0, co, 1000.0) - 6.0) < 0.05 && std::fabs(fx::bandMagDb(48000.0, co, 20.0)) < 0.3); }
  // UI5: formatting
  { char b[24]; ui::fmtDb(b, sizeof b, -0.02f); const std::string z = b; ui::fmtHz(b, sizeof b, 1500.f); const std::string k = b; ui::fmtHz(b, sizeof b, 120.f); const std::string h = b;
    TRUE_("UI5", "ui", "readouts: -0.02 dB shows +0.0 dB, 1500 Hz shows 1.5 kHz, 120 Hz shows 120 Hz", z == "+0.0 dB" && k == "1.5 kHz" && h == "120 Hz"); }
  // UI6: the canvas refuses text beyond its cap instead of overflowing
  { static ui::Canvas c; c.clear(); int ok = 0; for (int i = 0; i < 300; ++i) ok += c.print(10, 20, 1.f, 0, ui::Left, "x");
    TRUE_("UI6", "ui", "the 201st text item is refused, nothing overflows", ok == ui::Canvas::kMaxText && c.textCount() == ui::Canvas::kMaxText); }
  // UI7: theme choice from ux0:data/zerog/ui.txt
  { TRUE_("UI7", "ui", "\"theme nebula\" picks nebula; graphite and haze by name; missing or unknown text gives haze; no orange accent in either theme",
          &ui::themeFromText("textscale 1.25\ntheme nebula\n") == &ui::nebula() && &ui::themeFromText("theme = nebula") == &ui::nebula() && &ui::themeFromText("theme sunset") == &ui::haze() && &ui::themeFromText(nullptr) == &ui::haze() && &ui::themeFromText("theme graphite") == &ui::graphite() && &ui::themeFromText("theme haze") == &ui::haze() && ui::haze().accent[2] != zerog::pal::orange
          && ui::graphite().accent[2] != zerog::pal::orange && ui::nebula().accent[2] != zerog::pal::orange && ui::graphite().reduction != zerog::pal::orange); }
}
