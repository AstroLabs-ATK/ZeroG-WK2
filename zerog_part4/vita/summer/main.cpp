// ZERO-G SUMMER: a summing mixer and final-polish app. It sums up to 8 stems (WAV files you copy to ux0:data/zerog_summer/in/, or a quick
// recording from the Vita's microphone) into one stereo WAV through: a never-transparent clip gain stage per stem, a switchable summing model,
// console feel, a passive-style EQ, a voicing curve, gentle dynamics, bus compressor, tape, width and a true-peak limiter with a loudness target.
// A text report, the settings and (optionally) a null file are written next to the result in ux0:data/zerog_summer/out/.
//
// HONEST STATUS: the signal code (include/zerog/summer*.h, clipstage, passiveeq, circuit, ...) is tested on a PC. This app is only syntax-checked:
// it has not been built with the VitaSDK or run on a Vita. Unknown until it runs: CPU cost of 8 stems with every stage on (the live preview shows
// its own load and counts under-runs), real-time behaviour of the preview, file speed on the memory card, the microphone (low quality: it is the
// phone-grade mic of the console, not an audio interface), and every screen layout. Component values in the circuit models are my own, not
// measurements of any hardware.
//
// Controls (like ZERO-G LAB): hold SELECT + left/right changes page; SELECT + START for 1 s quits. Up/down choose a row, left/right change it
// (R held = bigger steps), Square resets the row, Cross toggles / runs it.
#ifndef ZEROG_NO_STD_THREAD
#define ZEROG_NO_STD_THREAD 1   // no pthread_create on the Vita
#endif
#include <psp2/audioin.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/ui_vita2d.h"
#include "summerui.h"
#include "zerog/blockring.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/dither.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/summerchain.h"
#include "zerog/summerio.h"
#include "zerog/summerrender.h"
#include "zerog/thirdoct.h"

namespace pal = zerog::pal;
namespace ch = zerog::chain;
namespace rn = zerog::render;
namespace sio = zerog::sio;

static const char* kRoot = "ux0:data/zerog_summer";
static const char* kIn = "ux0:data/zerog_summer/in";
static const char* kOut = "ux0:data/zerog_summer/out";
static const char* kCfg = "ux0:data/zerog_summer/settings.txt";
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- file access on the Vita (sceIo) ------------------------------------------------------------------------------------------------
struct VitaRead : sio::RawRead {
  SceUID fd = -1; uint64_t sz = 0;
  bool open(const char* p) override { close(); fd = sceIoOpen(p, SCE_O_RDONLY, 0); if (fd < 0) return false; const SceOff e = sceIoLseek(fd, 0, SCE_SEEK_END); if (e < 0) { close(); return false; } sz = uint64_t(e); sceIoLseek(fd, 0, SCE_SEEK_SET); return true; }
  int read(void* d, size_t n) override { return fd < 0 ? -1 : sceIoRead(fd, d, n); }
  bool seek(uint64_t p) override { return fd >= 0 && sceIoLseek(fd, SceOff(p), SCE_SEEK_SET) >= 0; }
  uint64_t size() const override { return sz; }
  void close() override { if (fd >= 0) sceIoClose(fd); fd = -1; }
  ~VitaRead() { close(); }
};
struct VitaWrite : sio::RawWrite {
  SceUID fd = -1;
  bool open(const char* p) override { fd = sceIoOpen(p, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); return fd >= 0; }
  bool write(const void* s, size_t n) override { if (fd < 0) return false; const char* c = static_cast<const char*>(s); while (n > 0) { const int w = sceIoWrite(fd, c, n > 65536 ? 65536 : n); if (w <= 0) return false; c += w; n -= size_t(w); } return true; }
  bool close() override { if (fd < 0) return true; const int r = sceIoClose(fd); fd = -1; return r >= 0; }
  bool rename(const char* a, const char* b) override { sceIoRemove(b); return sceIoRename(a, b) >= 0; }
  void remove(const char* p) override { sceIoRemove(p); }
};

// ---- the project model --------------------------------------------------------------------------------------------------------------
static ch::Settings gS, gDefS; static ch::StemSettings gSt[ch::kMaxStems], gDefSt[ch::kMaxStems];
static std::vector<std::string> gFiles; static std::vector<int> gPick;     // gPick[i] = index into gFiles of stem slot i
static std::string gMsg; static float gMsgT = 0.f; static double gCompareDb = 0.0; static bool gMatch = false, gHaveCompare = false;
static bool gMeasureRef = false, gMakeNull = false;
static void say(const std::string& m) { gMsg = m; gMsgT = 6.f; }

static void rescan() {
  gFiles.clear(); std::vector<zgfs::DirEntry> es; zgfs::listDir(kIn, es);
  for (const auto& e : es) { if (e.dir) continue; std::string n = e.name; std::string l; for (char c : n) l += char(c >= 'A' && c <= 'Z' ? c + 32 : c); if (l.size() > 4 && l.compare(l.size() - 4, 4, ".wav") == 0) gFiles.push_back(n); }
  std::sort(gFiles.begin(), gFiles.end());
  std::vector<int> keep; for (int i : gPick) if (i >= 0 && i < int(gFiles.size())) keep.push_back(i); gPick = keep;
}
static std::string stamp() { SceDateTime t; sceRtcGetCurrentClockLocalTime(&t); char b[40]; snprintf(b, sizeof b, "%04d%02d%02d_%02d%02d%02d", t.year, t.month, t.day, t.hour, t.minute, t.second); return b; }
static void saveCfg() { zgfs::mkdirs(kRoot); std::vector<ch::StemSettings> v(gSt, gSt + std::max<size_t>(1, gPick.size())); say(zgfs::writeText(kCfg, rn::saveSettings(gS, v)) ? "settings saved" : "COULD NOT SAVE settings.txt"); }
static void loadCfg(bool quiet) {
  std::string t; if (!zgfs::readAll(kCfg, t, 256 * 1024)) { if (!quiet) say("no saved settings yet"); return; }
  ch::Settings s = gS; std::vector<ch::StemSettings> v; if (!rn::loadSettings(t, s, v)) { if (!quiet) say("settings.txt is not valid; nothing changed"); return; }
  gS = s; for (size_t i = 0; i < v.size() && i < size_t(ch::kMaxStems); ++i) gSt[i] = v[i]; if (!quiet) say("settings loaded");
}

