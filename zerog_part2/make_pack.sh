#!/bin/sh
# Assembles dist/zerog_pack/ from dist/plugins (plugin files + the manual config snippet + a short readme).
# Copy the whole zerog_pack folder to ux0:data/ on the Vita, then run FLUX CAPACITOR > Setup. Only files that were built are included.
DIST=${1:-$(cd "$(dirname "$0")" && pwd)/dist}
PACK="$DIST/zerog_pack"; rm -rf "$PACK"; mkdir -p "$PACK"
cp "$DIST"/plugins/*.skprx "$DIST"/plugins/*.suprx "$PACK/" 2>/dev/null
cp "$(dirname "$0")/config_snippet.txt" "$PACK/config_snippet.txt"
if ls "$DIST"/optional/* >/dev/null 2>&1; then mkdir -p "$PACK/optional"; cp "$DIST"/optional/* "$PACK/optional/"
  printf '%s\n' "Optional plugins: Setup does NOT install these. To install one, move it up into zerog_pack/ and run Setup again." "vitacontrol.skprx: VitaControl with the 8BitDo Pro 3 driver and boot guard (never run on a Vita; read vita/controller/README.md first). Skip it if you already use another controller plugin." > "$PACK/optional/README.txt"; fi
cat > "$PACK/READ_ME_FIRST.txt" <<'TXT'
ZERO-G plugin pack
1. Copy this whole folder (zerog_pack) to ux0:data/   -> final path ux0:data/zerog_pack/
2. Install zerog_fluxcap.vpk with VitaShell, open FLUX CAPACITOR > Setup, choose Check, then Install/repair.
   (Setup needs HENkaku Settings > "Enable unsafe homebrew" ON, because it writes to ur0:tai.)
3. Restart the Vita.
No Setup app? Follow INSTALL.md, "By hand".
TXT
echo "pack: $PACK"; ls "$PACK" | sed 's/^/  /'
