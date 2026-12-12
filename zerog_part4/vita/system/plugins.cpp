// ZERO-G PLUGINS: lists every plugin in your taiHEN config (what it is, which section, whether the file exists), lets you switch the safe ones
// on and off, and keeps profiles ("Clean", "Gaming", ...) that switch a whole set at once. Rules and tests: include/zerog/pluginlist.h.
// Only .suprx plugins outside *KERNEL can be switched; kernel plugins and HENkaku are locked. "Off" keeps the line and marks it, so "on" restores it exactly.
// The old config is backed up first (ur0:data/zerog_plugins/backup) and can be put back with Undo. Nothing takes effect until you reboot.
// Recovery if the Vita will not start after a change: hold L while powering on (plugins are skipped), then use Undo here.
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/cfgedit.h"
#include "../common/vitafs.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/palette.h"
#include "zerog/pluginlist.h"

namespace pal = zerog::pal;
namespace tc = zerog::taicfg;
namespace pl = zerog::plugins;
static std::string taicfg_base(const std::string& p) { return zerog::taicfg::baseName(p); }

static const char* kUx0Cfg = "ux0:tai/config.txt";
static const char* kUr0Cfg = "ur0:tai/config.txt";
static const char* kBackupDir = "ur0:data/zerog_plugins/backup";
static const char* kProfDir = "ux0:data/zerog_plugins";
static const char* kProfFile = "ux0:data/zerog_plugins/profiles.txt";

static std::string gPath, gBytes, gWarn;
static tc::Config gCfg, gWork;          // gCfg = what is on the card, gWork = with your unsaved changes
static std::vector<pl::Item> gItems;
static std::vector<pl::Profile> gProf;

static void load() {
  gPath.clear(); gBytes.clear(); gWarn.clear(); gItems.clear();
  const bool ux = zgfs::exists(kUx0Cfg), ur = zgfs::exists(kUr0Cfg); const int live = tc::liveConfig(ux, ur);
  if (live == 0) { gWarn = "No taiHEN config found in ux0:tai/ or ur0:tai/."; return; }
  gPath = live == 1 ? kUx0Cfg : kUr0Cfg;
  if (ux && ur) gWarn = "Both ux0:tai/config.txt and ur0:tai/config.txt exist. taiHEN uses the ux0 one.";
  if (!zgfs::readAll(gPath.c_str(), gBytes, 256 * 1024)) { gWarn = "Could not read " + gPath + "."; gPath.clear(); return; }
  gCfg = tc::parse(gBytes); gWork = gCfg; gItems = pl::inventory(gWork);
}
static void refresh() { gItems = pl::inventory(gWork); }
static int unsavedLines() { int n = 0; for (size_t i = 0; i < gWork.lines.size() && i < gCfg.lines.size(); ++i) if (gWork.lines[i].text != gCfg.lines[i].text) ++n; return n; }

static void loadProfiles() {
  std::string t; zgfs::readAll(kProfFile, t, 32 * 1024); gProf = pl::parseProfiles(t);
  if (gProf.empty()) { gProf.push_back({"Clean", {}}); pl::Profile all; all.name = "All on"; for (const pl::Item& it : gItems) if (!it.locked && std::find(all.on.begin(), all.on.end(), it.base) == all.on.end()) all.on.push_back(it.base); gProf.push_back(all); }
}
static bool saveProfiles() { zgfs::mkdirs(kProfDir); return zgfs::writeText(kProfFile, pl::serializeProfiles(gProf)); }

static std::string applyToCard() {
  if (gPath.empty()) return "No config to change.";
  if (unsavedLines() == 0) return "No changes to apply.";
  const std::string err = zgcfg::writeWithBackup(kBackupDir, gPath, gBytes, tc::serialize(gWork));
  if (!err.empty()) return err;
  load();
  return "Saved. Reboot to use it. If the Vita does not start: hold L while powering on, then Undo here.";
}
static std::string undo() { bool ok = false; const std::string m = zgcfg::undoLast(kBackupDir, kUx0Cfg, kUr0Cfg, &ok); if (ok) load(); return m; }

