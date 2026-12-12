// ZERO-G SUMMER screen on the shared UI kit (include/zerog/ui.h). Platform-free: main.cpp fills a View each frame from its own state,
// drawSummer() lays it out, the Vita renders the canvas with vita2d, and tools/ui_preview renders the same canvas to a PNG on the PC.
// Layout: header with the nine pages (L/R), the page's rows on the left, a LIVE MONITOR panel on the right of every settings page
// (transport, loudness, peak, CPU, one bar per stem), so you hear and see the mix while you change it. Meters and Render use the full width.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include "zerog/ui.h"

namespace summerui {
namespace ui = ::zerog::ui;
namespace pal = ::zerog::pal;

enum Page { kStems, kMixer, kSumming, kFeel, kEq, kBus, kFinish, kMeters, kRender, kPages };
inline const char* const* pageNames() { static const char* const n[kPages] = {"STEMS", "MIXER", "SUMMING", "FEEL", "EQ", "BUS", "FINISH", "METERS", "RENDER"}; return n; }
// One accent per group of pages: sources violet, colour mint, EQ cyan, bus icy blue, measuring lemon.
inline uint32_t pageAccent(int p) { static const int g[kPages] = {0, 0, 2, 2, 1, 3, 3, 4, 4}; return ui::T().accent[g[p < 0 || p >= kPages ? 0 : p]]; }

struct Row { const char* label = ""; char value[48] = {0}; ui::RowStyle style = ui::RChoice; float norm = 0.f, defNorm = -1.f, zeroNorm = 0.5f; bool bipolar = false, disabled = false; };
struct File { const char* name = ""; int slot = -1; };   // slot: 0..7 if picked as a stem
constexpr int kMaxRows = 48, kMaxFiles = 400, kMaxStems = 8, kBands = 31, kMaxReport = 400;

struct View {
  int page = kStems;
  // settings pages
  const Row* rows = nullptr; int nRows = 0, cur = 0;
  const char* pageNote = nullptr;            // one line under the header (what this page does)
  // stems page
  bool fileList = true; const File* files = nullptr; int nFiles = 0, fileCur = 0;
  const char* stemTitle = nullptr;           // when a stem's own strip is open
  bool recording = false; float recSeconds = 0.f; unsigned recErr = 0;
  // live preview
  bool running = false, playing = false, reference = false, matched = false; float matchDb = 0.f;
  float momentary = -120.f, shortTerm = -120.f, peakDb = -120.f, corr = 1.f, cpu = 0.f; int underruns = 0, diskLate = 0; unsigned audioErr = 0;
  int nStems = 0; const char* stemNames[kMaxStems] = {nullptr}; float stemDb[kMaxStems] = {0}; float calDb = -18.f;
  float third[kBands] = {0};
  // render page
  bool rendering = false, renderDone = false; float progress = 0.f; const char* renderState = ""; float elapsed = 0.f;
  const char* const* report = nullptr; int nReport = 0, reportScroll = 0; int picked = 0;
  // message and quit
  const char* toast = nullptr; float toastAge = 99.f; float quitHold = 0.f;
};

inline float c01(float v) { return ui::c01(v); }

// The live monitor panel: what is playing and how it measures, on every settings page.
inline void monitor(ui::Canvas& c, const View& v, float x, float y, float w, float h, uint32_t acc) {
  const ui::Theme& t = ui::T();
  ui::panel(c, x, y, w, h, "LIVE MONITOR", acc);
  const char* st = !v.running ? "preview off" : (v.playing ? "PLAYING" : "PAUSED");
  const uint32_t sc = !v.running ? t.dim : (v.cpu > 0.85f || v.underruns > 0 ? t.bad : (v.playing ? t.ok : t.warn));
  c.disc(x + 18, y + 46, 5, sc); c.print(x + 30, y + 51, ui::kBody, sc, ui::Left, st);
  c.print(x + w - 12, y + 51, ui::kSmall, v.reference ? t.warn : t.dim, ui::Right, v.reference ? "REFERENCE (plain sum)" : "PROCESSED");
  if (!v.running) { c.print(x + 14, y + 80, ui::kSmall, t.dim, ui::Left, "Start plays a loop of the picked stems."); c.print(x + 14, y + 98, ui::kSmall, t.dim, ui::Left, "Turn the volume down first."); return; }
  char b[64];
  std::snprintf(b, sizeof b, "%.1f", double(v.shortTerm)); c.print(x + 14, y + 104, ui::kBig, t.value, ui::Left, b);
  c.print(x + 14 + 13.f * float(std::strlen(b)) + 8, y + 104, ui::kSmall, t.dim, ui::Left, "LUFS short-term");
  std::snprintf(b, sizeof b, "momentary %.1f", double(v.momentary)); c.print(x + w - 12, y + 104, ui::kSmall, t.dim, ui::Right, b);
  ui::meter(c, x + 14, y + 134, w - 28, 10, v.peakDb, v.peakDb, "PEAK dBFS");
  std::snprintf(b, sizeof b, "%.1f", double(v.peakDb)); c.print(x + w - 12, y + 128, ui::kSmall, v.peakDb > -1.f ? t.bad : t.dim, ui::Right, b);
  // stems: input level against the calibration zone (+-3 dB)
  float yy = y + 168; const float bx = x + 96, bw = w - 150;
  c.print(x + 14, yy, ui::kSmall, t.dim, ui::Left, "STEMS vs calibration");
  yy += 10;
  for (int i = 0; i < v.nStems && i < kMaxStems; ++i) {
    const float db = v.stemDb[i]; const uint32_t col = db > v.calDb + 3.f ? t.warn : (db < v.calDb - 3.f ? t.accent[3] : t.ok);
    char nm[16]; std::snprintf(nm, sizeof nm, "%.13s", v.stemNames[i] ? v.stemNames[i] : "?");
    c.print(x + 14, yy + 11, 0.6f, t.text, ui::Left, nm);
    c.rect(bx, yy + 3, bw, 7, t.track); ui::halo(c, bx, yy + 3, bw * c01((db + 60.f) / 60.f), 7, col); c.rect(bx, yy + 3, bw * c01((db + 60.f) / 60.f), 7, col);
    const float z0 = bx + bw * c01((v.calDb - 3.f + 60.f) / 60.f), z1 = bx + bw * c01((v.calDb + 3.f + 60.f) / 60.f);
    c.rect(z0, yy, z1 - z0, 1, t.value); c.rect(z0, yy + 12, z1 - z0, 1, t.value);
    std::snprintf(b, sizeof b, "%.0f", double(db)); c.print(x + w - 12, yy + 11, 0.6f, t.dim, ui::Right, b);
    yy += 17;
  }
  if (v.nStems == 0) { c.print(x + 14, yy + 14, ui::kSmall, t.dim, ui::Left, "no stems picked"); yy += 20; }
  // CPU and correlation
  yy = y + h - 48;
  c.print(x + 14, yy, ui::kSmall, t.dim, ui::Left, "CPU"); c.rect(x + 50, yy - 8, w - 120, 8, t.track); c.rect(x + 50, yy - 8, (w - 120) * c01(v.cpu), 8, v.cpu > 0.85f ? t.bad : acc);
  std::snprintf(b, sizeof b, "%.0f %%", double(v.cpu * 100.f)); c.print(x + w - 12, yy, ui::kSmall, v.cpu > 0.85f ? t.bad : t.text, ui::Right, b);
  std::snprintf(b, sizeof b, "corr %+.2f   under-runs %d   disk %d", double(v.corr), v.underruns, v.diskLate);
  c.print(x + 14, yy + 22, ui::kSmall, (v.corr < 0.f || v.underruns || v.diskLate) ? t.bad : t.dim, ui::Left, b);
}

inline void drawSummer(ui::Canvas& c, const View& v) {
  const ui::Theme& t = ui::T();
  c.clear(); ui::background(c);
  const uint32_t acc = pageAccent(v.page);
  char cpu[24]; std::snprintf(cpu, sizeof cpu, v.running ? "CPU %.0f %%" : "IDLE", double(v.cpu * 100.f));
  const ui::Chip chips[1] = {{cpu, !v.running ? t.faint : (v.cpu > 0.85f ? t.bad : (v.cpu > 0.6f ? t.warn : t.ok))}};
  ui::header(c, "SUMMER", pageNames(), kPages, v.page, chips, 1, acc, true);
  if (v.pageNote) c.print(16, 74, ui::kSmall, t.dim, ui::Left, v.pageNote);
  const float top = v.pageNote ? 86.f : 64.f;

  if (v.page == kMeters) {
    // full-width measuring page: the 1/3-octave spectrum and the loudness numbers
    ui::panel(c, 16, top, 600, 250, "SPECTRUM  1/3 octave", acc);
    const float gx = 30, gy = top + 38, gw = 572, gh = 176, bw = gw / float(kBands);
    for (int d = 0; d <= 72; d += 18) { const float yy = gy + gh * float(d) / 72.f; c.line(gx, yy, gx + gw, yy, pal::withAlpha(t.hair, 0.6f)); }
    for (int i = 0; i < kBands; ++i) {
      const float db = v.third[i], f = c01((db + 72.f) / 72.f), hh = gh * f; const uint32_t col = db > -6.f ? t.meterHi : (db > -18.f ? t.meterMid : t.meterLo);
      if (t.glow && hh > 1.f) c.rect(gx + float(i) * bw - 1, gy + gh - hh - 2, bw + 1, hh + 2, pal::withAlpha(col, 0.12f));
      c.rect(gx + float(i) * bw + 1, gy + gh - hh, bw - 3, hh > 1.f ? hh : 1.f, col);
    }
    const int idx[5] = {0, 7, 17, 27, 30}; const char* lab[5] = {"20", "100", "1k", "10k", "20k"};
    for (int k = 0; k < 5; ++k) c.print(gx + float(idx[k]) * bw, gy + gh + 16, 0.6f, t.faint, ui::Left, lab[k]);
    ui::panel(c, 632, top, 312, 250, "LOUDNESS", acc);
    char b[64];
    std::snprintf(b, sizeof b, "%.1f", double(v.shortTerm)); c.print(648, top + 84, ui::kBig * 1.3f, t.value, ui::Left, b); c.print(648, top + 108, ui::kSmall, t.dim, ui::Left, "LUFS short-term");
    std::snprintf(b, sizeof b, "momentary   %.1f LUFS", double(v.momentary)); c.print(648, top + 146, ui::kBody, t.text, ui::Left, b);
    std::snprintf(b, sizeof b, "peak        %.1f dBFS", double(v.peakDb)); c.print(648, top + 172, ui::kBody, v.peakDb > -1.f ? t.bad : t.text, ui::Left, b);
    std::snprintf(b, sizeof b, "correlation %+.2f", double(v.corr)); c.print(648, top + 198, ui::kBody, v.corr < 0.f ? t.bad : t.text, ui::Left, b);
    if (v.corr < 0.f) c.print(648, top + 218, ui::kSmall, t.bad, ui::Left, "negative: check polarity or mono");
    if (v.matched) { std::snprintf(b, sizeof b, "level matched %+.1f dB", double(v.matchDb)); c.print(648, top + 222, ui::kSmall, t.warn, ui::Left, b); }
    c.print(648, top + 240, ui::kSmall, v.reference ? t.warn : t.dim, ui::Left, v.reference ? "A/B: REFERENCE (plain sum)" : "A/B: PROCESSED");
    // stems against the calibration zone, two columns of four
    const float sy = top + 262, sh = ui::H - 34 - sy - 8; ui::panel(c, 16, sy, 928, sh, "STEMS vs calibration (+-3 dB zone)", acc);
    for (int i = 0; i < v.nStems && i < kMaxStems; ++i) {
      const float x = 30.f + float(i / 4) * 460.f, y = sy + 36.f + float(i % 4) * 20.f, bx = x + 110.f, bw = 290.f, db = v.stemDb[i];
      const uint32_t col = db > v.calDb + 3.f ? t.warn : (db < v.calDb - 3.f ? t.accent[3] : t.ok);
      char nm[16]; std::snprintf(nm, sizeof nm, "%.13s", v.stemNames[i] ? v.stemNames[i] : "?"); c.print(x, y + 10, 0.62f, t.text, ui::Left, nm);
      c.rect(bx, y + 2, bw, 8, t.track); c.rect(bx, y + 2, bw * c01((db + 60.f) / 60.f), 8, col);
      const float z0 = bx + bw * c01((v.calDb - 3.f + 60.f) / 60.f), z1 = bx + bw * c01((v.calDb + 3.f + 60.f) / 60.f); c.rect(z0, y - 1, z1 - z0, 1, t.value); c.rect(z0, y + 11, z1 - z0, 1, t.value);
      std::snprintf(b, sizeof b, "%.1f", double(db)); c.print(bx + bw + 40, y + 10, 0.62f, t.dim, ui::Right, b);
    }
    if (v.nStems == 0) c.print(30, sy + 50, ui::kSmall, t.dim, ui::Left, "no stems picked");
  } else if (v.page == kRender) {
    ui::panel(c, 16, top, 928, ui::H - 34 - top - 8, "RENDER  (writes ux0:data/zerog_summer/out)", acc);
    char b[96];
    if (!v.rendering && !v.renderDone) { std::snprintf(b, sizeof b, "Ready: %d stem(s) picked. Cross starts the render.", v.picked); c.print(32, top + 60, ui::kBody, t.text, ui::Left, b); }
    else {
      c.rect(32, top + 46, 896, 14, t.track); ui::halo(c, 32, top + 46, 896 * c01(v.progress), 14, acc); c.rect(32, top + 46, 896 * c01(v.progress), 14, v.renderDone ? t.ok : acc);
      std::snprintf(b, sizeof b, "%.0f %%   %s", double(v.progress * 100.f), v.renderState ? v.renderState : ""); c.print(32, top + 84, ui::kBody, t.text, ui::Left, b);
      if (v.rendering && v.progress > 0.02f) { std::snprintf(b, sizeof b, "%.0f s elapsed, about %.0f s left (estimate)", double(v.elapsed), double(v.elapsed * (1.f - v.progress) / v.progress)); c.print(928, top + 84, ui::kSmall, t.dim, ui::Right, b); }
    }
    for (int i = 0; i < 16 && v.reportScroll + i < v.nReport; ++i) c.print(32, top + 120 + float(i) * 19.f, 0.62f, t.text, ui::Left, v.report[v.reportScroll + i]);
    ui::scrollbar(c, 936, top + 106, ui::H - 34 - top - 130, v.nReport, 16, float(v.reportScroll));
  } else if (v.page == kStems && v.fileList) {
    const float lx = 16, lw = 576;
    if (v.nFiles == 0) { c.print(lx + 14, top + 40, ui::kBody, t.warn, ui::Left, "No .wav files found."); c.print(lx + 14, top + 64, ui::kSmall, t.dim, ui::Left, "Copy stems (16/24/32-bit or float, mono or stereo) into ux0:data/zerog_summer/in,"); c.print(lx + 14, top + 82, ui::kSmall, t.dim, ui::Left, "then pick Rescan."); }
    const int vis = int((ui::H - 34 - top - 12) / ui::kRowH); int first = v.fileCur - vis / 2; if (first > v.nFiles - vis) first = v.nFiles - vis; if (first < 0) first = 0;
    for (int i = 0; i < vis && first + i < v.nFiles; ++i) {
      const File& f = v.files[first + i]; const float y = top + float(i) * ui::kRowH; const bool sel = first + i == v.fileCur;
      if (sel) { c.rect(lx, y, lw, ui::kRowH - 2, t.raised); c.rect(lx, y, 3, ui::kRowH - 2, acc); }
      if (f.slot >= 0) { c.rect(lx + 12, y + 7, 22, 18, pal::withAlpha(acc, 0.85f)); char s[12]; std::snprintf(s, sizeof s, "%d", f.slot + 1); c.print(lx + 23, y + 21, ui::kSmall, t.value, ui::Centre, s); }
      else c.frame(lx + 12, y + 7, 22, 18, t.hair);
      c.print(lx + 46, y + 22, ui::kBody, sel ? t.text : (f.slot >= 0 ? t.text : t.dim), ui::Left, f.name);
    }
    ui::scrollbar(c, lx + lw + 4, top, ui::H - 34 - top - 10, v.nFiles, vis, float(first));
    monitor(c, v, 608, top, 336, ui::H - 34 - top - 8, acc);
    if (v.recording) { char b[80]; std::snprintf(b, sizeof b, "RECORDING  %.1f s   (Circle stops and saves; max 120 s)", double(v.recSeconds)); c.rect(16, ui::H - 34 - 40, 576, 32, pal::withAlpha(t.bad, 0.9f)); c.print(30, ui::H - 34 - 18, ui::kBody, t.value, ui::Left, b); }
    if (v.recErr) { char b[48]; std::snprintf(b, sizeof b, "Mic problem: error 0x%08X", v.recErr); c.print(30, ui::H - 34 - 48, ui::kSmall, t.bad, ui::Left, b); }
  } else {
    const float lx = 16, lw = 576;
    if (v.stemTitle) { c.print(lx + 14, top + 14, ui::kSmall, acc, ui::Left, v.stemTitle); }
    const float ly = v.stemTitle ? top + 24 : top;
    const int vis = int((ui::H - 34 - ly - 8) / ui::kRowH); int first = v.cur - vis / 2; if (first > v.nRows - vis) first = v.nRows - vis; if (first < 0) first = 0;
    for (int i = 0; i < vis && first + i < v.nRows; ++i) {
      const Row& r = v.rows[first + i];
      ui::RowSpec rs{r.label, r.value, r.style, r.norm, r.bipolar, r.defNorm, first + i == v.cur, false, r.disabled};
      rs.zeroNorm = r.zeroNorm;
      ui::row(c, lx, ly + float(i) * ui::kRowH, lw, rs, acc);
    }
    ui::scrollbar(c, lx + lw + 4, ly, ui::H - 34 - ly - 10, v.nRows, vis, float(first));
    monitor(c, v, 608, top, 336, ui::H - 34 - top - 8, acc);
  }
  if (v.audioErr) { char b[48]; std::snprintf(b, sizeof b, "Audio output error 0x%08X", v.audioErr); c.print(ui::W - 16, 74, ui::kSmall, t.bad, ui::Right, b); }

  // footer
  if (v.page == kMeters) { const ui::Hint h[] = {{ui::GL, "page"}, {ui::GStart, "play"}, {ui::GTriangle, "restart"}, {ui::GSquare, "A/B"}, {ui::GCircle, "match level"}}; ui::footer(c, h, 5, nullptr); }
  else if (v.page == kRender) { const ui::Hint h[] = {{ui::GL, "page"}, {ui::GCross, "render"}, {ui::GCircle, "cancel"}, {ui::GUpDown, "report"}}; ui::footer(c, h, 4, nullptr); }
  else if (v.page == kStems && v.fileList) { const ui::Hint h[] = {{ui::GL, "page"}, {ui::GCross, "pick"}, {ui::GTriangle, "strips"}, {ui::GCircle, "record"}, {ui::GStart, "play"}}; ui::footer(c, h, 5, "hold Circle+Triangle: quit"); }
  else { const ui::Hint h[] = {{ui::GL, "page"}, {ui::GUpDown, "row"}, {ui::GLeftRight, "change"}, {ui::GCross, "toggle"}, {ui::GSquare, "reset"}, {ui::GStart, "play"}}; ui::footer(c, h, 6, "hold Circle: big steps"); }
  ui::toast(c, v.toast, v.toastAge, acc, 6.f);
  if (v.quitHold > 0.f) c.rect(0, ui::H - 4, ui::W * c01(v.quitHold), 4, t.bad);
}

}  // namespace summerui
