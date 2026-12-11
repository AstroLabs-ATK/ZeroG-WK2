// ZERO-G TEXGEN: texture generator. One track, two synth layers, a texture rack per track. The vault (three dials) decides every random draw, so a result can
// be recalled from its code. It makes five candidates at a time with galactic names; you audition, keep or discard them, and the generator learns which ranges you keep.
//
// Honest limits: written on a PC and checked against the Vita headers with a host compiler only. Never built by the VitaSDK or run on a Vita until a CI log and your own
// report say so. The cost numbers for layers are ESTIMATES; the texture module costs come from the B5 measurements. Nothing here has been judged by ear.
// The master level is held low (about -9 dBFS peak) and soft-clipped. Start with the headphone volume low.
//
// Controls: see TEXGEN.md. L/R (or a tap on the left/right edge of either touch pad) = previous/next track; a tap in the middle of a pad opens the TUNE page, where each
//           layer's dials and texture modules can be set by hand (the cascade still moves linked dials) and any texture module, layer rack or layer can be bypassed.
//           The sticks scroll. Quit: hold Select + Start for 1 s.
// Optional: put a picture at ux0:data/zerog_texgen/seed.jpg. At start it leans the learned ranges toward the picture (strength 0.4), sets the vault from the picture,
// and the four heaviest planets of its world are drawn as the tracks. Aiming at a planet with the motion sensor is NOT in this version; L/R pick the track.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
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
#include "zerog/batch.h"
#include "zerog/stream.h"
#include "zerog/cover.h"
#include "zerog/features.h"
#include "zerog/planets.h"
#include "zerog/fastscroll.h"
#include "zerog/layer.h"
#include "zerog/texedit.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
namespace gn = zerog::gen;
static constexpr int kTr = 1;   // TEXGEN works on ONE generated track: two layers, every effect (the core still allows more)

static const char* kRoot = "ux0:data/zerog_texgen";
static const char* kRanges = "ux0:data/zerog_texgen/ranges.txt";
static const char* kKeeps = "ux0:data/zerog_texgen/kept";
static const char* kLast = "ux0:data/zerog_texgen/last_vault.txt";
static const char* kSeed = "ux0:data/zerog_texgen/seed.jpg";   // optional: a picture that leans the first candidates
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- shared with the audio thread ----------------------------------------------------------------------------------------------------
struct Shared {
  gn::ParamSet sets[kTr]; float gain[kTr]; bool mute[kTr], solo[kTr], dropped[kTr]; int active;
  volatile uint32_t version;
};
static Shared gShared;
static volatile int gRun = 0, gErr = 0, gShed = 0, gPlaying = 1; static volatile int gSusp[kTr] = {}; /* gSusp: set by the audio thread when the CPU ran short */ static volatile float gLoad = 0.f, gWorst = 0.f;
static SceUID gThread = -1;

