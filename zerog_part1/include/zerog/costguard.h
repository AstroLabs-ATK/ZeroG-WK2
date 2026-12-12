// TEXGEN cost guard: learns how far the layer cost estimates (layer.h, unmeasured) are from what the audio thread really measures,
// and uses the corrected estimate to skip a generated sound that would not fit before it is ever played. Without this, a heavy sound
// played until the audio thread noticed three late blocks, and every new screen change lifted the suspension again, so it crackled.
// Platform-free, header-only, tested on PC (tests/test_stylebook.cpp, CG*).
#pragma once
#include <cmath>

namespace zerog {
namespace gen {

struct CostGuard {
  float k = 1.f;   // measured / estimated
  // measuredPct: the audio thread's smoothed load (percent of a block); estimatePct: the estimate for what is playing. dt in seconds.
  void observe(float measuredPct, float estimatePct, float dt) {
    if (!(estimatePct >= 3.f) || !(measuredPct > 0.f) || !(dt > 0.f)) return;   // tiny estimates say little about the ratio
    float r = measuredPct / estimatePct; r = r < 0.3f ? 0.3f : (r > 4.f ? 4.f : r);
    const float a = dt * 0.5f; k += (r - k) * (a > 1.f ? 1.f : a);
  }
  float predict(float estimatePct) const { return estimatePct * k; }
  bool fits(float estimatePct, float capPct) const { return predict(estimatePct) <= capPct; }
};

}  // namespace gen
}  // namespace zerog
