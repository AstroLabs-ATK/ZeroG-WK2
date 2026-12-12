#!/bin/sh
# Host syntax check of every Vita source against the real VitaSDK, vita2d and taiHEN headers (fetched once into /tmp/vsdk).
# It catches typos and API misuse without a VitaSDK install; it does NOT link, and it compiles 64-bit, so it is not a build.
set -e
D=/tmp/vsdk; mkdir -p $D
for r in vitasdk/vita-headers xerpi/libvita2d yifanlu/taiHEN; do [ -d $D/$(basename $r) ] || git clone -q --depth 1 https://github.com/$r $D/$(basename $r); done
cd "$(dirname "$0")/.."
FAIL=0
for f in vita/*/main.cpp vita/*/app/main.cpp vita/system/system_main.cpp vita/system/tool_*.cpp vita/fx/audio/zgfx_audio.cpp vita/fx/qmr/zgfx_qmr.cpp vita/hud/zghud.cpp vita/usb/bridge/zgusb_backend_vita.cpp; do
  [ -f "$f" ] || continue
  if ! g++ -std=c++17 -fsyntax-only -w -D__vita__ -D__arm__ -DHAVE_VITA2D -DZGFX_NO_QMR=1 -I$D/vita-headers/include -I$D/libvita2d/libvita2d/include -I$D/taiHEN \
       -Iinclude -I"$(dirname "$f")" -Ivita/usb/upstream/include -Ivita/usb/bridge "$f" 2>/tmp/vsc.err; then echo "FAIL $f"; head -5 /tmp/vsc.err; FAIL=1; else echo "ok   $f"; fi
done
exit $FAIL
