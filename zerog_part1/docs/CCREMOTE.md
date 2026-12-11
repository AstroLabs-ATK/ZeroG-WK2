# ZERO-G CC REMOTE

The Vita as a MIDI controller for the MPC: 25 mixer strips from **Template V4** (tracks, submixes, returns, outputs) x 7 functions (Volume, Pan, Mute, Send 1-4), plus MMC transport. Send-only: the MPC cannot send its state back.

**Status: nothing here has run on a Vita or an MPC.** The control logic, the address map and the USB encoder patch are tested on a PC (`make test`, `make test-usbtx`).

## What you need
1. The VPK `zerog_ccremote.vpk` (CI job `ccremote`, artifact `zerog_ccremote`). It bundles the USB client module.
2. The **patched** kernel plugin `psvita_usb_audio_midi.skprx` from the same artifact. The stock plugin from upstream only sends clock/start/stop and *filters CC, notes and SysEx*; the patch (`vita/usb/patches/apply_tx_patch.py`, 2 helper functions in `midi_core.c`, MIT upstream) lets those through. Install like the stock one: copy to `ur0:tai/`, line under `*KERNEL` in `ur0:tai/config.txt` (replace the stock line, never both), reboot. The app shows a red warning if MIDI is being filtered (stock plugin).
3. A USB cable from the Vita (micro-B) to a USB-A **host** port of the MPC. The app takes over USB (MTP file transfer is off while it runs).
4. On the MPC: Menu > MIDI / Sync, enable the Vita as an input with *Global, Control and Track* on.

## Addresses (docs/CCREMOTE_MAP_V4.md has the full table)
* The 22 MIDI Learn mappings already in Template V4 are used **as they are** (channel 1), so those controls work without learning again.
* Everything else is new: channel 2 + function (Volume 2, Pan 3, Mute 4, Send 1-4 on 5-8), CC from one pool 16-63 (skipping 32 and 38), one per strip.
* Learn a new control once on the MPC: MIDI Learn, tap the on-screen control, move the matching fader on the Vita. Mappings are saved in the project, so save them into the template.
* Regenerate after changing the template: `python3 -I tools/gen_ccmap.py Template_V4.xpj --header include/zerog/ccmap_v4.h --doc docs/CCREMOTE_MAP_V4.md`. The app is rebuilt from that header.

## Controls
Touch a page tab (VOLUME, PAN, MUTE, SEND 1-4) or L/R. Drag a fader with a finger (several at once). D-pad left/right pick a strip, up/down or the left stick adjust, Circle resets (90 = 0 dB, pan centre), Cross mutes. Start = MMC play, Select = stop, Square = pause, touch REC for record. SEND ALL repeats every value (use it after MIDI Learn or a cable change). Hold Triangle+Start+Select for 1 s to quit.

## Config (`ux0:data/zerog_ccremote/config.txt`, written on first run)
`mute_pulse=0` (1 = every mute press is 127 then 0, for MPC mappings set to toggle on press), `legacy=1` (0 = ignore the template's mappings, use the new scheme everywhere), `mmc_device=127`.

## Not verified
Whether the MPC's MIDI Learn accepts every one of these controls (mixer volume/pan/mute/send are documented; insert-plugin parameters were not confirmed), whether Mute wants latch or pulse, USB behaviour on a real MPC, latency, and the patched kernel plugin on hardware.
