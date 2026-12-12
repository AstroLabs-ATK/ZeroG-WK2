# ZERO-G TEXGEN (texture generator)

**Status: written and tested on the PC only (the new `TG*` checks). The Vita app has been syntax-checked against the Vita headers with a host compiler. It has not been built by the VitaSDK or run on a Vita, and nothing has been judged by ear.**

## What it is
Four tracks. Each track has two synth layers (Level, Pitch, Wave, Tone, Reso, Motion, Rate, Drift, Sub, Noise, Spread) and **each layer has its own texture rack** (Wobble, Dropout, NoiseBed, Worn, Vinyl, Stutter),
34 dials in all (`cascade.h`). Dials are linked: turning one moves others, one pass and at most two hops, so it cannot loop. All link weights are first guesses.

- **Vault** (`vault.h`): three dials of 0 to 99. The combination plus a step number gives every random draw, so a result is recalled exactly from its code, for example `37-81-04`.
- **Learner** (`vibes.h`): keep or discard a candidate and each dial's range moves toward or away from it. A width floor (0.12 of the dial) stops it collapsing to one sound.
  It learns what you keep; it does not know what sounds good. The learned ranges are saved in `ux0:data/zerog_texgen/ranges.txt`.
- **Candidates and names** (`batch.h`, `names.h`): five at a time, each with a galactic name (576 combinations, no repeats until all are used).
- **Mixer** (`layer.h`): tracks sum with gain, pan and mute. The layer cost (2 % of a core at 444 MHz) is an ESTIMATE; the texture costs come from your B5 run.
  If the audio thread is slow three blocks in a row, the app drops a track and says so on screen.
- **Photo and planets** (`planets.h`): optional `ux0:data/zerog_texgen/seed.jpg` leans the first candidates toward the picture (strength 0.4), sets the vault from a tolerant hash of the picture,
  and draws the four heaviest planets of its world as the tracks. The tolerant hash usually survives a 1 % change but can flip near a step edge.
  Aiming at a planet by moving the Vita is not in this version; L/R pick the track.

## Controls
L/R track, up/down candidate, Cross audition, Square keep (also saved as a file in `ux0:data/zerog_texgen/kept/`), Start discard, Triangle new batch, Circle mute,
left/right turn the vault dial (Select + left/right picks the dial), Select + Cross restore the track's previous sound, Select + Start for 1 s quits.

## Safety
The master level is soft-clipped and held near -9 dBFS peak. Start with the headphone volume low. It is unsafe homebrew (it writes to `ux0:data/`).

## Not done
Per-layer looper and chop, granular engine, reverb, a real tape stage and the better resampler (the cubic one is weak at high frequencies; the generator does not use it yet),
motion-sensor aiming, live camera. The load for four full tracks has not been measured on a Vita: run an M1-style test before trusting it.

## Update: one sound at a time, and all tracks play
- **No batches.** Cross = next random sound (it plays on the selected track straight away), Square = previous sound (history of up to 200), Triangle = keep (teaches the learner, saves to `kept/`, and is the sound "near" can stay close to), Start = dislike (teaches the learner, drops it, moves on), Circle = mute track, L/R track, left/right vault dial (Select picks the dial), Select + Square restores the track's previous sound.
- **Style.** Select + Triangle cycles: *learned* (default, ranges from what you kept and discarded), *near this sound* (a window around the sound on the selected track; up/down makes it tighter or looser), *free* (the whole of every dial).
- **Fix: tracks 2-4 were silenced.** The app limited playback to the tracks that fit a 55 % CPU budget computed from my unmeasured cost estimate; a random 4-track set estimates at about 118 % of a core, so it usually allowed one track. That estimate no longer decides. Every track with a sound plays, and the audio thread drops a track only if blocks really run late (3 in a row over 85 % of the deadline). The screen now says "Playing N of M tracks" and shows TRACK DROPPED when the real timing check drops one. PC tests LY1-LY3 and ST1-ST12. Not run on a Vita: if it starts dropping tracks there, that is real overload and the numbers on that line are the first measurement of layer cost.

## Update: solo, and you choose what gets dropped
- **Select + Circle** solos the selected track (only soloed tracks are heard; several can be soloed). **Select + Cross** drops the selected track for good, and again brings it back. Circle alone is still mute.
- If the audio thread measures the CPU running short (3 blocks in a row over 85 % of the deadline) it **warns on screen** and suspends the most expensive audible track *temporarily* (shown red, "SUSPENDED (CPU)") so the sound does not glitch while you decide. It never drops anything for good. Any change you make (a solo, a drop, a new sound) lifts the suspension; if it is still too slow it comes back within 3 blocks.
- Workflow: solo each track in turn to hear what it adds, then drop the one you can live without. A soloed set costs less CPU, so soloing is also the quickest way to check whether a track is the problem.
- PC-tested (SO1-SO6): who is audible, which track is suspended, that a lone track is never suspended. Not run on a Vita.

## Update: per-layer texture racks, bypass switches and the TUNE page
**Status: PC-tested (TL1-TL11 and the older TG/LY/ST/SO checks). The Vita app is syntax-checked with a host compiler only; not built with VitaSDK, not run on a Vita, nothing judged by ear.**

