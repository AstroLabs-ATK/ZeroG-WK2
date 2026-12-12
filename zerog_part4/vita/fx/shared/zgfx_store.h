// Saved settings file, shared by the settings app and the boot/quick-menu plugin (Vita only).
#pragma once
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>
#include "zerog/fxchain.h"

#define ZGFX_DIR  "ux0:data/zerog_fx"
#define ZGFX_FILE "ux0:data/zerog_fx/params.bin"

namespace zgfx {
// Returns true and fills p if a valid file exists; otherwise p = defaults and false.
inline bool loadParams(zerog::fx::Params& p) {
  p = zerog::fx::defaults();
  SceUID f = sceIoOpen(ZGFX_FILE, SCE_O_RDONLY, 0);
  if (f < 0) return false;
  zerog::fx::Params t;
  int n = sceIoRead(f, &t, sizeof t);
  sceIoClose(f);
  if (n != (int)sizeof t || !zerog::fx::sanitize(t)) return false;
  p = t;
  return true;
}
// The settings that are live in the kernel mailbox right now (set by the app or the quick menu this session, even if never saved).
// Returns false if the mailbox is empty or unreachable. The caller must have checked that the kernel plugin is loaded.
#ifdef ZGFX_API_VERSION
inline bool fetchLive(zerog::fx::Params& p) {
  alignas(4) uint8_t blob[ZGFX_PARAM_BYTES]; uint32_t seq = 0;
  for (int tries = 0; tries < 20; ++tries) {          // the mailbox never blocks: 0 can also mean "busy", so retry a few times
    const int n = ZeroGFxGetParams(blob, sizeof blob, &seq);
    if (n == (int)sizeof(zerog::fx::Params)) { zerog::fx::Params t; memcpy(&t, blob, sizeof t); if (!zerog::fx::sanitize(t)) return false; p = t; return true; }
    if (n < 0) return false;
    sceKernelDelayThread(1000);
  }
  return false;
}
#endif
inline bool saveParams(const zerog::fx::Params& p) {
  sceIoMkdir("ux0:data", 0777);
  sceIoMkdir(ZGFX_DIR, 0777);
  SceUID f = sceIoOpen(ZGFX_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (f < 0) return false;
  int n = sceIoWrite(f, &p, sizeof p);
  sceIoClose(f);
  return n == (int)sizeof p;
}
}  // namespace zgfx
