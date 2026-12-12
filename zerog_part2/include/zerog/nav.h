// ZERO-G shared navigation input, platform-free so it is tested on the PC (tests/test_nav.cpp). The Vita glue is vita/common/vitanav.h.
//   L / R              previous / next page (or whatever "option" the app steps through: track, stem, tab)
//   tap left / right   a quick tap on the left or right edge of the front or the back touch pad does the same as L / R
//   tap middle         a quick tap in the middle of a pad (an app can use it for play/pause or a mode toggle)
//   d-pad up/down      scroll with RetroArch-style repeat (FastScroll); the sticks scroll too, faster the further you push
//   d-pad left/right   change a value (same repeat); the left stick's sideways push does it too, at a gentler top speed
//   quit               hold L + R for 1 s (works everywhere), or Circle + Triangle, or Select + Start (all three can be switched off per app)
// A tap is a touch shorter than 0.35 s that moves less than 5 % of the pad width, so gripping the back pad (long touches) does nothing.
#pragma once
#include <algorithm>
#include <cmath>
#include "fastscroll.h"

namespace zerog {
namespace nav {

enum class Zone { None, Left, Right, Middle };
inline Zone zoneOf(float x, float w, float edge = 0.22f) {
  if (!(w > 0.f)) return Zone::None;
  const float f = x / w;
  if (f < 0.f || f > 1.f) return Zone::None;
  return f < edge ? Zone::Left : (f > 1.f - edge ? Zone::Right : Zone::Middle);
}

// One touch pad. Call every frame; returns the zone of a tap on the frame the finger lifts, otherwise None.
class TapDetector {
 public:
  static constexpr float kMaxTapSeconds = 0.35f, kMaxTravel = 0.05f;
  Zone update(float dt, bool down, float x, float y, float w) {
    Zone out = Zone::None;
    if (down) {
      if (!down_) { down_ = true; t_ = 0.f; x0_ = x; y0_ = y; moved_ = false; }
      t_ += dt; if (std::fabs(x - x0_) > kMaxTravel * w || std::fabs(y - y0_) > kMaxTravel * w) moved_ = true;
    } else if (down_) { down_ = false; if (!moved_ && t_ <= kMaxTapSeconds) out = zoneOf(x0_, w); }
    return out;
  }
  void reset() { down_ = false; }
 private:
  bool down_ = false, moved_ = false; float t_ = 0.f, x0_ = 0.f, y0_ = 0.f;
};

// An analog stick axis (0..255, 128 = centre) as repeated steps. Outside a 20 % dead zone the first step comes at once, then 2 steps/s growing with the square of the push to maxPerSec.
class StickScroll {
 public:
  int step(int v, float dt, float maxPerSec = 24.f) {
    const float d = (float(std::max(0, std::min(255, v))) - 127.5f) / 127.5f, a = std::fabs(d);
    if (a < kDead) { active_ = false; acc_ = 0.f; return 0; }
    const float t = (a - kDead) / (1.f - kDead), rate = 2.f + (maxPerSec - 2.f) * t * t;
    if (!active_) { active_ = true; acc_ = 1.f; } else acc_ += rate * dt;
    const int n = int(acc_); acc_ -= float(n); return d < 0.f ? -n : n;
  }
  static constexpr float kDead = 0.20f;
 private:
  bool active_ = false; float acc_ = 0.f;
};

struct In {   // one frame of raw input (the glue fills this from the pad and the touch panels)
  bool l = false, r = false, lPressed = false, rPressed = false;
  bool up = false, down = false, left = false, right = false, upPressed = false, downPressed = false, leftPressed = false, rightPressed = false;
  bool select = false, start = false, circle = false, triangle = false;
  int lx = 128, ly = 128, rx = 128, ry = 128;
  bool frontDown = false, backDown = false; float fx = 0.f, fy = 0.f, bx = 0.f, by = 0.f; float frontW = 1920.f, backW = 1920.f;
};
struct Opts {
  bool frontTaps = true;      // false in an app whose front touch panel is part of its own interface
  bool backTaps = true;
  bool sticksScroll = true;   // both sticks' up/down scroll
  bool stickAdjust = true;    // the left stick's sideways push changes values
  bool quitCombo = true;      // master switch for both combos below
  bool quitSelectStart = true;
  bool quitShoulders = true;        // hold L + R
  bool quitCircleTriangle = true;   // off in an app where Circle and Triangle are both actions (a hold would fire them)
};
struct Out {
  int page = 0;               // -1 previous, +1 next (L/R and edge taps; if both shoulders are pressed together they cancel)
  int scroll = 0;             // rows, down positive
  int adjust = 0;             // value steps, right positive
  bool tapMid = false;        // a quick tap in the middle of the front or back pad
  bool quit = false; float quitHold = 0.f;   // 0..1
};

class Nav {
 public:
  Out update(const In& in, float dt, const Opts& o = Opts()) {
    Out out;
    if (in.rPressed) ++out.page;
    if (in.lPressed) --out.page;
    const Zone zf = tf_.update(dt, o.frontTaps && in.frontDown, in.fx, in.fy, in.frontW), zb = tb_.update(dt, o.backTaps && in.backDown, in.bx, in.by, in.backW);
    for (Zone z : {zf, zb}) { if (z == Zone::Right) ++out.page; else if (z == Zone::Left) --out.page; else if (z == Zone::Middle) out.tapMid = true; }
    out.page = std::max(-1, std::min(1, out.page));
    out.scroll = v_.step(in.down, in.up, in.downPressed, in.upPressed, dt);
    out.adjust = h_.step(in.right, in.left, in.rightPressed, in.leftPressed, dt);
    if (o.sticksScroll) out.scroll += sl_.step(in.ly, dt) + sr_.step(in.ry, dt);
    if (o.stickAdjust) out.adjust += sx_.step(in.lx, dt, 10.f);
    if (o.quitCombo && ((o.quitShoulders && in.l && in.r) || (o.quitSelectStart && in.select && in.start) || (o.quitCircleTriangle && in.circle && in.triangle))) { quitT_ += dt; out.quitHold = std::min(1.f, quitT_); out.quit = quitT_ >= 1.f; } else quitT_ = 0.f;
    return out;
  }
 private:
  FastScroll v_, h_; StickScroll sl_, sr_, sx_; TapDetector tf_, tb_; float quitT_ = 0.f;
};

}  // namespace nav
}  // namespace zerog
