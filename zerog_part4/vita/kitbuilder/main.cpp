// ZERO-G KIT BUILDER (Vita): browse WAV one-shots, audition them, lay out a 16-pad drum kit and save it as a folder with category sub-folders
// (Kick, Snare, Clap, Closed Hat, ...) plus a flat _PADS folder in pad order, ready to load on an MPC or SP-404. Saved files are exact copies.
// NEVER BUILT OR RUN ON A VITA YET. All logic is in include/zerog/kitbuilder.h (tested on a PC); this file does listing, copying, audio output and drawing.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <psp2/motion.h>
#include <psp2/power.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/kitbuilder.h"
#include "zerog/looper.h"
#include "zerog/kitextras.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
using namespace zerog::kit;

extern "C" { int _newlib_heap_size_user = 96 * 1024 * 1024; }   // up to 16 pads + 1 audition sample held in memory (6 s each at most)

static const char* kRoot = "ux0:data/zerog_kits";
static const char* kStart = "ux0:data";
static vita2d_pgf* gFont = nullptr;
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }
static float textW(float s, const char* t) { return float(vita2d_pgf_text_width(gFont, s, t)); }
static void clipText(float x, float y, uint32_t c, float s, const std::string& t, float maxW) {
  std::string u = t; while (u.size() > 3 && textW(s, u.c_str()) > maxW) u.erase(u.size() - 1);
  if (u.size() < t.size() && u.size() > 3) { u.erase(u.size() - 2); u += ".."; }
  text(x, y, c, s, u.c_str());
}

// ---- audio ----------------------------------------------------------------------------------------------------------------------------
static SceKernelLwMutexWork gMu; static PadMixer gMix; static Looper gLoop; static volatile int gRun = 1; static volatile float gPeakShown = 0.f;
static const float kOutGain = 0.7f;   // headroom for layering several pads; the mixer clamps at full scale and the screen shows a CLIP flag
struct Lock { Lock() { sceKernelLockLwMutex(&gMu, 1, nullptr); } ~Lock() { sceKernelUnlockLwMutex(&gMu, 1); } };
static int audioThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) return port;
  static float f[512]; static int16_t o[512];
  while (gRun) {
    { Lock l; gLoop.render(gMix, f, 256); gPeakShown = gMix.takePeak(); }   // the looper fires its steps at exact samples inside the block
    for (int i = 0; i < 512; ++i) { float v = f[i] * kOutGain * 32767.f; v = v > 32767.f ? 32767.f : (v < -32768.f ? -32768.f : v); o[i] = int16_t(v); }
    sceAudioOutOutput(port, o);
  }
  sceAudioOutReleasePort(port); return 0;
}

// ---- state ---------------------------------------------------------------------------------------------------------------------------
enum Focus { kBrowser, kPadsFocus, kLoop };
static std::string gDir = kStart; static std::vector<Entry> gList; static int gSel = 0, gTop = 0;
static Kit gKit; static Loaded gPadAudio[kPads]; static Loaded gAud; static int gCur = 0; static Focus gFocus = kBrowser;
static UndoLog gUndo; static bool gNoUndo = false; static std::string gPadWarn[kPads]; static bool gSessionDirty = false; static uint64_t gSessionAt = 0;
static std::string gKitName = "Kit 001", gMsg; static uint64_t gMsgUntil = 0; static uint32_t gAudFor = ~0u;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void say(const std::string& m, double sec = 4.0) { gMsg = m; gMsgUntil = nowUs() + uint64_t(sec * 1e6); }

