// Vita glue for zerog/nav.h: turns the pad (L/R, d-pad, both sticks) and both touch panels into zerog::nav::Out once per frame.
// Link SceTouch_stub. Call zgnav::init() once after vita2d_init(); then each frame: read the pad, call Glue::update(pad, dt, opts).
// Analog sampling is switched on (the sticks read 128 = centre; in digital mode they would not report). Host syntax check only; never run on a Vita.
#pragma once
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <string.h>
#include "zerog/nav.h"

namespace zgnav {

inline void init() {
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
}

class Glue {
 public:
  zerog::nav::Nav nav;
  // `pad` was just read with sceCtrlPeekBufferPositive. The pad's press edges are tracked here, so call update() exactly once per frame.
  zerog::nav::Out update(const SceCtrlData& pad, float dt, const zerog::nav::Opts& o = zerog::nav::Opts()) {
    using zerog::nav::In; In in; const unsigned b = pad.buttons, down = b & ~prev_; prev_ = b;
    in.l = (b & SCE_CTRL_LTRIGGER) != 0; in.r = (b & SCE_CTRL_RTRIGGER) != 0; in.lPressed = (down & SCE_CTRL_LTRIGGER) != 0; in.rPressed = (down & SCE_CTRL_RTRIGGER) != 0;
    in.up = (b & SCE_CTRL_UP) != 0; in.down = (b & SCE_CTRL_DOWN) != 0; in.left = (b & SCE_CTRL_LEFT) != 0; in.right = (b & SCE_CTRL_RIGHT) != 0;
    in.upPressed = (down & SCE_CTRL_UP) != 0; in.downPressed = (down & SCE_CTRL_DOWN) != 0; in.leftPressed = (down & SCE_CTRL_LEFT) != 0; in.rightPressed = (down & SCE_CTRL_RIGHT) != 0;
    in.select = (b & SCE_CTRL_SELECT) != 0; in.start = (b & SCE_CTRL_START) != 0; in.circle = (b & SCE_CTRL_CIRCLE) != 0; in.triangle = (b & SCE_CTRL_TRIANGLE) != 0;
    in.lx = pad.lx; in.ly = pad.ly; in.rx = pad.rx; in.ry = pad.ry;
    if (o.frontTaps) { SceTouchData td; memset(&td, 0, sizeof td); if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1) > 0 && td.reportNum > 0) { in.frontDown = true; in.fx = float(td.report[0].x); in.fy = float(td.report[0].y); } }
    if (o.backTaps) { SceTouchData td; memset(&td, 0, sizeof td); if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &td, 1) > 0 && td.reportNum > 0) { in.backDown = true; in.bx = float(td.report[0].x); in.by = float(td.report[0].y); } }
    return nav.update(in, dt, o);
  }
 private:
  unsigned prev_ = 0;
};

}  // namespace zgnav