// ---- parameter rows -----------------------------------------------------------------------------------------------------------------
enum K { kBool, kInt, kU32, kFloat, kDouble, kEnum, kIdx, kAction };
struct Row { const char* label; K k; void* p; float lo, hi, st; const char* const* nm; int nn; const double* tbl; const char* unit; int act; };
static std::vector<Row> gRows;
static void rBool(const char* l, bool& v) { gRows.push_back({l, kBool, &v, 0, 1, 1, nullptr, 0, nullptr, "", 0}); }
static void rInt(const char* l, int& v, int lo, int hi, const char* unit = "") { gRows.push_back({l, kInt, &v, float(lo), float(hi), 1, nullptr, 0, nullptr, unit, 0}); }
static void rU32(const char* l, uint32_t& v) { gRows.push_back({l, kU32, &v, 1, 99999, 1, nullptr, 0, nullptr, "", 0}); }
static void rF(const char* l, float& v, float lo, float hi, float st, const char* unit = "") { gRows.push_back({l, kFloat, &v, lo, hi, st, nullptr, 0, nullptr, unit, 0}); }
static void rD(const char* l, double& v, float lo, float hi, float st, const char* unit = "") { gRows.push_back({l, kDouble, &v, lo, hi, st, nullptr, 0, nullptr, unit, 0}); }
template <class E> static void rEnum(const char* l, E& v, const char* const* nm, int n) { static_assert(sizeof(E) == sizeof(int), "enum must be int sized"); gRows.push_back({l, kEnum, &v, 0, float(n - 1), 1, nm, n, nullptr, "", 0}); }
static void rNames(const char* l, int& v, const char* const* nm, int n) { gRows.push_back({l, kEnum, &v, 0, float(n - 1), 1, nm, n, nullptr, "", 0}); }
static void rIdx(const char* l, int& v, const double* tbl, int n, const char* unit) { gRows.push_back({l, kIdx, &v, 0, float(n - 1), 1, nullptr, n, tbl, unit, 0}); }
static void rAct(const char* l, int id) { gRows.push_back({l, kAction, nullptr, 0, 0, 0, nullptr, 0, nullptr, "", id}); }

static const char* kFlavours[3] = {"Op-amp", "Transformer", "Tube"}; static const char* kDepthNames[3] = {"Subtle", "Medium", "Strong"};
static const char* kBusModes[3] = {"Digital (ideal)", "Passive voltage sum", "Virtual earth sum"}; static const char* kMakeups[2] = {"Clean", "Tube"};
static const char* kFormats[3] = {"16-bit", "24-bit", "32-bit float"}; static const char* kSpeeds[2] = {"15 ips", "30 ips"}; static const char* kCharacters[3] = {"Glue", "Punch", "Squash"};
static const char* kZLab[4] = {"0 ohm", "50 ohm", "150 ohm", "600 ohm"}; static const char* kSumLab[4] = {"1 k", "4.7 k", "10 k", "47 k"}; static const char* kLoadLab[4] = {"10 k", "47 k", "100 k", "1 M"};
static const char* kTolLab[4] = {"0 %", "0.1 %", "0.5 %", "1 %"}; static const char* kCoupLab[4] = {"none", "1 M", "470 k", "100 k"};
static const char* kIronCorners[3] = {"40 Hz", "80 Hz", "160 Hz"};

enum Page { kStems, kMixer, kSumming, kFeel, kEq, kBus, kFinish, kMeters, kRender, kPages };
static const char* kPageNames[kPages] = {"Stems", "Mixer", "Summing", "Feel", "EQ", "Bus", "Finish", "Meters", "Render"};
static char gMixLbl[ch::kMaxStems * 2][72]; static const char* gStemNames[ch::kMaxStems];   // row labels and stem names that must outlive buildRows
enum Act { aSave = 1, aLoad, aResetAll, aRescan, aAutoAlign };
static int gStemSel = 0, gStemView = 0, gEqSet = 0;

