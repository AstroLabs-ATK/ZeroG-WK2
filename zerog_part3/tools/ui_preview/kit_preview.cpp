#include <string>
#include "../../vita/kitbuilder/kitui.h"
#include "dump.h"
using namespace kitui;
static zerog::ui::Canvas C;
int main(int argc, char** argv) {
  const std::string tn = argc > 1 ? argv[1] : "haze"; zerog::ui::setTheme(zerog::ui::themeFromText(("theme " + tn).c_str()));
  static Entry L[14]; const char* nm[14] = {"..", "Drums Vol 2", "kick_dusty_01.wav", "kick_808_long.wav", "snare_crack.wav", "clap_wide.wav", "hat_closed_tight.wav", "hat_open_wash.wav", "rim_click.wav", "tom_low.wav", "perc_shaker.wav", "crash_dark.wav", "fx_riser.wav", "808_glide_C.wav"};
  const int cat[14] = {-1, -1, 0, 0, 1, 2, 3, 4, 6, 5, 9, 8, 11, 10};
  for (int i = 0; i < 14; ++i) { L[i].name = nm[i]; L[i].dir = i < 2; L[i].cat = cat[i]; }
  View v; v.dir = "ux0:data/zerog_kits/samples/Drums Vol 2"; v.kitName = "Kit 004"; v.padsUsed = 11; v.battery = 64; v.list = L; v.nList = 14; v.sel = 4; v.focus = kPadsFocus;
  const char* cn[12] = {"Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Tom", "Rim", "Perc", "Cymbal", "Shaker", "808 Bass", "FX"};
  const int pc[16] = {0, 0, 1, 1, 2, 6, 3, 3, 4, 5, 5, 7, 7, 8, 9, 10};
  const char* lab[16] = {"kick_dusty_01", "kick_808_long", "snare_crack", "", "clap_wide", "rim_click", "hat_closed", "", "hat_open_wash", "tom_low", "", "perc_shaker", "", "crash_dark", "", "808_glide_C"};
  for (int i = 0; i < 16; ++i) { v.pads[i].cat = pc[i]; v.pads[i].catName = cn[pc[i]]; v.pads[i].label = lab[i]; v.pads[i].assigned = lab[i][0] != 0; }
  v.pads[2].playing = true; v.pads[5].warn = true; v.pads[11].mute = true; v.cur = 2;
  const uint8_t st[16] = {0, 0, 0, 0, 2, 0, 0, 1, 0, 0, 0, 0, 2, 0, 1, 0}; for (int k = 0; k < 16; ++k) v.steps[k] = st[k];
  v.playStep = 6; v.running = true; v.bpm = 92; v.bpmFrac = 0.35f; v.swingPct = 18; v.swingFrac = 0.18f; v.gain = 1.f; v.gainFrac = 0.66f; v.undoEmpty = false;
  v.info = "Pad 3  Snare  snare_crack  44.1 kHz 24-bit stereo 0.42 s"; v.fileInfo = "File: 44.1 kHz 24-bit stereo, 0.42 s"; v.peak = 0.7f;
  drawKit(C, v); dumpCanvas(C, ("/tmp/uiprev/kit_" + tn + ".txt").c_str());
}
