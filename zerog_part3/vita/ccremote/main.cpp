// ZERO-G CC REMOTE (Vita): the Vita as a MIDI controller for the MPC, built around Template V4's mixer.
// Sends MIDI control changes (faders, pan, mute, sends) and MMC transport over USB, using the psvita-usb-audio-midi plugin (PATCHED to transmit CC).
// NEVER BUILT OR RUN ON A VITA YET. Pure logic is tested on a PC (tests/test_ccremote.cpp); this file only does drawing, input and USB calls.
#include <psp2/ctrl.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "psvita_usb_audio_midi.h"
#include "zerog/ccremote.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
using namespace zerog::ccr;

static const char* kCfgDir = "ux0:data/zerog_ccremote";
static const char* kCfgFile = "ux0:data/zerog_ccremote/config.txt";
static vita2d_pgf* gFont = nullptr;
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

static const uint32_t kFuncCol[kNumFuncs] = {zgui::th().ok, zgui::th().accent[1], zgui::th().bad, zgui::th().accent[3], zgui::th().accent[3], zgui::th().accent[3], zgui::th().accent[3]};

// ---- USB ------------------------------------------------------------------------------------------------------------------------------
struct Usb {
  int loadResult = -1, acquireResult = -1; bool owned = false; uint64_t nextTryUs = 0;
  PsvitaUsbAudioMidiStatus st; bool active = false, wasActive = false; uint32_t filteredAtStart = 0; bool haveBase = false;
  int lastWrite = 0; uint32_t written = 0;
};
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }

static void usbLoad(Usb& u) {
  int ms = 0; const SceUID id = sceKernelLoadStartModule("app0:psvita_usb_audio_midi_client.suprx", 0, nullptr, 0, nullptr, &ms);
  u.loadResult = id < 0 ? int(id) : ms;
}
static void usbService(Usb& u) {
  if (u.loadResult < 0) return;
  if (!u.owned && nowUs() >= u.nextTryUs) {
    u.acquireResult = psvitaUsbAudioMidiAcquire(PSVITA_USB_AUDIO_MIDI_ACQUIRE_REPLACE_MTP);
    u.owned = u.acquireResult >= 0; u.nextTryUs = nowUs() + 2000000;   // retry every 2 s while the cable or USB state is not ready
  }
  memset(&u.st, 0, sizeof u.st); u.st.size = sizeof u.st;
  if (u.owned && psvitaUsbAudioMidiGetStatus(&u.st) >= 0) {
    u.active = u.st.state == PSVITA_USB_AUDIO_MIDI_STATE_ACTIVE;
    if (!u.haveBase) { u.filteredAtStart = u.st.filtered; u.haveBase = true; }
    // The kernel module gives the port back to content transfer when this app is suspended (PS button) or closed. After a resume the
    // module reads idle: take it again instead of showing "not connected" until the app restarts.
    if (u.st.state == PSVITA_USB_AUDIO_MIDI_STATE_IDLE || u.st.state == PSVITA_USB_AUDIO_MIDI_STATE_UNAVAILABLE) { u.owned = false; u.nextTryUs = 0; u.haveBase = false; }
  } else { u.active = false; if (u.owned) { u.owned = false; u.nextTryUs = nowUs() + 500000; } }
}
static void usbSend(Usb& u, const Msg* m, int n) {
  PsvitaUsbMidiEvent ev[64]; if (n > 64) n = 64;
  for (int i = 0; i < n; ++i) { memset(&ev[i], 0, sizeof ev[i]); ev[i].size = m[i].len; memcpy(ev[i].data, m[i].b, 3); }
  u.lastWrite = psvitaUsbMidiWrite(ev, uint32_t(n)); if (u.lastWrite > 0) u.written += uint32_t(u.lastWrite);
}

// ---- state ---------------------------------------------------------------------------------------------------------------------------
static int gPage = kVol, gSel = 0;   // gSel is a slot on the current page
static int gCapture[6]; static bool gTouchOn[6];   // slot a finger holds (index by touch id % 6), -1 = none

