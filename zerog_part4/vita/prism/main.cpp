// ZERO-G PRISM CONSOLE (PS Vita): a four-slot effect console for a loop or a stem. Pick a WAV (or the built-in demo loop), load four of fourteen effect modules in the order you
// like, play with Amount and Tone from the sticks, record Gesture loops of your knob moves, keep presets, and bounce the result to a 24-bit WAV.
// The Vita has no line input, so this processes files; it is not a live pedal. Original design; no code or artwork from any commercial product.
//
// Honest limits: written on a PC and checked against the Vita headers with a host compiler only. Never built by the VitaSDK or run on a Vita until a CI log and your own report say so.
// The audio engine (include/zerog/prism.h) is tested on the PC; the CPU cost on the Vita is NOT measured (watch the load number on screen). Nothing here has been judged by ear.
// The audio thread takes a short lock every 256 frames, held by the screen only for microseconds: that bends the "no locks in the audio thread" rule on purpose, to keep the code simple.
// Output is soft-limited (about -4 dBFS peak). Start with the headphone volume low.
//
// Controls (also in the footer and in docs/PRISM.md): L/R or a tap on a pad edge = RACK / SOURCE / PRESETS. Quit: hold Select + Start for 1 s.
//   RACK: Left/Right slot, Up/Down module, left stick Y = Amount, left stick X = Tone, Cross bypass, Square record Amount lane, Triangle record Tone lane, Circle clear lanes of the slot,
//         Start play/stop, Select+Left/Right move the slot in the chain, Select+Up/Down BPM (Circle held = 10), Select+Triangle sync, Select+Square loop length, Select+Cross bounce.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/palette.h"
#include "zerog/prism.h"
#include "zerog/resample.h"
#include "zerog/wav.h"
#include "zerog/wavwrite.h"

namespace pal = zerog::pal;
namespace pr = zerog::prism;

static const char* kRoot = "ux0:data/zerog_prism";
static const char* kIn = "ux0:data/zerog_prism/in";
static const char* kOut = "ux0:data/zerog_prism/out";
static const char* kPresets = "ux0:data/zerog_prism/presets";
static constexpr size_t kMaxSeconds = 60;
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- shared with the audio thread ----------------------------------------------------------------------------------------------------
static pr::Prism gP; static SceKernelLwMutexWork gMutex; static std::vector<float> gSrc; static size_t gSrcFrames = 0, gPos = 0;
static volatile int gRun = 0, gPlay = 1, gBounce = 0, gErr = 0; static volatile float gLoad = 0.f, gWorst = 0.f; static SceUID gThread = -1;
struct Lock { Lock() { sceKernelLockLwMutex(&gMutex, 1, NULL); } ~Lock() { sceKernelUnlockLwMutex(&gMutex, 1); } };
static inline float limit(float x) { return tanhf(0.8f * x) * 0.6f; }

static int audioThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gErr = port; gRun = 0; return 0; }
  static float l[256], r[256]; static int16_t out[512]; const float deadlineUs = 256.f / 48000.f * 1e6f;
  while (gRun) {
    const uint64_t t0 = nowUs();
    if (gBounce || !gPlay) { memset(out, 0, sizeof out); sceAudioOutOutput(port, out); continue; }
    { Lock lk;
      for (int i = 0; i < 256; ++i) { if (gSrcFrames) { l[i] = gSrc[2 * gPos]; r[i] = gSrc[2 * gPos + 1]; if (++gPos >= gSrcFrames) gPos = 0; } else l[i] = r[i] = 0.f; }
      gP.process(l, r, 256); }
    for (int i = 0; i < 256; ++i) { out[2 * i] = int16_t(lrintf(limit(l[i]) * 32767.f)); out[2 * i + 1] = int16_t(lrintf(limit(r[i]) * 32767.f)); }
    const float used = float(nowUs() - t0) / deadlineUs; gLoad += (used - gLoad) * 0.05f; gWorst = std::max(gWorst * 0.999f, used);
    sceAudioOutOutput(port, out);
  }
  memset(out, 0, sizeof out); for (int i = 0; i < 4; ++i) sceAudioOutOutput(port, out);
  sceAudioOutReleasePort(port); return 0;
}