static void buildRows(int page) {
  gRows.clear(); const int n = int(gPick.size());
  switch (page) {
    case kStems:
      if (gStemView == 1 && n > 0) {
        for (int i = 0; i < n && i < ch::kMaxStems; ++i) gStemNames[i] = gFiles[size_t(gPick[size_t(i)])].c_str();
        rEnum("Stem", gStemSel, gStemNames, n);
        ch::StemSettings& s = gSt[gStemSel];
        rEnum("Clip stage", s.flavour, kFlavours, 3); rEnum("Depth", s.depth, kDepthNames, 3); rF("Clip gain", s.clipGainDb, -24.f, 24.f, 0.5f, " dB"); rF("Trim", s.trimDb, -24.f, 12.f, 0.5f, " dB");
        rF("Pan / balance", s.pan, -1.f, 1.f, 0.05f); rBool("Polarity flip", s.polarity); rBool("Mute", s.mute); rBool("Solo", s.solo); rF("Mono below", s.monoBelowHz, 0.f, 400.f, 10.f, " Hz (0 = off)"); rInt("Delay", s.delaySamples, -ch::kMaxDelay, ch::kMaxDelay, " samples");
        if (gStemSel > 0) rAct("Auto-align to stem 1", aAutoAlign);
      }
      rAct("Rescan the in folder", aRescan); break;
    case kMixer:   // every stem at once: its clip gain (the clip stage is never transparent) and mute; flavour, depth and trim are in the stem's own page (Triangle)
      for (int i = 0; i < n && i < ch::kMaxStems; ++i) {
        const std::string nm = gFiles[size_t(gPick[size_t(i)])].substr(0, 34);
        snprintf(gMixLbl[2 * i], sizeof gMixLbl[0], "%d  %s", i + 1, nm.c_str()); rF(gMixLbl[2 * i], gSt[i].clipGainDb, -24.f, 24.f, 0.5f, " dB clip gain");
        snprintf(gMixLbl[2 * i + 1], sizeof gMixLbl[0], "     mute"); rBool(gMixLbl[2 * i + 1], gSt[i].mute);
      }
      break;
    case kSumming:
      rEnum("Summing model", gS.busMode, kBusModes, 3); rNames("Source impedance", gS.busParams.sourceZ, kZLab, 4); rNames("Summing resistor", gS.busParams.sumR, kSumLab, 4); rNames("Bus load", gS.busParams.load, kLoadLab, 4);
      rNames("Resistor tolerance", gS.busParams.tolerance, kTolLab, 4); rNames("L/R bus coupling", gS.busParams.couple, kCoupLab, 4); rU32("Tolerance pattern seed", gS.busParams.seed);
      rD("Calibration level (your stems' 0 VU)", gS.calLevelDbfs, -30.f, -6.f, 1.f, " dBFS"); rBool("Reference (no colour, plain sum)", gS.reference); rF("Amount (colour vs reference)", gS.amount, 0.f, 1.f, 0.05f); break;
    case kFeel:
      rBool("Console iron", gS.iron); rNames("  iron corner", gS.ironCorner, kIronCorners, 3); rF("  iron amount", gS.ironAmount, 0.f, 1.f, 0.05f);
      rBool("Console tube", gS.tube); rInt("  tube colour", gS.tubeColor, 0, 3); rF("  tube amount", gS.tubeAmount, 0.f, 1.f, 0.05f);
      rBool("Voicing curve", gS.voicingOn); rF("  amount", gS.voicing.amount, 0.f, 1.f, 0.05f); rF("  low trim", gS.voicing.lowDb, -6.f, 6.f, 0.5f, " dB"); rF("  mid trim", gS.voicing.midDb, -6.f, 6.f, 0.5f, " dB"); rF("  high trim", gS.voicing.highDb, -6.f, 6.f, 0.5f, " dB");
      rBool("  applies to mid", gS.voicing.onMid); rBool("  applies to side", gS.voicing.onSide); break;
    case kEq: {
      rBool("Passive EQ", gS.eqOn); rBool("Mid/side mode", gS.eq.midSide); rEnum("Make-up gain", gS.eq.makeup, kMakeups, 2);
      rInt("Editing set (0 = L/R or mid, 1 = side)", gEqSet, 0, 1); zerog::eq::Set& e = gEqSet ? gS.eq.b : gS.eq.a; using namespace zerog::eq;
      rIdx("Low boost", e.lowBoost, kDepthDb, kDepths, " dB"); rIdx("Low attenuate", e.lowAtten, kDepthDb, kDepths, " dB"); rIdx("Low corner", e.lowCorner, kLowCornerHz, kLowCorners, " Hz");
      rIdx("Bell A freq", e.aFreq, kBellAHz, kBellAFreqs, " Hz"); rIdx("Bell A Q", e.aBw, kBellQ, kBellQs, ""); rIdx("Bell A boost", e.aBoost, kDepthDb, kDepths, " dB"); rIdx("Bell A cut", e.aCut, kDepthDb, kDepths, " dB");
      rIdx("Bell B freq", e.bFreq, kBellBHz, kBellBFreqs, " Hz"); rIdx("Bell B Q", e.bBw, kBellQ, kBellQs, ""); rIdx("Bell B boost", e.bBoost, kDepthDb, kDepths, " dB"); rIdx("Bell B cut", e.bCut, kDepthDb, kDepths, " dB");
      rIdx("High boost", e.hiBoost, kDepthDb, kDepths, " dB"); rIdx("High boost corner", e.hiBoostCorner, kHiBoostHz, kHiBoostCorners, " Hz"); rIdx("High attenuate", e.hiAtten, kDepthDb, kDepths, " dB"); rIdx("High atten corner", e.hiAttenCorner, kHiAttenHz, kHiAttenCorners, " Hz");
      rIdx("High-pass", e.hpf, kHpfHz, kHpfs, " Hz (0 = off)"); rIdx("Low-pass", e.lpf, kLpfHz, kLpfs, " Hz (0 = off)"); break; }
    case kBus:
      rBool("3-band dynamics", gS.dynOn); rF("  amount", gS.dynAmount, 0.f, 1.f, 0.05f);
      rBool("Bus compressor", gS.compOn); rNames("  character", gS.compCharacter, kCharacters, 3); rF("  amount", gS.compAmount, 0.f, 1.f, 0.05f);
      rBool("Tape", gS.tapeOn); rNames("  speed", gS.tapeSpeed, kSpeeds, 2); rF("  amount", gS.tapeAmount, 0.f, 1.f, 0.05f);
      rBool("Mid-band width", gS.widthOn); rF("  width", gS.width, 0.f, 2.f, 0.05f); rF("  from", gS.widthLoHz, 100.f, 2000.f, 50.f, " Hz"); rF("  to", gS.widthHiHz, 2000.f, 16000.f, 500.f, " Hz"); rF("Master mono below", gS.masterMonoBelowHz, 0.f, 400.f, 10.f, " Hz (0 = off)"); break;
    case kFinish:
      rBool("Limiter (true-peak)", gS.limiterOn); rF("Ceiling", gS.ceilingDb, -6.f, 0.f, 0.1f, " dBTP"); rD("Loudness target", gS.targetLufs, -30.f, 0.f, 0.5f, " LUFS");
      rEnum("Format", gS.format, kFormats, 3); rBool("Dither (16-bit)", gS.dither); rBool("Also measure Reference (equal-loudness A/B)", gMeasureRef); rBool("Write a null file", gMakeNull);
      rAct("Save settings", aSave); rAct("Load settings", aLoad); rAct("Reset everything", aResetAll); break;
    default: break;
  }
}

static const void* defaultOf(const void* p) {
  const char* c = static_cast<const char*>(p);
  if (c >= reinterpret_cast<const char*>(&gS) && c < reinterpret_cast<const char*>(&gS) + sizeof gS) return reinterpret_cast<const char*>(&gDefS) + (c - reinterpret_cast<const char*>(&gS));
  if (c >= reinterpret_cast<const char*>(gSt) && c < reinterpret_cast<const char*>(gSt) + sizeof gSt) return reinterpret_cast<const char*>(gDefSt) + (c - reinterpret_cast<const char*>(gSt));
  return nullptr;
}
static void rowText(const Row& r, char* b, size_t cap) {
  switch (r.k) {
    case kBool: snprintf(b, cap, "%s", *static_cast<bool*>(r.p) ? "on" : "off"); break;
    case kInt: snprintf(b, cap, "%d%s", *static_cast<int*>(r.p), r.unit); break;
    case kU32: snprintf(b, cap, "%u", unsigned(*static_cast<uint32_t*>(r.p))); break;
    case kFloat: snprintf(b, cap, r.st < 0.1f ? "%.2f%s" : "%.1f%s", double(*static_cast<float*>(r.p)), r.unit); break;
    case kDouble: snprintf(b, cap, "%.1f%s", *static_cast<double*>(r.p), r.unit); break;
    case kEnum: { int v; memcpy(&v, r.p, sizeof v); v = std::max(0, std::min(r.nn - 1, v)); snprintf(b, cap, "%s", r.nm[v]); break; }
    case kIdx: { const int v = std::max(0, std::min(r.nn - 1, *static_cast<int*>(r.p))); snprintf(b, cap, "%d: %g%s", v, r.tbl[v], r.unit); break; }
    default: snprintf(b, cap, "press Cross"); break;
  }
}
static void rowAdjust(const Row& r, int dir, bool big) {
  const float m = big ? 5.f : 1.f;
  switch (r.k) {
    case kBool: *static_cast<bool*>(r.p) = !*static_cast<bool*>(r.p); break;
    case kInt: case kIdx: { int& v = *static_cast<int*>(r.p); v = int(std::max(r.lo, std::min(r.hi, float(v) + float(dir) * m))); break; }
    case kU32: { uint32_t& v = *static_cast<uint32_t*>(r.p); const int64_t nv = int64_t(v) + int64_t(dir) * (big ? 100 : 1); v = uint32_t(std::max<int64_t>(1, std::min<int64_t>(99999, nv))); break; }
    case kFloat: { float& v = *static_cast<float*>(r.p); v = std::max(r.lo, std::min(r.hi, std::floor(v / r.st + 0.5f) * r.st + float(dir) * r.st * m)); break; }
    case kDouble: { double& v = *static_cast<double*>(r.p); v = std::max(double(r.lo), std::min(double(r.hi), std::floor(v / double(r.st) + 0.5) * double(r.st) + double(dir) * double(r.st) * double(m))); break; }
    case kEnum: { int v; memcpy(&v, r.p, sizeof v); v = std::max(0, std::min(r.nn - 1, v + dir)); memcpy(r.p, &v, sizeof v); break; }
    default: break;
  }
}
static void rowReset(const Row& r) {
  const void* d = defaultOf(r.p); if (!d || r.k == kAction) return;
  switch (r.k) { case kBool: memcpy(r.p, d, sizeof(bool)); break; case kFloat: memcpy(r.p, d, sizeof(float)); break; case kDouble: memcpy(r.p, d, sizeof(double)); break; case kU32: memcpy(r.p, d, sizeof(uint32_t)); break; default: memcpy(r.p, d, sizeof(int)); break; }
}