static void defaultValue(Remote& r, int s, int f) {
  if (f == kVol) r.setNorm(s, f, 90.f / 127.f); else if (f == kPan) r.centrePan(s); else if (f != kMute) r.setNorm(s, f, 0.f);
}

static void drawStrip(const Remote& r, int slot, int s, bool selected) {
  const Rect b = slotRect(slot); const uint32_t col = kFuncCol[gPage];
  vita2d_draw_rectangle(b.x, b.y, b.w, b.h, zgui::th().raised);
  char nm[12]; snprintf(nm, sizeof nm, "%.9s", kStrips[s].name);
  text(b.x + 3, b.y + 17, r.muted(s) ? zgui::th().bad : zgui::th().text, 0.55f, nm);
  char num[8]; snprintf(num, sizeof num, "%d", s + 1); text(b.x + 3, b.y + 28, zgui::th().dim, 0.45f, num);
  const Rect f = faderRect(slot); char v[8];
  if (gPage == kMute) {
    const bool on = r.muted(s);
    vita2d_draw_rectangle(f.x + 6, f.y + 6, f.w - 12, f.h - 12, on ? zgui::th().bad : zgui::th().track);
    text(f.x + 10, f.y + f.h / 2 + 5, on ? zgui::th().value : zgui::th().dim, 0.6f, on ? "MUTED" : "open");
    snprintf(v, sizeof v, "%s", on ? "127" : "0");
  } else {
    vita2d_draw_rectangle(f.x + f.w / 2 - 3, f.y, 6, f.h, zgui::th().track);
    const float n = r.norm(s, gPage), ty = f.y + (1.f - n) * f.h;
    if (gPage == kPan) { const float cy = f.y + f.h / 2; vita2d_draw_rectangle(f.x + f.w / 2 - 3, n >= 0.5f ? ty : cy, 6, fabsf(ty - cy), col); vita2d_draw_rectangle(f.x + 6, cy, f.w - 12, 1, zgui::th().dim); }
    else vita2d_draw_rectangle(f.x + f.w / 2 - 3, ty, 6, f.y + f.h - ty, col);
    vita2d_draw_rectangle(f.x + 5, ty - 3, f.w - 10, 6, zgui::th().dim);
    snprintf(v, sizeof v, "%d", r.val7(s, gPage));
  }
  text(b.x + 3, b.y + b.h - 8, zgui::th().value, 0.55f, v);
  if (selected) { vita2d_draw_rectangle(b.x, b.y, b.w, 2, zgui::th().warn); vita2d_draw_rectangle(b.x, b.y + b.h - 2, b.w, 2, zgui::th().warn); vita2d_draw_rectangle(b.x, b.y, 2, b.h, zgui::th().warn); vita2d_draw_rectangle(b.x + b.w - 2, b.y, 2, b.h, zgui::th().warn); }
}