static long long fileSize(const std::string& p) { SceIoStat st; return sceIoGetstat(p.c_str(), &st) >= 0 ? (long long)st.st_size : -1; }

// ---- removing a plugin for good: lines out of BOTH configs (backed up first), files and owned data folders moved to the recycle folder ----
static const char* kRemovedDir = "ux0:data/zerog_plugins/removed";
static std::string flat(const std::string& path) { std::string o; for (char c : path) o += (c == ':' || c == '/') ? '_' : c; return o; }   // ur0:tai/x.suprx -> ur0_tai_x.suprx
static bool moveFile(const std::string& src, const std::string& dst) {
  if (sceIoRename(src.c_str(), dst.c_str()) >= 0) return true;                       // same device
  if (!zgfs::copyFile(src.c_str(), dst.c_str()) || fileSize(dst) != fileSize(src)) { sceIoRemove(dst.c_str()); return false; }   // across ur0/ux0: copy, check, then delete
  return sceIoRemove(src.c_str()) >= 0;
}
static int moveTree(const std::string& src, const std::string& dst, int depth = 0) {   // returns files that could not be moved
  if (depth > 8) return 1; zgfs::mkdirs(dst); std::vector<zgfs::DirEntry> v; int bad = 0;
  if (zgfs::listDir(src.c_str(), v)) for (const auto& e : v) { const std::string a = zgfs::join(src, e.name), b = zgfs::join(dst, e.name); if (e.dir) bad += moveTree(a, b, depth + 1); else if (!moveFile(a, b)) ++bad; }
  if (bad == 0) sceIoRmdir(src.c_str()); return bad;
}
struct RemoveView { bool open = false; pl::Removal r; std::string name; std::vector<std::string> files, folders; int lines = 0, otherLines = 0; };
static RemoveView gRm;
static void openRemove(const pl::Item& it) {
  gRm = RemoveView(); gRm.open = true; gRm.r = pl::planRemoval(gWork, it.base); gRm.name = it.info ? it.info->name : taicfg_base(it.path);
  for (const std::string& f : gRm.r.files) if (fileSize(f) >= 0) gRm.files.push_back(f);
  for (const std::string& d : gRm.r.folders) if (zgfs::dirExists(d.c_str())) gRm.folders.push_back(d);
  gRm.lines = int(gRm.r.lines.size());
  const std::string other = gPath == kUx0Cfg ? kUr0Cfg : kUx0Cfg; std::string ob;   // the config taiHEN is not using right now gets cleaned too
  if (zgfs::readAll(other.c_str(), ob, 256 * 1024)) gRm.otherLines = int(pl::planRemoval(tc::parse(ob), it.base).lines.size());
}
static std::string doRemove() {
  if (gRm.r.refused) return gRm.r.why;
  std::string note;
  const std::string paths[2] = {kUx0Cfg, kUr0Cfg};
  for (const std::string& path : paths) { std::string bytes; if (!zgfs::readAll(path.c_str(), bytes, 256 * 1024)) continue;
    tc::Config c = tc::parse(bytes); const pl::Removal r = pl::planRemoval(c, gRm.r.base); if (r.lines.empty()) continue; pl::applyRemoval(c, r);
    const std::string err = zgcfg::writeWithBackup(kBackupDir, path, bytes, tc::serialize(c)); if (!err.empty()) return err + " (" + path + ")"; }
  const std::string bin = std::string(kRemovedDir) + "/" + zgfs::stamp(); zgfs::mkdirs(bin); int moved = 0, bad = 0;
  for (const std::string& f : gRm.files) { if (moveFile(f, bin + "/" + flat(f))) ++moved; else ++bad; }
  for (const std::string& d : gRm.folders) { const int b = moveTree(d, bin + "/" + flat(d)); bad += b; if (!b) ++moved; }
  load(); refresh();
  note = "Removed " + gRm.name + ": " + std::to_string(gRm.lines + gRm.otherLines) + " config line(s), " + std::to_string(moved) + " file/folder(s) moved to " + kRemovedDir + ". Reboot to finish.";
  if (bad) note += "  " + std::to_string(bad) + " item(s) could not be moved (in use?): delete them in VitaShell.";
  return note;
}

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(zgui::th().bg); vita2d_pgf* font = vita2d_load_default_pgf(); zgui::loadTheme(); zgnav::init();
  load(); loadProfiles();
  int tab = 0, sel[2] = {0, 0}, top[2] = {0, 0}; float holdApply = 0.f, holdUndo = 0.f, holdSave = 0.f, holdDel = 0.f, quitHold = 0.f; bool latch = false; std::string msg;
  zerog::FastScroll scr; unsigned prev = 0; uint64_t last = sceKernelGetProcessTimeWide(); bool quit = false;
  while (!quit) {
    const uint64_t now = sceKernelGetProcessTimeWide(); const float dt = std::min(0.1f, float(now - last) / 1e6f); last = now;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons; static zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.quitCombo = false; const zerog::nav::Out nv = gnav.update(pad, dt, navOpts);   // L/R and pad-edge taps = page; sticks scroll
    if ((down & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) || nv.page) { tab = 1 - tab; msg.clear(); }   // d-pad, L/R and taps on a pad's edge
    const int n = tab == 0 ? int(gItems.size()) : int(gProf.size()) + 1;   // profiles tab: last row = "save current as new"
    int& s = sel[tab]; int& t = top[tab];
    s = std::max(0, std::min(std::max(0, n - 1), s + nv.scroll));
    if (s < t) t = s;
    if (s >= t + 6) t = s - 5;
    auto holdOf = [&](unsigned mask, float& h, float need) { if (!(pad.buttons & mask)) { h = 0.f; return false; } h += dt; if (h >= need && !latch) { latch = true; return true; } return false; };
    if (!(pad.buttons & (SCE_CTRL_START | SCE_CTRL_SQUARE | SCE_CTRL_SELECT))) latch = false;
    if (gRm.open) {   // remove dialog: hold Cross 1 s to remove, Circle cancels
      static float holdRm = 0.f;
      if (down & SCE_CTRL_CIRCLE) { gRm.open = false; msg = "Nothing removed."; quitHold = -10.f; }
      else if (!gRm.r.refused && (pad.buttons & SCE_CTRL_CROSS)) { holdRm += dt; if (holdRm >= 1.f) { holdRm = 0.f; msg = doRemove(); gRm.open = false; } } else holdRm = 0.f;
      holdDel = holdRm; holdApply = holdUndo = holdSave = 0.f;
      goto draw;
    }
    if (holdOf(SCE_CTRL_START, holdApply, 1.5f)) { msg = applyToCard(); }
    if (down & SCE_CTRL_TRIANGLE) { gWork = gCfg; refresh(); msg = "Unsaved changes discarded."; }
    if (tab == 0) {
      if ((down & SCE_CTRL_CROSS) && s < n) { const pl::Item it = gItems[size_t(s)];
        if (it.locked) msg = it.lockWhy; else if (pl::setOn(gWork, it, !it.on)) { refresh(); msg = it.on ? "Switched off (not saved yet: hold Start)." : "Switched on (not saved yet: hold Start)."; } }
      if (holdOf(SCE_CTRL_SQUARE, holdUndo, 1.5f)) msg = undo();
      if (holdOf(SCE_CTRL_SELECT, holdDel, 0.6f) && s < n) { if (unsavedLines()) msg = "Save (hold Start) or discard (Triangle) your switches first."; else openRemove(gItems[size_t(s)]); }
    } else {
      if ((down & SCE_CTRL_CROSS) && s < int(gProf.size())) { const int c = pl::apply(gWork, gProf[size_t(s)]); refresh(); msg = c ? "Profile staged: " + std::to_string(c) + " plugin(s) change. Hold Start to save." : "Nothing to change: the config already matches this profile."; }
      if (holdOf(SCE_CTRL_SQUARE, holdSave, 1.5f)) {
        pl::Profile cur; cur.on = pl::onSet(gItems);
        if (s < int(gProf.size())) { cur.name = gProf[size_t(s)].name; gProf[size_t(s)] = cur; msg = saveProfiles() ? "Saved the current plugins into \"" + cur.name + "\"." : "Could not save the profiles file."; }
        else if (int(gProf.size()) >= pl::kMaxProfiles) msg = "At most 8 profiles. Select one to overwrite or delete one first.";
        else { cur.name = "Profile " + std::to_string(int(gProf.size()) + 1); gProf.push_back(cur); msg = saveProfiles() ? "Saved as \"" + cur.name + "\"." : "Could not save the profiles file."; }
      }
      if (holdOf(SCE_CTRL_SELECT, holdDel, 1.0f) && s < int(gProf.size())) { msg = "Deleted \"" + gProf[size_t(s)].name + "\"."; gProf.erase(gProf.begin() + s); saveProfiles(); if (s > 0) --s; }
    }
    if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
  draw:
    vita2d_start_drawing(); vita2d_clear_screen(); zgui::background();
    zgui::header(font, "ZERO-G PLUGINS", nullptr);
    vita2d_pgf_draw_text(font, 340, 60, tab == 0 ? zgui::th().text : zgui::th().faint, 1.0f, "Plugins"); vita2d_pgf_draw_text(font, 450, 60, tab == 1 ? zgui::th().text : zgui::th().faint, 1.0f, "Profiles");
    vita2d_pgf_draw_text(font, 60, 86, zgui::th().dim, 0.7f, gPath.empty() ? "no config" : ("Config: " + gPath).c_str());
    const int un = unsavedLines(); if (un) vita2d_pgf_draw_text(font, 640, 60, zgui::th().warn, 0.85f, (std::to_string(un) + " unsaved change(s): hold Start").c_str());
    if (!gWarn.empty() && !gRm.open) vita2d_pgf_draw_text(font, 60, 108, zgui::th().warn, 0.75f, gWarn.c_str());
    if (gRm.open) {}   // the remove dialog covers the list
    else if (tab == 0) {
      if (gItems.empty()) vita2d_pgf_draw_text(font, 80, 170, zgui::th().dim, 0.9f, "No plugin lines found in the config.");
      for (int i = t; i < n && i < t + 6; ++i) {
        const pl::Item& it = gItems[size_t(i)]; const int y = 150 + (i - t) * 58; const bool sx = i == s; if (sx) vita2d_draw_rectangle(60, y - 28, 840, 54, zgui::th().raised);
        const long long sz = it.on || it.offByUs ? fileSize(it.path) : -1; const bool missing = (it.on || it.offByUs) && sz < 0;
        vita2d_pgf_draw_text(font, 76, y - 4, it.on ? zgui::th().ok : zgui::th().faint, 0.9f, it.on ? "ON " : "off");
        const std::string nm = it.info ? std::string(it.info->name) : it.path.substr(it.path.find_last_of("/:") == std::string::npos ? 0 : it.path.find_last_of("/:") + 1);
        vita2d_pgf_draw_text(font, 130, y - 4, sx ? zgui::th().text : zgui::th().dim, 0.9f, (nm + (it.locked ? "   [locked]" : "")).c_str());
        vita2d_pgf_draw_text(font, 640, y - 4, missing ? zgui::th().bad : zgui::th().faint, 0.75f, missing ? "FILE MISSING" : (sz >= 0 ? (std::to_string((sz + 512) / 1024) + " KB").c_str() : ""));
        const std::string sub = "*" + it.section + "   " + (it.info ? std::string(it.info->what) : it.path);
        vita2d_pgf_draw_text(font, 130, y + 16, zgui::th().faint, 0.68f, sub.c_str());
      }
    } else {
      for (int i = t; i < n && i < t + 6; ++i) {
        const int y = 150 + (i - t) * 58; const bool sx = i == s; if (sx) vita2d_draw_rectangle(60, y - 28, 840, 54, zgui::th().raised);
        if (i == int(gProf.size())) { vita2d_pgf_draw_text(font, 76, y, sx ? zgui::th().text : zgui::th().dim, 0.9f, "Save the current plugins as a new profile  (hold Square)"); continue; }
        const pl::Profile& p = gProf[size_t(i)]; vita2d_pgf_draw_text(font, 76, y - 4, sx ? zgui::th().text : zgui::th().dim, 0.95f, p.name.c_str());
        std::string list; for (const std::string& b : p.on) { list += b; list += "  "; } if (list.empty()) list = "(every switchable plugin off)";
        if (list.size() > 100) list = list.substr(0, 97) + "...";
        vita2d_pgf_draw_text(font, 76, y + 16, zgui::th().faint, 0.68f, list.c_str());
      }
    }
    if (!msg.empty()) vita2d_pgf_draw_text(font, 60, 512, zgui::th().warn, 0.72f, msg.c_str());
    if (gRm.open) {
      vita2d_draw_rectangle(0, 0, 960, 544, zgui::th().bg); zgui::card(80, 70, 800, 400, gRm.r.refused ? zgui::th().bad : zgui::th().warn, true);
      vita2d_pgf_draw_text(font, 104, 108, gRm.r.refused ? zgui::th().bad : zgui::th().warn, 1.0f, ("Remove " + gRm.name + "?").c_str());
      int y = 142;
      auto line = [&](uint32_t col, float sc, const std::string& t) { if (y < 440) vita2d_pgf_draw_text(font, 104, y, col, sc, t.c_str()); y += 24; };
      if (gRm.r.refused) line(zgui::th().text, 0.75f, gRm.r.why);
      else {
        line(zgui::th().text, 0.75f, std::to_string(gRm.lines) + " line(s) in " + gPath + (gRm.otherLines ? ", " + std::to_string(gRm.otherLines) + " in the other config" : "") + "  (backed up first)");
        for (const std::string& f : gRm.files) line(zgui::th().dim, 0.7f, "file    " + f);
        for (const std::string& d : gRm.folders) line(zgui::th().dim, 0.7f, "folder  " + d + "  (its settings)");
        if (gRm.files.empty() && gRm.folders.empty()) line(zgui::th().dim, 0.7f, "no files found (only the config lines)");
        if (!gRm.r.warn.empty()) line(zgui::th().warn, 0.7f, gRm.r.warn);
        line(zgui::th().faint, 0.68f, std::string("Files go to ") + kRemovedDir + " (delete them there for good). Takes effect after a reboot.");
      }
      vita2d_pgf_draw_text(font, 104, 452, zgui::th().text, 0.75f, gRm.r.refused ? "circle back" : "hold cross 1 s: remove      circle: cancel");
    }
    zgui::footerLine(font, tab == 0 ? "cross on/off   hold SELECT remove   hold START save   triangle discard   hold SQUARE undo   left/right tab   hold circle quit"
                                                              : "cross stage profile   hold SQUARE save current into it   hold SELECT delete   hold START save   left/right tab");
    float bar = std::max(std::max(holdApply / 1.5f, holdUndo / 1.5f), std::max(holdSave / 1.5f, holdDel)); bar = std::max(bar, quitHold);
    if (bar > 0.f) vita2d_draw_rectangle(0, 538, 960.f * std::min(1.f, bar), 6, zgui::th().accent[0]);
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
