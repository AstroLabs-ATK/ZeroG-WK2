// Draws a zerog::ui::Canvas (include/zerog/ui.h) with vita2d. Include after <vita2d.h> and zgui.h.
// Text uses the same size setting as zgui (ux0:data/zerog/ui.txt): the canvas layouts are drawn for the default 1.25, so the default draws
// them as designed and a larger setting scales the text up from there (layouts may then get tight; turn it down if text overlaps).
// Lines are batched into one vita2d_draw_array call per colour run, which keeps the draw-call count and pool use down.
#pragma once
#include <vita2d.h>
#include <math.h>
#include "zgui.h"
#include "zerog/ui.h"

namespace zgui {

// loadTheme() is in zgui.h (one place for the theme choice).
inline void drawCanvas(vita2d_pgf* font, const zerog::ui::Canvas& c) {
  namespace vis = zerog::vis;
  const vis::PrimList& l = c.prims;
  int i = 0;
  while (i < l.size()) {
    const vis::Prim& p = l.at(i);
    if (p.kind == vis::Line) {   // a run of lines: one draw_array call
      int j = i; while (j < l.size() && l.at(j).kind == vis::Line && j - i < 512) ++j;
      vita2d_color_vertex* v = (vita2d_color_vertex*)vita2d_pool_memalign(size_t(j - i) * 2 * sizeof(vita2d_color_vertex), sizeof(vita2d_color_vertex));
      if (!v) return;   // pool exhausted: stop drawing this frame rather than write through a null pointer
      for (int k = i; k < j; ++k) {
        const vis::Prim& q = l.at(k); vita2d_color_vertex* a = v + 2 * (k - i);
        a[0].x = q.x0 + 0.5f; a[0].y = q.y0 + 0.5f; a[0].z = 0.5f; a[0].color = q.col;
        a[1].x = q.x1 + 0.5f; a[1].y = q.y1 + 0.5f; a[1].z = 0.5f; a[1].color = q.col;
      }
      vita2d_draw_array(SCE_GXM_PRIMITIVE_LINES, v, size_t(j - i) * 2);
      i = j; continue;
    }
    switch (p.kind) {
      case vis::Rect: vita2d_draw_rectangle(p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0, p.col); break;
      case vis::Disc: vita2d_draw_fill_circle(p.x0, p.y0, p.x1, p.col); break;
      case vis::Ring: {
        const int seg = p.x1 < 40.f ? 20 : 40; const int passes = p.y1 > 1.5f ? int(p.y1 + 0.5f) : 1;
        for (int k = 0; k < passes; ++k) { const float r = p.x1 - 0.5f * float(passes - 1) + float(k); float px = p.x0 + r, py = p.y0;
          for (int s = 1; s <= seg; ++s) { const float a = 6.2831853f * float(s) / float(seg), x = p.x0 + cosf(a) * r, y = p.y0 + sinf(a) * r; vita2d_draw_line(px, py, x, y, p.col); px = x; py = y; } }
        break; }
      default: break;
    }
    ++i;
  }
  const float k = textScale() / kDefaultScale;
  for (int t = 0; t < c.textCount(); ++t) {
    const zerog::ui::Text& tx = c.text(t); float s = tx.size * k;
    float x = tx.x;
    if (tx.align != zerog::ui::Left) { const int w = (vita2d_pgf_text_width)(font, s, tx.s); x -= tx.align == zerog::ui::Centre ? float(w) * 0.5f : float(w); if (x < 6.f) x = 6.f; }
    char b[260]; s = fitText(font, x, s, tx.s, b, sizeof b);   // never past the right edge (see zgui::fitText)
    (vita2d_pgf_draw_text)(font, int(x) + 1, int(tx.y) + 1, kShadow & 0x80FFFFFFu, s, b);
    (vita2d_pgf_draw_text)(font, int(x), int(tx.y), tx.col, s, b);
  }
}

}  // namespace zgui