static int audioThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gErr = port; gRun = 0; return 0; }
  static gn::Mixer mixer; mixer.prepare(48000.0, 20261205u, kTr);
  static float l[256], r[256]; static int16_t out[512]; uint32_t seen = 0xFFFFFFFFu; int over = 0; int active = 1; float cost[kTr] = {}, sets_gain[kTr] = {0.8f}; bool sMute[kTr] = {}, sSolo[kTr] = {}, sDrop[kTr] = {}, audible[kTr] = {true}, dirty = true;
  const float deadlineUs = 256.f / 48000.f * 1e6f;
  while (gRun) {
    if (seen != gShared.version) {   // take a consistent copy of what the screen wrote
      Shared c; for (int tries = 0; tries < 4; ++tries) { const uint32_t v = gShared.version; c = gShared; if (v == gShared.version) { seen = v; break; } }
      for (int t = 0; t < kTr; ++t) mixer.setTrack(t, c.sets[t]);
      for (int t = 0; t < kTr; ++t) { cost[t] = gn::trackCostPct444(c.sets[t]); gSusp[t] = 0; }   // a change from the screen lifts the automatic suspension; if still too slow it comes back within 3 blocks
      for (int t = 0; t < kTr; ++t) { sets_gain[t] = c.gain[t]; sMute[t] = c.mute[t]; sSolo[t] = c.solo[t]; sDrop[t] = c.dropped[t]; }
      active = std::max(1, std::min(kTr, c.active)); over = 0; gShed = 0; dirty = true;
    }
    if (dirty) { bool anySolo = false; for (int t = 0; t < kTr; ++t) anySolo = anySolo || (sSolo[t] && !sDrop[t]);
      for (int t = 0; t < kTr; ++t) { const bool aud = gn::trackAudible(sMute[t], sSolo[t], sDrop[t], gSusp[t] != 0, anySolo); audible[t] = aud && t < active; mixer.setMix(t, sets_gain[t], 0.5f, !aud); }
      dirty = false; }
    mixer.setActive(active); gPlaying = 0; for (int t = 0; t < active; ++t) if (audible[t]) ++gPlaying;
    const uint64_t t0 = nowUs(); mixer.process(l, r, 256);
    for (int i = 0; i < 256; ++i) { const float a = tanhf(0.6f * l[i]) * 0.35f, b = tanhf(0.6f * r[i]) * 0.35f; out[2 * i] = int16_t(lrintf(a * 32767.f)); out[2 * i + 1] = int16_t(lrintf(b * 32767.f)); }
    const float used = float(nowUs() - t0) / deadlineUs; gLoad += (used - gLoad) * 0.05f; gWorst = std::max(gWorst * 0.999f, used);
    if (used > 0.85f) { if (++over >= 3) { const int v = gn::pickSuspend(audible, cost, kTr); if (v >= 0) { gSusp[v] = 1; gShed = 1; dirty = true; } over = 0; } } else over = 0;   // too slow three blocks in a row: suspend the most expensive audible track for now and warn; the owner decides what to drop
    sceAudioOutOutput(port, out);
  }
  memset(out, 0, sizeof out); for (int i = 0; i < 4; ++i) sceAudioOutOutput(port, out);
  sceAudioOutReleasePort(port); return 0;
}

// ---- state ---------------------------------------------------------------------------------------------------------------------------
struct TrackState { gn::ParamSet cur, prev; std::string name = "empty"; bool mute = false, solo = false, dropped = false; float gain = 0.8f; };
static TrackState gTrack[kTr];
static gn::Vault gVault; static gn::Ranges gRanges, gLearned;   // gLearned is what is saved; gRanges is gLearned leaned toward the photo, so the lean never piles up between runs
static gn::Cascade gCascade; static gn::NameBook gNames;
static zerog::World gWorld; static gn::PlanetTracks gPT; static bool gHavePhoto = false;
static gn::Stream gStream; static std::string gNote;

static void push() {
  for (int t = 0; t < kTr; ++t) { gShared.sets[t] = gTrack[t].cur; gShared.gain[t] = gTrack[t].gain; gShared.mute[t] = gTrack[t].mute; gShared.solo[t] = gTrack[t].solo; gShared.dropped[t] = gTrack[t].dropped; }
  gn::ParamSet s[kTr]; int n = 0; for (int t = 0; t < kTr; ++t) { s[t] = gTrack[t].cur; if (gTrack[t].name != "empty") n = t + 1; }
  gShared.active = std::max(1, n);   // every track that has a sound plays; the audio thread's own timing check drops one only if blocks really run late (the cost estimate is not used to decide: it is unmeasured and was silencing tracks 2-4)
  __sync_synchronize(); gShared.version = gShared.version + 1;
}
// the next random sound from the vault (or the one after it if you stepped back); it is put on the selected track straight away
static void applyPrefs(gn::ParamSet& p);
static void audition(int trk, const gn::Candidate& c) { gTrack[trk].prev = gTrack[trk].cur; gTrack[trk].cur = c.p; applyPrefs(gTrack[trk].cur); gTrack[trk].name = c.name; gTrack[trk].mute = false; push(); gNote = std::string(gn::styleName(gStream.style())) + ": " + c.name; }
static void restartStream() { gStream.reset(); gNames.reset(); }
static std::string safeName(const std::string& s) { std::string o; for (char c : s) o += (isalnum((unsigned char)c) || c == ' ') ? c : '_'; return o; }
static void saveRanges() { zgfs::mkdirs(kRoot); zgfs::writeText(kRanges, gLearned.serialize()); zgfs::writeText(kLast, gVault.code() + "\n"); }


