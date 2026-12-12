# ZERO-G controls (the shared scheme)

**Status: the logic (`include/zerog/nav.h`) is PC-tested (NV1-NV6). The Vita glue (`vita/common/vitanav.h`) and the apps are syntax-checked with a host compiler only. Never built with VitaSDK, never run on a Vita.**

Select and Start are hard to press, so the apps no longer need them for anything common. The shared scheme (`zerog/nav.h`):

| Input | Does |
|---|---|
| **L / R** | previous / next page, or whatever the app steps through (track, list, tab) |
| **Tap the left / right edge** of the front or back touch pad (outer 22 % of the width) | the same as L / R |
| **Tap the middle** of a pad | an app-specific toggle (play/pause, TUNE page, browser/pads) |
| **d-pad up/down** | scroll, repeating and speeding up the longer it is held |
| **Left or right stick, up/down** | scroll, faster the further you push (2 to 24 rows a second, 20 % dead zone) |
| **d-pad left/right, left stick sideways** | change a value (the stick tops out at 10 steps a second) |
| **Quit** | hold L + R for 1 s (every app that has it), or Circle + Triangle, or Select + Start (all still work except where an app turns one off) |

A tap is a touch shorter than 0.35 s that moves less than 5 % of the pad, so a long touch, a grip on the back pad or a swipe does nothing. Apps whose own interface is on the front touch panel (CC REMOTE, KIT BUILDER) take taps from the back pad only.

## Per app
| App | Page / option | Scrolling | Other |
|---|---|---|---|
| SUMMER | L/R, edge taps = page | d-pad, sticks | Start or middle tap = preview play/pause; Circle on the stem list = record; new Mixer page |
| TEXGEN | L/R, edge taps = step the compass through your styles | d-pad, sticks (variety around the style, or near width) | middle tap = TUNE page; Circle (twice) drops the selected style; SELECT + Circle skips a sound; Start mute |
| CC REMOTE | L/R, back-pad edge taps = page | its own stick nudge | back-pad middle tap = MMC play/stop (what was last sent); hold L+R quits |
| KIT BUILDER | L/R, back-pad edge taps = target pad / move pad | d-pad, sticks | tap SAVE KIT on screen; back-pad middle tap = browser/pads; hold L+R quits |
| PLAYER | L/R, edge taps = previous/next track (lists: next/previous list) | d-pad, sticks | middle tap = play/pause or open Now Playing; hold Circle quits as before |
| SYSTEM > PLUGINS | L/R, edge taps, d-pad left/right = tab | d-pad, sticks | the hold-to-apply / hold-to-delete safety holds are unchanged on purpose |
| SYSTEM > DOCTOR, TIDY, SPEED, PERF | L/R, edge taps = page up/down the list | d-pad, sticks | unchanged otherwise |

## Not changed, and why
- **LAB** is the button and touch tester: its Select + left/right paging exists so L, R and both touch pads stay free to be tested.
- **SPACE** is a flight app: L/R fly up and down and the touch panel looks around.
- **SYSTEM** menu: up/down, Cross opens a tool, hold Circle 1 s quits; a tool's own quit returns to the menu. **Setup** (inside SYSTEM) is a one-shot installer menu.
- Safety holds (apply to the memory card, delete a profile) deliberately stay hard to do by accident.
