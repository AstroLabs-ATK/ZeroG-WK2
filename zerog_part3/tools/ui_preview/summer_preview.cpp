// Summer screens with made-up data, dumped for render.py.
#include <string>
#include "../../vita/summer/summerui.h"
#include "dump.h"
using namespace summerui;
static zerog::ui::Canvas C;
int main(int argc, char** argv) {
  const std::string tn = argc > 1 ? argv[1] : "haze"; zerog::ui::setTheme(zerog::ui::themeFromText(("theme " + tn).c_str()));
  static Row rows[12]; const char* labs[12] = {"Summing model", "Bus impedance", "Summing resistor", "Tolerance", "Coupling cap", "Make-up amp", "Make-up gain", "Crosstalk", "Noise floor", "Hum", "Drive", "Reference (plain sum)"};
  for (int i = 0; i < 12; ++i) { rows[i].label = labs[i]; rows[i].style = i == 11 ? zerog::ui::RToggle : (i < 6 && i != 0 ? zerog::ui::RChoice : zerog::ui::RSlider); rows[i].norm = 0.15f + 0.07f * float(i); rows[i].defNorm = 0.5f; std::snprintf(rows[i].value, sizeof rows[i].value, i == 0 ? "Passive voltage sum" : (i == 11 ? "off" : "%.1f dB"), double(-12.f + 2.f * float(i))); }
  rows[0].style = zerog::ui::RChoice; rows[6].bipolar = true; rows[6].zeroNorm = 0.5f;
  static File files[10]; const char* fn[10] = {"01 Kick.wav", "02 Snare.wav", "03 Hats.wav", "04 808.wav", "05 Keys L.wav", "06 Keys R.wav", "07 Pad.wav", "08 Vox lead.wav", "09 Vox dbl.wav", "10 FX riser.wav"};
  for (int i = 0; i < 10; ++i) { files[i].name = fn[i]; files[i].slot = i < 7 ? i : -1; }
  static const char* rep[6] = {"render 48 kHz 24-bit, 7 stems, 3:12", "passive sum: -6.2 dB bus loss, make-up +6.0 dB", "integrated -14.2 LUFS, true peak -1.1 dBTP", "per-stem clip stage: 0 overs", "output: ux0:data/zerog_summer/out/mix_20261211_2010.wav", "time 41.8 s (4.6x real time)"};
  View v; v.running = true; v.playing = true; v.momentary = -13.2f; v.shortTerm = -14.1f; v.peakDb = -2.4f; v.corr = 0.42f; v.cpu = 0.58f; v.nStems = 7; v.calDb = -18.f;
  for (int i = 0; i < 7; ++i) { v.stemNames[i] = fn[i]; v.stemDb[i] = -24.f + 3.f * float(i); }
  for (int i = 0; i < kBands; ++i) v.third[i] = -20.f - 1.2f * float(i) + 8.f * std::sin(float(i) * 0.7f);
  v.files = files; v.nFiles = 10; v.fileCur = 3; v.rows = rows; v.nRows = 12; v.cur = 6; v.report = rep; v.nReport = 6;
  const struct { int page; const char* name; } shots[] = {{kStems, "stems"}, {kSumming, "summing"}, {kMeters, "meters"}, {kRender, "render"}};
  for (const auto& s : shots) { View w = v; w.page = s.page; if (s.page == kSumming) w.pageNote = "Component values are adjustable models, not measurements of any unit."; if (s.page == kRender) { w.renderDone = true; w.progress = 1.f; w.renderState = "done"; }
    drawSummer(C, w); char p[96]; std::snprintf(p, sizeof p, "/tmp/uiprev/summer_%s_%s.txt", tn.c_str(), s.name); dumpCanvas(C, p); }
}
