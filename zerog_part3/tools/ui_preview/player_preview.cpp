#include <string>
#include "../../vita/player/playerui.h"
#include "zerog/vis.h"
#include "dump.h"
using namespace playerui;
static zerog::ui::Canvas C;
int main(int argc, char** argv) {
  const std::string tn = argc > 1 ? argv[1] : "haze"; zerog::ui::setTheme(zerog::ui::themeFromText(("theme " + tn).c_str()));
  static const char* cols[6] = {"Recent", "All", "Beats", "Loops", "Masters", "Settings"};
  static Track tr[9]; const char* ti[9] = {"Purple Skies (final)", "Lucid Loop 92bpm", "Night Drive v3", "Haze Bounce", "Wishing Well flip", "Astral Keys", "Low End Theory test", "Moonwalk 140", "bad_header.wav"};
  const char* len[9] = {"3:12", "0:16", "2:58", "2:41", "3:30", "1:05", "0:44", "2:20", ""}; const char* tag[9] = {"48k/24", "44.1k/24", "48k/24", "44.1k/16", "96k/24", "48k/32f", "44.1k/24", "48k/24", "unsupported"};
  for (int i = 0; i < 9; ++i) { tr[i].title = ti[i]; tr[i].length = len[i]; tr[i].tag = tag[i]; tr[i].bad = i == 8; }
  BrowserView b; b.cols = cols; b.nCols = 6; b.col = 2; b.colPos = 2.f; b.rows = tr; b.nRows = 9; b.row = 2; b.rowPos = 2.f; b.nowTitle = "Purple Skies (final)"; b.nowProgress = 0.38f; b.nowTime = "1:13 / 3:12"; b.queueLen = 2;
  drawBrowser(C, b); dumpCanvas(C, ("/tmp/uiprev/player_browser_" + tn + ".txt").c_str());
  // now playing: the console scene underneath, then the overlay
  zerog::vis::hotColour() = zerog::ui::T().accent[4];
  zerog::analyze::Readout r; for (int i = 0; i < zerog::analyze::kBands; ++i) r.bands[i] = 0.4f + 0.4f * std::sin(float(i) * 0.5f); r.peakDb = -3.f; r.rmsDb = -14.f; r.peakHoldDb = -2.f; r.correlation = 0.5f; r.width = 0.3f;
  zerog::vis::Console cn; zerog::vis::PrimList pl; for (int k = 0; k < 30; ++k) { pl.clear(); cn.frame(r, 0.016f, pl); }
  PlayerView p; p.title = "Purple Skies (final)"; p.time = "1:13 / 3:12"; p.tag = "48k/24"; p.progress = 0.38f; p.queueLen = 2; p.coverSpace = true; p.scene = 2; p.overlay = true; p.peakDb = -3.f; p.rmsDb = -14.f; p.corr = 0.5f; p.width = 0.3f;
  drawPlayerOverlay(C, p);
  zerog::ui::Canvas both; both.clear(); for (int i = 0; i < pl.size(); ++i) { const auto& q = pl.at(i); both.prims.add(q.kind, q.x0, q.y0, q.x1, q.y1, q.col); }
  for (int i = 0; i < C.prims.size(); ++i) { const auto& q = C.prims.at(i); both.prims.add(q.kind, q.x0, q.y0, q.x1, q.y1, q.col); }
  for (int i = 0; i < C.textCount(); ++i) { const auto& t = C.text(i); both.print(t.x, t.y, t.size, t.col, zerog::ui::Align(t.align), t.s); }
  dumpCanvas(both, ("/tmp/uiprev/player_now_" + tn + ".txt").c_str());
}
