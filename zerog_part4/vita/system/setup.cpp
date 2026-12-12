// ZERO-G Setup: puts the ZERO-G plugins in ur0:tai/ and adds them to taiHEN's config.txt in the right sections.
// It exists because copying a .suprx "into" config.txt does nothing: the file goes into ur0:tai/, and only its PATH goes into config.txt,
// under *ALL (user plugins) or *KERNEL (kernel plugins). A .suprx under *KERNEL is silently never loaded.
// Input: the folder ux0:data/zerog_pack (copy the 'zerog_pack' folder from the build there with any file transfer; ux0: is always writable).
// Needs "Enable unsafe homebrew" in HENkaku Settings (it writes to ur0:). It backs up config.txt first and never creates one from nothing.
// The logic is in include/zerog/setuplogic.h (PC-tested with an in-memory file system). Only the thin file layer below is Vita code.
// NOT built with the VitaSDK or run on a Vita as of this writing.
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "zerog/setuplogic.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/ui_vita2d.h"
#endif

using namespace zerog;

struct VitaFs : setup::Fs {
  bool exists(const std::string& p) override { SceIoStat st; memset(&st, 0, sizeof st); return sceIoGetstat(p.c_str(), &st) >= 0; }
  bool read(const std::string& p, std::string& out) override {
    SceUID f = sceIoOpen(p.c_str(), SCE_O_RDONLY, 0); if (f < 0) return false;
    out.clear(); char buf[16384]; for (;;) { const int n = sceIoRead(f, buf, sizeof buf); if (n < 0) { sceIoClose(f); return false; } if (n == 0) break; out.append(buf, size_t(n)); }
    sceIoClose(f); return true;
  }
  int write(const std::string& p, const std::string& d) override {
    SceUID f = sceIoOpen(p.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); if (f < 0) return f;
    size_t off = 0; while (off < d.size()) { const int n = sceIoWrite(f, d.data() + off, d.size() - off); if (n <= 0) { sceIoClose(f); return n < 0 ? n : -1; } off += size_t(n); }
    sceIoClose(f); return 0;
  }
  int mkdir(const std::string& p) override { const int rc = sceIoMkdir(p.c_str(), 0777); return (rc < 0 && exists(p)) ? 0 : rc; }
  int rename(const std::string& a, const std::string& b) override { return sceIoRename(a.c_str(), b.c_str()); }
  int remove(const std::string& p) override { return sceIoRemove(p.c_str()); }
};

static std::vector<std::string> gLines;
static void saveLog() {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog", 0777);
  std::string s; for (const auto& l : gLines) { s += l; s += "\n"; }
  FILE* f = fopen("ux0:data/zerog/setup_log.txt", "w"); if (f) { fwrite(s.data(), 1, s.size(), f); fclose(f); }
}
static void show(const setup::Report& r, const char* title) {
  gLines.clear(); gLines.push_back(std::string("== ") + title + (r.ok ? "  [OK]" : "  [not done]")); for (const auto& l : r.lines) gLines.push_back(l); saveLog();
}

int main() {
  VitaFs fs;
#ifndef HAVE_VITA2D
  show(setup::install(fs), "Install (no screen build: ran automatically)");
  sceKernelDelayThread(500000); sceKernelExitProcess(0); return 0;
#else
  vita2d_init(); vita2d_pgf* font = vita2d_load_default_pgf(); zgui::loadTheme();
  static const char* kMenu[] = {"Check (look only)", "Install / repair", "Remove our lines from config.txt", "Undo: restore the original config.txt", "Restart the Vita"};
  int sel = 0, scroll = 0, confirm = -1; uint32_t prev = 0;
  gLines.push_back("Copy the 'zerog_pack' folder to ux0:data/ first, then choose Install / repair.");
  gLines.push_back("Cross = run   Up/Down = menu   L/R = scroll the report   Circle = exit");
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d); sceCtrlPeekBufferPositive(0, &d, 1);
    const uint32_t pressed = d.buttons & ~prev; prev = d.buttons;
    if (pressed & SCE_CTRL_CIRCLE) break;
    if (pressed & SCE_CTRL_DOWN) { sel = (sel + 1) % 5; confirm = -1; }
    if (pressed & SCE_CTRL_UP) { sel = (sel + 4) % 5; confirm = -1; }
    if (pressed & SCE_CTRL_LTRIGGER) { if (scroll > 0) --scroll; }
    if (pressed & SCE_CTRL_RTRIGGER) { if (scroll + 12 < int(gLines.size())) ++scroll; }
    if (pressed & SCE_CTRL_CROSS) {
      scroll = 0;
      if (sel == 0) { show(setup::check(fs), "Check"); confirm = -1; }
      else if (sel == 4) {
        if (confirm == sel) scePowerRequestColdReset(); else { confirm = sel; gLines.assign(1, "Press Cross again to restart the Vita now."); }
      } else if (confirm != sel) { confirm = sel; gLines.assign(1, "Press Cross again to confirm. config.txt is backed up first."); }
      else {
        confirm = -1;
        if (sel == 1) show(setup::install(fs), "Install / repair");
        else if (sel == 2) show(setup::uninstall(fs), "Remove our lines");
        else show(setup::undo(fs), "Undo");
      }
    }
    {   // drawn on the shared UI kit
      namespace ui = zerog::ui; static ui::Canvas c; const ui::Theme& t = ui::T();
      c.clear(); ui::background(c);
      ui::header(c, "ZERO-G SETUP", nullptr, 0, 0, nullptr, 0, t.accent[0]);
      for (int i = 0; i < 5; ++i) {
        const bool armed = confirm == i; ui::RowSpec r{kMenu[i], armed ? "press X again" : "", ui::RAction, 0.f, false, -1.f, i == sel, false, false};
        ui::row(c, 16, 64 + float(i) * ui::kRowH, 600, r, i >= 2 && i <= 4 ? t.warn : t.accent[0]);
      }
      ui::panel(c, 16, 248, 928, 544 - 34 - 256, "REPORT", t.accent[1]);
      for (int i = 0; i < 12 && scroll + i < int(gLines.size()); ++i) c.print(30, 294 + float(i) * 18.f, 0.62f, t.text, ui::Left, gLines[size_t(scroll + i)].c_str());
      ui::scrollbar(c, 936, 278, 544 - 34 - 290, int(gLines.size()), 12, float(scroll));
      ui::panel(c, 632, 64, 312, 172, "WHAT IT DOES", t.accent[2]);
      static const char* help[5][3] = {{"Looks at config.txt and the pack.", "Changes nothing.", ""}, {"Copies the plugins to ur0:tai and", "adds their lines. config.txt is", "backed up first."},
        {"Takes ZERO-G's lines out of", "config.txt. The plugin files stay.", ""}, {"Puts back the config.txt saved", "before the first install.", ""}, {"Restarts the Vita so the plugins", "load.", ""}};
      for (int k = 0; k < 3; ++k) c.print(646, 110 + float(k) * 20.f, ui::kSmall, t.dim, ui::Left, help[sel][k]);
      const ui::Hint h[] = {{ui::GUpDown, "choose"}, {ui::GCross, "run"}, {ui::GL, "scroll report"}, {ui::GCircle, "exit"}}; ui::footer(c, h, 4, "needs Enable unsafe homebrew");
      vita2d_start_drawing(); vita2d_clear_screen(); zgui::drawCanvas(font, c);
    }
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini();
  sceKernelExitProcess(0);
  return 0;
#endif
}
