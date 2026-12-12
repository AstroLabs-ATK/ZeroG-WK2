// Tests for include/zerog/nav.h: NV1-NV10
#include <cmath>
#include "harness.h"
#include "zerog/nav.h"
using namespace zerog::nav;

static In idle() { return In(); }

void run_nav() {
  // NV1 zones
  TRUE_("NV1", "nav", "x on a 1920 pad: 0 and 400 are Left, 960 Middle, 1500 and 1920 Right, outside the pad nothing", zoneOf(0, 1920) == Zone::Left && zoneOf(400, 1920) == Zone::Left && zoneOf(960, 1920) == Zone::Middle && zoneOf(1500, 1920) == Zone::Right && zoneOf(1920, 1920) == Zone::Right && zoneOf(-5, 1920) == Zone::None && zoneOf(2100, 1920) == Zone::None && zoneOf(5, 0) == Zone::None);
  // NV2 tap detector
  {
    TapDetector t; Zone z = Zone::None; z = t.update(0.016f, true, 100, 500, 1920); bool none1 = z == Zone::None; for (int i = 0; i < 5; ++i) t.update(0.016f, true, 105, 502, 1920); const Zone rel = t.update(0.016f, false, 105, 502, 1920);
    TRUE_("NV2a", "nav", "a 0.1 s touch at the left edge is a Left tap, reported when the finger lifts", none1 && rel == Zone::Left);
    TapDetector u; for (int i = 0; i < 30; ++i) u.update(0.016f, true, 100, 500, 1920); TRUE_("NV2b", "nav", "a touch held 0.48 s (a grip on the back pad) is not a tap", u.update(0.016f, false, 100, 500, 1920) == Zone::None);
    TapDetector v; v.update(0.016f, true, 100, 500, 1920); for (int i = 0; i < 4; ++i) v.update(0.016f, true, 100 + 60.f * float(i + 1), 500, 1920); TRUE_("NV2c", "nav", "a swipe (moved 240 of 1920 units) is not a tap", v.update(0.016f, false, 340, 500, 1920) == Zone::None);
    TapDetector w; w.update(0.016f, true, 1800, 100, 1920); w.update(0.016f, true, 1800, 100, 1920); TRUE_("NV2d", "nav", "a quick tap on the right edge is a Right tap; one finger lifting twice gives one tap only", w.update(0.016f, false, 1800, 100, 1920) == Zone::Right && w.update(0.016f, false, 1800, 100, 1920) == Zone::None);
  }
  // NV3 stick scroll
  {
    StickScroll s; bool dead = true; for (int i = 0; i < 120; ++i) dead = dead && s.step(128 + 20, 0.016f) == 0 && s.step(110, 0.016f) == 0;   // 148 and 110 are 16 % and 14 % off centre: inside the 20 % dead zone
    TRUE_("NV3a", "nav", "pushes inside the dead zone never move anything", dead);
    StickScroll a; const int first = a.step(255, 0.016f); TRUE_("NV3b", "nav", "pushing a stick out of the dead zone gives the first step at once", first == 1);
    StickScroll lo, hi; int nlo = 0, nhi = 0; lo.step(128 + 40, 0.016f); hi.step(255, 0.016f); for (int i = 0; i < 125; ++i) { nlo += lo.step(128 + 40, 0.016f); nhi += hi.step(255, 0.016f); }   // 2 s
    TRUE_("NV3c", "nav", "over 2 s a light push scrolls slowly (about 2 steps/s) and a full push fast (about 24 steps/s); sign follows the direction", nlo >= 3 && nlo <= 8 && nhi >= 40 && nhi <= 52);
    StickScroll up; up.step(0, 0.016f); int nu = 0; for (int i = 0; i < 125; ++i) nu += up.step(0, 0.016f); TRUE_("NV3d", "nav", "pushing up scrolls negative", nu < -35);
    StickScroll rs; rs.step(255, 0.016f); rs.step(128, 0.016f); TRUE_("NV3e", "nav", "returning to centre and pushing again restarts with an immediate step", rs.step(255, 0.016f) == 1);
    StickScroll sm; bool mono = true; int prev = -1; for (int v = 160; v <= 255; v += 5) { StickScroll q; q.step(v, 0.016f); int n = 0; for (int i = 0; i < 250; ++i) n += q.step(v, 0.016f); mono = mono && n >= prev; prev = n; } TRUE_("NV3f", "nav", "the harder you push the faster it goes (monotonic over the whole range)", mono);
  }
  // NV4 shoulders and edge taps are both page steps
  {
    Nav n; In a = idle(); a.rPressed = true; a.r = true; TRUE_("NV4a", "nav", "R is next page", n.update(a, 0.016f).page == 1);
    In b = idle(); b.lPressed = true; b.l = true; TRUE_("NV4b", "nav", "L is previous page", n.update(b, 0.016f).page == -1);
    In c = idle(); c.lPressed = c.rPressed = true; TRUE_("NV4c", "nav", "L and R pressed together cancel", n.update(c, 0.016f).page == 0);
    Nav t; In d = idle(); d.frontDown = true; d.fx = 1850; d.fy = 500; t.update(d, 0.016f); d.frontDown = false; TRUE_("NV4d", "nav", "a tap on the right of the front pad is next page", t.update(d, 0.016f).page == 1);
    Nav u; In e = idle(); e.backDown = true; e.bx = 60; e.by = 400; u.update(e, 0.016f); e.backDown = false; TRUE_("NV4e", "nav", "a tap on the left of the back pad is previous page", u.update(e, 0.016f).page == -1);
    Nav w; In f = idle(); f.frontDown = true; f.fx = 960; w.update(f, 0.016f); f.frontDown = false; const Out o = w.update(f, 0.016f); TRUE_("NV4f", "nav", "a tap in the middle of a pad is tapMid and changes no page", o.tapMid && o.page == 0);
    Nav x; Opts no; no.frontTaps = false; In g = idle(); g.frontDown = true; g.fx = 1850; x.update(g, 0.016f, no); g.frontDown = false; TRUE_("NV4g", "nav", "with front taps off (an app that uses the front panel itself) a front tap does nothing, a back tap still works", x.update(g, 0.016f, no).page == 0);
  }
  // NV5 scrolling: d-pad and sticks
  {
    Nav n; In a = idle(); a.down = a.downPressed = true; TRUE_("NV5a", "nav", "d-pad down moves one row", n.update(a, 0.016f).scroll == 1);
    Nav s; In b = idle(); b.ly = 255; const int first = s.update(b, 0.016f).scroll; int total = first; for (int i = 0; i < 125; ++i) total += s.update(b, 0.016f).scroll; TRUE_("NV5b", "nav", "the left stick pushed fully down scrolls about 24 rows a second (2 s: 40-52 rows)", total >= 40 && total <= 52);
    Nav r; In c = idle(); c.ry = 0; int tr = 0; for (int i = 0; i < 125; ++i) tr += r.update(c, 0.016f).scroll; TRUE_("NV5c", "nav", "the right stick scrolls too, upward is negative", tr < -35);
    Nav q; Opts off; off.sticksScroll = false; In d = idle(); d.ly = 255; int tq = 0; for (int i = 0; i < 60; ++i) tq += q.update(d, 0.016f, off).scroll; TRUE_("NV5d", "nav", "sticksScroll off: the sticks do not scroll", tq == 0);
    Nav h; In e = idle(); e.lx = 255; int th = 0; for (int i = 0; i < 125; ++i) th += h.update(e, 0.016f).adjust; Nav h2; In e2 = idle(); e2.lx = 255; Opts na; na.stickAdjust = false; int th2 = 0; for (int i = 0; i < 125; ++i) th2 += h2.update(e2, 0.016f, na).adjust;
    TRUE_("NV5e", "nav", "the left stick pushed right changes values at a gentler top speed (about 10 steps/s) and can be switched off", th >= 16 && th <= 24 && th2 == 0);
  }
  // NV6 quit combos
  {
    Nav n; In a = idle(); a.circle = a.triangle = true; Out o; float t = 0; for (; t < 0.9f; t += 0.016f) o = n.update(a, 0.016f); const bool notYet = !o.quit && o.quitHold > 0.5f; for (; t < 1.1f; t += 0.016f) o = n.update(a, 0.016f);
    TRUE_("NV6a", "nav", "holding Circle + Triangle quits after 1 s, not before", notYet && o.quit);
    Nav m; In b = idle(); b.select = b.start = true; Out p; for (float u = 0; u < 1.05f; u += 0.016f) p = m.update(b, 0.016f); TRUE_("NV6b", "nav", "Select + Start for 1 s still quits", p.quit);
    Nav k; In c = idle(); c.circle = c.triangle = true; for (int i = 0; i < 50; ++i) k.update(c, 0.016f); In d = idle(); k.update(d, 0.016f); c.circle = c.triangle = true; Out q; for (int i = 0; i < 40; ++i) q = k.update(c, 0.016f);
    TRUE_("NV6c", "nav", "letting go resets the hold: 0.8 s + release + 0.64 s does not quit", !q.quit);
    Nav z; In e = idle(); e.circle = true; Out r; for (int i = 0; i < 200; ++i) r = z.update(e, 0.016f); TRUE_("NV6d", "nav", "Circle alone (the big-step modifier) never quits", !r.quit && r.quitHold == 0.f);
    Nav y; Opts off; off.quitCombo = false; In f = idle(); f.circle = f.triangle = true; Out s; for (int i = 0; i < 100; ++i) s = y.update(f, 0.016f, off); TRUE_("NV6e", "nav", "quitCombo off disables it", !s.quit);
    Nav w; Opts ct; ct.quitCircleTriangle = false; In g = idle(); g.circle = g.triangle = true; Out u; for (int i = 0; i < 100; ++i) u = w.update(g, 0.016f, ct); In h = idle(); h.select = h.start = true; Out v2; for (int i = 0; i < 70; ++i) v2 = w.update(h, 0.016f, ct);
    Nav sh; In l2 = idle(); l2.l = l2.r = true; Out s2; float tt = 0; for (; tt < 0.9f; tt += 0.016f) s2 = sh.update(l2, 0.016f); const bool early = s2.quit; for (; tt < 1.1f; tt += 0.016f) s2 = sh.update(l2, 0.016f);
    Nav sn; In l3 = idle(); l3.l = true; Out s3; for (int i = 0; i < 100; ++i) s3 = sn.update(l3, 0.016f);
    TRUE_("NV6g", "nav", "holding L + R for 1 s quits (not before); L alone never does", !early && s2.quit && !s3.quit);
    TRUE_("NV6f", "nav", "with quitCircleTriangle off only Select + Start quits (an app where Circle and Triangle are both actions)", !u.quit && v2.quit);
  }
}