// Reads seed.jpg (if present and sane), makes a world from it, leans the ranges and sets the vault from the picture's loose hash.
static bool loadSeedPhoto() {
  std::string head; if (!zgfs::readAll(kSeed, head, 262144)) return false; int w = 0, h = 0;
  if (!zerog::cover::jpegSize(reinterpret_cast<const uint8_t*>(head.data()), head.size(), w, h) || !zerog::cover::sizeOk(w, h)) { gNote = "seed.jpg is unreadable or too large (max 2048 px side)"; return false; }
  vita2d_texture* tex = vita2d_load_JPEG_file(kSeed); if (!tex) { gNote = "seed.jpg could not be decoded"; return false; }
  const int tw = vita2d_texture_get_width(tex), th = vita2d_texture_get_height(tex), stride = vita2d_texture_get_stride(tex); const uint8_t* d = (const uint8_t*)vita2d_texture_get_datap(tex);
  zerog::Image im(128, 128); for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) { const uint8_t* q = d + size_t(y * th / 128) * size_t(stride) + size_t(x * tw / 128) * 4; uint8_t* o = im.px(x, y); o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; }   // texture bytes are R,G,B,A
  vita2d_wait_rendering_done(); vita2d_free_texture(tex);
  const zerog::Features f = zerog::extractFeatures(im); zerog::StyleControls sc; gWorld = zerog::generateWorld(f, sc, 0.f, 0); gPT = gn::assignTracks(gWorld, kTr);
  gn::leanRanges(gRanges, zerog::pictureMacros(f), 0.4f); gVault = gn::Vault::fromEntropy(gn::looseHash(f)); gHavePhoto = true; gNote = "seeded from seed.jpg: vault " + gVault.code(); return true;
}

static float estimateCost() {
  gn::ParamSet s[kTr]; int n = 0; for (int t = 0; t < kTr; ++t) { s[t] = gTrack[t].cur; if (gTrack[t].name != "empty") n = t + 1; }
  gn::Mixer m; m.setActive(std::max(1, n)); return m.costPct444(s, std::max(1, n));
}

