# ZERO-G KIT BUILDER

Browse WAV one-shots on the Vita, audition them (also several at once), lay out a 16-pad drum kit, and save it as a folder you can load on an MPC or SP-404.

**Status: nothing here has run on a Vita.** Listing, naming, category guessing, WAV decoding/resampling for audition, the pad mixer and the save plan are tested on a PC (`make test`).

## Saved layout (`ux0:data/zerog_kits/Kit 001/`)
* `Kick/ Snare/ Clap/ Closed Hat/ Open Hat/ Tom/ Rim/ Perc/ Cymbal/ Shaker/ 808 Bass/ FX/` - all created, even when empty. Files are named `<pad number>_<original name>.wav`.
* `_PADS/` - the same files flat, in pad order 01-16, for loading a whole bank in one go.
* `kit.txt` - the manifest (pad -> category -> source file). Open the folder in the app and press X on `kit.txt` to reload the kit and keep working.
* Files are **exact copies** (no resampling, no re-encoding). A kit is never overwritten: every save makes the next free "Kit NNN" (rename folders with VitaShell).

## Controls
Browser: Up/Down pick (Left/Right jump 10), X plays a file or opens a folder, Circle goes up, Triangle puts the file on the selected pad and moves to the next empty one, Square puts it on a free pad of its guessed category (from the file name: kick, snare, hat, open, clap, rim, tom, crash, shaker, perc, 808, fx...). Tap a row to play it, tap a pad to play it. Select switches to the pads: D-pad moves, X plays, Square clears, Triangle changes the pad's category, L/R move the sample to the neighbouring pad. Start saves. Hold Triangle+Start+Select for 1 s to quit.

## Limits
* Audition keeps at most 6 s per sample, converted to 48 kHz (only for listening); files over 32 MB are refused. WAV 16/24/32-bit PCM and 32-bit float, mono or stereo (the repo's WAV reader). Not RF64.
* Output has headroom (x0.7) and clamps at full scale; a CLIP flag shows when layered pads exceed it.
* Not done yet: renaming a kit on the Vita, MP3/FLAC, pattern lengths other than one bar of 16 steps.

## Looper (new): hear the kit as a groove and swap sounds while it plays
**Status: the sequencer core (`include/zerog/looper.h`) is PC-tested (LP1-LP9, 28 checks: sample-exact steps, no drift over 100 bars, swing, block-size independence, choke, mute/solo, recording, file round trip). The screen, touch handling and audio-thread hookup are syntax-checked with a host compiler only; never built with VitaSDK, never run on a Vita.**

* One bar, 16 steps (16ths), 50-220 BPM, swing 0-33 % of a step. Each step per pad is off / soft / medium / accent. A step fires on its exact sample, so the groove does not wobble with the audio block size.
* **Swap sounds live:** with the loop running, pick any file in the browser and press Triangle (or Square for auto-category): the pad takes the new sound on its next hit, the pattern stays. Changing a pad's category, moving it (L/R on the pads) or clearing it keeps the pattern in step (moving carries the pattern with the sound).
* Closed and open hats choke each other (a closed hat cuts a ringing open hat). Everything else rings out.
* **Looper focus** (back-pad middle tap or Select cycles browser > pads > looper): L/R or Up/Down (or a stick) pick the pad, Left/Right (or the left stick) move the step cursor, X cycles the step off > medium > accent > soft, Triangle plays/stops, Square mutes the pad, Circle solos it.
* **Front touch:** tap a step cell to cycle it; PLAY/STOP, REC (taps on pads or X on a pad are recorded to the nearest step while the loop runs), STARTER (a pattern built from the pad categories; each tap makes a different variation) and CLEAR buttons; drag the tempo and swing bars.
* **Save:** SAVE KIT also writes `pattern.txt` into the kit folder (if the pattern has any hits); opening `kit.txt` loads it back. The WAV copies are still exact and no existing kit is overwritten.
* Per-pad gain exists in the pattern file (0-1.5, default 1.0) but has no screen control yet; it only affects playback.
* Not measured: CPU of the looper on a Vita (it only adds a step check per audio block, the mixing cost is unchanged), and how the touch bars feel.

## Handheld extras (new)
**Status: the logic (`include/zerog/kitextras.h`) is PC-tested (KX1-KX5, 26 checks). The screen, the Vita motion/power calls and the touch buttons are syntax-checked only; never built with VitaSDK or run on a Vita. Motion units are UNVERIFIED: the shake detector only uses the ratio to the gravity it measures at rest.**
* **One pattern, by design:** this is a kit builder, not a sequencer. The looper stays one bar of 16 steps; there are no pattern banks.
* **Session autosave:** the kit (pad files, categories) and the pattern are written to `ux0:data/zerog_kits/_session.txt` every 2 s when something changed, and on exit. Next launch restores it, so a closed app, a flat battery or a crash costs at most 2 s of work. Saving a kit still makes the real, numbered folder.
* **Shake to pick:** shake the Vita and a random .wav from the folder you are browsing lands on the current pad (a file whose name guesses the pad's category is preferred).
* **FILL:** one tap fills every free pad from the folder you are in, matching file names to pad categories first (kick to a kick pad, snare to a snare pad ...), then the rest in order. Pads that already hold a sample are never touched.
* **UNDO:** steps back the last 16 changes (assign, clear, swap, FILL). It reloads the earlier file, so it needs that file to still exist.
* **Sample check:** each pad shows a warning when its sample clips (CLIPS), is very quiet, is silent, has a DC offset, starts late (more than 25 ms of silence before the hit, which feels laggy on a pad) or is over 4 s. The browser shows the same check for the file you are auditioning. A pad with a warning gets an orange `!`.
* **Pad level** (bar under swing): 0-150 % per pad, playback only; saved files are never changed.
* **Battery and sleep:** the header shows battery %; at 20 % and 8 % a message tells you to save. While the looper runs the Vita is kept from auto-suspending.
* Not done: renaming a kit on the Vita (needs the system keyboard dialog), pitch/tune per pad, trimming or fading a sample (every saved file is an exact copy by design), MP3/FLAC.