// ---- sources -------------------------------------------------------------------------------------------------------------------------
static std::string gSrcName = "Demo loop"; static std::string gNote;
static void makeDemo(std::vector<float>& v) {   // 2 bars at 100 BPM: kick, snare, hats and a minor chord stab. Only here so the app makes sound with no files.
  const double sr = 48000.0, beat = 60.0 / 100.0; const size_t n = size_t(8.0 * beat * sr); v.assign(n * 2, 0.f); uint32_t rng = 12345;
  auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return float(int32_t(rng >> 8) - 8388608) / 8388608.f; };
  auto add = [&](size_t i, float x) { if (i < n) { v[2 * i] += x; v[2 * i + 1] += x; } };
  for (int b = 0; b < 8; ++b) {
    const size_t s0 = size_t(double(b) * beat * sr);
    for (size_t k = 0; k < size_t(0.3 * sr); ++k) { const double t = double(k) / sr; const double f = 50.0 + 90.0 * exp(-t * 28.0); static double ph = 0; if (k == 0) ph = 0; ph += 6.2831853 * f / sr; add(s0 + k, float(0.7 * sin(ph) * exp(-t * 9.0))); }
    if (b % 2 == 1) for (size_t k = 0; k < size_t(0.18 * sr); ++k) { const double t = double(k) / sr; add(s0 + k, float(0.25 * rnd() * exp(-t * 22.0) + 0.2 * sin(6.2831853 * 190.0 * t) * exp(-t * 25.0))); }
    for (int h = 0; h < 2; ++h) { const size_t h0 = s0 + size_t(double(h) * 0.5 * beat * sr); static float p = 0; for (size_t k = 0; k < size_t(0.05 * sr); ++k) { const float x = rnd(); const float hp = x - p; p = x; add(h0 + k, 0.12f * hp * float(exp(-double(k) / sr * 70.0))); } }
    if (b % 4 == 0) for (size_t k = 0; k < size_t(1.4 * sr); ++k) { const double t = double(k) / sr; const double e = exp(-t * 2.2); add(s0 + k, float(0.07 * e * (sin(6.2831853 * 220.0 * t) + sin(6.2831853 * 261.63 * t) + sin(6.2831853 * 329.63 * t) + 0.5 * sin(6.2831853 * 110.0 * t)))); }
  }
}
static void setSource(std::vector<float>&& v, const std::string& name) { Lock lk; gSrc.swap(v); gSrcFrames = gSrc.size() / 2; gPos = 0; gP.restart(); gSrcName = name; }
static bool loadWavFile(const std::string& path, const std::string& name) {
  std::string raw; if (!zgfs::readAll(path.c_str(), raw, 48u * 1024u * 1024u)) { gNote = "could not read it (over 48 MB or unreadable): " + name; return false; }
  const zerog::wav::Info in = zerog::wav::parse(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), raw.size());
  if (!in.ok || in.channels < 1 || in.channels > 2) { gNote = std::string("not a usable WAV: ") + in.error; return false; }
  size_t frames = size_t(in.frames); const size_t cap = size_t(in.sampleRate) * kMaxSeconds; if (frames > cap) frames = cap;
  if (in.dataOffset + frames * in.blockAlign > raw.size()) frames = (raw.size() - size_t(in.dataOffset)) / std::max<size_t>(1, in.blockAlign);
  std::vector<float> pcm(frames * 2); zerog::wav::decode(in, reinterpret_cast<const uint8_t*>(raw.data()) + in.dataOffset, frames, pcm.data());
  std::vector<float> outv;
  if (in.sampleRate == 48000) outv.swap(pcm);
  else { zerog::resample::Polyphase rs; rs.init(in.sampleRate, 48000); outv.resize(rs.outCapacityFor(frames) * 2 + 2 * 256); size_t k = rs.process(pcm.data(), frames, outv.data(), rs.outCapacityFor(frames)); outv.resize(k * 2); }
  if (outv.size() < 2 * 2048) { gNote = "too short to loop: " + name; return false; }
  setSource(std::move(outv), name); gNote = "loaded " + name; return true;
}