// ---- TUNE page: set everything by hand ------------------------------------------------------------------------------------------------
// Five tabs (L/R): SOUND (engine, its four details, the eleven dials), TEXTURE (six modules: amount + details), ECHO, SPACE, MUSIC (key, scale, BPM, snap, sync).
// The row model and what each button does to a row live in zerog/texedit.h (tested on the PC). Dials go through the cascade, so linked dials still move.
namespace ed = zerog::gen::edit;
static bool gTune = false; static int gTab = 0, gTuneLayer = 0, gTuneRow = 0; static float gFlash[gn::kParams];
static int gLock[2] = {-1, -1};            // engine lock per layer for newly drawn sounds (-1 = let the generator pick)
static gn::Musical gMus;                   // key, scale, BPM, snap, sync: carried onto every new sound
static const char* layerTag(int l) { return l == 0 ? "A" : "B"; }
static void applyPrefs(gn::ParamSet& p) { p.mus = gMus; for (int l = 0; l < gn::kLayers; ++l) if (gLock[l] >= 0 && p.engine[l] != gLock[l]) p.setEngine(l, gLock[l]); }
static std::string movedNote(const gn::ParamSet& before, const gn::ParamSet& after, int turned) {   // which linked dials the cascade moved, biggest first
  struct M { int i; float d; }; std::vector<M> m; for (int i = 0; i < gn::kParams; ++i) if (i != turned && std::fabs(after.v[i] - before.v[i]) > 0.0005f) m.push_back({i, after.v[i] - before.v[i]});
  std::sort(m.begin(), m.end(), [](const M& a, const M& b) { return std::fabs(a.d) > std::fabs(b.d); }); std::string o; char b[64];
  for (size_t k = 0; k < m.size() && k < 3; ++k) { snprintf(b, sizeof b, "%s%s %s %+.2f", k ? ", " : "", layerTag(gn::layerOfParam(m[k].i)), gn::paramName(m[k].i), double(m[k].d)); o += b; gFlash[m[k].i] = 0.8f; }
  if (m.size() > 3) o += ", ...";
  return m.empty() ? "no linked dial moved" : "also moved: " + o;
}
static bool isToggleKind(ed::RowKind k) { return k == ed::kLayerOn || k == ed::kDsp || k == ed::kEchoOn || k == ed::kSpaceOn || k == ed::kSnap || k == ed::kSync; }
static void tuneInput(int trk, bool sel, unsigned down, unsigned held, const zerog::nav::Out& nv) {
  gn::ParamSet& cur = gTrack[trk].cur;
  if (nv.page) { gTab = ((gTab + nv.page) % ed::kTabs + ed::kTabs) % ed::kTabs; gTuneRow = 0; }
  if (down & SCE_CTRL_TRIANGLE) gTuneLayer ^= 1;
  const int l = gTuneLayer; const std::vector<ed::Row> rows = ed::rows(gTab, l); const int n = int(rows.size());
  if (gTuneRow >= n) gTuneRow = n - 1;
  if (nv.scroll) gTuneRow = ((gTuneRow + nv.scroll) % n + n) % n;
  const ed::Row row = rows[size_t(gTuneRow)]; bool changed = false; const std::string label = ed::rowLabel(row, cur, l);
  if (down & SCE_CTRL_CROSS) { if (ed::toggle(row, cur, l)) { changed = true; gNote = label + ": " + ed::rowValue(row, cur, l, gLock); } }
  int dir = 0; if (isToggleKind(row.kind)) { if (down & SCE_CTRL_RIGHT) dir = 1; else if (down & SCE_CTRL_LEFT) dir = -1; } else dir = nv.adjust;
  if (dir && !(down & SCE_CTRL_CROSS)) {
    const gn::ParamSet before = cur;
    if (ed::adjust(row, cur, l, dir, (held & SCE_CTRL_CIRCLE) != 0, gCascade, gLock)) { changed = true; gNote = std::string("layer ") + layerTag(l) + "  " + label + " = " + ed::rowValue(row, cur, l, gLock);
      if (row.kind == ed::kDial || row.kind == ed::kSlotAmount) gNote += "   " + movedNote(before, cur, row.kind == ed::kDial ? row.a : gn::slotIndex(l, row.a)); }
  }
  if (down & SCE_CTRL_SQUARE) { const gn::ParamSet before = cur; if (ed::reset(row, cur, l, gCascade, gLock)) { changed = true; gNote = "reset " + label + " to " + ed::rowValue(row, cur, l, gLock); (void)before; } }
  if (gTab == ed::kTabMusic && changed) gMus = cur.mus;   // new sounds carry the key and tempo from now on
  if ((down & SCE_CTRL_START) && !sel && gTrack[trk].name != "empty") { gn::Candidate c; c.name = gTrack[trk].name + " tuned"; c.seed = 0; c.p = cur; gLearned.keep(cur); gRanges.keep(cur); saveRanges();
    const std::string path = std::string(kKeeps) + "/" + safeName(c.name) + ".txt"; gNote = zgfs::writeText(path.c_str(), gn::serialize(c)) ? "kept the tuned sound as " + c.name : "kept in memory only (could not write the file)"; }
  if (changed) { if (gTrack[trk].name == "empty") gTrack[trk].name = "tuned"; push(); }
}
static void drawTune(int trk, float dt) {
  char b[220]; const gn::ParamSet& p = gTrack[trk].cur; const int l = gTuneLayer;
  snprintf(b, sizeof b, "%s   audio %.0f%%   ~%.0f%% core", gTrack[trk].name.c_str(), double(gLoad) * 100.0, double(gn::trackCostPct444(p)));
  zgui::header(gFont, "TEXGEN  TUNE", b, pal::rubellite);
  // tabs and the layer chip
  for (int t = 0; t < ed::kTabs; ++t) zgui::tab(gFont, 20.f + float(t) * 112.f, 58, 108, ed::tabName(t), t == gTab, pal::aquamarine);
  if (ed::tabIsPerLayer(gTab)) { snprintf(b, sizeof b, "LAYER %s  (%s)%s", layerTag(l), gn::engineName(p.engine[l]), p.layerOn(l) ? "" : "  OFF"); text(600, 80, l == 0 ? pal::citrine : pal::aquamarine, 0.7f, b); }
  else text(600, 80, pal::citrine, 0.7f, "both layers");
  const std::vector<ed::Row> rows = ed::rows(gTab, l); const int n = int(rows.size()); const int vis = 9; const float rowH = 38.f; const int sel = std::min(gTuneRow, n - 1);
  int first = std::max(0, std::min(sel - vis / 2, n - vis)); if (n <= vis) first = 0;
  for (int k = 0; k < vis && first + k < n; ++k) {
    const int ri = first + k; const ed::Row& r = rows[size_t(ri)]; const float y = 100.f + float(k) * rowH; const bool hot = ri == sel;
    zgui::card(20, y, 600, rowH - 4, pal::sapphire, hot);
    int idx = -1; if (r.kind == ed::kDial) idx = r.a; else if (r.kind == ed::kSlotAmount) idx = gn::slotIndex(l, r.a); if (idx >= 0 && gFlash[idx] > 0.f) vita2d_draw_rectangle(612, y, 8, rowH - 4, pal::citrine);
    const std::string lab = ed::rowLabel(r, p, l); const std::string val = ed::rowValue(r, p, l, gLock);
    text(34, y + 24, hot ? pal::moonstone : pal::text, 0.62f, lab.c_str());
    const float f = ed::rowFrac(r, p, l); if (f >= 0.f) zgui::meter(300, y + 12, 140, 10, f, hot ? pal::aquamarine : pal::sapphire);
    uint32_t vc = pal::text; if (val.find("BYPASS") != std::string::npos || val == "OFF") vc = pal::citrine; else if (val.rfind("ON", 0) == 0) vc = pal::emerald;
    text(f >= 0.f ? 452 : 300, y + 24, vc, 0.62f, val.c_str());
  }
  if (n > vis) { const float h = 340.f; vita2d_draw_rectangle(626, 100, 4, h, pal::recess); vita2d_draw_rectangle(626, 100.f + h * float(first) / float(n), 4, h * float(vis) / float(n), pal::silverDark); }
  // right panel: what this row does
  zgui::card(646, 100, 294, 338, pal::amethyst, false);
  const std::string help = ed::rowHelp(rows[size_t(sel)], p, l); const std::string lab = ed::rowLabel(rows[size_t(sel)], p, l);
  text(660, 130, pal::citrine, 0.7f, lab.c_str());
  { std::string h = help; float y = 162; while (!h.empty() && y < 420) { size_t cut = h.size() > 26 ? h.rfind(' ', 26) : h.size(); if (cut == std::string::npos || cut == 0) cut = std::min<size_t>(26, h.size()); text(660, y, pal::text, 0.55f, h.substr(0, cut).c_str()); h = h.size() > cut ? h.substr(cut + (h[cut] == ' ' ? 1 : 0)) : std::string(); y += 24; } }
  for (int i = 0; i < gn::kParams; ++i) gFlash[i] = std::max(0.f, gFlash[i] - dt);
  text(20, 462, pal::citrine, 0.6f, gNote.c_str());
  zgui::footer(gFont, "Up/Down row   Left/Right value (hold Circle: big)   Cross on/bypass   Square reset   Triangle layer A/B   L/R tab",
               "Start keep this sound   tap middle of a pad (or Select+Up): back   texture order: Stutter Wobble Worn Dropout Vinyl NoiseBed");
}

