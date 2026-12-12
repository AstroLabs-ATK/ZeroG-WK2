// ZERO-G FX settings app. Edits the effect settings, sends them live to the kernel mailbox (the in-game plugin picks them up
// within ~50 ms), shows the plugin's status, and saves the settings so the boot plugin can restore them after a restart.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#include "fxscreen.h"
#include "zerog/fastscroll.h"
#include "../../common/vitafs.h"
#include "zerog/taicfg.h"
#include "../shared/zgfx_api.h"
#include "../shared/zgfx_store.h"
#ifdef HAVE_VITA2D
#include <vita2d.h>
#include "../../common/ui_vita2d.h"
#endif

using namespace zgfxapp;

int main() {
#ifdef HAVE_VITA2D
  vita2d_init();
  vita2d_set_clear_color(0xFF101010);
  vita2d_pgf* font = vita2d_load_default_pgf();
#endif
  fx::Params p;
  bool saved = zgfx::loadParams(p);   // the boot default (replaced below by the live settings when the plugin already has some)
  bool live = false;
  p.seq++;
  // The kernel plugin is reached through syscalls. If it is not loaded, the first call crashes the app, so look first:
  // (1) a marker file left from a start that never got past that call means it crashed last time, and (2) the plugin must be in the config.
  static const char* kMarker = "ux0:data/zerog_fx/first_call.txt";
  bool bridge = true, canRetry = false; const char* why = nullptr;
  {
    std::string cfg;
    const bool haveCfg = zgfs::readAll("ux0:tai/config.txt", cfg, 65536) || zgfs::readAll("ur0:tai/config.txt", cfg, 65536);
    if (zgfs::exists(kMarker)) { bridge = false; canRetry = true; why = "Last start crashed on the first plugin call. The kernel plugin is probably not loaded. Triangle = try again."; }
    else if (!haveCfg || !zerog::taicfg::kernelPluginListed(zerog::taicfg::parse(cfg), "zgfx_kernel.skprx")) { bridge = false; why = "zgfx_kernel.skprx is not under *KERNEL in tai/config.txt, so the effects cannot work. Add it, reboot, then open this app again."; }
  }
  auto push = [&]() { if (bridge) ZeroGFxSetParams(&p, sizeof p); };
  if (bridge) {   // the marker exists only while the first call is in flight
    zgfs::mkdirs("ux0:data/zerog_fx"); zgfs::writeText(kMarker, "calling ZeroGFxGetParams\n");
    // Changes take effect live and stay until a reboot without saving. So open on what is live now; push the boot default only
    // if the mailbox is still empty (nothing set yet this session), so reopening the app never undoes unsaved changes.
    if (zgfx::fetchLive(p)) live = true; else push();
    sceIoRemove(kMarker);
  }
  // Screen: five tabs (L/R), the tab's rows (up/down), left/right change (hold Square for fine steps), Cross toggles, Triangle A/B bypass,
  // Start saves as the boot default, Select resets, Circle exits. Drawing: fxscreen.h (previewed and tested on the PC).
  zerog::FastScroll scr; uint64_t lastT = sceKernelGetProcessTimeWide();
  ScreenState ss; StatusView sv;
  uint32_t prev = 0, held = 0; uint64_t nextRepeat = 0, toastAt = sceKernelGetProcessTimeWide();
  ss.toast = live ? "Live settings (changes apply now; Start saves them for after a reboot)" : saved ? "Loaded boot default (changes apply now)" : "Defaults (changes apply now)";
  ZgfxStatusBlob st; memset(&st, 0, sizeof st);
#ifdef HAVE_VITA2D
  static zerog::ui::Canvas canvas;   // about 50 KB: static, not on the stack
  zgui::loadTheme();
#endif
  auto toast = [&](const char* m, uint32_t col, uint64_t now) { ss.toast = m; ss.toastCol = col; toastAt = now; };
  for (;;) {
    SceCtrlData d; memset(&d, 0, sizeof d);
    sceCtrlPeekBufferPositive(0, &d, 1);
    const uint64_t now = sceKernelGetProcessTimeWide();
    const uint32_t pressed = d.buttons & ~prev;
    prev = d.buttons;
    if (pressed & SCE_CTRL_CIRCLE) break;
    if (pressed & SCE_CTRL_LTRIGGER) ss.tab = (ss.tab + T_COUNT - 1) % T_COUNT;
    if (pressed & SCE_CTRL_RTRIGGER) ss.tab = (ss.tab + 1) % T_COUNT;
    const int* rows; const int n = tabRows(ss.tab, &rows); int& sel = ss.sel[ss.tab];
    { float dt = float(now - lastT) / 1e6f; if (dt > 0.1f) dt = 0.1f; lastT = now;
      const int m = scr.step(d.buttons & SCE_CTRL_DOWN, d.buttons & SCE_CTRL_UP, pressed & SCE_CTRL_DOWN, pressed & SCE_CTRL_UP, dt);
      if (pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sel = ((sel + m) % n + n) % n;   // a tap wraps around
      else { sel += m; if (sel < 0) sel = 0; if (sel >= n) sel = n - 1; } }       // holding stops at the ends
    const int id = rows[sel];
    ss.fine = (d.buttons & SCE_CTRL_SQUARE) != 0;
    int dir = 0;
    if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { held = d.buttons & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT); nextRepeat = now + 350000; dir = (pressed & SCE_CTRL_RIGHT) ? 1 : -1; }
    else if ((d.buttons & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) && held && now >= nextRepeat) { nextRepeat = now + 70000; dir = (d.buttons & SCE_CTRL_RIGHT) ? 1 : -1; }
    if (dir && kRows[id].kind != Action && adjust(p, id, dir, ss.fine)) push();
    if (pressed & SCE_CTRL_CROSS) {
      if (kRows[id].kind == Action) { if (zgfx::saveParams(p)) toast("Saved as boot default (already live)", ui::T().ok, now); else toast("Could not save (ux0:data/zerog_fx)", ui::T().bad, now); }
      else { adjust(p, id, 0); push(); }
    }
    if (pressed & SCE_CTRL_TRIANGLE) {
      if (canRetry) { sceIoRemove(kMarker); toast("Close the app and open it again", ui::T().warn, now); why = nullptr; canRetry = false; }
      else { p.enabled = p.enabled ? 0 : 1; push(); toast(p.enabled ? "Effects on (A)" : "Bypassed (B)", p.enabled ? ui::T().accent[0] : ui::T().dim, now); }
    }
    if (pressed & SCE_CTRL_START) { if (zgfx::saveParams(p)) toast("Saved as boot default (already live)", ui::T().ok, now); else toast("Could not save", ui::T().bad, now); }
    if (pressed & SCE_CTRL_SELECT) { const uint8_t en = p.enabled, usb = p.usb; p = fx::defaults(); p.enabled = en; p.usb = usb; push(); toast("Reset to defaults", ui::T().warn, now); }
    static uint64_t lastStatus = 0;
    if (bridge && now - lastStatus > 250000) { lastStatus = now; ZgfxStatusBlob t; if (ZeroGFxGetStatus(&t, sizeof t) == (int)sizeof t && t.magic == ZGFX_STATUS_MAGIC) st = t; }
    sv.valid = st.magic == ZGFX_STATUS_MAGIC; sv.ports = st.activePorts; sv.shed = st.shedLevel; sv.late = st.late; sv.load = st.loadEma; sv.worst = st.loadWorst;
    sv.predictedPct = st.predictedPct; sv.peakDb = st.peakDb; sv.reductionDb = st.reductionDb;
    ss.toastAge = float(now - toastAt) / 1e6f;
#ifdef HAVE_VITA2D
    drawFx(canvas, p, ss, sv);
    vita2d_start_drawing(); vita2d_clear_screen();
    zgui::drawCanvas(font, canvas);
    if (why) { vita2d_draw_rectangle(0, 438, 960, 34, pal::withAlpha(pal::ruby, 0.92f)); vita2d_pgf_draw_text(font, 16, 461, 0xFFFFFFFF, 0.8f, why); }
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
#else
    sceKernelDelayThread(16000);
#endif
  }
#ifdef HAVE_VITA2D
  vita2d_free_pgf(font); vita2d_fini();
#endif
  sceKernelExitProcess(0);
  return 0;
}
