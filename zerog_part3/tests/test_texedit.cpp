// Tests for texedit.h: the TUNE screen's rows and what the d-pad does to them.
#include <cmath>
#include <set>
#include "harness.h"
#include "zerog/texedit.h"

using namespace zerog::gen;
namespace ed = zerog::gen::edit;

void run_texedit() {
  Cascade cas;
  {
    // every detail appears on exactly one tab per layer (engine details only on Sound), so nothing is unreachable
    std::set<int> seen; int dials = 0, slots = 0;
    for (int t = 0; t < ed::kTabs; ++t) for (const ed::Row& r : ed::rows(t, 1)) { if (r.kind == ed::kDetail) seen.insert(r.a); if (r.kind == ed::kDial) ++dials; if (r.kind == ed::kSlotAmount) ++slots; }
    bool all = true; for (int id = 0; id < kDetails; ++id) all = all && seen.count(id) == 1;
    TRUE_("TE9a", "texedit", "every one of the 34 details can be reached on some tab, and the 11 dials and 6 module amounts too", all && int(seen.size()) == kDetails && dials == kLayerParams && slots == kSlots);
    bool names = true; ParamSet p; for (int e = 0; e < kEngines; ++e) { p.setEngine(1, e); for (int t = 0; t < ed::kTabs; ++t) for (const ed::Row& r : ed::rows(t, 1)) { const std::string s = ed::rowLabel(r, p, 1); const std::string v = ed::rowValue(r, p, 1, nullptr); if (s.empty() || s == "?" || v.empty()) names = false; } }
    TRUE_("TE9b", "texedit", "every row of every tab, with every engine, has a label and a value text", names);
  }
  {
    ParamSet p; int lock[2] = {-1, -1};
    ed::Row eng{ed::kEngine, 0};
    ed::adjust(eng, p, 0, 1, false, cas, lock); const int e1 = p.engine[0]; ed::adjust(eng, p, 0, -1, false, cas, lock); ed::adjust(eng, p, 0, -1, false, cas, lock);
    TRUE_("TE9c", "texedit", "Engine steps Osc > Cloud and wraps below Osc to Drone", e1 == 1 && p.engine[0] == 3);
    p.setEngine(0, 2); p.setDetail(0, kDetE2, 0.9f); ed::adjust(eng, p, 0, 1, false, cas, lock); TRUE_("TE9d", "texedit", "changing the engine resets that layer's four engine details", std::fabs(p.det[0][kDetE2] - detailDefaultNorm(kDetE2, 3)) < 1e-6f);
    ed::Row lk{ed::kEngineLock, 0}; ed::adjust(lk, p, 0, 1, false, cas, lock); TRUE_("TE9e", "texedit", "Engine lock steps off > Osc and puts the layer on that engine", lock[0] == 0 && p.engine[0] == 0 && lock[1] == -1);
    ed::adjust(lk, p, 0, -1, false, cas, lock); TRUE_("TE9f", "texedit", "and back to off", lock[0] == -1);
  }
  {
    ParamSet p; ed::Row fb{ed::kDetail, kDetEchoFb}; const float n0 = p.det[0][kDetEchoFb];
    ed::adjust(fb, p, 0, 1, false, cas, nullptr); const float n1 = p.det[0][kDetEchoFb]; ed::adjust(fb, p, 0, 1, true, cas, nullptr); const float n2 = p.det[0][kDetEchoFb];
    TRUE_("TE9g", "texedit", "a continuous detail moves 0.02 per small step and 0.10 per big step", std::fabs(n1 - n0 - 0.02f) < 1e-5f && std::fabs(n2 - n1 - 0.10f) < 1e-5f);
    for (int i = 0; i < 100; ++i) ed::adjust(fb, p, 0, 1, true, cas, nullptr);
    TRUE_("TE9h", "texedit", "it stops at the end of its range and reports no change there", p.det[0][kDetEchoFb] == 1.f && !ed::adjust(fb, p, 0, 1, false, cas, nullptr));
    ed::Row ty{ed::kDetail, kDetSpaceType}; std::set<int> kinds; for (int i = 0; i < 6; ++i) { ed::adjust(ty, p, 0, 1, false, cas, nullptr); kinds.insert(int(std::lround(detailValue(detailDef(kDetSpaceType), p.det[0][kDetSpaceType])))); }
    TRUE_("TE9i", "texedit", "an enum detail (Space type) steps through its choices one at a time (Hall > Plate > Cave: 2 and 3 seen from the default) and stops at the last", kinds.size() == 2 && int(std::lround(detailValue(detailDef(kDetSpaceType), p.det[0][kDetSpaceType]))) == 3);
    ed::adjust(ty, p, 0, -1, false, cas, nullptr); TRUE_("TE9j", "texedit", "and steps back", int(std::lround(detailValue(detailDef(kDetSpaceType), p.det[0][kDetSpaceType]))) == 2);
    TRUE_("TE9k", "texedit", "value text reads as the real unit: Space type Plate, Echo time 1/4", ed::rowValue(ty, p, 0, nullptr) == "Plate" && ed::rowValue({ed::kDetail, kDetEchoDiv}, p, 0, nullptr) == "1/4");
    ed::reset(fb, p, 0, cas, nullptr); TRUE_("TE9l", "texedit", "Square resets a detail to its default", std::fabs(p.det[0][kDetEchoFb] - detailDefaultNorm(kDetEchoFb)) < 1e-6f);
  }
  {
    ParamSet p; ed::Row key{ed::kKey, 0}, sc{ed::kScale, 0}, bpm{ed::kBpm, 0}, sn{ed::kSnap, 0}, sy{ed::kSync, 0};
    for (int i = 0; i < 13; ++i) ed::adjust(key, p, 0, 1, false, cas, nullptr);
    const int k13 = p.mus.key; ed::adjust(key, p, 0, -1, false, cas, nullptr); ed::adjust(key, p, 0, -1, false, cas, nullptr);
    TRUE_("TE9m", "texedit", "Key wraps around the 12 notes (C up 13 times = C#, then two down = B)", k13 == 1 && p.mus.key == 11);
    ed::adjust(sc, p, 0, -1, false, cas, nullptr); ed::adjust(sc, p, 0, -1, false, cas, nullptr); TRUE_("TE9n", "texedit", "Scale wraps (Minor down twice = Chromatic)", p.mus.scale == kScales - 1);
    p.mus.bpm = 214.f; ed::adjust(bpm, p, 0, 1, true, cas, nullptr); const float hi = p.mus.bpm; p.mus.bpm = 52.f; ed::adjust(bpm, p, 0, -1, true, cas, nullptr);
    TRUE_("TE9o", "texedit", "BPM moves by 1 or 10 and stays inside 50..220", hi == 220.f && p.mus.bpm == 50.f);
    ed::adjust(sn, p, 0, 1, false, cas, nullptr); ed::adjust(sy, p, 0, -1, false, cas, nullptr); TRUE_("TE9p", "texedit", "Snap and Sync flip with left or right", p.mus.snap && p.mus.sync);
    ed::reset(bpm, p, 0, cas, nullptr); ed::reset(key, p, 0, cas, nullptr); TRUE_("TE9q", "texedit", "Square resets BPM to 90 and Key to C", p.mus.bpm == 90.f && p.mus.key == 0);
  }
  {
    ParamSet p; ed::Row dsp{ed::kDsp, 0}, ech{ed::kEchoOn, 0}, spc{ed::kSpaceOn, 0}, sl{ed::kSlotAmount, 1}, on{ed::kLayerOn, 0};
    ed::toggle(dsp, p, 1); ed::toggle(ech, p, 1); ed::toggle(spc, p, 0); ed::toggle(sl, p, 1); ed::toggle(on, p, 0);
    TRUE_("TE9r", "texedit", "Cross flips the right bypass bits: layer B rack, layer B echo, layer A space, layer B module 1, layer A off", !p.dspOn(1) && (p.bypass2 & ParamSet::echoBit(1)) && (p.bypass2 & ParamSet::spaceBit(0)) && p.slotBypassed(1, 1) && !p.layerOn(0) && p.dspOn(0) && p.layerOn(1) && !(p.bypass2 & ParamSet::echoBit(0)));
    ed::toggle(sl, p, 1); ed::toggle(ech, p, 1); TRUE_("TE9s", "texedit", "and a second Cross flips them back", !p.slotBypassed(1, 1) && !(p.bypass2 & ParamSet::echoBit(1)));
    ParamSet q; q.setDetail(0, kDetEchoMix, 0.5f); ed::Row dial{ed::kDial, 3}; const float before = q.v[3]; ed::adjust(dial, q, 0, 1, false, cas, nullptr);
    TRUE_("TE9t", "texedit", "a dial row goes through the cascade (the dial moves 0.02) and Cross on it does nothing", std::fabs(q.v[3] - before - 0.02f) < 1e-4f && !ed::toggle(dial, q, 0));
    TRUE_("TE9u", "texedit", "the Sound tab has 3 + 4 + 11 rows, Texture 1 + 6 + 12 rows, Echo 7, Space 7, Music 5", ed::rows(ed::kTabSound, 0).size() == 18 && ed::rows(ed::kTabTexture, 0).size() == 1 + 6 + 12 && ed::rows(ed::kTabEcho, 0).size() == 7 && ed::rows(ed::kTabSpace, 0).size() == 7 && ed::rows(ed::kTabMusic, 0).size() == 5);
  }
}
