// Writes a ui::Canvas as text for render.py (PC preview of the Vita screens).
#pragma once
#include <cstdio>
#include "zerog/ui.h"
inline void dumpCanvas(const zerog::ui::Canvas& c, const char* path) {
  FILE* f = std::fopen(path, "w"); if (!f) return;
  for (int i = 0; i < c.prims.size(); ++i) { const auto& p = c.prims.at(i); std::fprintf(f, "P %d %.2f %.2f %.2f %.2f %u\n", int(p.kind), p.x0, p.y0, p.x1, p.y1, p.col); }
  for (int i = 0; i < c.textCount(); ++i) { const auto& t = c.text(i); std::fprintf(f, "T %.1f %.1f %.3f %u %d %s\n", t.x, t.y, t.size, t.col, int(t.align), t.s); }
  std::fclose(f);
}
