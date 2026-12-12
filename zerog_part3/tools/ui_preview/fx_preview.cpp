// Builds the FX settings screen in a few states and dumps each for render.py.
#include "../../vita/fx/app/fxscreen.h"
#include "dump.h"
#include <string>
using namespace zgfxapp;
static zerog::ui::Canvas C;
int main(int argc, char** argv) {
  const std::string tn = argc > 1 ? argv[1] : "graphite"; zerog::ui::setTheme(zerog::ui::themeFromText(("theme " + tn).c_str()));
  fx::Params p = fx::defaults(); p.enabled = 1; fx::applyPreset(p, 1); p.eq[1].gainDb = 3.5f; p.eq[1].hz = 220; p.eq[3].gainDb = -2.5f; p.eq[3].hz = 3500; p.modOn[1] = 1; p.modAmt[1] = 0.62f; p.tubeMode = 4;
  StatusView st; st.valid = true; st.ports = 1; st.load = 0.52f; st.worst = 0.66f; st.predictedPct = 31.f; st.peakDb = -4.2f; st.reductionDb = 2.8f;
  ScreenState s;
  const char* names[T_COUNT] = {"main", "eq", "character", "stereo", "system"};
  const int sels[T_COUNT] = {2, 2, 3, 0, 1};
  for (int t = 0; t < T_COUNT; ++t) { s.tab = t; s.sel[t] = sels[t]; if (t == 0) { s.toast = "Saved as boot default"; s.toastAge = 0.8f; } else s.toast = nullptr;
    drawFx(C, p, s, st); char path[64]; std::snprintf(path, sizeof path, "/tmp/uiprev/%s_%s.txt", tn.c_str(), names[t]); dumpCanvas(C, path); }
  return 0;
}