static const char* kBtnName[4] = {"STOP", "PLAY", "REC", "PAUSE"};
static const Mmc kBtnCmd[4] = {kMmcStop, kMmcPlay, kMmcRecord, kMmcPause};
static Rect btnRect(int i) { return Rect{10.f + i * 112.f, kScreenH - kBottom + 10.f, 104.f, kBottom - 18.f}; }
static Rect tabRect(int i) { return Rect{i * (kScreenW / kNumFuncs), 0.f, kScreenW / kNumFuncs - 2.f, kTop - 6.f}; }
static Rect resyncRect() { return Rect{10.f + 4 * 112.f, kScreenH - kBottom + 10.f, 104.f, kBottom - 18.f}; }
static bool inRect(const Rect& r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(zgui::th().bg); gFont = vita2d_load_default_pgf(); zgui::loadTheme();
  zgnav::init();   // analog sticks, both touch panels
  zgfs::mkdirs(kCfgDir);
  Config cfg; { std::string t; if (zgfs::readAll(kCfgFile, t, 4096)) parseConfig(t.c_str(), cfg); else zgfs::writeText(kCfgFile, "mute_pulse=0\nlegacy=1\nmmc_device=127\n"); }
  static Remote remote(cfg);
  Usb usb; usbLoad(usb);
  for (int i = 0; i < 6; ++i) { gCapture[i] = -1; gTouchOn[i] = false; }
  unsigned prev = 0; uint64_t holdUntil = 0, exitHold = 0, resyncAt = 0; float stickAcc = 0.f; bool quit = false;
  zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.frontTaps = false; navOpts.sticksScroll = false; navOpts.stickAdjust = false; navOpts.quitSelectStart = false; navOpts.quitCircleTriangle = false;   // the front panel is this app's own interface, Circle resets a value, the left stick is the fader nudge; hold L+R 1 s quits
  bool mmcRunning = false; uint64_t lastT = nowUs();
  while (!quit) {
    usbService(usb);
    if (usb.active && !usb.wasActive) remote.sendAll();   // cable plugged in / lease taken: push every current value
    usb.wasActive = usb.active;
    int ids[kNumStrips]; const int count = stripsOnPage(gPage, ids);
    if (gSel >= count) gSel = count ? count - 1 : 0;

    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const unsigned pressed = pad.buttons & ~prev; prev = pad.buttons;
    const uint64_t nowT = nowUs(); const float dtN = std::min(0.1f, float(nowT - lastT) / 1e6f); lastT = nowT;
    const zerog::nav::Out nv = gnav.update(pad, dtN, navOpts);
    if (nv.quit) quit = true;
    if (nv.page) gPage = (gPage + nv.page + kNumPages) % kNumPages;                       // L/R, or a tap on the left/right edge of the BACK pad
    if (nv.tapMid) { mmcRunning = !mmcRunning; remote.sendTransport(mmcRunning ? kMmcPlay : kMmcStop); }   // tap the middle of the back pad: play / stop (what was last sent, not the MPC's real state)
    if (pressed & SCE_CTRL_RIGHT) gSel = (gSel + 1) % (count ? count : 1);
    if (pressed & SCE_CTRL_LEFT) gSel = (gSel + count - 1) % (count ? count : 1);
    const int sel = count ? ids[gSel] : 0;
    if (count && gPage != kMute) {
      if (pressed & SCE_CTRL_UP) { remote.nudge(sel, gPage, 1); holdUntil = nowUs() + 350000; }
      if (pressed & SCE_CTRL_DOWN) { remote.nudge(sel, gPage, -1); holdUntil = nowUs() + 350000; }
      if ((pad.buttons & (SCE_CTRL_UP | SCE_CTRL_DOWN)) && nowUs() > holdUntil) { remote.nudge(sel, gPage, (pad.buttons & SCE_CTRL_UP) ? 1 : -1); holdUntil = nowUs() + 40000; }
      const float dy = (float(pad.ly) - 127.5f) / 127.5f;   // left stick up = more
      if (fabsf(dy) > 0.25f) { stickAcc += -dy * fabsf(dy) * 3.f; const int whole = int(stickAcc); if (whole) { remote.nudge(sel, gPage, whole); stickAcc -= float(whole); } } else stickAcc = 0.f;
      if (pressed & SCE_CTRL_CIRCLE) defaultValue(remote, sel, gPage);
    }
    if (count && (pressed & SCE_CTRL_CROSS) && supports(sel, kMute)) remote.toggleMute(sel);
    const bool quitCombo = (pad.buttons & SCE_CTRL_TRIANGLE) != 0;   // Triangle held = the quit combo: Start/Select must not send transport then
    if ((pressed & SCE_CTRL_START) && !quitCombo) remote.sendTransport(kMmcPlay);
    if ((pressed & SCE_CTRL_SELECT) && !quitCombo) remote.sendTransport(kMmcStop);
    if (pressed & SCE_CTRL_SQUARE) remote.sendTransport(kMmcPause);
    // hold Triangle+Start+Select for 1 s to quit
    if ((pad.buttons & SCE_CTRL_TRIANGLE) && (pad.buttons & SCE_CTRL_START) && (pad.buttons & SCE_CTRL_SELECT)) { if (!exitHold) exitHold = nowUs(); if (nowUs() - exitHold > 1000000) quit = true; }
    else exitHold = 0;

    // touch: tabs, transport buttons, faders (a finger keeps the fader it started on)
    SceTouchData td; memset(&td, 0, sizeof td); sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);
    bool down[6] = {false, false, false, false, false, false};
    for (int i = 0; i < int(td.reportNum) && i < 6; ++i) {
      const int id = td.report[i].id % 6; const float x = touchToScreenX(td.report[i].x), y = touchToScreenY(td.report[i].y);
      down[id] = true; const bool begin = !gTouchOn[id];
      if (begin) {
        gCapture[id] = -1;
        for (int t = 0; t < kNumPages; ++t) if (inRect(tabRect(t), x, y)) { gPage = t; }
        for (int b = 0; b < 4; ++b) if (inRect(btnRect(b), x, y)) remote.sendTransport(kBtnCmd[b]);
        if (inRect(resyncRect(), x, y)) remote.sendAll();
        const int slot = slotAt(x, y);
        if (slot >= 0 && slot < count) { gSel = slot; gCapture[id] = slot; if (gPage == kMute) remote.toggleMute(ids[slot]); }
      }
      if (gCapture[id] >= 0 && gCapture[id] < count && gPage != kMute) remote.setNorm(ids[gCapture[id]], gPage, faderValue(gCapture[id], y));
    }
    for (int i = 0; i < 6; ++i) { if (!down[i]) gCapture[i] = -1; gTouchOn[i] = down[i]; }

    // MIDI out: at most 12 events a frame (720/s): the plugin sends one USB packet at a time, so a burst of moves must not flood its queue
    if (usb.active) {
      Msg m[12]; const int n = remote.drain(m, 12);
      if (n) { usbSend(usb, m, n); if (usb.lastWrite < n) resyncAt = nowUs() + 500000; }
      if (resyncAt && nowUs() > resyncAt) { remote.sendAll(); resyncAt = 0; }
    }

    vita2d_start_drawing(); vita2d_clear_screen(); zgui::background();
    for (int t = 0; t < kNumPages; ++t) { const Rect r = tabRect(t); vita2d_draw_rectangle(r.x, r.y + 2, r.w, r.h, t == gPage ? kFuncCol[t] : zgui::th().raised); text(r.x + 8, r.y + 24, t == gPage ? zgui::th().value : zgui::th().dim, 0.7f, kFuncName[t]); }
    for (int i = 0; i < count && i < kSlots; ++i) drawStrip(remote, i, ids[i], i == gSel);
    for (int b = 0; b < 4; ++b) { const Rect r = btnRect(b); vita2d_draw_rectangle(r.x, r.y, r.w, r.h, b == 2 ? zgui::th().bad : zgui::th().raised); text(r.x + 12, r.y + r.h / 2 + 7, zgui::th().value, 0.8f, kBtnName[b]); }
    { const Rect r = resyncRect(); vita2d_draw_rectangle(r.x, r.y, r.w, r.h, zgui::th().accent[1]); text(r.x + 8, r.y + r.h / 2 + 7, zgui::th().value, 0.7f, "SEND ALL"); }
    char line[160];
    if (usb.loadResult < 0) snprintf(line, sizeof line, "USB module did not load (%08X): reinstall the VPK", unsigned(usb.loadResult));
    else if (!usb.owned) snprintf(line, sizeof line, "USB: waiting (acquire %08X) - plugin installed? cable in?", unsigned(usb.acquireResult));
    else if (!usb.active) snprintf(line, sizeof line, "USB: not active yet (state %u) - connect the cable to the MPC", unsigned(usb.st.state));
    else snprintf(line, sizeof line, "USB ACTIVE   sent %u   CC %u   dropped %u", usb.written, remote.sentCount(), usb.st.tx_dropped);
    text(580, kScreenH - kBottom + 30, usb.active ? zgui::th().ok : zgui::th().warn, 0.65f, line);
    if (usb.owned && usb.haveBase && usb.st.filtered > usb.filteredAtStart) text(580, kScreenH - kBottom + 56, zgui::th().bad, 0.65f, "MIDI is being FILTERED: the kernel plugin is not the patched one");
    else text(580, kScreenH - kBottom + 56, zgui::th().dim, 0.5f, "L/R page  Left/Right pick  Up/Down or L-stick adjust  X mute  O reset  Start play  Select stop");
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  if (usb.owned) psvitaUsbAudioMidiRelease();
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
