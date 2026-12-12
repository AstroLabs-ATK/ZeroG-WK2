// Tests for include/zerog/kitextras.h
#include <set>
#include <vector>
#include "harness.h"
#include "zerog/kitextras.h"

using namespace zerog;
using namespace zerog::kit;

void run_kitextras() {
  // KX1 sample stats
  {
    std::vector<float> hot(2 * 4800, 0.f); for (size_t i = 0; i < 4800; ++i) { hot[2 * i] = hot[2 * i + 1] = (i % 2 ? 1.f : -1.f); }
    
    const SampleStats a = sampleStats(hot.data(), 4800); TRUE_("KX1a", "kitextras", "a full-scale sample is flagged as clipping with peak 0 dB", a.clip && std::fabs(a.peakDb) < 0.1f && !a.quiet);
    std::vector<float> q(2 * 4800, 0.f); for (size_t i = 0; i < 4800; ++i) { q[2 * i] = q[2 * i + 1] = 0.05f * std::sin(0.3f * float(i)); }
    const SampleStats b = sampleStats(q.data(), 4800); TRUE_("KX1b", "kitextras", "a -26 dB sample is QUIET, not clipping", b.quiet && !b.clip && std::fabs(b.peakDb + 26.f) < 0.5f);
    std::vector<float> late(2 * 9600, 0.f); for (size_t i = 4800; i < 9600; ++i) late[2 * i] = late[2 * i + 1] = 0.5f * std::sin(0.2f * float(i));
    const SampleStats c = sampleStats(late.data(), 9600); TRUE_("KX1c", "kitextras", "100 ms of silence before the hit is reported (LATE-START, lead 100 ms)", c.late && std::fabs(c.leadMs - 100.f) < 2.f);
    std::vector<float> z(2 * 480, 0.f); const SampleStats d = sampleStats(z.data(), 480); TRUE_("KX1d", "kitextras", "digital silence is SILENT", d.silent && statsWarning(d) == "SILENT");
    std::vector<float> off(2 * 4800, 0.3f); const SampleStats e = sampleStats(off.data(), 4800); TRUE_("KX1e", "kitextras", "a constant offset is flagged DC", e.dc);
    const SampleStats f = sampleStats(nullptr, 0); TRUE_("KX1f", "kitextras", "no data is silent, no crash", f.silent);
    std::vector<float> ok(2 * 24000, 0.f); for (size_t i = 0; i < 24000; ++i) ok[2 * i] = ok[2 * i + 1] = 0.5f * std::sin(0.1f * float(i)) * std::exp(-float(i) / 6000.f); ok[0] = 0.5f;
    TRUE_("KX1g", "kitextras", "a healthy one-shot (-6 dB peak, immediate, 0.5 s) has no warning", statsWarning(sampleStats(ok.data(), 24000)).empty());
  }
  // KX2 auto fill
  {
    Kit k; std::vector<std::string> f = {"ux0:d/Kick_01.wav", "ux0:d/Kick_02.wav", "ux0:d/Snare A.wav", "ux0:d/readme.txt", "ux0:d/CHH_03.wav", "ux0:d/weird.wav"};
    const auto plan = planAutoFill(k, f);
    bool hasKick = false, hasSnare = false, hasHat = false; for (const Fill& x : plan) { if (x.file.find("Kick_01") != std::string::npos && k.pad[x.pad].cat == kKick) hasKick = true; if (x.file.find("Snare") != std::string::npos && k.pad[x.pad].cat == kSnare) hasSnare = true; if (x.file.find("CHH") != std::string::npos && k.pad[x.pad].cat == kClosedHat) hasHat = true; }
    TRUE_("KX2a", "kitextras", "files go to a pad of their own category (kick, snare, closed hat) and non-wav files are skipped", hasKick && hasSnare && hasHat && plan.size() == 5);
    std::set<int> pads; for (const Fill& x : plan) pads.insert(x.pad); TRUE_("KX2b", "kitextras", "no pad is used twice", pads.size() == plan.size());
    Kit full; for (int p = 0; p < kPads; ++p) { full.pad[p].src = "x"; } TRUE_("KX2c", "kitextras", "a full kit takes nothing", planAutoFill(full, f).empty());
    Kit part; part.pad[0].src = "keep.wav"; bool touched = false; for (const Fill& x : planAutoFill(part, f)) touched = touched || x.pad == 0; TRUE_("KX2d", "kitextras", "an assigned pad is never overwritten", !touched);
    std::vector<std::string> many; for (int i = 0; i < 40; ++i) many.push_back("a" + std::to_string(i) + ".wav"); TRUE_("KX2e", "kitextras", "40 unnamed files fill exactly the 16 free pads", planAutoFill(Kit(), many).size() == 16);
  }
  // KX3 undo
  {
    UndoLog u; Pad a; a.src = "one.wav"; a.cat = kSnare; u.push(3, a); u.pushSwap(1, 2); UndoEntry e;
    TRUE_("KX3a", "kitextras", "undo returns the newest entry first", u.pop(e) && e.kind == UndoEntry::kSwap && e.pad == 1 && e.other == 2);
    TRUE_("KX3b", "kitextras", "then the pad's previous sample and category", u.pop(e) && e.pad == 3 && e.before.src == "one.wav" && e.before.cat == kSnare);
    TRUE_("KX3c", "kitextras", "an empty log pops nothing", !u.pop(e) && u.empty());
    for (int i = 0; i < 40; ++i) u.push(i % 16, a); TRUE_("KX3d", "kitextras", "the log keeps the newest 16 entries", u.size() == UndoLog::kDepth);
  }
  // KX4 shake
  {
    ShakeDetector s; int hits = 0; for (int i = 0; i < 200; ++i) hits += s.feed(0.f, 0.f, 1.f, 0.016f) ? 1 : 0; TRUE_("KX4a", "kitextras", "resting still gives no shake", hits == 0);
    ShakeDetector t; int h2 = 0; for (int i = 0; i < 300; ++i) { const float th = 0.5f * std::min(1.f, float(i) / 300.f); h2 += t.feed(std::sin(th), 0.f, std::cos(th), 0.016f) ? 1 : 0; } TRUE_("KX4b", "kitextras", "a slow tilt of 30 degrees over 5 s is not a shake", h2 == 0);
    ShakeDetector u; for (int i = 0; i < 100; ++i) u.feed(0, 0, 1, 0.016f); int h3 = 0; for (int i = 0; i < 20; ++i) h3 += u.feed(0, 0, (i % 4 < 2) ? 3.2f : -1.5f, 0.016f) ? 1 : 0; TRUE_("KX4c", "kitextras", "a hard shake gives exactly one event (refractory time)", h3 == 1);
    ShakeDetector v; for (int i = 0; i < 100; ++i) v.feed(0, 0, 1, 0.016f); for (int i = 0; i < 100; ++i) v.feed(0, 0, 1, 0.016f); const bool again = [&] { bool r = false; for (int i = 0; i < 80; ++i) r = r || v.feed(0, 0, 3.f, 0.016f); return r; }(); TRUE_("KX4d", "kitextras", "a second shake after a pause is detected again", again);
    ShakeDetector w; int h5 = 0; for (int i = 0; i < 100; ++i) h5 += w.feed(0, 0, 0, 0.016f) ? 1 : 0; TRUE_("KX4e", "kitextras", "a sensor that reports zero gravity never triggers", h5 == 0);
    ShakeDetector n; TRUE_("KX4f", "kitextras", "NaN input is ignored", !n.feed(NAN, 0, 0, 0.016f));
  }
  // KX5 session and battery
  {
    Kit k; k.pad[2].src = "ux0:data/a b/Snare 1.wav"; k.pad[2].cat = kSnare; k.pad[9].src = "ux0:x/Hat.wav"; k.pad[9].cat = kOpenHat; Pattern p; p.bpm = 101.f; p.vel[2][4] = 3; p.vel[9][14] = 2; p.mute[5] = true;
    Kit k2; Pattern p2; int cur = 0; const bool ok = sessionFromText(sessionToText(k, p, 9), k2, p2, cur);
    TRUE_("KX5a", "kitextras", "session round-trips pads (with spaces in paths), categories, pattern and the selected pad", ok && cur == 9 && k2.pad[2].src == "ux0:data/a b/Snare 1.wav" && k2.pad[9].cat == kOpenHat && k2.pad[2].label == "Snare 1" && p2.vel[2][4] == 3 && p2.vel[9][14] == 2 && p2.mute[5] && std::fabs(p2.bpm - 101.f) < 0.1f);
    Kit k3; Pattern p3; int c3; TRUE_("KX5b", "kitextras", "a file that is not a session is refused", !sessionFromText("nope", k3, p3, c3));
    Kit k4; Pattern p4; int c4 = 0; sessionFromText("zerog-session 1\ncur 99\npad 77 3\npad 1 99\nsrc 99 x\nsrc 1 only.wav\n", k4, p4, c4); TRUE_("KX5c", "kitextras", "out-of-range pads and categories are ignored, cur is clamped", c4 == 15 && k4.pad[0].src == "only.wav" && k4.pad[0].cat == kDefaultPadCat[0]);
    TRUE_("KX5d", "kitextras", "battery: fine above 20 %, low at 20, critical at 8, never while charging", batteryLevel(50, false) == 0 && batteryLevel(20, false) == 1 && batteryLevel(8, false) == 2 && batteryLevel(5, true) == 0 && batteryLevel(-1, false) == 0);
  }
}