// ---- files, presets, bounce ----------------------------------------------------------------------------------------------------------
struct Item { std::string name, path; };
static bool isWav(const std::string& n) { if (n.size() < 5) return false; std::string t = n.substr(n.size() - 4); for (char& c : t) c = char(tolower((unsigned char)c)); return t == ".wav"; }
static std::vector<Item> gFiles, gPresetFiles;
static void scanFiles() {
  gFiles.clear(); gFiles.push_back({"Demo loop (built in)", ""}); std::vector<zgfs::DirEntry> es; zgfs::listDir(kIn, es);
  std::sort(es.begin(), es.end(), [](const zgfs::DirEntry& a, const zgfs::DirEntry& b) { return a.name < b.name; });
  for (const auto& e : es) if (!e.dir && isWav(e.name)) gFiles.push_back({e.name, zgfs::join(kIn, e.name)});
}
static void scanPresets() {
  gPresetFiles.clear(); int n = 0; const pr::FactoryPreset* f = pr::factoryPresets(&n); for (int i = 0; i < n; ++i) gPresetFiles.push_back({std::string("* ") + f[i].name, ""});
  std::vector<zgfs::DirEntry> es; zgfs::listDir(kPresets, es); std::sort(es.begin(), es.end(), [](const zgfs::DirEntry& a, const zgfs::DirEntry& b) { return a.name < b.name; });
  for (const auto& e : es) if (!e.dir && e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".txt") == 0) gPresetFiles.push_back({e.name.substr(0, e.name.size() - 4), zgfs::join(kPresets, e.name)});
}
static void loadPreset(int i) {
  int nf = 0; pr::factoryPresets(&nf);
  if (i < nf) { Lock lk; pr::loadFactory(gP, i); gNote = "loaded " + gPresetFiles[size_t(i)].name.substr(2); return; }
  std::string t; if (!zgfs::readAll(gPresetFiles[size_t(i)].path.c_str(), t, 40000)) { gNote = "could not read that preset"; return; }
  Lock lk; gNote = gP.fromText(t) ? "loaded " + gPresetFiles[size_t(i)].name : "that preset file is damaged: nothing changed";
}
static void savePreset() {
  zgfs::mkdirs(kRoot); zgfs::mkdirs(kPresets); char nm[48]; int k = 1; std::string path;
  for (; k < 1000; ++k) { snprintf(nm, sizeof nm, "Prism %02d", k); path = zgfs::join(kPresets, std::string(nm) + ".txt"); if (!zgfs::exists(path.c_str())) break; }
  std::string t; { Lock lk; t = gP.toText(nm); } gNote = zgfs::writeText(path.c_str(), t) ? std::string("saved ") + nm : "could not write the preset"; scanPresets();
}
static void bounce() {   // renders the loaded source once (plus a 4 s tail) through the console exactly as it sounds, to a 24-bit stereo WAV
  gBounce = 1; sceKernelDelayThread(60000); zgfs::mkdirs(kRoot); zgfs::mkdirs(kOut);
  std::string base = gSrcName; for (char& c : base) if (!isalnum((unsigned char)c)) c = '_'; if (base.size() > 24) base.resize(24);
  char nm[96]; std::string path; for (int k = 1; k < 1000; ++k) { snprintf(nm, sizeof nm, "%s_prism_%02d.wav", base.c_str(), k); path = zgfs::join(kOut, nm); if (!zgfs::exists(path.c_str())) break; }
  const size_t tail = 4 * 48000, total = gSrcFrames + tail; bool ok = total > 0;
  SceUID fd = ok ? sceIoOpen(path.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777) : -1; ok = ok && fd >= 0;
  if (ok) { const std::vector<uint8_t> hdr = zerog::wav::makeHeader(zerog::wav::Fmt::Pcm24, 48000, 2, total); ok = !hdr.empty() && sceIoWrite(fd, hdr.data(), hdr.size()) == int(hdr.size()); }
  if (ok) {
    Lock lk; gP.restart(); static float l[4096], r[4096], il[8192]; static uint8_t enc[4096 * 6]; size_t pos = 0; uint64_t lastDraw = nowUs();
    while (pos < total && ok) {
      const size_t n = std::min<size_t>(4096, total - pos); for (size_t i = 0; i < n; ++i) { const size_t g = pos + i; l[i] = g < gSrcFrames ? gSrc[2 * g] : 0.f; r[i] = g < gSrcFrames ? gSrc[2 * g + 1] : 0.f; }
      gP.process(l, r, n); for (size_t i = 0; i < n; ++i) { il[2 * i] = limit(l[i]); il[2 * i + 1] = limit(r[i]); }
      const size_t bytes = zerog::wav::encode(zerog::wav::Fmt::Pcm24, il, n, 2, enc, sizeof enc, nullptr); ok = bytes && sceIoWrite(fd, enc, bytes) == int(bytes); pos += n;
      if (nowUs() - lastDraw > 250000) { lastDraw = nowUs(); vita2d_start_drawing(); vita2d_clear_screen(); zgui::background(); zgui::header(gFont, "PRISM  BOUNCE", "rendering", zgui::th().accent[0]); zgui::card(60, 200, 840, 90, zgui::th().accent[0], true); text(90, 240, zgui::th().value, 0.8f, "Rendering to a 24-bit WAV..."); zgui::meter(90, 260, 780, 12, float(pos) / float(total), zgui::th().accent[2]); vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers(); }
    }
    gP.restart();
  }
  if (fd >= 0) sceIoClose(fd);
  gNote = ok ? "bounced to " + path : "bounce failed (disk full or unreadable)"; gBounce = 0;
}