static void refresh() {
  std::vector<zgfs::DirEntry> v; gList.clear();
  if (zgfs::listDir(gDir.c_str(), v)) for (const auto& e : v) { Entry x; x.name = e.name; x.dir = e.dir; x.size = e.bytes; gList.push_back(x); }
  sortAndFilter(gList); if (gSel >= int(gList.size())) gSel = int(gList.size()) - 1;
  if (gSel < 0) gSel = 0;
  gTop = 0; gAudFor = ~0u;
}
static std::string existingKitNameFree() {
  std::vector<zgfs::DirEntry> v; std::vector<std::string> names; if (zgfs::listDir(kRoot, v)) for (const auto& e : v) if (e.dir) names.push_back(e.name);
  return nextKitName(names);
}
static bool loadFile(const std::string& path, Loaded& out, std::string& err) {
  std::string raw; if (!zgfs::readAll(path.c_str(), raw, 32u << 20)) { err = "could not read (or over 32 MB)"; return false; }
  if (!loadForAudition(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), out, 6.0)) { err = out.info.error[0] ? out.info.error : "unreadable"; return false; }
  return true;
}
static void audition(const std::string& path) {
  std::string err;
  { Lock l; gMix.stop(kAudition); }
  Loaded tmp; if (!loadFile(path, tmp, err)) { say("Cannot play: " + err); return; }
  { Lock l; gMix.stop(kAudition); gAud = tmp; gMix.setSample(kAudition, gAud.st48.data(), gAud.st48.size() / 2); gMix.trigger(kAudition); }
}
static void setPadSample(int p) { Lock l; gMix.setSample(p, gPadAudio[p].st48.empty() ? nullptr : gPadAudio[p].st48.data(), gPadAudio[p].st48.size() / 2); }
// The looper can trigger a pad at any moment, so a pad's sample is stopped, replaced and re-pointed inside ONE lock; the old buffer is freed after the lock is released.
static void swapPadAudio(int p, Loaded& other) { Lock l; gMix.stop(p); std::swap(gPadAudio[p], other); gMix.setSample(p, gPadAudio[p].st48.empty() ? nullptr : gPadAudio[p].st48.data(), gPadAudio[p].st48.size() / 2); }
static void assign(int p, const std::string& path, bool hear = true) {
  std::string err; Loaded tmp; if (!loadFile(path, tmp, err)) { say("Cannot assign: " + err); return; }
  if (!gNoUndo) gUndo.push(p, gKit.pad[p]);
  gPadWarn[p] = statsWarning(sampleStats(tmp.st48.data(), tmp.st48.size() / 2)); gSessionDirty = true;
  Pad& pd = gKit.pad[p]; pd.src = path; pd.label = stem(baseName(path)); pd.rate = tmp.info.sampleRate; pd.bits = tmp.info.bits; pd.channels = tmp.info.channels; pd.seconds = tmp.seconds;
  swapPadAudio(p, tmp); if (hear) { Lock l; gMix.trigger(p); }   // hear the new sound at once; a running loop keeps going and uses it from its next hit
}
static void clearPad(int p) { if (!gNoUndo && gKit.pad[p].assigned()) gUndo.push(p, gKit.pad[p]); gPadWarn[p].clear(); gSessionDirty = true; Loaded none; swapPadAudio(p, none); gKit.clear(p); { Lock l; gLoop.pat.clearPad(p); } }
static void swapPads(int a, int b) {
  if (!gNoUndo) gUndo.pushSwap(a, b);
  std::swap(gPadWarn[a], gPadWarn[b]); gSessionDirty = true;
  gKit.swap(a, b);
  { Lock l; gMix.stop(a); gMix.stop(b); std::swap(gPadAudio[a], gPadAudio[b]); std::swap(gLoop.pat.gain[a], gLoop.pat.gain[b]); std::swap(gLoop.pat.mute[a], gLoop.pat.mute[b]); std::swap(gLoop.pat.solo[a], gLoop.pat.solo[b]);
    for (int k = 0; k < kSteps; ++k) std::swap(gLoop.pat.vel[a][k], gLoop.pat.vel[b][k]);   // the pattern travels with the sound
    for (int q : {a, b}) gMix.setSample(q, gPadAudio[q].st48.empty() ? nullptr : gPadAudio[q].st48.data(), gPadAudio[q].st48.size() / 2); }
}
static int nextEmpty(int from) { for (int i = 1; i <= kPads; ++i) { const int p = (from + i) % kPads; if (!gKit.pad[p].assigned()) return p; } return from; }
static void autoAssign(const std::string& path) {
  const int g = guessCategory(baseName(path)); int p = gCur;
  if (g >= 0) {
    int found = -1; for (int i = 0; i < kPads && found < 0; ++i) if (gKit.pad[i].cat == g && !gKit.pad[i].assigned()) found = i;
    if (found < 0) { for (int i = 0; i < kPads && found < 0; ++i) if (!gKit.pad[i].assigned()) found = i; if (found >= 0) gKit.pad[found].cat = Cat(g); }
    if (found >= 0) p = found;
  }
  assign(p, path); gCur = p; say(std::string("Pad ") + std::to_string(p + 1) + ": " + kCatFolder[gKit.pad[p].cat]);
}
static uint32_t gRnd = 2463534242u;
static uint32_t rnd() { gRnd ^= gRnd << 13; gRnd ^= gRnd >> 17; gRnd ^= gRnd << 5; return gRnd; }
static void undoLast() {
  UndoEntry e; if (!gUndo.pop(e)) { say("Nothing to undo"); return; }
  gNoUndo = true;
  if (e.kind == UndoEntry::kSwap) swapPads(e.pad, e.other);               // a swap undoes itself
  else if (e.before.assigned()) { std::string err; Loaded t; if (loadFile(e.before.src, t, err)) assign(e.pad, e.before.src, true); else { clearPad(e.pad); say("Undo: the earlier file is gone"); } gKit.pad[e.pad].cat = e.before.cat; }
  else { clearPad(e.pad); gKit.pad[e.pad].cat = e.before.cat; }
  gNoUndo = false; gCur = e.pad; say("Undone (" + std::to_string(gUndo.size()) + " more steps back)");
}
static void fillFromFolder() {
  std::vector<std::string> files; for (const Entry& e : gList) if (!e.dir && isWavName(e.name)) files.push_back(joinPath(gDir, e.name));
  const std::vector<Fill> plan = planAutoFill(gKit, files); if (plan.empty()) { say("Nothing to fill: no free pads, or no .wav files in this folder"); return; }
  int n = 0; for (const Fill& f : plan) { assign(f.pad, f.file, false); if (gKit.pad[f.pad].src == f.file) ++n; }
  say("Filled " + std::to_string(n) + " free pads from this folder, matched by name. Undo steps them back.", 6);
}
static void shakePick() {   // shake the Vita: put a random file of this folder on the current pad (same category first)
  std::vector<std::string> same, any; for (const Entry& e : gList) { if (e.dir || !isWavName(e.name)) continue; any.push_back(e.name); if (guessCategory(e.name) == int(gKit.pad[gCur].cat)) same.push_back(e.name); }
  const std::vector<std::string>& pool = same.empty() ? any : same; if (pool.empty()) { say("Shake: no .wav files in this folder"); return; }
  const std::string& f = pool[rnd() % pool.size()]; assign(gCur, joinPath(gDir, f)); say("Shake: pad " + std::to_string(gCur + 1) + " = " + f);
}
static const char* kSession = "ux0:data/zerog_kits/_session.txt"; static std::string gSessionLast;
static void saveSession() { std::string t; { Lock l; t = sessionToText(gKit, gLoop.pat, gCur); } if (t != gSessionLast && zgfs::writeText(kSession, t)) gSessionLast = t; }
static void restoreSession() {
  std::string t; if (!zgfs::readAll(kSession, t, 64 * 1024)) return; Kit k; Pattern pt; int cur = 0; if (!sessionFromText(t, k, pt, cur)) return;
  gNoUndo = true; int ok = 0, missing = 0;
  for (int i = 0; i < kPads; ++i) { gKit.pad[i].cat = k.pad[i].cat; if (k.pad[i].assigned()) { std::string err; Loaded tmp; if (loadFile(k.pad[i].src, tmp, err)) { assign(i, k.pad[i].src, false); gKit.pad[i].cat = k.pad[i].cat; ++ok; } else ++missing; } }
  gNoUndo = false; { Lock l; gLoop.pat = pt; } gCur = cur; gSessionLast = t;
  if (ok || missing) say("Restored your last session: " + std::to_string(ok) + " pads" + (missing ? ", " + std::to_string(missing) + " files missing" : ""), 6);
}
static void loadKitFile(const std::string& path) {
  std::string t; if (!zgfs::readAll(path.c_str(), t, 64 * 1024)) { say("Cannot read kit.txt"); return; }
  Kit k; std::string nm; if (!parseManifest(t, k, &nm)) { say("Not a ZERO-G kit file"); return; }
  gNoUndo = true; gUndo.clear();
  for (int i = 0; i < kPads; ++i) clearPad(i);
  { std::string pt; Pattern np; if (zgfs::readAll(joinPath(parentOf(path), "pattern.txt").c_str(), pt, 16 * 1024) && patternFromText(pt, np)) { Lock l; gLoop.pat = np; } }
  int ok = 0, missing = 0;
  for (int i = 0; i < kPads; ++i) if (k.pad[i].assigned()) { const Cat c = k.pad[i].cat; const std::string src = k.pad[i].src; gKit.pad[i].cat = c; std::string err; Loaded tmp;
    if (loadFile(src, tmp, err)) { assign(i, src, false); ++ok; } else ++missing; }
  gNoUndo = false;
  for (int i = 0; i < kPads; ++i) if (!gKit.pad[i].assigned() && k.pad[i].cat != gKit.pad[i].cat) gKit.pad[i].cat = k.pad[i].cat;
  gKitName = existingKitNameFree(); say("Loaded " + nm + ": " + std::to_string(ok) + " pads" + (missing ? ", " + std::to_string(missing) + " source files missing" : "") + ". Saving makes a NEW kit: " + gKitName, 6);
}
static void saveKit() {
  if (gKit.count() == 0) { say("Nothing to save: assign some samples first"); return; }
  gKitName = existingKitNameFree();   // never overwrite a kit that already exists
  const SavePlan p = planSave(gKit, kRoot, gKitName);
  if (!p.ok) { say("Save failed: " + p.error); return; }
  for (const std::string& d : p.dirs) zgfs::mkdirs(d);
  int ok = 0, bad = 0; for (const CopyOp& c : p.copies) { if (zgfs::copyFile(c.src.c_str(), c.dst.c_str())) ++ok; else ++bad; }
  const bool man = zgfs::writeText((p.kitDir + "/kit.txt").c_str(), p.manifest);
  if (gLoop.pat.hits() > 0) zgfs::writeText((p.kitDir + "/pattern.txt").c_str(), patternToText(gLoop.pat));   // the groove travels with the kit (the WAV copies stay exact)
  say(bad || !man ? "Saved with problems: " + std::to_string(bad) + " copies failed" + (man ? "" : ", no kit.txt") : "Saved " + std::to_string(ok) + " files to " + p.kitDir, 7);
  gKitName = existingKitNameFree();
}

