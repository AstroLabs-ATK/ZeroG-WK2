#!/bin/sh
# Runs a vita2d app's own drawing code on the PC for a few frames and renders the last frame to a PNG (no Vita needed).
# System calls are stubbed (files fail to open, no threads or audio start), so the screen shows the app's start state.
# Usage: sh tools/ui_preview/shim_app.sh <app source> <out.png> [frames] [extra g++ flags]
set -e
SRC=$1; OUT=$2; FR=${3:-4}; shift 3 2>/dev/null || true
Z=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d)
for r in vitasdk/vita-headers xerpi/libvita2d; do [ -d /tmp/vsdk/$(basename $r) ] || git clone -q --depth 1 https://github.com/$r /tmp/vsdk/$(basename $r); done
INC="-D__vita__ -D__arm__ -DHAVE_VITA2D -I/tmp/vsdk/vita-headers/include -I/tmp/vsdk/libvita2d/libvita2d/include -I$Z/include -I$Z/tools/ui_preview -I$(dirname $SRC)"
g++ -std=c++17 -O0 -w $INC "$@" -c $Z/tools/ui_preview/vita2d_shim.cpp -o $T/shim.o
g++ -std=c++17 -O0 -w $INC "$@" -c $SRC -o $T/app.o
g++ $T/app.o $T/shim.o -o $T/app -lm -lpthread 2>&1 | grep -oE "undefined reference to \`[^']+'" | sed "s/undefined reference to \`//; s/'$//" | sort -u > $T/undef.txt || true
python3 - $T <<'PY'
import sys; T=sys.argv[1]
neg=('sceIoOpen','sceIoDopen','sceKernelCreateThread','sceAudioOutOpenPort','sceAudioInOpenPort','sceIoRead','sceIoDread','sceKernelLoadStartModule','sceIoGetstat','sceAppMgrAppParamGetString')
nul=('vita2d_load_JPEG_file','vita2d_load_PNG_file','vita2d_create_empty_texture','vita2d_texture_get_datap')
sp={'sceKernelGetProcessTimeWide':'unsigned long long sceKernelGetProcessTimeWide(){ static unsigned long long t=1000000; t+=16667; return t; }',
    'sceKernelGetSystemTimeWide':'unsigned long long sceKernelGetSystemTimeWide(){ static unsigned long long t=1000000; t+=16667; return t; }',
    'sceKernelExitProcess':'int sceKernelExitProcess(int r){ exit(0); }'}
o=['#include <stdlib.h>','extern "C" {']
cpp=[]
for n in sorted(set(open(T+'/undef.txt').read().split())):
    if n.endswith('()'): cpp.append(f'int {n[:-2]}(){{ return 0; }}'); continue   # a C++ function with no arguments (e.g. a tool entry point)
    o.append(sp.get(n, f'void* {n}(){{ return 0; }}' if n in nul else (f'int {n}(){{ return -1; }}' if n in neg else f'int {n}(){{ return 0; }}')))
o.append('}'); o+=cpp; open(T+'/stubs.cpp','w').write('\n'.join(o)+'\n')
PY
g++ -w -c $T/stubs.cpp -o $T/stubs.o && g++ $T/app.o $T/shim.o $T/stubs.o -o $T/app -lm -lpthread
SHIM_FRAMES=$FR SHIM_OUT=$T/out.txt timeout 30 $T/app >/dev/null 2>&1 || true
python3 $Z/tools/ui_preview/render.py $T/out.txt $OUT && echo "$OUT"
