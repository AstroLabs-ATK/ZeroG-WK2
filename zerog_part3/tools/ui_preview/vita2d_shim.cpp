// PC shim: vita2d draws go into a zerog::ui::Canvas; after N frames the canvas is dumped and the program exits.
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "zerog/ui.h"
#include "dump.h"
extern "C" {
#include <vita2d.h>
}
static zerog::ui::Canvas* gC() { static zerog::ui::Canvas* c = new zerog::ui::Canvas(); return c; }
static int gFrame = 0;
static float gScale = 1.25f;
extern "C" {
int vita2d_init(void) { return 0; } int vita2d_init_advanced(unsigned int) { return 0; } int vita2d_fini(void) { return 0; }
void vita2d_set_clear_color(unsigned int) {}
void vita2d_start_drawing(void) { gC()->clear(); }
void vita2d_end_drawing(void) {} void vita2d_clear_screen(void) {} void vita2d_wait_rendering_done(void) {}
void vita2d_swap_buffers(void) {
  ++gFrame; const char* n = getenv("SHIM_FRAMES"); const int want = n ? atoi(n) : 3;
  if (gFrame >= want) { dumpCanvas(*gC(), getenv("SHIM_OUT") ? getenv("SHIM_OUT") : "/tmp/shim/out.txt"); exit(0); }
}
void vita2d_draw_rectangle(float x, float y, float w, float h, unsigned int c) { gC()->rect(x, y, w, h, c); }
void vita2d_draw_line(float x0, float y0, float x1, float y1, unsigned int c) { gC()->line(x0, y0, x1, y1, c); }
void vita2d_draw_fill_circle(float x, float y, float r, unsigned int c) { gC()->disc(x, y, r, c); }
void* vita2d_pool_memalign(unsigned int size, unsigned int) { static char pool[1 << 22]; static unsigned off = 0; if (off + size > sizeof pool) off = 0; void* p = pool + off; off += (size + 15) & ~15u; return p; }
void vita2d_draw_array(SceGxmPrimitiveType, const vita2d_color_vertex* v, size_t n) { for (size_t i = 0; i + 1 < n; i += 2) gC()->line(v[i].x - 0.5f, v[i].y - 0.5f, v[i + 1].x - 0.5f, v[i + 1].y - 0.5f, v[i].color); }
vita2d_pgf* vita2d_load_default_pgf(void) { return (vita2d_pgf*)1; } void vita2d_free_pgf(vita2d_pgf*) {}
int vita2d_pgf_draw_text(vita2d_pgf*, int x, int y, unsigned int color, float scale, const char* t) { if ((color >> 24) < 0xC0 && (color & 0xFFFFFF) == 0) return 0; gC()->print(float(x), float(y), scale, color, zerog::ui::Left, t); return 0; }
int vita2d_pgf_text_width(vita2d_pgf*, float scale, const char* t) { return int(9.0f * scale * float(strlen(t))); }
int vita2d_pgf_text_height(vita2d_pgf*, float scale, const char*) { return int(17.f * scale); }
}
