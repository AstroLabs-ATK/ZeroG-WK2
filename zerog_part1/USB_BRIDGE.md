# ZERO-G USB bridge (Vita as a USB audio device)

**State: written, PC-tested against a fake backend, syntax-checked against stub headers. NOT built with VitaSDK. NEVER run on a Vita.**
Everything marked *unverified* below can only be settled on hardware.

## What it does
A switch in ZERO-G FX settings (row "USB bridge") makes the in-game audio hook (`zgfx_audio.suprx`) copy a game's final stereo output to a USB host
and mix the host's stereo audio into the game, for any program that plays audio through a MAIN port. It is independent of the effects switch.
The Vita is the USB **device** (it plugs into a computer or an MPC Live 3 as a USB audio + MIDI interface); the Vita cannot be the host.

## Parts
| Part | Where | Role |
|------|-------|------|
| Upstream psvita-usb-audio-midi v0.2 (MIT, Intermynd Instruments); the vendored copy is unmodified, the 44.1 kHz option is a patch applied to a build-time copy | `vita/usb/upstream/`, `vita/usb/patches/0001-rate-44100.patch` | kernel module `psvita_usb_audio_midi.skprx` (UAC1 device: 10-ch S16 at 44.1 kHz (default build) or 48 kHz in to host, stereo from host, MIDI clock/transport) and client module |
| TeeOut / InjectIn | `include/zerog/usbtee.h` | lock-free rings between the game's audio thread and the worker |
| Bridge state machine | `vita/usb/bridge/zgusb_bridge.h` | idle / load / acquire / active / back-off / failed; pumps the rings; releases USB after 1.5 s without audio |
| Vita backend + worker thread | `vita/usb/bridge/zgusb_backend_vita.cpp` | thin calls into the upstream client API; 3 ms worker loop |
| PortMux hooks | `vita/fx/audio/portmux.h` | `usbTee` (after FX), then `usbMix` (host audio added after the tee, so it is never sent back); one MAIN port owns the bridge |
| Switch | `fx::Params::usb`, row `R_USB` | saved with the FX settings; presets never change it |

## Flow
game -> (FX if on) -> tee to USB ring -> + host audio -> real `sceAudioOutOutput`. The game's own buffer is never written; a private scratch copy is used.
Nothing is loaded and MTP is not touched until the switch is on **and** the game is playing; after 1.5 s of silence the lease is released and MTP comes back.

## 44.1 kHz mode (added 2026-12-11)
`build_upstream.sh` applies `0001-rate-44100.patch` to a copy of upstream and builds it with `PSVITA_USB_AUDIO_RATE_44100`. What changes: both stream descriptors say 44100 Hz;
IN max packet 900 B (45 frames x 10 ch); each 8 ms request carries 352 or 353 frames (a 0.1-frame phase accumulator keeps the long-run rate exact; it is rolled back with the ring when a submit fails);
the diagnostics accept those request sizes. ZERO-G side: game audio (always 48 kHz) goes through the 48->44.1 polyphase resampler before it is written, host audio is converted 44.1->48 before it is mixed in.
Without the flag the patched code is identical to upstream. Tested: upstream's own host tests pass at both rates (also under ASan/UBSan) with new checks for the 44.1 packet arithmetic and rollback; ZERO-G's bridge tests check frame counts, no loss at the 512-frame write limit, and that a 1 kHz tone stays 1 kHz.
**Not tested: any of it on a Vita or an MPC.** The riskiest part: SceUdcd splits a request at the max packet size, so each request ends in a short packet (upstream's 48 kHz design avoided short tails on purpose, and says why in its tests).
Whether SceUdcd and the host tolerate that is only learnable on hardware. The bridge writes `ux0:data/zerog/usb_status.txt` about every 2 s while it is active (its own state plus the kernel module's `shortCompletions`, `lateCompletions`, underruns, rearm delay); the Test Suite report includes it. (Upstream's `diagnostic.txt` only exists if you run upstream's own scope app, which is not part of this build.)
A "descriptor says 44.1 but the data is 48 kHz" trick was rejected: the host would be fed 8.8 % more samples than it consumes.
Host audio coming in is not clock-corrected against the Vita's 48 kHz clock; after a long session the 8192-frame ring can slowly over/underrun (counted in the inject underrun counter).

## Limits (known, from the upstream design)
- The USB rate is fixed when the kernel module is built (descriptors are constants): **44.1 kHz by default** (what an MPC expects), 48 kHz with `ZGUSB_RATE=48000`. It is not a runtime switch.
- Vita-to-host latency about 128 ms (upstream primes 6144 frames). Fine for recording, poor for monitoring.
- MIDI is clock/transport only (upstream). No note data.
- Only MAIN ports at 48 kHz stereo, 64..1024 frames. BGM ports and games using other rates/formats are not bridged.
- Microphone/voice ports are not bridged.
- Must not run with vitastick, vita-udcd-uvc or VitaShell's USB mode (upstream says so).
- Taking the lease replaces MTP/USB mass storage while active.

## Which hosts can work
| Device | Result |
|--------|--------|
| Computer (Windows/macOS/Linux) | expected to work (UAC1 class-compliant, 48 kHz) - unverified |
| MPC Live 3 | **unverified.** MPC standalone wants class-compliant devices at 44.1 kHz / 128 samples per Akai's documentation for other MPCs; the 44.1 kHz build now matches the rate, but the 128 ms latency, the 10-channel interface and the short-tail packets are all untested against it |
| SP-404MK2, M-VAVE FM-1 | **not reachable.** Both are USB *devices*; two devices cannot talk to each other, and the Vita cannot act as a host without the external 5 V arrangement that was ruled out |

## Unverified on hardware (what to look for first)
1. Can `sceKernelLoadStartModule("ur0:tai/psvita_usb_audio_midi_client.suprx")` run inside a retail game process? If not, `zgusb` goes to Failed (state shown in the log) and the game is unaffected.
2. Do the plugin's weak-linked client imports bind after that late load?
3. How games react to MTP disappearing while the bridge is active.
4. Whether the host sees the interface and at what rate.

## Building
`build_all.sh` (or `build_docker.sh` / `.bat`) builds upstream first, then `zgfx_audio` with `-DZGUSB_UPSTREAM_DIR/-DZGUSB_UPSTREAM_BUILD`. Without those variables `zgfx_audio` is built without USB.
See `BUILD.md`. Licensing: `NOTICE.md`.
