// Editor model for the TEXGEN TUNE screen: which rows each tab shows, what each row is called, how its value reads, and what the d-pad does to it. No drawing, no platform
// calls, so it is tested on the PC (tests/test_texedit.cpp). Tabs: Sound (engine + its four details + eleven dials), Texture (the six modules, each with its amount and its
// details), Echo, Space, Music (key, scale, BPM, snap, sync - shared by both layers). A bypass switch (Cross) keeps the value.
#pragma once
#include <string>
#include <vector>
#include "cascade.h"
#include "texparams.h"

namespace zerog {
namespace gen {
namespace edit {

enum Tab { kTabSound = 0, kTabTexture, kTabEcho, kTabSpace, kTabMusic, kTabs };
inline const char* tabName(int t) { static const char* n[kTabs] = {"SOUND", "TEXTURE", "ECHO", "SPACE", "MUSIC"}; return (t >= 0 && t < kTabs) ? n[t] : "?"; }

enum RowKind { kLayerOn, kEngine, kEngineLock, kDial, kDetail, kDsp, kSlotAmount, kEchoOn, kSpaceOn, kKey, kScale, kBpm, kSnap, kSync };
struct Row { RowKind kind; int a = 0; };   // a: dial index, detail id, or slot number (layer comes from the caller)

// texture modules in signal order, with the details each owns
struct ModuleDef { int slot; int n; int det[3]; };
inline const ModuleDef* modules() {
  static const ModuleDef m[kSlots] = {
    {5, 2, {kDetStutSize, kDetStutRate, -1}},   // Stutter
    {0, 2, {kDetWow, kDetFlutter, -1}},         // Wobble
    {3, 1, {kDetWornCorner, -1, -1}},           // Worn
    {1, 2, {kDetDropRate, kDetDropDepth, -1}},  // Dropout
    {4, 2, {kDetVinylSpeed, kDetCrackle, -1}},  // Vinyl
    {2, 3, {kDetBedType, kDetBedMode, kDetBedTrim}},   // NoiseBed
  };
  return m;
}

inline std::vector<Row> rows(int tab, int layer) {
  std::vector<Row> r;
  switch (tab) {
    case kTabSound:
      r.push_back({kLayerOn, 0}); r.push_back({kEngine, 0}); r.push_back({kEngineLock, 0});
      for (int k = 0; k < 4; ++k) r.push_back({kDetail, kDetE1 + k});
      for (int d = 0; d < kLayerParams; ++d) r.push_back({kDial, layerBase(layer) + d});
      break;
    case kTabTexture:
      r.push_back({kDsp, 0});
      for (int m = 0; m < kSlots; ++m) { const ModuleDef& md = modules()[m]; r.push_back({kSlotAmount, md.slot}); for (int i = 0; i < md.n; ++i) r.push_back({kDetail, md.det[i]}); }
      break;
    case kTabEcho: r.push_back({kEchoOn, 0}); for (int id = kDetEchoMix; id <= kDetEchoMod; ++id) r.push_back({kDetail, id}); break;
    case kTabSpace: r.push_back({kSpaceOn, 0}); for (int id = kDetSpaceMix; id <= kDetSpacePre; ++id) r.push_back({kDetail, id}); break;
    default: r.push_back({kKey, 0}); r.push_back({kScale, 0}); r.push_back({kBpm, 0}); r.push_back({kSnap, 0}); r.push_back({kSync, 0}); break;
  }
  return r;
}
inline bool tabIsPerLayer(int tab) { return tab != kTabMusic; }

inline int slotOf(const Row& r) { return r.a; }
inline const char* moduleOfDetail(int id) { return detailDef(id, 0).group; }

inline std::string rowLabel(const Row& r, const ParamSet& p, int layer) {
  switch (r.kind) {
    case kLayerOn: return "Layer on";
    case kEngine: return "Engine";
    case kEngineLock: return "Engine lock (new sounds)";
    case kDial: return layerParamName(r.a % kLayerParams);
    case kDetail: { const DetailDef d = detailDef(r.a, p.engine[layer]); const std::string g = d.group ? d.group : ""; if (r.a >= kDetE1 && r.a <= kDetE4) return d.name ? d.name : "?"; return g + " " + (d.name ? d.name : "?"); }
    case kDsp: return "Texture rack";
    case kSlotAmount: return std::string(slotName(r.a)) + " amount";
    case kEchoOn: return "Echo on";
    case kSpaceOn: return "Space on";
    case kKey: return "Key"; case kScale: return "Scale"; case kBpm: return "BPM"; case kSnap: return "Snap pitch to key"; case kSync: return "Sync rates to BPM";
  }
  return "?";
}
// -1 = this row has no bar
inline float rowFrac(const Row& r, const ParamSet& p, int layer) {
  switch (r.kind) {
    case kDial: return p.v[r.a];
    case kSlotAmount: return p.v[slotIndex(layer, r.a)];
    case kDetail: return p.det[layer][r.a];
    case kBpm: return (p.mus.bpm - kMinBpm2) / (kMaxBpm2 - kMinBpm2);
    default: return -1.f;
  }
}
inline std::string rowValue(const Row& r, const ParamSet& p, int layer, const int* lock) {
  char b[48];
  switch (r.kind) {
    case kLayerOn: return p.layerOn(layer) ? "ON" : "OFF";
    case kEngine: return engineName(p.engine[layer]);
    case kEngineLock: return (lock && lock[layer] >= 0) ? engineName(lock[layer]) : "off (random)";
    case kDial: std::snprintf(b, sizeof b, "%.2f", double(p.v[r.a])); return b;
    case kSlotAmount: { const int i = slotIndex(layer, r.a); std::snprintf(b, sizeof b, "%.2f%s", double(p.v[i]), (p.slotBypassed(layer, r.a) || !p.dspOn(layer)) ? "  BYPASS" : (p.v[i] > 0.02f ? "  on" : "  idle")); return b; }
    case kDetail: return detailText(detailDef(r.a, p.engine[layer]), p.det[layer][r.a]);
    case kDsp: return p.dspOn(layer) ? "ON" : "BYPASS";
    case kEchoOn: return (p.bypass2 & ParamSet::echoBit(layer)) ? "BYPASS" : (p.det[layer][kDetEchoMix] > 0.02f ? "ON" : "ON (mix is 0)");
    case kSpaceOn: return (p.bypass2 & ParamSet::spaceBit(layer)) ? "BYPASS" : (p.det[layer][kDetSpaceMix] > 0.02f ? "ON" : "ON (mix is 0)");
    case kKey: return keyName(p.mus.key);
    case kScale: return scaleName(p.mus.scale);
    case kBpm: std::snprintf(b, sizeof b, "%.0f", double(p.mus.bpm)); return b;
    case kSnap: return p.mus.snap ? "ON" : "off";
    case kSync: return p.mus.sync ? "ON" : "off";
  }
  return "";
}
// One line saying what the row does (shown under the list).
inline std::string rowHelp(const Row& r, const ParamSet& p, int layer) {
  switch (r.kind) {
    case kEngine: return engineHint(p.engine[layer]);
    case kEngineLock: return "keeps this engine on the layer when you draw new sounds; off lets the generator pick";
    case kDsp: return "the layer's whole texture rack; bypassing keeps every amount";
    case kEchoOn: return "tempo-locked delay after the texture rack; Time is a note length at the BPM (Music tab)";
    case kSpaceOn: return "reverb after the echo; 8-line network, 4 room types";
    case kKey: return "the root note for Snap and for Cloud, Bells and Drone pitches";
    case kScale: return "which notes count as in the key";
    case kBpm: return "50-220; Echo always follows it, rates follow it when Sync is on";
    case kSnap: return "moves each layer's Pitch dial to the nearest note of the key";
    case kSync: return "LFO, grain and bell-note rates become note lengths of the BPM";
    case kDetail: { const DetailDef d = detailDef(r.a, p.engine[layer]); return std::string(d.group ? d.group : "") + (d.unit && d.unit[0] ? std::string("  (") + d.unit + ")" : std::string()); }
    default: return "";
  }
}

inline float stepNorm(const DetailDef& d, float n, int dir, bool big) {
  const int steps = detailSteps(d);
  if (steps > 0) { const float v = detailValue(d, n); const float lo = d.kind == kEnum ? 0.f : d.lo; const float hi = d.kind == kEnum ? float(d.nEnum - 1) : d.hi; float nv = v + float(dir); if (nv < lo) nv = lo; if (nv > hi) nv = hi; return detailNorm(d, nv); }
  float x = n + float(dir) * (big ? 0.10f : 0.02f); return x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
}
inline int wrap(int v, int n) { return ((v % n) + n) % n; }

// d-pad left/right (dir = -1 or +1). Returns true when something changed. lock may be null.
inline bool adjust(const Row& r, ParamSet& p, int layer, int dir, bool big, const Cascade& cas, int* lock) {
  if (!dir) return false;
  switch (r.kind) {
    case kLayerOn: p.toggle(ParamSet::offBit(layer)); return true;
    case kEngine: p.setEngine(layer, wrap(p.engine[layer] + dir, kEngines)); return true;
    case kEngineLock: if (!lock) return false; { const int v = wrap(lock[layer] + 1 + dir, kEngines + 1) - 1; lock[layer] = v; if (v >= 0 && p.engine[layer] != v) p.setEngine(layer, v); } return true;
    case kDial: cas.turn(p, r.a, p.v[r.a] + (big ? 0.10f : 0.02f) * float(dir)); return true;
    case kSlotAmount: { const int i = slotIndex(layer, r.a); cas.turn(p, i, p.v[i] + (big ? 0.10f : 0.02f) * float(dir)); return true; }
    case kDetail: { const DetailDef d = detailDef(r.a, p.engine[layer]); const float n = stepNorm(d, p.det[layer][r.a], dir, big); const bool ch = n != p.det[layer][r.a]; p.setDetail(layer, r.a, n); return ch; }
    case kDsp: p.toggle(ParamSet::dspBit(layer)); return true;
    case kEchoOn: p.bypass2 = uint8_t(p.bypass2 ^ ParamSet::echoBit(layer)); return true;
    case kSpaceOn: p.bypass2 = uint8_t(p.bypass2 ^ ParamSet::spaceBit(layer)); return true;
    case kKey: p.mus.key = uint8_t(wrap(p.mus.key + dir, 12)); return true;
    case kScale: p.mus.scale = uint8_t(wrap(p.mus.scale + dir, kScales)); return true;
    case kBpm: { const float nb = clampBpm2(p.mus.bpm + float(dir) * (big ? 10.f : 1.f)); const bool ch = nb != p.mus.bpm; p.mus.bpm = nb; return ch; }
    case kSnap: p.mus.snap = !p.mus.snap; return true;
    case kSync: p.mus.sync = !p.mus.sync; return true;
  }
  return false;
}
// Cross: flip a bypass or an on/off row; other rows do nothing.
inline bool toggle(const Row& r, ParamSet& p, int layer) {
  switch (r.kind) {
    case kLayerOn: p.toggle(ParamSet::offBit(layer)); return true;
    case kDsp: p.toggle(ParamSet::dspBit(layer)); return true;
    case kEchoOn: p.bypass2 = uint8_t(p.bypass2 ^ ParamSet::echoBit(layer)); return true;
    case kSpaceOn: p.bypass2 = uint8_t(p.bypass2 ^ ParamSet::spaceBit(layer)); return true;
    case kSnap: p.mus.snap = !p.mus.snap; return true;
    case kSync: p.mus.sync = !p.mus.sync; return true;
    case kSlotAmount: p.toggle(ParamSet::slotBit(layer, r.a)); return true;
    default: return false;
  }
}
// Square: back to the default of this row.
inline bool reset(const Row& r, ParamSet& p, int layer, const Cascade& cas, int* lock) {
  static const ParamSet def; const Musical dm;
  switch (r.kind) {
    case kEngine: p.setEngine(layer, 0); return true;
    case kEngineLock: if (!lock) return false; lock[layer] = -1; return true;
    case kDial: cas.turn(p, r.a, def.v[r.a]); return true;
    case kSlotAmount: { const int i = slotIndex(layer, r.a); cas.turn(p, i, def.v[i]); return true; }
    case kDetail: p.setDetail(layer, r.a, detailDefaultNorm(r.a, p.engine[layer])); return true;
    case kKey: p.mus.key = dm.key; return true; case kScale: p.mus.scale = dm.scale; return true; case kBpm: p.mus.bpm = dm.bpm; return true;
    case kSnap: p.mus.snap = dm.snap; return true; case kSync: p.mus.sync = dm.sync; return true;
    default: return false;
  }
}

}  // namespace edit
}  // namespace gen
}  // namespace zerog