// ---- live preview (worker thread, 16-bit port, cheap settings) ------------------------------------------------------------------------
struct LiveRig {
  std::vector<std::unique_ptr<VitaRead>> rd; std::vector<std::unique_ptr<sio::WavFileSource>> src; std::vector<rn::StemReader> rdr; std::unique_ptr<ch::Chain> chain; size_t len = 0; int n = 0;
};
static LiveRig* gRig = nullptr; static SceUID gLiveTh = -1, gMtx = -1;
static volatile int gWantSpec = 0;   // set by the UI only while the Meters page is drawn: the 1/3-octave bars are the one meter with a real CPU cost
static volatile int gRun = 0, gPlaying = 0, gRestart = 0, gErr = 0, gGen = 0, gUnder = 0, gPos = 0, gLen = 0;
static volatile float gThird[zerog::third::kBands], gStemDb[ch::kMaxStems], gMom = -120.f, gShort = -120.f, gCorr = 1.f, gPeak = -120.f, gCpu = 0.f;
static ch::Settings gPend; static ch::StemSettings gPendSt[ch::kMaxStems]; static bool gPendMatch = false; static double gPendCompare = 0.0;

static void liveApply() {
  if (gMtx < 0) return;
  sceKernelLockMutex(gMtx, 1, NULL); gPend = gS; for (int i = 0; i < ch::kMaxStems; ++i) gPendSt[i] = gSt[i]; gPendMatch = gMatch && gHaveCompare; gPendCompare = gCompareDb; ++gGen; sceKernelUnlockMutex(gMtx, 1);
}
// The stems are read ahead by a feeder thread into gFeed (blocks of n stems x 256 frames, L then R per stem): the audio thread never
// touches a file or allocates. Loop and restart are done with the ring's numbered restart handshake (blockring.h).
static zerog::BlockRing gFeed; static SceUID gFeedTh = -1; static volatile int gStarve = 0;
static int feederThread(SceSize, void*) {
  LiveRig& R = *gRig; const int n = R.n; size_t fpos = 0;
  while (gRun) {
    unsigned g = 0;
    if (gFeed.restartRequested(&g)) { for (auto& r : R.rdr) r.rewind(); fpos = 0; gFeed.confirmRestart(g); continue; }
    float* w = gFeed.writeSlot();
    if (!w) { sceKernelDelayThread(2000); continue; }
    for (int i = 0; i < n; ++i) R.rdr[size_t(i)].read(w + i * 512, w + i * 512 + 256, 256);
    gFeed.commit(); fpos += 256;
    if (fpos >= R.len) { for (auto& r : R.rdr) r.rewind(); fpos = 0; }   // the audio thread wraps at the same block, so the loop stays seamless
  }
  return 0;
}
static int liveThread(SceSize, void*) {
  LiveRig& R = *gRig; const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gErr = port; gRun = 0; return 0; }
  int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
  const int n = R.n; static float bl[ch::kMaxStems][256], br[ch::kMaxStems][256]; float oL[256], oR[256], inter[512]; int16_t pcm[512];
  zerog::dither::Tpdf dith(7u); zerog::loud::Meter meter; meter.prepare(48000.0); static zerog::third::Analyzer ana; ana.prepare(48000.0); bool anaOn = false;   // static: about 30 KB of state, kept off the thread stack
  double ms[ch::kMaxStems] = {0}, cLL = 1e-9, cRR = 1e-9, cLR = 0; float peak = 0.f, cpu = 0.f; int seen = -1; bool match = false; double cmp = 0.0; size_t pos = 0;
  while (gRun) {
    if (seen != gGen) {
      if (sceKernelTryLockMutex(gMtx, 1) < 0) goto settled;   // never wait on the UI: try again next block
      { const ch::Settings s = gPend; ch::StemSettings st[ch::kMaxStems]; for (int i = 0; i < ch::kMaxStems; ++i) st[i] = gPendSt[i]; match = gPendMatch; cmp = gPendCompare; seen = gGen; sceKernelUnlockMutex(gMtx, 1);
      R.chain->set(s); for (int i = 0; i < n; ++i) R.chain->setStem(i, st[i]); }
    }
    settled:
    if (gRestart) { gFeed.requestRestart(); gRestart = 0; }
    if (gFeed.restarting()) { if (gFeed.finishRestart()) { R.chain->reset(); meter.reset(); pos = 0; } else { memset(pcm, 0, sizeof pcm); sceAudioOutOutput(port, pcm); continue; } }
    if (!gPlaying) { memset(pcm, 0, sizeof pcm); sceAudioOutOutput(port, pcm); continue; }
    const uint64_t t0 = nowUs(); const float* pl[ch::kMaxStems]; const float* pr[ch::kMaxStems];
    static float blk[ch::kMaxStems * 512]; if (!gFeed.read(blk)) { memset(blk, 0, sizeof(float) * size_t(n) * 512); ++gStarve; }   // the feeder fell behind: silence, counted
    for (int i = 0; i < n; ++i) { memcpy(bl[i], blk + i * 512, sizeof bl[i]); memcpy(br[i], blk + i * 512 + 256, sizeof br[i]); pl[i] = bl[i]; pr[i] = br[i]; double e = 0; for (int k = 0; k < 256; ++k) e += 0.5 * (double(bl[i][k]) * bl[i][k] + double(br[i][k]) * br[i][k]); ms[i] += 0.0053 * (e / 256.0 - ms[i]); gStemDb[i] = float(10.0 * log10(ms[i] + 1e-12)); }
    R.chain->process(pl, pr, 256, oL, oR);
    if (match) { const float g = float(pow(10.0, cmp / 20.0)); for (int k = 0; k < 256; ++k) { oL[k] *= g; oR[k] *= g; } }
    float pk = 0.f; for (int k = 0; k < 256; ++k) { inter[2 * k] = oL[k]; inter[2 * k + 1] = oR[k]; pk = std::max(pk, std::max(fabsf(oL[k]), fabsf(oR[k]))); cLL += double(oL[k]) * oL[k]; cRR += double(oR[k]) * oR[k]; cLR += double(oL[k]) * oR[k]; }
    cLL *= 0.995; cRR *= 0.995; cLR *= 0.995; gCorr = float(cLR / sqrt(cLL * cRR + 1e-18)); peak = std::max(pk, peak * 0.97f); gPeak = peak > 1e-6f ? 20.f * log10f(peak) : -120.f;
    meter.feed(oL, oR, 256); gMom = float(meter.momentary()); gShort = float(meter.shortTerm()); if (gWantSpec) { if (!anaOn) { ana.reset(); anaOn = true; } ana.feed(oL, oR, 256); float db[zerog::third::kBands]; ana.read(db); for (int b = 0; b < zerog::third::kBands; ++b) gThird[b] = db[b]; } else anaOn = false;
    dith.toInt16(inter, pcm, 512);
    const uint64_t t1 = nowUs(); const float load = float(t1 - t0) / 5333.f; cpu += 0.05f * (load - cpu); gCpu = cpu; if (load > 1.f) ++gUnder;
    pos += 256; gPos = int(pos); if (pos >= R.len) { R.chain->reset(); meter.reset(); pos = 0; }   // the feeder rewound the stems at this same block
    sceAudioOutOutput(port, pcm);
  }
  sceAudioOutReleasePort(port); return 0;
}
static SceUID gEqTh = -1; static volatile int gEqRun = 0, gEqMain = 0;
// Designs passive-EQ changes off the audio thread (the audio thread only installs finished designs). One thread, every ~3 ms.
static int eqThread(SceSize, void*) { while (gEqRun) { LiveRig* r = gRig; if (r && r->chain) r->chain->pumpEq(); sceKernelDelayThread(3000); } return 0; }
static void eqStop() { gEqRun = 0; gEqMain = 0; if (gEqTh >= 0) { sceKernelWaitThreadEnd(gEqTh, NULL, NULL); sceKernelDeleteThread(gEqTh); gEqTh = -1; } }
static void liveStop() {
  eqStop(); gRun = 0; gPlaying = 0; if (gLiveTh >= 0) { sceKernelWaitThreadEnd(gLiveTh, NULL, NULL); sceKernelDeleteThread(gLiveTh); gLiveTh = -1; }
  if (gFeedTh >= 0) { sceKernelWaitThreadEnd(gFeedTh, NULL, NULL); sceKernelDeleteThread(gFeedTh); gFeedTh = -1; }
  delete gRig; gRig = nullptr;
}
static bool liveStart() {
  liveStop(); const int n = int(gPick.size()); if (n == 0) { say("pick at least one stem first"); return false; }
  if (gMtx < 0) gMtx = sceKernelCreateMutex("zg_summer_mx", 0, 0, NULL);
  gRig = new LiveRig(); LiveRig& R = *gRig; R.n = n; R.rdr.resize(size_t(n));
  for (int i = 0; i < n; ++i) {
    R.rd.emplace_back(new VitaRead()); R.src.emplace_back(new sio::WavFileSource(R.rd.back().get())); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(i)])];
    if (!R.src.back()->open(path.c_str())) { say(gFiles[size_t(gPick[size_t(i)])] + ": " + R.src.back()->error()); delete gRig; gRig = nullptr; return false; }
    gSt[i].monoSource = R.src.back()->channels() == 1;
    if (!R.rdr[size_t(i)].init(R.src.back().get(), 48000, gSt[i].delaySamples, 256)) { say("could not start reading a stem"); delete gRig; gRig = nullptr; return false; }
    R.len = std::max(R.len, R.rdr[size_t(i)].length());
  }
  if (R.len == 0) { say("the stems are empty"); delete gRig; gRig = nullptr; return false; }
  R.chain.reset(new ch::Chain()); R.chain->prepare(48000.0, n, false, 1); gLen = int(R.len); gUnder = 0; gPos = 0; gErr = 0; gGen = 0; liveApply(); gRestart = 0; gRun = 1; gPlaying = 1;
  gFeed.init(32, size_t(n) * 512); gStarve = 0;   // 32 blocks = 170 ms of read-ahead
  gFeedTh = sceKernelCreateThread("zg_summer_feed", feederThread, 0x10000108, 0x10000, 0, 0, NULL);
  if (gFeedTh < 0) { char m[80]; snprintf(m, sizeof m, "could not start the stem reader thread (0x%08X)", (unsigned)gFeedTh); gRun = 0; delete gRig; gRig = nullptr; say(m); return false; }
  sceKernelStartThread(gFeedTh, 0, NULL);
  for (int w = 0; w < 100 && gFeed.queued() < 8; ++w) sceKernelDelayThread(2000);   // prime about 40 ms before audio starts
  gLiveTh = sceKernelCreateThread("zg_summer_live", liveThread, 0x10000100, 0x20000, 0, 0, NULL);
  if (gLiveTh < 0) { gRun = 0; sceKernelWaitThreadEnd(gFeedTh, NULL, NULL); sceKernelDeleteThread(gFeedTh); gFeedTh = -1; delete gRig; gRig = nullptr; say("could not start the preview thread"); return false; }
  // The EQ helper thread: try a few priorities and stack sizes (the first one that the kernel accepts wins). If none works the main loop
  // pumps the EQ designs instead (slower, about every frame, but the preview still works). The error code is shown either way.
  gEqRun = 1; gEqTh = -1; gEqMain = 0; int eqErr = 0;
  static const int kEqPrio[2] = {0x10000110, 0x10000100}; static const unsigned kEqStack[2] = {0x8000, 0x20000};
  for (int pi = 0; pi < 2 && gEqTh < 0; ++pi) for (int si = 0; si < 2 && gEqTh < 0; ++si) { gEqTh = sceKernelCreateThread("zg_summer_eq", eqThread, kEqPrio[pi], kEqStack[si], 0, 0, NULL); if (gEqTh < 0) eqErr = gEqTh; }
  if (gEqTh >= 0) sceKernelStartThread(gEqTh, 0, NULL);
  else { gEqRun = 0; gEqMain = 1; char m[96]; snprintf(m, sizeof m, "EQ helper thread unavailable (0x%08X): EQ updates run from the main loop", (unsigned)eqErr); say(m); }
  sceKernelStartThread(gLiveTh, 0, NULL); return true;
}

