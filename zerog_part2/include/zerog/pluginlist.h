// Plugin inventory and profiles for ZERO-G PLUGINS. Works on the parsed taiHEN config (taicfg.h). Platform-free, tested on the PC.
// Safety rules: kernel plugins (*KERNEL section or .skprx) and anything named henkaku* are LOCKED and never switched; only .suprx lines
// in other sections can be turned off. "Off" means the line is kept and prefixed with a marker comment, so it can be turned back on exactly.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "taicfg.h"

namespace zerog {
namespace plugins {

constexpr const char* kOffTag = "# zerog-off: ";

struct Known { const char* file; const char* name; const char* what; };
// Recognised by FILE NAME only: a plugin with the same name from somewhere else would be described the same way.
inline const Known* known(const std::string& baseLower) {
  static const Known k[] = {
    {"henkaku.skprx", "HENkaku", "the exploit loader. Never touched"}, {"henkaku.suprx", "HENkaku", "the exploit loader. Never touched"},
    {"gamesd.skprx", "SD2Vita (gamesd)", "maps the SD card in the game-card slot as ux0:"}, {"storagemgr.skprx", "StorageMgr", "maps external storage (SD2Vita and memory cards)"},
    {"psvshell.skprx", "PSVshell", "overlay with FPS, clocks and profiles (SELECT + UP). ZERO-G PERF writes its profiles"},
    {"vitagrafix.suprx", "VitaGrafix", "per-game resolution and frame-rate patches. ZERO-G PERF writes its config"},
    {"ioplus.skprx", "ioPlus", "lets apps access more of the file system"}, {"kubridge.skprx", "kubridge", "kernel helper used by ported games and emulators"},
    {"nonpdrm.skprx", "NoNpDrm", "plays installed PSN content without its licence"}, {"quickmenureborn.suprx", "QuickMenuReborn", "adds widgets to the Quick Menu"},
    {"ds34vita.skprx", "DS3/DS4 support", "use PS3 and PS4 controllers"},
    {"zgfx_kernel.skprx", "ZERO-G FX (kernel)", "mailbox for the FX settings"}, {"zgfx_audio.suprx", "ZERO-G FX (audio)", "the in-game effects"},
    {"zgfx_boot.suprx", "ZERO-G FX (boot)", "restores FX settings after a restart"}, {"zgfx_qmr.suprx", "ZERO-G FX (quick menu)", "FX widgets in the Quick Menu"},
    {"zghud.suprx", "ZERO-G HUD", "FPS, 1% low, graph, resolution page"}, {"zgprobe.suprx", "ZERO-G combos probe", "records what a button combo can do"},
  };
  for (const Known& e : k) if (baseLower == e.file) return &e;
  return nullptr;
}

struct Item {
  int line = -1;                 // index into Config::lines
  std::string section, path, base;   // base = lower-case file name
  bool on = true;
  bool locked = false;           // never switched by this app
  std::string lockWhy;           // shown when the person tries to switch a locked line
  bool offByUs = false;          // off with our marker, so it can be turned back on
  const Known* info = nullptr;
};

inline bool looksLikePlugin(const std::string& t) { const std::string l = taicfg::lower(t); return t.find(':') != std::string::npos && (taicfg::endsWith(l, ".suprx") || taicfg::endsWith(l, ".skprx")); }

// Every plugin line in file order: active ones, our own "off" lines, and (locked, for information) lines other tools or you commented out.
inline std::vector<Item> inventory(const taicfg::Config& c) {
  std::vector<Item> out; std::string sec;
  const std::string tag(kOffTag);
  for (size_t i = 0; i < c.lines.size(); ++i) {
    const std::string raw = c.lines[i].text, t = taicfg::trim(raw);
    if (t.empty()) continue;
    if (t[0] == '*') { sec = taicfg::trim(t.substr(1)); continue; }
    Item it; it.line = int(i); it.section = sec;
    if (t[0] == '#') {
      const size_t at = raw.find(tag);
      if (at != std::string::npos && taicfg::trim(raw.substr(0, at)).empty()) { it.path = taicfg::trim(raw.substr(at + tag.size())); it.on = false; it.offByUs = true; }
      else {
        std::string rest = taicfg::trim(t.substr(1));
        if (rest.compare(0, 16, "zerog-doctor: ") == 0 || rest.compare(0, 15, "zerog-doctor:") == 0) rest = taicfg::trim(rest.substr(rest.find(':') + 1));
        if (!looksLikePlugin(rest)) continue;   // an ordinary comment
        it.path = rest; it.on = false; it.locked = true; it.lockWhy = "Commented out by you or another tool. Edit it in a text editor.";
      }
    } else it.path = t;
    it.base = taicfg::lower(taicfg::baseName(it.path)); it.info = known(it.base);
    if (!it.locked) {
      const bool kernel = taicfg::isKernelSection(sec) || taicfg::endsWith(it.base, ".skprx");
      if (taicfg::isHenkaku(it.path)) { it.locked = true; it.lockWhy = "HENkaku is never switched off."; }
      else if (kernel) { it.locked = true; it.lockWhy = "Kernel plugins stay as they are: turning one off can hide your SD card or stop the system from booting."; }
      else if (sec.empty()) { it.locked = true; it.lockWhy = "This line is before any section; leave it."; }
    }
    out.push_back(it);
  }
  return out;
}

// Turns one plugin line on or off. Returns false (and changes nothing) for a locked line or one that is not in the right state.
inline bool setOn(taicfg::Config& c, const Item& it, bool on) {
  if (it.locked || it.line < 0 || size_t(it.line) >= c.lines.size()) return false;
  std::string& text = c.lines[size_t(it.line)].text; const std::string tag(kOffTag);
  const size_t at = text.find(tag);
  if (on) { if (it.on || at == std::string::npos || !taicfg::trim(text.substr(0, at)).empty()) return false; text = text.substr(at + tag.size()); return true; }
  if (!it.on || taicfg::trim(text) != it.path) return false;
  text = tag + taicfg::trim(text); return true;
}

// ---- removing a plugin for good ----
// Every config line that names the file (any section, on, our "off", or commented out), the files those lines point at, other
// copies with the same name in the usual plugin folders, and the data folders we know belong to it. The app moves the files into
// ux0:data/zerog_plugins/removed/<time>/ (not deleted outright) and backs up the config first, so a removal can be undone by hand.
struct Removal {
  std::string base;                      // lower-case file name
  std::vector<int> lines;                // config line indices to delete, ascending
  std::vector<std::string> files;        // candidate files (the app keeps the ones that exist)
  std::vector<std::string> folders;      // candidate data folders that belong only to this plugin
  bool refused = false; std::string why; // never removed here
  bool kernel = false; std::string warn; // allowed, but say what may stop working
};
// Plugins that must never be removed from here: the loader itself and anything that maps the memory card (the config and apps may live on it).
inline bool removalRefused(const std::string& baseLower, std::string* why) {
  static const char* storage[] = {"gamesd.skprx", "storagemgr.skprx", "yamt.skprx", "usbmc.skprx", "sd2vita.skprx", "uma0.skprx", "storage_mgr_kernel.skprx", "ux0.skprx"};
  if (taicfg::isHenkaku(baseLower) || baseLower.compare(0, 6, "taihen") == 0) { if (why) *why = "HENkaku/taiHEN can't be removed here."; return true; }
  for (const char* s : storage) if (baseLower == s) { if (why) *why = "This maps your memory card. Removing it can hide ux0: (and the config on it) and break booting, so it is only removed by hand."; return true; }
  return false;
}
inline void addUnique(std::vector<std::string>& v, const std::string& x) { for (const std::string& y : v) if (taicfg::lower(y) == taicfg::lower(x)) return; v.push_back(x); }
inline Removal planRemoval(const taicfg::Config& c, const std::string& baseIn) {
  Removal r; r.base = taicfg::lower(baseIn);
  if (removalRefused(r.base, &r.why)) { r.refused = true; return r; }
  for (const Item& it : inventory(c)) if (it.base == r.base) { r.lines.push_back(it.line); addUnique(r.files, it.path); if (taicfg::isKernelSection(it.section)) r.kernel = true; }
  if (taicfg::endsWith(r.base, ".skprx")) r.kernel = true;
  std::sort(r.lines.begin(), r.lines.end()); r.lines.erase(std::unique(r.lines.begin(), r.lines.end()), r.lines.end());
  static const char* dirs[] = {"ur0:tai/", "ux0:tai/", "ux0:plugins/", "ur0:plugins/", "ux0:data/tai/", "ur0:QuickMenuReborn/", "ux0:QuickMenuReborn/"};
  const std::string name = taicfg::baseName(r.files.empty() ? baseIn : r.files.front());
  for (const char* d : dirs) addUnique(r.files, std::string(d) + name);
  struct Owned { const char* base; const char* dir; };   // data folders written only by that plugin (or its ZERO-G app)
  static const Owned own[] = {{"zghud.suprx", "ux0:data/zerog_hud"}, {"zgfx_audio.suprx", "ux0:data/zerog_fx"}, {"psvshell.skprx", "ur0:data/PSVshell"},
                              {"vitagrafix.suprx", "ux0:data/VitaGrafix"}, {"zgcal.suprx", "ux0:data/zerog_cal"}};
  for (const Owned& o : own) if (r.base == o.base) r.folders.push_back(o.dir);
  if (r.base == "zgfx_qmr.suprx") { /* its only file is the QuickMenuReborn copy, already in the list */ }
  if (r.kernel) r.warn = "Kernel plugin: apps or plugins that rely on it stop working after the reboot.";
  if (r.base == "zgfx_kernel.skprx") r.warn = "Remove zgfx_audio.suprx too, or games will run without the effects (they stay safe either way).";
  if (r.base == "quickmenureborn.suprx") r.warn = "Quick Menu widgets from other plugins (and ZERO-G FX's) disappear with it.";
  return r;
}
// Deletes the planned lines from the config. Returns the number of lines removed.
inline int applyRemoval(taicfg::Config& c, const Removal& r) {
  if (r.refused) return 0; int n = 0;
  for (size_t k = r.lines.size(); k-- > 0;) { const int i = r.lines[k]; if (i >= 0 && size_t(i) < c.lines.size()) { c.lines.erase(c.lines.begin() + i); ++n; } }
  return n;
}

// ---- profiles: a name and the plugin file names that are ON (only switchable ones are listed) ----
struct Profile { std::string name; std::vector<std::string> on; };
constexpr int kMaxProfiles = 8, kMaxName = 24, kMaxOn = 64;

inline std::vector<std::string> onSet(const std::vector<Item>& items) {
  std::vector<std::string> v; for (const Item& it : items) if (!it.locked && it.on && std::find(v.begin(), v.end(), it.base) == v.end()) v.push_back(it.base);
  return v;
}
// Applies a profile to the config. Locked lines are never touched. Returns the number of lines switched.
inline int apply(taicfg::Config& c, const Profile& p) {
  int changed = 0;
  for (const Item& it : inventory(c)) {
    if (it.locked) continue;
    const bool want = std::find(p.on.begin(), p.on.end(), it.base) != p.on.end();
    if (want != it.on && setOn(c, it, want)) ++changed;
  }
  return changed;
}

inline std::string serializeProfiles(const std::vector<Profile>& ps) {
  std::string s;
  for (const Profile& p : ps) { s += "[" + p.name + "]\n"; for (const std::string& b : p.on) s += b + "\n"; }
  return s;
}
inline std::vector<Profile> parseProfiles(const std::string& text) {
  std::vector<Profile> ps; size_t i = 0;
  while (i < text.size()) {
    size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
    std::string l = taicfg::trim(text.substr(i, e - i)); i = e + 1;
    if (l.empty()) continue;
    if (l[0] == '[') {
      const size_t r = l.find(']'); if (r == std::string::npos || ps.size() >= size_t(kMaxProfiles)) { if (ps.size() >= size_t(kMaxProfiles)) break; continue; }
      Profile p; p.name = taicfg::trim(l.substr(1, r - 1)); if (p.name.size() > size_t(kMaxName)) p.name.resize(size_t(kMaxName));
      if (p.name.empty()) continue;
      ps.push_back(p);
    } else if (!ps.empty() && ps.back().on.size() < size_t(kMaxOn) && l.size() < 80 && l.find_first_of("/\\:*") == std::string::npos) ps.back().on.push_back(taicfg::lower(l));
  }
  return ps;
}

}  // namespace plugins
}  // namespace zerog
