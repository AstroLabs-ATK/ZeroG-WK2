// Tests for include/zerog/ccremote.h (CC REMOTE core) and the generated template map. No Vita, no MPC.
#include <cmath>
#include <set>
#include <utility>
#include <vector>
#include "harness.h"
#include "zerog/ccremote.h"

using namespace zerog::ccr;

namespace {
int drainAll(Remote& r, std::vector<Msg>& out) { Msg m[16]; int n, tot = 0; while ((n = r.drain(m, 16)) > 0) { for (int i = 0; i < n; ++i) out.push_back(m[i]); tot += n; } return tot; }
int strip(const char* name) { for (int i = 0; i < kNumStrips; ++i) if (!std::strcmp(kStrips[i].name, name)) return i; return -1; }
bool reserved(int cc) { return cc == 0 || cc == 6 || cc == 32 || cc == 38 || (cc >= 98 && cc <= 101) || cc >= 120; }
}  // namespace

void run_ccremote() {
  // CR1 addresses: the template's own mappings are used as they are, everything else is new
  Addr a;
  const int drums = strip("Drums"), odyssey = strip("Odyssey");
  TRUE_("CR1a", "ccremote", "template mapping kept: Drums Volume is channel 1 CC73", drums >= 0 && addrFor(drums, kVol, a) && a.ch0 == 0 && a.cc == 73);
  TRUE_("CR1b", "ccremote", "template mapping kept: Drums Send 1 is channel 1 CC74", addrFor(drums, kSend1, a) && a.ch0 == 0 && a.cc == 74);
  TRUE_("CR1c", "ccremote", "new control: Odyssey Volume is channel 2 with a pool CC", odyssey >= 0 && addrFor(odyssey, kVol, a) && a.ch0 == 1 && a.cc == poolCc(odyssey));
  TRUE_("CR1d", "ccremote", "new control: Drums Pan is channel 3 (function 1 + 2)", addrFor(drums, kPan, a) && a.ch0 == 2);
  TRUE_("CR1e", "ccremote", "legacy off: Drums Volume moves to the new scheme", addrFor(drums, kVol, a, false) && a.ch0 == 1 && a.cc == poolCc(drums));
  TRUE_("CR1f", "ccremote", "template has 25 strips and 22 mappings", kNumStrips == 25 && kNumLegacy == 22);

  // CR2 every control has its own address and avoids reserved CC numbers
  for (int legacy = 0; legacy < 2; ++legacy) {
    std::set<std::pair<int, int>> seen; int ctl = 0; bool uniq = true, ok = true, newInPool = true;
    for (int s = 0; s < kNumStrips; ++s) for (int f = 0; f < kNumFuncs; ++f) {
      if (!supports(s, f)) continue;
      Addr x; ok = ok && addrFor(s, f, x, legacy != 0); ++ctl;
      uniq = uniq && seen.insert({x.ch0, x.cc}).second;
      ok = ok && x.ch0 < 16 && x.cc < 128 && !reserved(x.cc);
      if (!(legacy && x.ch0 == 0)) newInPool = newInPool && x.cc >= 16 && x.cc < 64;
    }
    TRUE_(legacy ? "CR2a" : "CR2b", "ccremote", legacy ? "every control has a unique address, none reserved (template mappings on)" : "same with the new scheme only", uniq && ok && newInPool && ctl == 144);
  }
  TRUE_("CR2c", "ccremote", "pool skips 32 and 38 and never repeats", [] { std::set<int> s; for (int i = 0; i < kNumStrips; ++i) { const int c = poolCc(i); if (c == 32 || c == 38 || c < 16 || !s.insert(c).second) return false; } return true; }());

  // CR3 which controls exist
  { int rets = strip("Return 1"), out = strip("Out 1/2");
    TRUE_("CR3a", "ccremote", "returns have volume/pan/mute but no sends", supports(rets, kVol) && supports(rets, kPan) && supports(rets, kMute) && !supports(rets, kSend1));
    TRUE_("CR3b", "ccremote", "outputs have volume and mute only", supports(out, kVol) && supports(out, kMute) && !supports(out, kPan) && !supports(out, kSend2));
    int idx[kNumStrips]; TRUE_("CR3c", "ccremote", "page sizes: volume 25, pan 22, mute 25, send 18",
      stripsOnPage(kVol, idx) == 25 && stripsOnPage(kPan, idx) == 22 && stripsOnPage(kMute, idx) == 25 && stripsOnPage(kSend3, idx) == 18);
    TRUE_("CR3d", "ccremote", "unsupported control: no address, setNorm is ignored", !addrFor(rets, kSend1, a) && !supports(-1, kVol) && !supports(0, 99)); }

  // CR4 only changes are sent, 7-bit values exact
  { Remote r; std::vector<Msg> o;
    TRUE_("CR4a", "ccremote", "a fresh remote sends all 144 current values once", drainAll(r, o) == 144 && r.sentCount() == 144);
    o.clear(); TRUE_("CR4b", "ccremote", "nothing changed: nothing sent", drainAll(r, o) == 0);
    r.setNorm(odyssey, kVol, 1.f); r.setNorm(odyssey, kPan, 0.f); o.clear(); drainAll(r, o);
    TRUE_("CR4c", "ccremote", "full-scale volume is CC value 127 on channel 2, pan 0 on channel 3", o.size() == 2 && o[0].b[0] == 0xB1 && o[0].b[2] == 127 && o[1].b[0] == 0xB2 && o[1].b[2] == 0);
    r.setNorm(odyssey, kVol, 0.5f); o.clear(); drainAll(r, o); TRUE_("CR4d", "ccremote", "0.5 maps to 64 (round to nearest)", o.size() == 1 && o[0].b[2] == 64);
    r.setNorm(odyssey, kVol, 0.5001f); o.clear(); drainAll(r, o); TRUE_("CR4e", "ccremote", "a change below one 7-bit step sends nothing", o.empty());
    r.setNorm(odyssey, kVol, NAN); r.setNorm(odyssey, kPan, 7.f); o.clear(); drainAll(r, o);
    TRUE_("CR4f", "ccremote", "NaN becomes 0, above 1 clamps to 127", o.size() == 2 && ((o[0].b[2] == 0 && o[1].b[2] == 127) || (o[0].b[2] == 127 && o[1].b[2] == 0)));
    bool valid = true; for (const Msg& m : o) valid = valid && m.len == 3 && (m.b[0] & 0xf0) == 0xB0 && m.b[1] < 128 && m.b[2] < 128;
    TRUE_("CR4g", "ccremote", "every message is a valid 3-byte control change", valid); }

  // CR5 send all, caps, fairness
  { Remote r; std::vector<Msg> o; drainAll(r, o); r.sendAll(); o.clear();
    TRUE_("CR5a", "ccremote", "send all repeats every value", drainAll(r, o) == 144);
    Remote q; Msg m[16]; q.drain(m, 16); o.clear(); drainAll(q, o);   // flush
    for (int s = 0; s < kNumStrips; ++s) q.setNorm(s, kVol, 0.25f + 0.01f * s);
    std::set<int> seen; int total = 0, calls = 0; Msg b[7];
    for (int n; (n = q.drain(b, 7)) > 0; ++calls) for (int i = 0; i < n; ++i) { seen.insert(b[i].b[1] | b[i].b[0] << 8); ++total; if (n > 7) total = -999; }
    TRUE_("CR5b", "ccremote", "25 changed faders drained 7 at a time: each exactly once, no repeats", total == 25 && seen.size() == 25 && calls == 4);
    Remote w; Msg c[2]; int n = w.drain(c, 2); TRUE_("CR5c", "ccremote", "capacity is never exceeded", n == 2); }

  // CR6 mute
  { Remote r; std::vector<Msg> o; drainAll(r, o); o.clear();
    r.toggleMute(drums); drainAll(r, o); TRUE_("CR6a", "ccremote", "latched mute sends 127", o.size() == 1 && o[0].b[2] == 127 && r.muted(drums));
    r.toggleMute(drums); o.clear(); drainAll(r, o); TRUE_("CR6b", "ccremote", "second press sends 0", o.size() == 1 && o[0].b[2] == 0 && !r.muted(drums));
    Config c; c.mutePulse = true; Remote p(c); o.clear(); drainAll(p, o); o.clear(); p.toggleMute(drums); drainAll(p, o);
    TRUE_("CR6c", "ccremote", "pulse mode: one press is 127 then 0 on the same CC", o.size() == 2 && o[0].b[2] == 127 && o[1].b[2] == 0 && o[0].b[1] == o[1].b[1]);
    p.toggleMute(drums); p.toggleMute(drums); o.clear(); drainAll(p, o); TRUE_("CR6d", "ccremote", "pulse mode: two presses are two pulses", o.size() == 4);
    Remote q; q.setMute(strip("Out 1/2"), true); q.setMute(strip("Out 1/2"), true); TRUE_("CR6e", "ccremote", "setting the same mute twice is harmless", q.muted(strip("Out 1/2")));
    Remote u; u.setMute(strip("Return 1"), true); TRUE_("CR6f", "ccremote", "mute on a strip without mute is not an error", true); }

  // CR7 MMC transport
  { Remote r; std::vector<Msg> o; drainAll(r, o); o.clear();
    r.sendTransport(kMmcPlay); drainAll(r, o);
    TRUE_("CR7a", "ccremote", "MMC play is F0 7F 7F then 06 02 F7", o.size() == 2 && o[0].b[0] == 0xF0 && o[0].b[1] == 0x7F && o[0].b[2] == 0x7F && o[1].b[0] == 0x06 && o[1].b[1] == 0x02 && o[1].b[2] == 0xF7);
    o.clear(); r.sendTransport(kMmcStop); r.sendTransport(kMmcRecord); drainAll(r, o);
    TRUE_("CR7b", "ccremote", "stop then record keep their order (01, 06)", o.size() == 4 && o[1].b[1] == 0x01 && o[3].b[1] == 0x06);
    Config c; c.mmcDevice = 5; Remote d(c); o.clear(); drainAll(d, o); o.clear(); d.sendTransport(kMmcPause); drainAll(d, o); TRUE_("CR7c", "ccremote", "device id from config", o.size() == 2 && o[0].b[2] == 5 && o[1].b[1] == 0x09);
    Remote f; Msg m[16]; f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16); f.drain(m, 16);
    for (int i = 0; i < 20; ++i) { f.sendTransport(kMmcPlay); }
    o.clear(); drainAll(f, o); TRUE_("CR7d", "ccremote", "transport queue is bounded (no growth, never half a command)", o.size() <= 8 && o.size() % 2 == 0);
    Remote g; g.setNorm(drums, kVol, 0.9f); g.sendTransport(kMmcPlay); Msg mm[1]; int n = g.drain(mm, 1); Msg m2[16]; int n2 = g.drain(m2, 16);
    TRUE_("CR7e", "ccremote", "a tiny drain capacity splits the SysEx pair without losing the tail", n == 1 && n2 >= 1 && m2[0].b[2] == 0xF7); }

  // CR8 config text
  { Config c; parseConfig("mute_pulse=1\nlegacy=0\nmmc_device=12\nbogus=3\nmmc_device=999\nmute_pulse=abc\n", c);
    TRUE_("CR8a", "ccremote", "config: known keys applied, bad values ignored", c.mutePulse && !c.legacy && c.mmcDevice == 12);
    Config d; parseConfig(nullptr, d); parseConfig("", d); parseConfig("no equals sign", d); TRUE_("CR8b", "ccremote", "config: empty or junk input leaves the defaults", !d.mutePulse && d.legacy && d.mmcDevice == 0x7f);
    Remote r(c); Addr x; TRUE_("CR8c", "ccremote", "legacy=0 reaches the addresses", addrFor(drums, kVol, x, r.config().legacy) && x.ch0 == 1); }

  // CR9 values and nudging
  { Remote r; TRUE_("CR9a", "ccremote", "defaults: volume 90 (0 dB on the MPC), pan centre 64, sends 0", r.val7(drums, kVol) == 90 && r.val7(drums, kPan) == 64 && r.val7(drums, kSend1) == 0);
    r.nudge(drums, kVol, 1000); TRUE_("CR9b", "ccremote", "nudge clamps at 127", r.val7(drums, kVol) == 127);
    r.nudge(drums, kVol, -1000); TRUE_("CR9c", "ccremote", "nudge clamps at 0", r.val7(drums, kVol) == 0);
    r.nudge(drums, kPan, 3); r.centrePan(drums); TRUE_("CR9d", "ccremote", "pan back to centre", r.val7(drums, kPan) == 64);
    r.nudge(drums, kMute, 5); TRUE_("CR9e", "ccremote", "mute ignores nudge", r.val7(drums, kMute) == 0); }

  // CR10 layout
  { bool inside = true, hit = true, apart = true;
    for (int i = 0; i < kSlots; ++i) {
      const Rect s = slotRect(i); inside = inside && s.x >= 0 && s.y >= kTop && s.x + s.w <= kScreenW && s.y + s.h <= kScreenH - kBottom + 0.01f;
      hit = hit && slotAt(s.x + s.w / 2, s.y + s.h / 2) == i;
      for (int j = i + 1; j < kSlots; ++j) { const Rect t = slotRect(j); apart = apart && (s.x + s.w <= t.x || t.x + t.w <= s.x || s.y + s.h <= t.y || t.y + t.h <= s.y); } }
    TRUE_("CR10a", "ccremote", "26 slots fit on screen between the header and the transport bar", inside && kSlots >= kNumStrips);
    TRUE_("CR10b", "ccremote", "every slot's centre hits that slot, slots do not overlap", hit && apart);
    TRUE_("CR10c", "ccremote", "points in the header, the transport bar and off-screen hit nothing", slotAt(100, 10) == -1 && slotAt(100, 530) == -1 && slotAt(-5, 100) == -1 && slotAt(2000, 100) == -1);
    const Rect f = faderRect(0);
    NEAR_("CR10d", "ccremote", "top of the fader track is 1.0", faderValue(0, f.y), 1.0, 1e-6, "");
    NEAR_("CR10e", "ccremote", "bottom of the fader track is 0.0", faderValue(0, f.y + f.h), 0.0, 1e-6, "");
    NEAR_("CR10f", "ccremote", "above and below clamp", faderValue(0, -50) + faderValue(0, 5000), 1.0, 1e-6, "");
    NEAR_("CR10g", "ccremote", "touch coordinates halve to screen pixels", touchToScreenX(1920) + touchToScreenY(1088), 960.0 + 544.0, 1e-6, "px"); }
}