// ---- microphone recording (low quality: the console's own mic) ------------------------------------------------------------------------
static std::vector<int16_t> gRec; static volatile int gRecRun = 0, gRecErr = 0; static volatile int gRecN = 0; static SceUID gRecTh = -1; static const size_t kRecMax = 48000u * 120u;
static int recThread(SceSize, void*) {
  const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, 768, 48000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
  if (port < 0) { gRecErr = port; gRecRun = 0; return 0; }
  static int16_t buf[768];
  while (gRecRun && gRec.size() + 768 <= kRecMax) { const int r = sceAudioInInput(port, buf); if (r < 0) { gRecErr = r; break; } gRec.insert(gRec.end(), buf, buf + 768); gRecN = int(gRec.size()); }
  sceAudioInReleasePort(port); gRecRun = 0; return 0;
}
static void rescan();
static void recToggle() {
  if (!gRecRun) {
    if (gRecTh >= 0) { sceKernelWaitThreadEnd(gRecTh, NULL, NULL); sceKernelDeleteThread(gRecTh); gRecTh = -1; }
    gRec.clear(); gRec.reserve(kRecMax); gRecN = 0; gRecErr = 0; gRecRun = 1; gRecTh = sceKernelCreateThread("zg_summer_rec", recThread, 0x10000100, 0x10000, 0, 0, NULL);
    if (gRecTh < 0) { gRecRun = 0; say("could not start recording"); return; } sceKernelStartThread(gRecTh, 0, NULL); return;
  }
  gRecRun = 0; sceKernelWaitThreadEnd(gRecTh, NULL, NULL); sceKernelDeleteThread(gRecTh); gRecTh = -1;
  if (gRec.size() < 4800) { say("recording too short, not saved"); return; }
  zgfs::mkdirs(kIn); VitaWrite w; const std::string fin = std::string(kIn) + "/mic_" + stamp() + ".wav"; sio::AtomicSink sink(&w, fin);
  const auto h = zerog::wav::makeHeader(zerog::wav::Fmt::Pcm16, 48000, 1, gRec.size());
  const bool ok = !h.empty() && sink.write(h.data(), h.size()) && sink.write(reinterpret_cast<const uint8_t*>(gRec.data()), gRec.size() * 2) && sink.commit();
  if (!ok) { sink.abort(); }
  say(ok ? "saved " + fin.substr(fin.rfind('/') + 1) + " (low-quality mic recording)" : "COULD NOT SAVE the recording"); gRec.clear(); gRec.shrink_to_fit(); rescan();
}