// ---- screens ---------------------------------------------------------------------------------------------------------------------------
static int gPage = 0, gSel = 0, gFileSel = 0, gPresetSel = 0, gRecLane = 0; static float gShown[pr::kSlots][2];
static void drawRack(float dt) {
  char b[160]; pr::Prism& p = gP;
  snprintf(b, sizeof b, "%s  %.0f BPM  sync %s  loop %d bar%s  %s   load %.0f%%", gSrcName.substr(0, 18).c_str(), double(p.bpm), p.sync ? "on" : "off", p.loopBars, p.loopBars > 1 ? "s" : "", gPlay ? "PLAYING" : "stopped", double(gLoad) * 100.0);
  zgui::header(gFont, "PRISM CONSOLE", b, zgui::th().accent[0]);
  for (int i = 0; i < 3; ++i) zgui::tab(gFont, 20.f + float(i) * 112.f, 56, 108, i == 0 ? "RACK" : (i == 1 ? "SOURCE" : "PRESETS"), gPage == i, zgui::th().accent[2]);
  for (int s = 0; s < pr::kSlots; ++s) {
    const float x = 20.f + float(s) * 232.f, y = 94.f; const pr::SlotState& st = p.slot[s]; const bool hot = s == gSel;
    zgui::card(x, y, 222, 262, hot ? zgui::th().accent[0] : zgui::th().accent[1], hot);
    snprintf(b, sizeof b, "SLOT %d%s", s + 1, st.bypass ? "   BYPASS" : (st.module == pr::kOff ? "   empty" : (st.amount > 0.02f ? "" : "   idle"))); text(x + 16, y + 28, st.bypass ? zgui::th().warn : zgui::th().dim, 0.5f, b);
    text(x + 16, y + 68, st.module == pr::kOff ? zgui::th().dim : zgui::th().value, 0.95f, pr::moduleName(st.module));
    if (st.module != pr::kOff) for (int k = 0; k < 2; ++k) {
      const float v = p.effective(s, k); const bool laneOn = (p.lane[0].has && p.lane[0].slot == s && p.lane[0].which == k) || (p.lane[1].has && p.lane[1].slot == s && p.lane[1].which == k);
      const bool rec = (p.lane[0].rec && p.lane[0].slot == s && p.lane[0].which == k) || (p.lane[1].rec && p.lane[1].slot == s && p.lane[1].which == k);
      text(x + 16, y + 114 + float(k) * 62, zgui::th().text, 0.5f, k == 0 ? pr::amountName(st.module) : pr::toneName(st.module));
      zgui::meter(x + 16, y + 124 + float(k) * 62, 190, 14, v, rec ? zgui::th().bad : (laneOn ? zgui::th().warn : (k == 0 ? zgui::th().accent[1] : zgui::th().accent[3])));
      snprintf(b, sizeof b, "%.2f%s", double(v), rec ? "  REC" : (laneOn ? "  loop" : "")); text(x + 16, y + 158 + float(k) * 62, rec ? zgui::th().bad : (laneOn ? zgui::th().warn : zgui::th().dim), 0.5f, b);
    }
  }
  // gesture loop position
  zgui::card(20, 366, 920, 56, zgui::th().warn, false); zgui::meter(36, 402, 888, 8, p.loopPhase(), zgui::th().warn);
  const int beats = p.loopBars * 4; for (int i = 0; i <= beats; ++i) vita2d_draw_rectangle(36.f + 888.f * float(i) / float(beats), 396, i % 4 == 0 ? 3.f : 1.f, 18, pal::withAlpha(zgui::th().value, 0.5f));
  snprintf(b, sizeof b, "GESTURE  lane 1: %s   lane 2: %s", p.lane[0].rec ? "recording" : (p.lane[0].has ? "playing" : "empty"), p.lane[1].rec ? "recording" : (p.lane[1].has ? "playing" : "empty")); text(36, 390, zgui::th().warn, 0.5f, b);
  text(20, 450, zgui::th().warn, 0.58f, gNote.c_str()); (void)dt;
  zgui::footer(gFont, "L/R page   Left/Right slot   Up/Down module   left stick: Y Amount, X Tone   Cross bypass   Start play/stop",
               "Square rec Amount lane   Triangle rec Tone lane   Circle clear lanes   Select+: arrows move slot / BPM, Triangle sync, Square loop, Cross bounce");
}
static void drawList(const char* title, const std::vector<Item>& items, int sel, const char* help1, const char* help2) {
  char b[160]; snprintf(b, sizeof b, "%s", gNote.empty() ? "" : gNote.c_str()); zgui::header(gFont, "PRISM CONSOLE", gSrcName.substr(0, 24).c_str(), zgui::th().accent[0]);
  for (int i = 0; i < 3; ++i) zgui::tab(gFont, 20.f + float(i) * 112.f, 56, 108, i == 0 ? "RACK" : (i == 1 ? "SOURCE" : "PRESETS"), gPage == i, zgui::th().accent[2]);
  const int vis = 9, n = int(items.size()); const int first = n <= vis ? 0 : std::max(0, std::min(sel - vis / 2, n - vis));
  for (int k = 0; k < vis && first + k < n; ++k) { const float y = 96.f + float(k) * 38.f; const bool hot = first + k == sel; zgui::card(20, y, 920, 34, zgui::th().accent[1], hot); text(36, y + 24, hot ? zgui::th().value : zgui::th().text, 0.62f, items[size_t(first + k)].name.c_str()); }
  if (items.size() <= 1 && !strcmp(title, "files")) text(36, 460, zgui::th().warn, 0.55f, "put .wav files in ux0:data/zerog_prism/in/ (up to 60 s, mono or stereo, any rate)");
  text(20, 462, zgui::th().warn, 0.58f, b); (void)title; zgui::footer(gFont, help1, help2);
}