static void drawScreen(int trk, int dial, float quitHold) {
  char b[220];
  snprintf(b, sizeof b, "vault %s   %d kept  %d discarded", gVault.code().c_str(), gRanges.keeps, gRanges.discards);
  zgui::header(gFont, "ZERO-G TEXGEN", b, pal::rubellite);
  const gn::ParamSet& p = gTrack[trk].cur; const gn::Candidate* cur = gStream.current();
  // big sound card
  zgui::card(20, 62, 600, 120, pal::rubellite, true);
  if (cur) { text(40, 112, pal::moonstone, 1.05f, cur->name.c_str()); snprintf(b, sizeof b, "%d of %d heard   style: %s", gStream.position() + 1, int(gStream.size()), gn::styleName(gStream.style())); text(40, 146, pal::dim, 0.62f, b); }
  else text(40, 120, pal::dim, 0.85f, "press Cross for the first sound");
  text(40, 172, pal::citrine, 0.55f, gNote.c_str());
  // the two layers
  for (int l = 0; l < gn::kLayers; ++l) {
    const float x = 20.f + float(l) * 304.f; zgui::card(x, 196, 296, 118, l == 0 ? pal::sapphire : pal::amethyst, false);
    snprintf(b, sizeof b, "LAYER %s   %s%s", layerTag(l), gn::engineName(p.engine[l]), p.layerOn(l) ? "" : "  (off)"); text(x + 16, 226, l == 0 ? pal::citrine : pal::aquamarine, 0.7f, b);
    zgui::meter(x + 16, 242, 264, 10, p.v[gn::layerBase(l) + gn::kLevel], l == 0 ? pal::sapphire : pal::amethyst);
    snprintf(b, sizeof b, "echo %s   space %s", p.echoActive(l) ? "on" : "off", p.spaceActive(l) ? "on" : "off"); text(x + 16, 280, pal::text, 0.55f, b);
    snprintf(b, sizeof b, "lock: %s", gLock[l] >= 0 ? gn::engineName(gLock[l]) : "random"); text(x + 16, 304, pal::dim, 0.5f, b);
  }
  // key and tempo
  zgui::card(640, 62, 300, 252, pal::aquamarine, false);
  text(656, 94, pal::aquamarine, 0.7f, "KEY AND TEMPO");
  snprintf(b, sizeof b, "%s %s", gn::keyName(gMus.key), gn::scaleName(gMus.scale)); text(656, 134, pal::moonstone, 1.0f, b);
  snprintf(b, sizeof b, "%.0f BPM", double(gMus.bpm)); text(656, 172, pal::text, 0.85f, b);
  text(656, 208, gMus.snap ? pal::emerald : pal::dim, 0.58f, gMus.snap ? "snap pitch to key: ON" : "snap pitch to key: off"); text(656, 232, gMus.sync ? pal::emerald : pal::dim, 0.58f, gMus.sync ? "rates follow BPM: ON" : "rates follow BPM: off");
  text(656, 268, pal::dim, 0.5f, "set on TUNE > MUSIC"); text(656, 290, pal::dim, 0.5f, "new sounds use these");
  // load
  const float cost = estimateCost(); const float load = gLoad;
  zgui::card(20, 328, 920, 70, load > 0.8f ? pal::ruby : pal::emerald, false);
  snprintf(b, sizeof b, "audio %.0f%% of a block (worst %.0f%%)    estimate %.0f%% of a core at 444 MHz%s", load * 100.f, gWorst * 100.f, cost, gShed ? "    TRACK DROPPED (too slow)" : "");
  text(36, 356, gShed || load > 0.8f ? pal::ruby : pal::text, 0.6f, b); zgui::meter(36, 370, 888, 10, load, load > 0.8f ? pal::ruby : pal::emerald);
  if (gSusp[0]) text(20, 428, pal::ruby, 0.6f, "WARNING: the CPU can't keep up, so this track is suspended for now. Simplify the sound (fewer modules, no Echo or Space).");
  if (gErr) { snprintf(b, sizeof b, "Audio output error 0x%08X", (unsigned)gErr); text(20, 452, pal::ruby, 0.7f, b); }
  (void)dial;
  zgui::footer(gFont, "Cross next sound   Square previous   Triangle keep   Circle dislike   Start mute   Up/Down style width   tap pad middle: TUNE",
               "Select+: Triangle style   Cross drop   Square restore   Left/Right vault dial     vault dial shown above     Select+Start 1 s quit");
  if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
}