// ---- render ---------------------------------------------------------------------------------------------------------------------------
struct RenderRig {
  std::vector<std::unique_ptr<VitaRead>> rd; std::vector<std::unique_ptr<sio::WavFileSource>> src; VitaWrite wOut, wNull; std::unique_ptr<sio::AtomicSink> sOut, sNull; rn::Renderer rend; std::string name; uint64_t t0 = 0; bool finished = false;
};
static RenderRig* gRR = nullptr; static std::vector<std::string> gReportLines; static std::string gRenderState;
static void splitLines(const std::string& t) { gReportLines.clear(); size_t a = 0; while (a < t.size()) { size_t e = t.find('\n', a); if (e == std::string::npos) e = t.size(); std::string l = t.substr(a, e - a); while (l.size() > 118) { gReportLines.push_back(l.substr(0, 118)); l = "    " + l.substr(118); } gReportLines.push_back(l); a = e + 1; } }
static void renderFree() { delete gRR; gRR = nullptr; }
static bool renderStart() {
  liveStop(); renderFree(); const int n = int(gPick.size()); if (n == 0) { say("pick at least one stem first"); return false; }
  zgfs::mkdirs(kOut); gRR = new RenderRig(); RenderRig& R = *gRR; std::vector<rn::Source*> srcs; std::vector<uint32_t> rates; std::vector<ch::StemSettings> ss;
  for (int i = 0; i < n; ++i) {
    R.rd.emplace_back(new VitaRead()); R.src.emplace_back(new sio::WavFileSource(R.rd.back().get())); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(i)])];
    if (!R.src.back()->open(path.c_str())) { say(gFiles[size_t(gPick[size_t(i)])] + ": " + R.src.back()->error()); renderFree(); return false; }
    srcs.push_back(R.src.back().get()); rates.push_back(R.src.back()->rate()); ss.push_back(gSt[i]);
  }
  R.name = "mix_" + stamp(); R.sOut.reset(new sio::AtomicSink(&R.wOut, std::string(kOut) + "/" + R.name + ".wav"));
  if (gMakeNull) R.sNull.reset(new sio::AtomicSink(&R.wNull, std::string(kOut) + "/" + R.name + "_null.wav"));
  rn::Options o; o.projectRate = rn::chooseProjectRate(rates); o.oversample = 4; o.measureReference = gMeasureRef; o.title = R.name;
  if (!R.rend.begin(srcs, ss, gS, R.sOut.get(), R.sNull.get(), o)) { say("render could not start: " + R.rend.error()); renderFree(); return false; }
  R.t0 = nowUs(); gReportLines.clear(); gRenderState = "rendering"; return true;
}
static void renderPump(float budgetSec) {
  if (!gRR) { return; }
  RenderRig& R = *gRR; if (R.finished) { return; }
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND); sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
  const uint64_t end = nowUs() + uint64_t(budgetSec * 1e6f); while (R.rend.state() == rn::State::Running && nowUs() < end) R.rend.step();
  if (R.rend.state() == rn::State::Running) return;
  R.finished = true;
  if (R.rend.state() == rn::State::Done) {
    const std::string base = std::string(kOut) + "/" + R.name; zgfs::writeText((base + ".report.txt").c_str(), R.rend.report());
    std::vector<ch::StemSettings> v(gSt, gSt + gPick.size()); zgfs::writeText((base + ".settings.txt").c_str(), rn::saveSettings(gS, v));
    if (R.rend.compareAvailable()) { gCompareDb = R.rend.compareGainDb(); gHaveCompare = true; liveApply(); }
    splitLines(R.rend.report()); gRenderState = "done: " + R.name + ".wav"; say("saved " + R.name + ".wav, .report.txt and .settings.txt");
  } else { gRenderState = R.rend.state() == rn::State::Cancelled ? "cancelled; no file was kept" : "FAILED: " + R.rend.error() + " (no partial file kept)"; gReportLines.clear(); gReportLines.push_back(gRenderState); }
}

