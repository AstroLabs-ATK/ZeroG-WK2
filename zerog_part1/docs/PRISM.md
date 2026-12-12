# ZERO-G PRISM CONSOLE (PS Vita app, vita/prism)

A four-slot effect console for a loop or a stem. The Vita has no line input, so it processes **WAV files** (or a built-in demo loop); it is not a live pedal.
Original design, no code or artwork from any commercial product.

## Status (honest)
- Engine `include/zerog/prism.h`: compiles, 26 checks in `tests/test_prism.cpp` pass on a PC. **Measured:** structure, bit-exact settled-off, block-size independence, preset round-trip, gesture record/playback.
- App `vita/prism/main.cpp`: only syntax-checked against the Vita headers with a host compiler. **Never built with the VitaSDK, never run on a Vita.** Expect a first-CI-run fix or two.
- CPU cost on the Vita: **not measured**; the screen shows a live load number. Nothing here was judged by ear. Start with low headphone volume (output is soft-limited at about -4 dBFS).
- The audio thread takes a short lock every 256 frames (screen holds it for microseconds). This bends the no-locks rule on purpose.

## Modules (each in one slot at a time; Amount + Tone knobs)
Chorus, Tremolo, Phaser, Filter, Drive, Crush, Wobble, Dropout, Worn, Vinyl, Stutter, Hiss, Echo, Space. Slots run in series, 1 to 4. A module is active when Amount > 0.02. Switching or bypassing crossfades in 12 ms; settled-off is bit-exact.

## Gesture loops
Two lanes. Square records an Amount move, Triangle a Tone move: one trip round the loop (1/2/4/8 bars, 16 points per beat), then it plays back. Circle clears the slot's lanes. Changing loop length clears lanes. Lanes follow a module when you move its slot.

## Controls
| | |
|---|---|
| L / R, or tap a pad edge | page: RACK / SOURCE / PRESETS |
| Left / Right | choose slot |
| Up / Down | change module in slot |
| Left stick Y / X | Amount / Tone |
| Right stick Y | BPM |
| Cross | bypass slot |
| Start | play / stop |
| Select + Left/Right | move slot in the chain |
| Select + Up/Down | BPM (hold Circle for 10) |
| Select + Triangle | tempo sync on/off |
| Select + Square | loop length |
| Select + Cross | bounce to 24-bit WAV (source + 4 s tail) |
| Hold Select + Start 1 s | quit |

SOURCE page: Cross loads a WAV from `ux0:data/zerog_prism/in/` (mono/stereo, any rate, cut at 60 s, resampled to 48 kHz). PRESETS page: 10 factory presets (marked `*`), Cross loads, Triangle saves as `Prism NN` to `ux0:data/zerog_prism/presets/`. Bounces go to `ux0:data/zerog_prism/out/`.

## Build
CI job `prism` in `.github/workflows/vita.yml` builds `zerog_prism.vpk` (title ID ZEROGPRM1). Install only when you decide to.

## Next
MPC version "Prism Console" (AstroLabs, effect) comes after this builds and runs.


## Per-slot Mix and Detail A/B, Width (engine 1.1)
Each slot also has `mix` (wet share), and two module-specific detail knobs `a` and `b`; the console has `width` (0 mono, 1 unchanged, 2 wide).
Defaults (mix 1, a 0.5, b 0.5, width 1) reproduce the earlier sound bit-for-bit (checked against the previous engine for all 14 modules, sync on and off).
Presets write `xslot` / `width` lines only when a value differs, so old preset text still loads and new text without extras is identical to the old format.
The Vita app does not expose these controls yet (tests PR27..PR36 cover them in the engine). Meaning per module is in plugins/Prism Console/README.md (MPC plugin).
