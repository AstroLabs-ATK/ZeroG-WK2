# Shared look and text size (all ZERO-G apps)

Status: **syntax-checked against the Vita headers only; never built with VitaSDK or run on a Vita, so nobody has looked at the result on the real screen.**

- `vita/common/zgui.h` is included right after `<vita2d.h>` in 13 apps. It routes every `vita2d_pgf_draw_text`, `_textf`, `text_width` and `text_height` call through one place, which (1) scales the text and (2) draws a 1-pixel dark shadow so it stays readable on the coloured panels. It also has helpers (card, header, footer, meter, tab) used by the new TEXGEN screens.
- **Text size**: default 1.25 times the old size. Change it without rebuilding: create `ux0:data/zerog/ui.txt` with one line, `textscale 1.0` (the old size) up to `textscale 1.8`. Allowed 0.8 to 1.8; anything else gives 1.25.
- Palette: body text and dim text are lighter than before (`include/zerog/palette.h`), for contrast.
- Risk: screens laid out at the old size can now overlap neighbouring text, most likely in the dense apps (KIT BUILDER, PERF, SUMMER, TIDY). Turn `textscale` down until it reads cleanly, and send me a photo of any overlap; the fix is then per screen.
- Redesigned with the new look so far: TEXGEN (main screen and TUNE). The other apps keep their layouts but get the bigger, shadowed text and brighter palette.

## Input
Ten apps (CC REMOTE, KIT BUILDER, PLAYER, SPEED, TEXGEN, DOCTOR, PLUGINS, PERF, TIDY, SUMMER) already use the shared `vitanav.h` scheme: L/R or a tap on a touch-pad edge = previous/next page, tap in the middle = toggle, d-pad or sticks scroll, hold L+R (or Select+Start where Circle/Triangle are actions) to quit. Not changed on purpose: LAB (it exists to read raw buttons), SPACE (the sticks and triggers are the flight controls) and SETUP (it edits config.txt; an accidental touch tap should not confirm anything).