// ---- auto-align (cross-correlation of the first 10 s against stem 1) ---------------------------------------------------------------------
static bool loadHead(int slot, std::vector<float>& mono) {
  VitaRead io; sio::WavFileSource src(&io); const std::string path = std::string(kIn) + "/" + gFiles[size_t(gPick[size_t(slot)])]; if (!src.open(path.c_str())) return false;
  rn::StemReader rd; if (!rd.init(&src, 48000, 0, 4096)) return false; const size_t n = std::min<size_t>(48000u * 10u, rd.length()); mono.assign(n, 0.f); std::vector<float> l(4096), r(4096);
  for (size_t a = 0; a < n; a += 4096) { const size_t m = std::min<size_t>(4096, n - a); rd.read(l.data(), r.data(), m); for (size_t i = 0; i < m; ++i) mono[a + i] = 0.5f * (l[i] + r[i]); }
  return true;
}
static void autoAlign(int k) {
  std::vector<float> a, b; if (k <= 0 || !loadHead(0, a) || !loadHead(k, b)) { say("could not read the stems to align"); return; }
  const size_t n = std::min(a.size(), b.size()); double conf = 0; const int d = ch::estimateOffset(a.data(), b.data(), n, ch::kMaxDelay, &conf);
  char m[128]; if (d == ch::kNoOffset) { snprintf(m, sizeof m, "no confident offset (best match %.2f); delay unchanged", conf); say(m); return; }
  gSt[k].delaySamples = std::max(-ch::kMaxDelay, std::min(ch::kMaxDelay, -d)); snprintf(m, sizeof m, "stem %d lags stem 1 by %d samples (match %.2f): delay set to %d", k + 1, d, conf, gSt[k].delaySamples); say(m);
}