- **A texture rack per layer** (was one rack on the sum of both layers). Each layer has its own six amounts, so layer A can be dusty and wobbly while layer B stays clean. Sounds made before this change load, but a vault code now draws a different sound than it did (34 dials are drawn instead of 28).
- **The cascade is per layer.** Each layer's Motion drives that layer's Wobble, Noise drives its NoiseBed, Drift its Worn, its Vinyl darkens its Tone, its Stutter nudges its Rate. The synth-dial links that only layer A had (Tone->Reso, Noise->Tone, ...) now exist for layer B too. The cross-layer Level and Pitch links are unchanged. Still one pass, two hops, nothing moves twice.
- **Signal order inside a rack is fixed** (no reordering): Stutter, Wobble, Worn, Dropout, Vinyl, NoiseBed. Pitch and time effects act on the sound first, the medium's wear after them, and the additive noise last so it is not itself wobbled or filtered. Both layers' Wobble delay the same 4 ms, so the layers stay time-aligned whatever is switched on.
- **Bypass switches** (they keep the dial values): each texture module, each layer's whole DSP rack, and each layer. Switching fades in 12 ms (no click) and, once settled, a bypassed module passes the signal bit-exactly (tested) and costs no CPU. The cost estimate counts only modules that are really processing; a layer that is off costs nothing.
- **TUNE page** (tap the middle of the front or back touch pad, or Select + Up; again to leave): two columns, layer A and layer B, each with Layer on/off, DSP on/bypass, the 11 synth dials and the 6 texture modules. Up/down or a stick picks the row, left/right or the left stick sets the value (hold Circle for big steps), the cascade moves the linked dials and the note line names the ones that moved (they flash on the page). Cross bypasses or re-enables a module, rack or layer, Square resets a dial to its default (cascading), Triangle switches between layer A and B, L/R still pick the track. Start keeps the tuned sound (saved in `kept/`, teaches the learner).
- **Controls changed outside TUNE:** Circle is now *dislike* (it was mute) and Start is *mute* (it was dislike); both are still easy to reach. L/R and a tap on the left/right edge of either touch pad pick the track. The sticks set how wide "near" is. Quit is still hold Select + Start for 1 s (Circle and Triangle are both actions here, so they are not a quit combo in this app).
- **Old files:** `ranges.txt` and `kept/*.txt` from the 28-dial version still load (the six texture values are copied to both layers).
- **Cost:** two racks per track doubles the rack base (2.2 % per rack at 444 MHz, measured by B5) for a track with both layers on. Four tracks of two layers is 8 racks. This has not been measured on a Vita; the audio-thread governor still suspends the most expensive track if blocks run late.

## Update: one track
The app now handles a single generated track: two synth layers and every texture effect (per-layer racks, bypasses, TUNE page). The four-track mixer still exists in the core (tests use it) but the app only runs track 1, so the CPU estimate is two racks, not eight. L/R and edge taps therefore do nothing in TEXGEN. Syntax-checked only; not built with VitaSDK or run on a Vita.


## Update: engines, key and tempo, every setting by hand (new)
Status: PC-tested logic (tests TE1-TE9 in `make test`); the screen is syntax-checked against the Vita headers only. **Never built with VitaSDK, never run on a Vita. Nothing here was judged by ear.** The CPU costs are estimates.

**Four engines per layer** (the layer's Pitch, Wave, Tone... dials mean something in each): Osc (the old oscillator), Cloud (24 grains from a sine/noise source, pitched from the key), Bells (8 FM voices walking up or down the scale), Drone (up to 7 voices on a chord through vowel formants). The generator picks engines at random for new sounds; you can lock either layer to one engine (TUNE > SOUND > Engine lock). Changing engine fades the old one out and the new one in over 12 ms.
**Key and tempo**: TUNE > MUSIC sets key, scale (Major, Minor, Dorian, Phrygian, Minor pent, Major pent, Whole tone, Chromatic) and BPM (50-220). *Snap* moves each layer's Pitch dial to the nearest note of the key. *Sync* turns the Rate dial into note lengths of the BPM. Cloud grains, Bells notes and Drone chords always land on notes of the key. Echo always follows the BPM.
**Echo and Space** (additive, after each layer's texture rack): Echo = tempo-locked delay (time 1/16..1/2, feedback to 0.95, damping, ping-pong, tape wobble). Space = reverb (Room, Hall, Plate, Cave; size, decay 0.3-12 s, damping, pre-delay). Both are off while their Mix is 0.
**Every texture setting**: Wobble wow/flutter depth, Dropout rate/depth, NoiseBed type/mode/level trim, Worn corner, Vinyl speed/crackle, Stutter size/rate. The defaults leave the old sound unchanged (bit-exact).

TUNE screen: L/R changes tab (SOUND, TEXTURE, ECHO, SPACE, MUSIC), Up/Down row, Left/Right value (hold Circle for big steps), Cross = on/bypass, Square = reset the row, Triangle = layer A/B, Start = keep. The right-hand panel says what the selected row does.
Saved sounds (`kept/*.txt`) store engines, key, BPM and every detail. Files from before this update still load with defaults.
**Things that changed for you**: vault codes made before this update give different sounds (the generator now also draws engines); details are manual only (the learner does not tune them).
Memory: the mixer is prepared for one track in this app.

## Style compass controls (2026-12-12; supersedes the Circle/Select lines above)

- **L/R** (or an edge tap) steps the compass through every style in the book, one stop each (numbered dots), up to all 8. With no styles yet it turns the needle 45 degrees and leans the learned ranges that way.
- **Variety**: with a style selected, each new sound gets its own ranges somewhere in the overlap between that style and its nearest neighbour, widened by the variety amount, plus a small random lean. Up/down sets variety (0-100%, default 50%); the soft halo around the selected dot shows it. 0% stays close to the style.
- **Circle** drops the style the compass is set on; press it again within 1.25 s to confirm (the dot turns red while armed). The keep files in `kept/` are not deleted.
- **SELECT + Circle** skips the current sound and teaches the learner to avoid sounds like it (this was Circle alone). Solo is gone (there is one track).
- Holding SELECT swaps the footer to the SELECT combos. Unverified on a Vita: written and checked on a PC only.
