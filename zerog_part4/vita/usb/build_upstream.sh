#!/bin/sh
# Builds the vendored psvita-usb-audio-midi (MIT) for the Vita: kernel module, client module and the stub libraries zgfx_audio links.
# Usage: [ZGUSB_RATE=44100|48000] sh vita/usb/build_upstream.sh [outdir]   (default 44100, what an MPC expects; needs VITASDK)
# The upstream folder is not modified: it is copied to <outdir>/src first and vita/usb/patches/0001-rate-44100.patch is applied to the COPY
# (it only adds an optional 44.1 kHz mode; ZGUSB_RATE=48000 builds stock upstream). Point ZGUSB_UPSTREAM_DIR at <outdir>/src. Upstream also builds an SDL2 "scope" test app; that block is always cut from the COPY of CMakeLists.txt so the rest still builds.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/../../build/usb}
[ -n "$VITASDK" ] || { echo "VITASDK is not set. Use build_docker.sh / build_docker.bat, or install VitaSDK."; exit 2; }
rm -rf "$OUT/src"; mkdir -p "$OUT"
cp -R "$HERE/upstream" "$OUT/src"
RATE=${ZGUSB_RATE:-44100}
RATEARG=""
if [ "$RATE" = 44100 ]; then
  if command -v patch >/dev/null 2>&1; then patch -p1 -d "$OUT/src" < "$HERE/patches/0001-rate-44100.patch" || exit 3
  else (cd "$OUT/src" && git apply "$HERE/patches/0001-rate-44100.patch") || exit 3; fi
  RATEARG="-DZGUSB_RATE_44100=ON"
fi
echo "USB sample rate: $RATE Hz"
# Always cut upstream's scope demo app: ZERO-G does not use it, and on the CI image (SDL2 + vitaGL present) it fails to link (vitaGL needs libstdc++).
{
  echo "Building without upstream's scope demo app (not needed by ZERO-G)."
  python3 - "$OUT/src/CMakeLists.txt" <<'PY'
import re, sys
p = sys.argv[1]; s = open(p).read()
a = s.index("\tfind_package(SDL2 REQUIRED)")
b = s.index("\t# Vita module names are limited")
open(p, "w").write(s[:a] + s[b:])
PY
}
# Optional: ZG_USB_TX_PATCH=1 lets the Vita TRANSMIT CC / notes / MMC (stock upstream only transmits clock/start/stop). Used by the CC REMOTE app; the default build stays stock.
if [ "${ZG_USB_TX_PATCH:-0}" = "1" ]; then
  python3 -I "$HERE/patches/apply_tx_patch.py" "$OUT/src/src/common/midi_core.c"
fi
cmake -S "$OUT/src" -B "$OUT/b" -DPSVITA_USB_AUDIO_MIDI_VITA=ON -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release $RATEARG
cmake --build "$OUT/b" --parallel
echo "---- upstream USB build outputs ----"
ls -l "$OUT/b"/*.skprx "$OUT/b"/*.suprx "$OUT/b"/libpsvita_usb_audio_midi_client_stub_weak.a
echo "$OUT/b" > "$OUT/BUILD_DIR.txt"; echo "$RATE" > "$OUT/RATE.txt"