// ---- drawing ----------------------------------------------------------------------------------------------------------------------------
static const uint32_t kCatCol[kNumCats] = {pal::ruby, pal::orange, pal::rubellite, pal::citrine, pal::citrine, pal::amethyst, pal::sapphire, pal::emerald, pal::aquamarine, pal::emerald, pal::silverDark, pal::dim};
static const int kRowH = 22, kListTop = 56, kRows = 19;
static const float kPadX = 492.f, kPadY = 56.f, kPadW = 114.f, kPadH = 80.f;
static float padLeft(int i) { return kPadX + float(i % 4) * kPadW; }
static float padTop(int i) { return kPadY + float(i / 4) * kPadH; }

// looper panel geometry (front touch panel works on it too)
static const float kStepX = 492.f, kStepY = 382.f, kStepW = 28.f, kStepH = 24.f;
static const float kBtnY = 412.f, kBtnW = 104.f, kBtnH = 24.f, kBtnGap = 4.f;   // PLAY, REC, STARTER, CLEAR
static const float kBarX = 580.f, kBarW = 360.f, kTempoY = 440.f, kSwingY = 456.f, kGainY = 472.f, kBarH = 12.f;
static bool gRec = false; static int gStepCur = 0; static uint32_t gStarterVar = 0;
static void loopToggle() { Lock l; if (gLoop.running()) gLoop.stop(); else gLoop.start(); }
static void recordPad(int p) { if (gRec) { Lock l; gLoop.recordHit(p, 2); } }
static void setTempoFrac(float f) { f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f); Lock l; gLoop.pat.bpm = float(int(kMinBpm + f * (kMaxBpm - kMinBpm) + 0.5f)); }
static void setSwingFrac(float f) { f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f); Lock l; gLoop.pat.swing = float(int(f * 100.f + 0.5f)) / 100.f * kMaxSwing; }
static void cycleStep(int p, int st) { Lock l; gLoop.pat.cycle(p, st); }
static void applyStarter() { Pattern np = gLoop.pat; starter(np, gKit, gStarterVar++); Lock l; std::memcpy(gLoop.pat.vel, np.vel, sizeof np.vel); }
static void clearPattern() { Lock l; gLoop.pat.clear(); }
static const char* focusName(Focus f) { return f == kBrowser ? "BROWSER" : (f == kPadsFocus ? "PADS" : "LOOPER"); }
static const float kSaveX = 826.f, kSaveY = 8.f, kSaveW = 124.f, kSaveH = 28.f, kUndoX = 690.f, kUndoW = 66.f, kFillX = 760.f, kFillW = 60.f;
static int gBatt = -1, gBattLevel = 0; static bool gCharging = false; static ShakeDetector gShake; static uint64_t gHousekeep = 0;
static void drawAll(const SceCtrlData&) {
  vita2d_draw_rectangle(0, 0, 960, 44, pal::panel);
  text(10, 28, pal::moonstone, 0.85f, "KIT BUILDER");
  clipText(170, 28, pal::dim, 0.6f, gDir, 230.f);
  { char kn[96]; snprintf(kn, sizeof kn, "%s  %d/16  bat %d%%%s", gKitName.c_str(), gKit.count(), gBatt, gCharging ? "+" : ""); text(410, 28, gBatt >= 0 && !gCharging && gBatt <= 20 ? pal::ruby : pal::text, 0.58f, kn); }
  // browser
  vita2d_draw_rectangle(8, kListTop - 4, 470, kRows * kRowH + 8, gFocus == kBrowser ? pal::panel : pal::recess);
  if (gList.empty()) text(16, kListTop + 18, pal::dim, 0.65f, "(no folders or .wav files here)");
  for (int r = 0; r < kRows; ++r) {
    const int i = gTop + r; if (i >= int(gList.size())) break; const Entry& e = gList[size_t(i)]; const float y = float(kListTop + r * kRowH);
    if (i == gSel) vita2d_draw_rectangle(10, y, 466, float(kRowH - 2), gFocus == kBrowser ? pal::sapphire : pal::silverDark);
    const int g = e.dir ? -1 : guessCategory(e.name);
    clipText(16, y + 16, e.dir ? pal::citrine : pal::text, 0.6f, e.dir ? "[" + e.name + "]" : e.name, g >= 0 ? 330.f : 440.f);
    if (g >= 0) { const char* cn = kCatFolder[g]; text(470 - textW(0.5f, cn), y + 15, kCatCol[g], 0.5f, cn); }
  }
  // pads
  for (int i = 0; i < kPads; ++i) {
    const Pad& p = gKit.pad[i]; const float x = padLeft(i), y = padTop(i); const bool pl = gMix.playing(i);
    vita2d_draw_rectangle(x + 2, y + 2, kPadW - 4, kPadH - 4, pl ? pal::mix(pal::panel, kCatCol[p.cat], 0.8f) : (p.assigned() ? pal::mix(pal::panel, kCatCol[p.cat], 0.25f) : pal::recess));
    if (i == gCur) { const uint32_t c = gFocus == kPadsFocus ? pal::citrine : pal::dim; vita2d_draw_rectangle(x + 2, y + 2, kPadW - 4, 2, c); vita2d_draw_rectangle(x + 2, y + kPadH - 4, kPadW - 4, 2, c); vita2d_draw_rectangle(x + 2, y + 2, 2, kPadH - 4, c); vita2d_draw_rectangle(x + kPadW - 4, y + 2, 2, kPadH - 4, c); }
    char n[8]; snprintf(n, sizeof n, "%d", i + 1); text(x + 8, y + 18, pal::dim, 0.5f, n);
    if (!gPadWarn[i].empty()) text(x + kPadW - 20, y + 18, pal::orange, 0.6f, "!");
    if (gLoop.pat.mute[i]) text(x + kPadW - 24, y + 36, pal::ruby, 0.45f, "M"); else if (gLoop.pat.solo[i]) text(x + kPadW - 24, y + 36, pal::citrine, 0.45f, "S");
    text(x + 8, y + 36, kCatCol[p.cat], 0.5f, kCatFolder[p.cat]);
    if (p.assigned()) clipText(x + 8, y + 58, pal::moonstone, 0.5f, p.label, kPadW - 16.f);
  }
  // looper panel: the current pad's 16 steps, transport, tempo, swing
  { const int cp0 = gCur; const int cs = gLoop.step(); const bool lf = gFocus == kLoop;
    for (int k = 0; k < kSteps; ++k) {
      const float x = kStepX + float(k) * kStepW; const uint8_t v = gLoop.pat.vel[cp0][k]; const uint32_t col = kCatCol[gKit.pad[cp0].cat];
      vita2d_draw_rectangle(x + 1, kStepY, kStepW - 2, kStepH, v ? pal::mix(pal::recess, col, 0.25f + 0.25f * float(v)) : ((k / 4) % 2 ? pal::panel : pal::recess));
      if (k == cs) vita2d_draw_rectangle(x + 1, kStepY, kStepW - 2, 3, pal::moonstone);
      if (lf && k == gStepCur) { vita2d_draw_rectangle(x + 1, kStepY + kStepH - 3, kStepW - 2, 3, pal::citrine); }
    }
    const char* bl[4] = {gLoop.running() ? "STOP" : "PLAY", gRec ? "REC ON" : "REC", "STARTER", "CLEAR"};
    for (int b = 0; b < 4; ++b) { const float x = kStepX + float(b) * (kBtnW + kBtnGap); const bool on = (b == 0 && gLoop.running()) || (b == 1 && gRec);
      vita2d_draw_rectangle(x, kBtnY, kBtnW, kBtnH, on ? (b == 1 ? pal::ruby : pal::emerald) : pal::panel); text(x + 10, kBtnY + 17, pal::moonstone, 0.55f, bl[b]); }
    char t[48]; snprintf(t, sizeof t, "%d BPM", int(gLoop.pat.bpm + 0.5f)); text(kStepX, kTempoY + 11, pal::text, 0.5f, t);
    snprintf(t, sizeof t, "swing %d%%", int(gLoop.pat.swing / kMaxSwing * 100.f + 0.5f)); text(kStepX, kSwingY + 11, pal::text, 0.5f, t);
    vita2d_draw_rectangle(kBarX, kTempoY, kBarW, kBarH, pal::recess); vita2d_draw_rectangle(kBarX, kTempoY, kBarW * (gLoop.pat.bpm - kMinBpm) / (kMaxBpm - kMinBpm), kBarH, pal::sapphire);
    vita2d_draw_rectangle(kBarX, kSwingY, kBarW, kBarH, pal::recess); vita2d_draw_rectangle(kBarX, kSwingY, kBarW * gLoop.pat.swing / kMaxSwing, kBarH, pal::amethyst);
  }
  // selected pad / file info (one line)
  { const Pad& cp = gKit.pad[gCur]; char info[200]; int n = snprintf(info, sizeof info, "Pad %d  %s", gCur + 1, kCatFolder[cp.cat]);
    if (!cp.assigned()) snprintf(info + n, sizeof info - size_t(n), "  (empty)");
    else { zerog::wav::Info wi; wi.ok = true; wi.sampleRate = cp.rate; wi.bits = cp.bits; wi.channels = cp.channels; char d[64]; describe(wi, cp.seconds, d, sizeof d); snprintf(info + n, sizeof info - size_t(n), "  %s  %s", cp.label.c_str(), d); }
    const char* flag = gLoop.pat.mute[gCur] ? "MUTE" : (gLoop.pat.solo[gCur] ? "SOLO" : "");
    if (flag[0]) text(kPadX + 330, 516, gLoop.pat.mute[gCur] ? pal::ruby : pal::citrine, 0.55f, flag);
    clipText(12, 496, pal::moonstone, 0.55f, info, 460.f);
    if (!gPadWarn[gCur].empty()) text(kPadX, 516, pal::orange, 0.55f, ("check: " + gPadWarn[gCur]).c_str()); }
  if (!gList.empty() && !gList[size_t(gSel)].dir && gAudFor == uint32_t(gSel) && gAud.info.ok) { char d[64]; describe(gAud.info, gAud.seconds, d, sizeof d); const std::string w = statsWarning(sampleStats(gAud.st48.data(), gAud.st48.size() / 2));
    text(12, 512, pal::aquamarine, 0.5f, (std::string("File: ") + d + (gAud.cut ? " (first 6 s)" : "") + (w.empty() ? "" : "  check: " + w)).c_str()); }
  { const float g = gLoop.pat.gain[gCur]; vita2d_draw_rectangle(kBarX, kGainY, kBarW, kBarH, pal::recess); vita2d_draw_rectangle(kBarX, kGainY, kBarW * g / 1.5f, kBarH, pal::emerald); char t[32]; snprintf(t, sizeof t, "pad level %d%%", int(g * 100.f + 0.5f)); text(kStepX, kGainY + 11, pal::text, 0.5f, t); }
  vita2d_draw_rectangle(kPadX, 496, 460, 6, pal::recess); { float p = gPeakShown; p = p > 1.2f ? 1.2f : p; vita2d_draw_rectangle(kPadX, 496, 460.f * (p / 1.2f), 6, p > 1.f ? pal::ruby : pal::emerald); }
  if (gMix.clipped()) text(kPadX + 400, 516, pal::ruby, 0.55f, "CLIP");
  vita2d_draw_rectangle(kSaveX, kSaveY, kSaveW, kSaveH, pal::panel); text(kSaveX + 14, kSaveY + 20, pal::citrine, 0.7f, "SAVE KIT");   // touch it: same as Start
  vita2d_draw_rectangle(kUndoX, kSaveY, kUndoW, kSaveH, pal::panel); text(kUndoX + 8, kSaveY + 20, gUndo.empty() ? pal::dim : pal::moonstone, 0.65f, "UNDO");
  vita2d_draw_rectangle(kFillX, kSaveY, kFillW, kSaveH, pal::panel); text(kFillX + 10, kSaveY + 20, pal::moonstone, 0.65f, "FILL");
  if (nowUs() < gMsgUntil) { vita2d_draw_rectangle(8, 500, 944, 28, pal::withAlpha(pal::rgb(0, 0, 0), 0.75f)); clipText(16, 520, pal::citrine, 0.65f, gMsg, 928.f); }
  else {
    const char* h1 = gFocus == kBrowser ? "BROWSER  Up/Down/stick scroll  Left/Right jump 10  X play/open  O up  Triangle->pad  Square auto  L/R target pad"
      : (gFocus == kPadsFocus ? "PADS  D-pad move  X play  Square clear  Triangle category  L/R or back-pad edge: move pad along the grid"
      : "LOOPER  L/R or Up/Down pick pad  Left/Right step  X step on/off/accent  Triangle play/stop  Square mute  O solo");
    text(8, 522, pal::dim, 0.5f, h1);
    text(8, 538, pal::dim, 0.5f, "back-pad middle tap/Select: browser>pads>looper  SHAKE: random file on this pad  FILL: fill free pads from this folder  UNDO  Start/SAVE KIT: save");
  }
}

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf();
  zgnav::init();   // analog sticks, both touch panels
  sceKernelCreateLwMutex(&gMu, "zgkit", 0, 0, nullptr);
  gLoop.prepare(48000.f); sceMotionStartSampling();
  zgfs::mkdirs(kRoot); if (!zgfs::dirExists(kStart)) gDir = "ux0:";
  gKitName = existingKitNameFree(); refresh();
  restoreSession();
  const SceUID th = sceKernelCreateThread("zgkit_audio", audioThread, 0x10000100, 0x4000, 0, 0, nullptr); if (th >= 0) sceKernelStartThread(th, 0, nullptr);
  unsigned prev = 0; bool prevTouch = false; uint64_t repeatAt = 0, exitHold = 0, lastT = nowUs(); bool quit = false;
  zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.frontTaps = false; navOpts.quitCircleTriangle = false; navOpts.quitSelectStart = false;   // the front panel is this app's own interface; hold L+R 1 s quits
  while (!quit) {
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const unsigned pr = pad.buttons & ~prev; prev = pad.buttons;
    const uint64_t nowT = nowUs(); const float dtN = std::min(0.1f, float(nowT - lastT) / 1e6f); lastT = nowT; (void)repeatAt;
    const zerog::nav::Out nv = gnav.update(pad, dtN, navOpts); if (nv.quit) quit = true;
    { SceMotionState ms; memset(&ms, 0, sizeof ms); if (sceMotionGetState(&ms) >= 0 && gShake.feed(ms.acceleration.x, ms.acceleration.y, ms.acceleration.z, dtN)) shakePick(); }
    if (nowT - gHousekeep > 2000000u) { gHousekeep = nowT; saveSession();   // autosave: closing the app, a flat battery or a crash loses at most 2 s
      gBatt = scePowerGetBatteryLifePercent(); gCharging = scePowerIsBatteryCharging() != 0; const int bl = batteryLevel(gBatt, gCharging);
      if (bl > gBattLevel) say(bl == 2 ? "Battery critical: SAVE KIT now (your session is also autosaved)" : "Battery low: save your kit soon", 8);
      gBattLevel = bl;
      if (gLoop.running()) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND); }   // a running loop keeps the Vita awake
    if (nv.tapMid) gFocus = Focus((int(gFocus) + 1) % 3);   // tap the middle of the back pad: browser <-> pads (Select does it too)
    const bool quitCombo = (pad.buttons & SCE_CTRL_TRIANGLE) != 0;   // Triangle held = the quit combo: Start/Select must not save or switch then
    if ((pr & SCE_CTRL_SELECT) && !quitCombo) gFocus = Focus((int(gFocus) + 1) % 3);
    if ((pr & SCE_CTRL_START) && !quitCombo) saveKit();
    if (gFocus == kBrowser) {
      const int n = int(gList.size()); const int mv = nv.scroll + 10 * nv.adjust;   // up/down and both sticks scroll, left/right (or the left stick sideways) jump 10
      if (mv && n) { gSel += mv; if (gSel < 0) gSel = 0; if (gSel >= n) gSel = n - 1; if (gSel < gTop) gTop = gSel; if (gSel >= gTop + kRows) gTop = gSel - kRows + 1; }
      if (n && (pr & SCE_CTRL_CROSS)) {
        const Entry& e = gList[size_t(gSel)];
        if (e.dir) { gDir = joinPath(gDir, e.name); gSel = 0; refresh(); }
        else if (e.name == "kit.txt") loadKitFile(joinPath(gDir, e.name));
        else { audition(joinPath(gDir, e.name)); gAudFor = uint32_t(gSel); }
      }
      if (pr & SCE_CTRL_CIRCLE) { const std::string par = parentOf(gDir); if (!par.empty()) { const std::string was = baseName(gDir); gDir = par; refresh(); for (int i = 0; i < int(gList.size()); ++i) if (gList[size_t(i)].name == was) { gSel = i; gTop = i > 3 ? i - 3 : 0; } } }
      if (n && !gList[size_t(gSel)].dir && gList[size_t(gSel)].name != "kit.txt") {
        if (pr & SCE_CTRL_TRIANGLE) { assign(gCur, joinPath(gDir, gList[size_t(gSel)].name)); gCur = nextEmpty(gCur); }
        if (pr & SCE_CTRL_SQUARE) autoAssign(joinPath(gDir, gList[size_t(gSel)].name));
      }
      if (nv.page) gCur = (gCur + nv.page + kPads) % kPads;   // L/R or a tap on the back pad's edge: which pad the next Triangle fills
    } else if (gFocus == kPadsFocus) {
      if ((pr & SCE_CTRL_RIGHT) && gCur % 4 < 3) ++gCur;
      if ((pr & SCE_CTRL_LEFT) && gCur % 4 > 0) --gCur;
      if ((pr & SCE_CTRL_DOWN) && gCur < 12) gCur += 4;
      if ((pr & SCE_CTRL_UP) && gCur > 3) gCur -= 4;
      if (pr & SCE_CTRL_CROSS) { { Lock l; gMix.trigger(gCur); } recordPad(gCur); }
      if (pr & SCE_CTRL_SQUARE) clearPad(gCur);
      if (pr & SCE_CTRL_TRIANGLE) gKit.pad[gCur].cat = Cat((gKit.pad[gCur].cat + 1) % kNumCats);
      if (nv.page > 0 && gCur < kPads - 1) { swapPads(gCur, gCur + 1); ++gCur; }   // L/R or a back-pad edge tap: move this pad along the grid
      if (nv.page < 0 && gCur > 0) { swapPads(gCur, gCur - 1); --gCur; }
      if (pr & SCE_CTRL_CIRCLE) gFocus = kBrowser;
    }
    else {   // kLoop
      if (nv.page) gCur = (gCur + nv.page + kPads) % kPads;                 // L/R, back-pad edge taps: previous / next pad
      if (nv.scroll) gCur = (gCur + 4 * nv.scroll + kPads) % kPads;           // up/down and sticks: a row of pads
      if (nv.adjust) gStepCur = (gStepCur + nv.adjust + kSteps * 8) % kSteps; // left/right (or the left stick sideways): the step cursor
      if (pr & SCE_CTRL_CROSS) { cycleStep(gCur, gStepCur); { Lock l; if (!gLoop.running() && gPadAudio[gCur].st48.size()) gMix.trigger(gCur, velScale(gLoop.pat.vel[gCur][gStepCur]) * gLoop.pat.gain[gCur]); } }
      if ((pr & SCE_CTRL_TRIANGLE) && !((pad.buttons & SCE_CTRL_START) && (pad.buttons & SCE_CTRL_SELECT))) loopToggle();   // (Triangle+Start+Select is the old quit combo)
      if (pr & SCE_CTRL_SQUARE) { Lock l; gLoop.pat.mute[gCur] = !gLoop.pat.mute[gCur]; }
      if (pr & SCE_CTRL_CIRCLE) { Lock l; gLoop.pat.solo[gCur] = !gLoop.pat.solo[gCur]; }
    }
    { Lock l; chokeGroups(gKit, gLoop.choke); }
    if ((pad.buttons & SCE_CTRL_TRIANGLE) && (pad.buttons & SCE_CTRL_START) && (pad.buttons & SCE_CTRL_SELECT)) { if (!exitHold) exitHold = nowUs(); if (nowUs() - exitHold > 1000000) quit = true; } else exitHold = 0;
    // touch (front panel): pads, file rows, SAVE KIT, step cells, looper buttons, tempo and swing bars (dragging)
    SceTouchData td; memset(&td, 0, sizeof td); sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);
    const bool touching = td.reportNum > 0;
    if (touching) {
      const float x = td.report[0].x * 0.5f, y = td.report[0].y * 0.5f;
      static int drag = 0;   // 1 tempo bar, 2 swing bar: a drag that starts on a bar stays on it
      if (!prevTouch) drag = 0;
      if (!prevTouch) {
        if (y >= kSaveY && y < kSaveY + kSaveH && x >= kUndoX && x < kUndoX + kUndoW) undoLast();
        else if (y >= kSaveY && y < kSaveY + kSaveH && x >= kFillX && x < kFillX + kFillW) fillFromFolder();
        else if (x >= kSaveX && x < kSaveX + kSaveW && y >= kSaveY && y < kSaveY + kSaveH) saveKit();
        else if (x >= kPadX && x < kPadX + 4 * kPadW && y >= kPadY && y < kPadY + 4 * kPadH) { gCur = int((y - kPadY) / kPadH) * 4 + int((x - kPadX) / kPadW); { Lock l; gMix.trigger(gCur); } recordPad(gCur); }
        else if (x >= kStepX && x < kStepX + kSteps * kStepW && y >= kStepY && y < kStepY + kStepH) { gStepCur = int((x - kStepX) / kStepW); cycleStep(gCur, gStepCur); }
        else if (y >= kBtnY && y < kBtnY + kBtnH && x >= kStepX && x < kStepX + 4 * (kBtnW + kBtnGap)) {
          const int b = int((x - kStepX) / (kBtnW + kBtnGap));
          if (b == 0) loopToggle(); else if (b == 1) gRec = !gRec; else if (b == 2) { applyStarter(); say("Starter pattern " + std::to_string(int(gStarterVar))); } else { clearPattern(); say("Pattern cleared"); }
        }
        else if (y >= kTempoY - 3 && y < kTempoY + kBarH + 3 && x >= kBarX - 10) drag = 1;
        else if (y >= kSwingY - 3 && y < kSwingY + kBarH + 3 && x >= kBarX - 10) drag = 2;
        else if (y >= kGainY - 3 && y < kGainY + kBarH + 3 && x >= kBarX - 10) drag = 3;
        else if (x >= 8 && x < 478 && y >= kListTop && y < kListTop + kRows * kRowH) {
          const int i = gTop + int((y - kListTop) / kRowH);
          if (i < int(gList.size())) { gSel = i; gFocus = kBrowser; const Entry& e = gList[size_t(i)]; if (!e.dir && e.name != "kit.txt") { audition(joinPath(gDir, e.name)); gAudFor = uint32_t(i); } }
        }
      }
      if (drag == 1) setTempoFrac((x - kBarX) / kBarW);
      if (drag == 2) setSwingFrac((x - kBarX) / kBarW);
      if (drag == 3) { float f = (x - kBarX) / kBarW; f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f); Lock l; gLoop.pat.gain[gCur] = float(int(f * 30.f + 0.5f)) / 20.f; }
    }
    prevTouch = touching;
    vita2d_start_drawing(); vita2d_clear_screen(); drawAll(pad); vita2d_end_drawing(); vita2d_swap_buffers();
  }
  saveSession(); gRun = 0; sceKernelDelayThread(30000); { Lock l; gMix.stopAll(); }
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