int main(int, char**) {
  zgfs::mkdirs(kRoot); zgfs::mkdirs(kKeeps);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); zgnav::init();
  { std::string s; if (zgfs::readAll(kRanges, s, 16 * 1024)) { if (gLearned.parse(s)) gNote = "loaded what the generator learned so far"; else gNote = "ranges.txt was damaged: starting fresh"; }
    if (zgfs::readAll(kLast, s, 64)) gn::Vault::parse(s.c_str(), gVault); }
  gShared.active = 1; gShared.version = 0; for (int t = 0; t < kTr; ++t) { gShared.gain[t] = 0.8f; gShared.mute[t] = false; gShared.solo[t] = false; gShared.dropped[t] = false; }
  gRanges = gLearned;
  { std::string probe; if (zgfs::readAll(kSeed, probe, 16)) loadSeedPhoto(); }
  restartStream(); gRun = 1; gThread = sceKernelCreateThread("zg_texgen_audio", audioThread, 0x10000100, 0x10000, 0, 0, NULL);
  if (gThread >= 0) sceKernelStartThread(gThread, 0, NULL); else { gRun = 0; gErr = gThread; }
  push();
  int trk = 0, dial = 0; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false; zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.quitCircleTriangle = false;   // Circle and Triangle are both actions here
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0; const zerog::nav::Out nv = gnav.update(pad, dt, navOpts);
    quitHold = nv.quitHold; if (nv.quit) quit = true;
    if (!quit) {
      if (nv.page) { trk = (trk + nv.page + kTr) % kTr; }                                   // L/R and taps on the left/right edge of either pad
      if (nv.tapMid || (sel && (down & SCE_CTRL_UP))) gTune = !gTune;                                              // tap the middle of a pad: TUNE page on/off
      if (gTune) tuneInput(trk, sel, down, pad.buttons, nv);
      else {
        if (nv.scroll) gStream.widen(nv.scroll);                                                                  // up/down and the sticks: how wide "near" is
        if (down & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
          const int dir = (down & SCE_CTRL_RIGHT) ? 1 : -1;
          if (sel) dial = (dial + dir + gn::Vault::kDials) % gn::Vault::kDials;
          else { gVault.turn(dial, dir); restartStream(); gNote = "vault turned: " + gVault.code() + "   Cross for the first sound"; saveRanges(); }
        }
        const bool dislike = !sel && (down & SCE_CTRL_CIRCLE);
        if (sel && (down & SCE_CTRL_CIRCLE)) { gTrack[trk].solo = !gTrack[trk].solo; push(); gNote = gTrack[trk].solo ? "solo on track " + std::to_string(trk + 1) : "solo off on track " + std::to_string(trk + 1); }
        if (!sel && (down & SCE_CTRL_START)) { gTrack[trk].mute = !gTrack[trk].mute; push(); gNote = gTrack[trk].mute ? "muted track " + std::to_string(trk + 1) : "unmuted track " + std::to_string(trk + 1); }
        if (sel && (down & SCE_CTRL_TRIANGLE)) { gStream.cycleStyle(); if (gStream.style() == gn::Style::kNear) { if (gTrack[trk].name != "empty") gStream.setAnchor(gTrack[trk].cur); else if (gStream.current()) gStream.setAnchor(gStream.current()->p); }
          gNote = std::string("style: ") + gn::styleName(gStream.style()) + ((gStream.style() == gn::Style::kNear && !gStream.hasAnchor()) ? " (play a sound first so there is something to stay near)" : ""); }
        else if (sel && (down & SCE_CTRL_CROSS)) { gTrack[trk].dropped = !gTrack[trk].dropped; push(); gNote = gTrack[trk].dropped ? "dropped track " + std::to_string(trk + 1) + " (Select+Cross brings it back)" : "track " + std::to_string(trk + 1) + " is back"; }
        else if (down & SCE_CTRL_CROSS) { const gn::Candidate& c = gStream.next(gVault, gRanges, gCascade, gNames); audition(trk, c); }
        else if (sel && (down & SCE_CTRL_SQUARE)) { gTrack[trk].cur = gTrack[trk].prev; gNote = "restored the previous sound on track " + std::to_string(trk + 1); push(); }
        else if (down & SCE_CTRL_SQUARE) { const gn::Candidate* c = gStream.back(); if (c) audition(trk, *c); else gNote = "this is the first sound you heard"; }
        else if ((down & SCE_CTRL_TRIANGLE) && gStream.current()) { const gn::Candidate& c = *gStream.current(); gLearned.keep(c.p); gRanges.keep(c.p); gStream.setAnchor(c.p); saveRanges(); const std::string path = std::string(kKeeps) + "/" + safeName(c.name) + ".txt";
          gNote = zgfs::writeText(path.c_str(), gn::serialize(c)) ? "kept " + c.name + " (style now near it if you choose Near)" : "kept in memory only (could not write the file)"; }
        else if (dislike && gStream.current()) { const gn::Candidate c = *gStream.current(); gLearned.discard(c.p); gRanges.discard(c.p); saveRanges(); gStream.dropCurrent();
          const gn::Candidate& n = gStream.next(gVault, gRanges, gCascade, gNames); audition(trk, n); gNote = "disliked " + c.name + "; next: " + n.name; }
      }
    }
    vita2d_start_drawing(); vita2d_clear_screen(); if (gTune) drawTune(trk, dt); else drawScreen(trk, dial, quitHold); if (gTune && quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite); vita2d_end_drawing(); vita2d_swap_buffers();
  }
  gRun = 0; if (gThread >= 0) { sceKernelWaitThreadEnd(gThread, NULL, NULL); sceKernelDeleteThread(gThread); }
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