int main(int, char**) {
  zgfs::mkdirs("ux0:data/zerog"); zgfs::mkdirs(kRoot); zgfs::mkdirs(kIn); zgfs::mkdirs(kOut); zgfs::mkdirs(kPresets);
  vita2d_init(); vita2d_set_clear_color(zgui::th().bg); gFont = vita2d_load_default_pgf(); zgui::loadTheme(); zgnav::init();
  sceKernelCreateLwMutex(&gMutex, "zg_prism", 0, 0, NULL);
  gP.prepare(48000.0, 20261205u); pr::loadFactory(gP, 1); { std::vector<float> d; makeDemo(d); setSource(std::move(d), "Demo loop"); } scanFiles(); scanPresets();
  gRun = 1; gThread = sceKernelCreateThread("zg_prism_audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL); if (gThread >= 0) sceKernelStartThread(gThread, 0, NULL); else { gRun = 0; gErr = gThread; }
  unsigned prev = 0; uint64_t last = nowUs(); bool quit = false; zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.quitCircleTriangle = false; float quitHold = 0.f; bool selHeld = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0; selHeld = sel; const zerog::nav::Out nv = gnav.update(pad, dt, navOpts); quitHold = nv.quitHold; if (nv.quit) quit = true;
    if (!quit) {
      if (nv.page) gPage = ((gPage + nv.page) % 3 + 3) % 3;
      if (gPage == 0) {
        if (sel) {
          if (down & SCE_CTRL_LEFT) { if (gSel > 0) { Lock lk; gP.swapSlots(gSel, gSel - 1); --gSel; } }
          if (down & SCE_CTRL_RIGHT) { if (gSel < pr::kSlots - 1) { Lock lk; gP.swapSlots(gSel, gSel + 1); ++gSel; } }
          if (down & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { Lock lk; gP.setBpm(gP.bpm + ((down & SCE_CTRL_UP) ? 1.f : -1.f) * ((pad.buttons & SCE_CTRL_CIRCLE) ? 10.f : 1.f)); gNote = "BPM " + std::to_string(int(gP.bpm)); }
          if (down & SCE_CTRL_TRIANGLE) { Lock lk; gP.sync = !gP.sync; gNote = gP.sync ? "rates and Echo follow the BPM" : "rates are free (Echo still follows the BPM)"; }
          if (down & SCE_CTRL_SQUARE) { Lock lk; gP.setLoopBars(gP.loopBars >= 8 ? 1 : gP.loopBars * 2); gNote = "Gesture loop " + std::to_string(gP.loopBars) + " bar(s); lanes cleared"; }
          if (down & SCE_CTRL_CROSS) bounce();
        } else {
          if (down & SCE_CTRL_LEFT) gSel = std::max(0, gSel - 1);
          if (down & SCE_CTRL_RIGHT) gSel = std::min(pr::kSlots - 1, gSel + 1);
          if (down & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { const int dir = (down & SCE_CTRL_UP) ? -1 : 1; Lock lk; const int m = ((int(gP.slot[gSel].module) + dir) % pr::kModules + pr::kModules) % pr::kModules; gP.setModule(gSel, m); gNote = std::string("slot ") + std::to_string(gSel + 1) + ": " + pr::moduleName(gP.slot[gSel].module) + " (a module sits in one slot at a time)"; }
          if (down & SCE_CTRL_CROSS) { Lock lk; gP.toggleBypass(gSel); }
          if (down & (SCE_CTRL_SQUARE | SCE_CTRL_TRIANGLE)) { Lock lk; if (gP.slot[gSel].module == pr::kOff) gNote = "put a module in the slot first"; else { gP.record(gRecLane, gSel, (down & SCE_CTRL_TRIANGLE) ? 1 : 0); gRecLane ^= 1; gNote = "recording one trip round the loop: move the stick"; } }
          if (down & SCE_CTRL_CIRCLE) { Lock lk; for (int l = 0; l < pr::kLanes; ++l) if (gP.lane[l].slot == gSel) gP.clearLane(l); gNote = "cleared this slot's Gesture lanes"; }
          if (down & SCE_CTRL_START) { gPlay = !gPlay; if (gPlay) { Lock lk; gP.restart(); gPos = 0; } }
          const float sy = (128.f - float(pad.ly)) / 128.f, sx = (float(pad.lx) - 128.f) / 128.f; Lock lk;
          if (std::fabs(sy) > 0.18f) gP.setAmount(gSel, gP.slot[gSel].amount + sy * dt * 0.7f);
          if (std::fabs(sx) > 0.18f) gP.setTone(gSel, gP.slot[gSel].tone + sx * dt * 0.7f);
          const float ry = (128.f - float(pad.ry)) / 128.f; if (std::fabs(ry) > 0.25f) gP.setBpm(gP.bpm + ry * dt * 25.f);
        }
      } else if (gPage == 1) {
        const int n = int(gFiles.size()); if (n) { if (nv.scroll) gFileSel = ((gFileSel + nv.scroll) % n + n) % n;
          if (down & SCE_CTRL_CROSS) { if (gFileSel == 0) { std::vector<float> d; makeDemo(d); setSource(std::move(d), "Demo loop"); gNote = "demo loop"; } else loadWavFile(gFiles[size_t(gFileSel)].path, gFiles[size_t(gFileSel)].name); }
          if (down & SCE_CTRL_TRIANGLE) scanFiles(); }
      } else {
        const int n = int(gPresetFiles.size()); if (n) { if (nv.scroll) gPresetSel = ((gPresetSel + nv.scroll) % n + n) % n; if (down & SCE_CTRL_CROSS) loadPreset(gPresetSel); }
        if (down & SCE_CTRL_TRIANGLE) savePreset();
      }
    }
    vita2d_start_drawing(); vita2d_clear_screen(); zgui::background();
    if (gPage == 0) drawRack(dt);
    else if (gPage == 1) drawList("files", gFiles, gFileSel, "Up/Down choose   Cross load (loops it)   Triangle rescan   L/R page", "WAVs are read from ux0:data/zerog_prism/in/   anything over 60 s is cut   other sample rates are converted to 48 kHz");
    else drawList("presets", gPresetFiles, gPresetSel, "Up/Down choose   Cross load   Triangle save the current rack as Prism NN   L/R page", "* = factory presets   yours live in ux0:data/zerog_prism/presets/   Gesture loops are saved with the preset");
    if (gErr) { char b[64]; snprintf(b, sizeof b, "Audio output error 0x%08X", (unsigned)gErr); text(20, 484, zgui::th().bad, 0.6f, b); }
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, zgui::th().accent[0]);
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers(); (void)selHeld;
  }
  gRun = 0; if (gThread >= 0) { sceKernelWaitThreadEnd(gThread, NULL, NULL); sceKernelDeleteThread(gThread); }
  sceKernelDeleteLwMutex(&gMutex); vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