// ---- drawing --------------------------------------------------------------------------------------------------------------------------
static int gCur[kPages] = {0}, gScroll[kPages] = {0}, gFileCur = 0, gRepScroll = 0; static bool gResumeLive = false;   // gResumeLive: a stem pick stopped a playing preview; restart it when the file list is left
// The screen is drawn by summerui.h on the shared UI kit; this fills its View from the app's state each frame.
static float normOfRow(const Row& r, const void* p) {
  if (!p || r.hi <= r.lo) return 0.f;
  float v = 0.f;
  switch (r.k) { case kInt: case kIdx: v = float(*static_cast<const int*>(p)); break; case kU32: v = float(*static_cast<const uint32_t*>(p)); break;
    case kFloat: v = *static_cast<const float*>(p); break; case kDouble: v = float(*static_cast<const double*>(p)); break; default: return 0.f; }
  return std::max(0.f, std::min(1.f, (v - r.lo) / (r.hi - r.lo)));
}
static void fillRows(std::vector<summerui::Row>& out) {
  out.resize(gRows.size());
  for (size_t i = 0; i < gRows.size(); ++i) {
    const Row& r = gRows[i]; summerui::Row& o = out[i]; o = summerui::Row(); o.label = r.label; rowText(r, o.value, sizeof o.value);
    switch (r.k) {
      case kBool: o.style = zerog::ui::RToggle; o.norm = *static_cast<bool*>(r.p) ? 1.f : 0.f; break;
      case kEnum: o.style = zerog::ui::RChoice; break;
      case kAction: o.style = zerog::ui::RAction; break;
      default: o.style = zerog::ui::RSlider; o.norm = normOfRow(r, r.p); o.bipolar = r.lo < 0.f && r.hi > 0.f; o.zeroNorm = o.bipolar ? (0.f - r.lo) / (r.hi - r.lo) : 0.f;
        { const void* d = defaultOf(r.p); o.defNorm = d ? normOfRow(r, d) : -1.f; } break;
    }
  }
}
// ---- main -----------------------------------------------------------------------------------------------------------------------------
static void resetAll() { gS = gDefS; for (int i = 0; i < ch::kMaxStems; ++i) gSt[i] = gDefSt[i]; gMatch = false; say("everything back to defaults"); }
int main(int, char**) {
  zgfs::mkdirs(kRoot); zgfs::mkdirs(kIn); zgfs::mkdirs(kOut); gFont = nullptr;
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); zgui::loadTheme();
  zgnav::init(); rescan(); loadCfg(true); liveApply();
  zgnav::Glue gnav; int page = kStems; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t; if (gMsgT > 0.f) gMsgT -= dt;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons; const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0;
    const zerog::nav::Out nv = gnav.update(pad, dt);   // L/R and taps on a pad's left/right edge = page; sticks scroll; hold Circle+Triangle (or Select+Start) 1 s = quit
    if (nv.page) page = (page + nv.page + kPages) % kPages;
    else if (sel && (down & SCE_CTRL_RIGHT)) page = (page + 1) % kPages; else if (sel && (down & SCE_CTRL_LEFT)) page = (page + kPages - 1) % kPages;
    quitHold = nv.quitHold; if (nv.quit) quit = true;
    if (gRecRun && page != kStems) recToggle();   // leaving the page ends a recording (and saves it)
    if (!sel) {
      const int mv = nv.scroll, ad = nv.adjust; const bool big = (pad.buttons & SCE_CTRL_CIRCLE) != 0 && page != kMeters && page != kRender;
      if (((down & SCE_CTRL_START) || nv.tapMid) && page != kRender) { if (!gRun) liveStart(); else gPlaying = !gPlaying; }   // preview play/pause from any page (SELECT+START is the quit hold, so not here)
      if (page == kStems && gStemView == 0) {
        if (!gFiles.empty()) gFileCur = std::max(0, std::min(int(gFiles.size()) - 1, gFileCur + mv));
        if ((down & SCE_CTRL_CROSS) && !gFiles.empty()) {
          int at = -1; for (size_t k = 0; k < gPick.size(); ++k) if (gPick[k] == gFileCur) at = int(k);
          if (at >= 0) { gPick.erase(gPick.begin() + at); for (int k = at; k < ch::kMaxStems - 1; ++k) gSt[k] = gSt[k + 1]; gSt[ch::kMaxStems - 1] = ch::StemSettings(); if (gRun && gPlaying) gResumeLive = true; liveStop(); }
          else if (gPick.size() < size_t(ch::kMaxStems)) { gSt[gPick.size()] = ch::StemSettings(); gPick.push_back(gFileCur); if (gRun && gPlaying) gResumeLive = true; liveStop(); } else say("8 stems is the limit");
        }
        if ((down & SCE_CTRL_TRIANGLE) && !gPick.empty()) { gStemView = 1; gStemSel = std::min(gStemSel, int(gPick.size()) - 1); }
        if (down & SCE_CTRL_CIRCLE) recToggle();   // record from the console mic (was R: L/R now change page)
      }
      if (page <= kFinish && !(page == kStems && gStemView == 0)) {
        buildRows(page); int& cur = gCur[page]; if (!gRows.empty()) cur = std::max(0, std::min(int(gRows.size()) - 1, cur + mv)); else cur = 0;
        if (page == kStems && gStemView == 1) {
          if (down & SCE_CTRL_TRIANGLE) { gStemView = 0; }
          buildRows(page);
        }
        if (page == kMixer && (down & SCE_CTRL_TRIANGLE) && !gPick.empty()) { gStemSel = std::max(0, std::min(int(gPick.size()) - 1, cur / 2)); gStemView = 1; page = kStems; }   // open this stem's own page
        bool changed = false;
        if (!gRows.empty()) {
          const Row& r = gRows[size_t(std::min(cur, int(gRows.size()) - 1))];
          if (ad && r.k != kAction) { for (int k = 0; k < std::abs(ad); ++k) rowAdjust(r, ad > 0 ? 1 : -1, big); changed = true; }
          if ((down & SCE_CTRL_SQUARE) && r.k != kAction) { rowReset(r); changed = true; }
          if (down & SCE_CTRL_CROSS) {
            if (r.k == kBool) { rowAdjust(r, 1, false); changed = true; }
            else if (r.k == kAction) {
              switch (r.act) { case aSave: saveCfg(); break; case aLoad: loadCfg(false); changed = true; break; case aResetAll: resetAll(); changed = true; break; case aRescan: rescan(); say("rescanned"); break; case aAutoAlign: autoAlign(gStemSel); changed = true; break; default: break; }
            }
          }
        }
        if (page == kEq && gEqSet < 0) gEqSet = 0;
        if (changed && gRun) liveApply();
      } else if (page == kMeters) {
        if ((down & SCE_CTRL_TRIANGLE) && gRun) gRestart = 1;
        if (down & SCE_CTRL_SQUARE) { gS.reference = !gS.reference; liveApply(); }
        if (down & SCE_CTRL_CIRCLE) { if (gHaveCompare) { gMatch = !gMatch; liveApply(); } else say("render once with 'Also measure Reference' on Finish to get the matching gain"); }
      } else if (page == kRender) {
        if (down & SCE_CTRL_CROSS) { if (!gRR || gRR->finished) { renderFree(); renderStart(); } }
        if ((down & SCE_CTRL_CIRCLE) && gRR && !gRR->finished) { gRR->rend.cancel(); }
        gRepScroll = std::max(0, std::min(std::max(0, int(gReportLines.size()) - 17), gRepScroll + mv));
      }
    }
    gWantSpec = (page == kMeters);
    if (gResumeLive && !(page == kStems && gStemView == 0)) { gResumeLive = false; if (!gPick.empty() && !(gRR && !gRR->finished)) liveStart(); }
    if (gRun) { sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND); }
    if (gRR && !gRR->finished) renderPump(0.03f);
    if (gEqMain) { LiveRig* r = gRig; if (r && r->chain) r->chain->pumpEq(); }
    {   // build the view and draw it
      static summerui::View v; static zerog::ui::Canvas canvas; static std::vector<summerui::Row> rows; static std::vector<summerui::File> files; static std::vector<const char*> rep;
      v = summerui::View(); v.page = page;
      if (page <= kFinish && !(page == kStems && gStemView == 0)) { buildRows(page); fillRows(rows); v.rows = rows.data(); v.nRows = int(rows.size()); v.cur = std::max(0, std::min(int(rows.size()) - 1, gCur[page])); }
      if (page == kMixer) v.pageNote = gPick.empty() ? "No stems picked yet: pick up to 8 on the Stems page (Cross)." : "Clip gain per stem: the clip stage colours even at 0 dB. Triangle opens the stem for flavour, depth and trim.";
      if (page == kSumming) v.pageNote = "Component values are my own adjustable models, not measurements of any unit. Reference = plain sum.";
      if (page == kEq) v.pageNote = "Each section is a simulated passive network; boost and cut at one corner interact. Make-up gain restores level.";
      v.fileList = gStemView == 0;
      if (page == kStems && gStemView == 0) {
        files.resize(gFiles.size()); for (size_t i = 0; i < gFiles.size(); ++i) { files[i].name = gFiles[i].c_str(); files[i].slot = -1; for (size_t k = 0; k < gPick.size(); ++k) if (gPick[k] == int(i)) files[i].slot = int(k); }
        v.files = files.data(); v.nFiles = int(files.size()); v.fileCur = gFileCur;
      }
      static char stemTitle[160];
      if (page == kStems && gStemView != 0 && !gPick.empty()) { snprintf(stemTitle, sizeof stemTitle, "STEM %d OF %d   %s   (Triangle: back to the files)", gStemSel + 1, int(gPick.size()), gFiles[size_t(gPick[size_t(gStemSel)])].c_str()); v.stemTitle = stemTitle; }
      v.recording = gRecRun != 0; v.recSeconds = float(gRecN) / 48000.f; v.recErr = unsigned(gRecErr);
      v.running = gRun != 0; v.playing = gPlaying != 0; v.reference = gS.reference; v.matched = gMatch && gHaveCompare && !gS.reference; v.matchDb = float(gCompareDb);
      v.momentary = gMom; v.shortTerm = gShort; v.peakDb = gPeak; v.corr = gCorr; v.cpu = gCpu; v.underruns = gUnder; v.diskLate = gStarve; v.audioErr = unsigned(gErr);
      v.nStems = std::min<int>(int(gPick.size()), summerui::kMaxStems); v.calDb = float(gS.calLevelDbfs);
      for (int i = 0; i < v.nStems; ++i) { v.stemNames[i] = gFiles[size_t(gPick[size_t(i)])].c_str(); v.stemDb[i] = gStemDb[i]; }
      for (int i = 0; i < summerui::kBands && i < zerog::third::kBands; ++i) v.third[i] = gThird[i];
      v.rendering = gRR && !gRR->finished; v.renderDone = gRR && gRR->finished; v.progress = gRR ? gRR->rend.progress() : 0.f; v.renderState = gRenderState.c_str(); v.elapsed = gRR ? float(double(nowUs() - gRR->t0) / 1e6) : 0.f;
      rep.resize(gReportLines.size()); for (size_t i = 0; i < rep.size(); ++i) rep[i] = gReportLines[i].c_str(); v.report = rep.data(); v.nReport = int(rep.size()); v.reportScroll = gRepScroll; v.picked = int(gPick.size());
      v.toast = gMsgT > 0.f ? gMsg.c_str() : nullptr; v.toastAge = gMsgT > 0.f ? 6.f - gMsgT : 99.f; v.quitHold = quitHold;
      summerui::drawSummer(canvas, v);
      vita2d_start_drawing(); vita2d_clear_screen(); zgui::drawCanvas(gFont, canvas);
    }
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  liveStop(); if (gRecRun) recToggle(); if (gRR && !gRR->finished) gRR->rend.cancel(); renderFree();
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
