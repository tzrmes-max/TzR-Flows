# Changelog

LOOP.Y Flow turns DnBOX 0.0.26 into a MIDI controller for Loopy Pro on the M-VAVE SMK-37. This log keeps every version: what changed, why, and how it was checked.

## The work at a glance

- **20 versions in 13 days,** from 1.0 on December 12 to 1.0.19 on December 24, 2026, with a second take of the screen version, 1.0.17B, between them. One of them, 1.0.14, was built and then dropped.
- **98 files against DnBOX 0.0.26:** 39 new and 59 changed. The firmware gained 3,137 lines and lost 277. The tests gained 3,914 lines, including 22 new host tests.
- **Every version is checked the same way.** It's applied to a clean copy of DnBOX 0.0.26, the locked settings and the original inputs are verified, and the firmware is compiled for the Elite and the Pro. Then the tests for the parts that changed run, and on most versions the full host suite too, about 450 tests. The suite's only failures are 4 or 5 tests that also fail on the original DnBOX, because of the test environment.
- **Tested on the keyboard before the website.** A new version goes on the website only after it has been tested on the keyboard. The website shows the version in `web/RELEASED`.
- **Tested with Loopy Pro 2.1 and 2.0.5,** in December 2026.
- **Built alongside the firmware:** the web installer, the website, and a simulator that runs the firmware's own code in the browser.
- **A Technical log under each version,** folded: what it was built from, every file and function that changed, the saved test runs, and the packages, with their checksums where they were uploaded.

| Version | In short |
| --- | --- |
| [1.0.21](#1021) | CHORD can follow the scale (FOLLOW), and each USB port shows by its own name in Loopy's mixer. On the website |
| [1.0.20](#1020-alpha-the-screen-version-only) | The screen version's own USB port, LOOP.Y Screen. ALPHA, on the website |
| [1.0.19](#1019) | Clips shown as they are, rows that stay put, and SCALE, CHORD and ARP at a long press. On the website |
| [1.0.18](#1018-in-testing) | The bars stop with Loopy, and SCRNCAST sends far less. Went out in 1.0.19 |
| [1.0.17B](#1017b-in-testing) | The screen version's second take: faster, steadier, and floating inside Loopy. ALPHA, in testing |
| [1.0.17](#1017) | The screen version, ALPHA: the keyboard's screen live in a viewer page |
| [1.0.16](#1016) | Its own USB ID for the public release |
| [1.0.15](#1015) | The keys on channel 11, and dimmer idle pads |
| [1.0.14](#1014-dropped) | Dropped: a third USB port for the keys |
| [1.0.13](#1013) | The wheels in Loopy mode |
| [1.0.12](#1012) | Knob sensitivity, swapped knob banks, and PLAY without a drum |
| [1.0.11](#1011-tested-on-the-keyboard) | Drum pads that feel like drum pads, and drums only. Tested on the keyboard |
| [1.0.10](#1010-tested-on-the-keyboard) | 16 drum pads with their own colours and GM notes, in Loopy mode too. Tested on the keyboard |
| [1.0.9](#109) | MIDI only: no sound engines. The keys panel, MIDI OUT and MIDI MONITOR |
| [1.0.8](#108) | White clips, the loop length, a bar for each bar, chords in the low octave, and the animated flower |
| [1.0.7](#107) | Dimmer idle pads, and recorded hits go out once |
| [1.0.6](#106) | The clock from one port, MIDI from the black keys, and a new drum screen |
| [1.0.5](#105) | The Loopy screen: all 40 clips as rings |
| [1.0.4](#104) | Two USB ports, LOOP.Y Control and LOOP.Y Drums |
| [1.0.3](#103) | Empty pads glow (IDLE PADS) |
| [1.0.2](#102) | The drums silenced in Loopy mode, until 1.0.4 |
| [1.0.1](#101) | CCs for MIDI Learn, and the pads as in DnBOX |
| [1.0](#10) | LOOP.Y Flow: Loopy mode first |

## How it works

- **Loopy Pro sees an APC40 mkII.** On its LOOP.Y Control port the keyboard speaks the APC40 mkII's protocol. Loopy maps the pads to clips by itself, and sends back each clip's colour and state: playing, recording, or waiting to start.
- **Two USB MIDI ports.** LOOP.Y Control carries everything for Loopy: the clip pads, the knobs, the faders and the keys. LOOP.Y Drums carries the drum sequencer and the drum pads, so a drum note never reaches Loopy as a clip press.
- **CCs that are yours to map.** The knobs and faders send CCs that the APC40 mkII doesn't use, on channel 16. Loopy doesn't map them by itself, so nothing changes by surprise: you connect them with MIDI Learn.
- **MIDI only.** The sound engines aren't compiled in. That frees about half of the code space, and the processor only does MIDI. The sequencers still send the same notes at the same times.
- **Loopy keeps time.** Loopy is the clock master, and the keyboard follows it from one port.
- **No Bluetooth support for now: USB and the TRS jack.** Since December 22, the packages on the website come without the Bluetooth controller, the part built from JieLi's files, like DnBOX's own packages. The firmware is the same, and the BLUETOOTH menu shows NO IMAGE. Bluetooth is on the roadmap.

## 1.0.21

**What changed**

- **CHORD can follow the scale: FOLLOW.** A new field on the CHORD page, after STRUM: OFF (the default) or SCALE. With SCALE on, a chord takes its notes from the scale and keeps its size. In B minor, MAJ on E plays E G B, on C# C# E G, and on D D F# A. A 7th chord stays a 7th chord. With SCALE off, or FOLLOW off, the chords are as before.
- **Each port shows by its own name in Loopy's mixer.** The keyboard's USB name is now LOOP.Y (it was LOOP.Y Flow SMK37 ELITE). The ports keep their names: LOOP.Y Control, LOOP.Y Drums and, in the screen version, LOOP.Y Screen.
- **New USB ids.** The MIDI-only packages are 0x3738 (0x3737 before), and the screen version is 0x0005 (0x0004 before). An iPad shows the keyboard as a new device once. In Loopy, pick its ports again: LOOP.Y Control in the Loopy setup step, the clock, and your instruments' MIDI sources.
- **M-Flasher no longer finds the running keyboard.** For its update mode, hold OCT− and OCT+ together for 5 seconds. The update loader keeps its name, and M-Flasher finds it.

**Why**

- On December 29, the owner asked for the chords to stay in the scale when SCALE is on, as an option on the CHORD page, off by default.
- In Loopy's mixer, all three LOOP.Y strips read LOOP.Y FLOW. An iPad names a port with the device's name first, and Loopy shows about the first 11 letters. The owner asked to rename them in all packages, as the firmware isn't released yet.
- An iPad keeps the names it first saw for a USB id, so the new names need new ids.

**How it works**

- FOLLOW is bit 6 of `ck_x1`, saved with the settings. An older project loads OFF. With SCALE on, each next chord note goes as many scale notes up as the chord's own interval spans: a second 1, a third 2, a fourth 3, a fifth 4, a sixth 5, a seventh 6. The SC types build that way already. Inversion and STRUM work as before. The highest note any chord reaches stays 125.
- An iPad names a port "device port", unless the port's name starts with the device's name. With the device named LOOP.Y, each port shows by its own name.
- M-Flasher looks for a model word in the USB name (smk37 and the like). LOOP.Y has none.

**Checked**

- Applied to a clean DnBOX 0.0.26: 101 files. The 98 of 1.0.20, plus `app/x0x.h` (a comment), the new FOLLOW test and the latency test's script. Every file matches the repository.
- A new host test, `ck_follow_test.c`: 17,418,245 checks, 0 failures. It checks the B minor chords, every chord without FOLLOW as before, and every note of every chord with FOLLOW: in the scale and at most 127. It covers the 30 chords, 24 scales, 12 roots, the 12 chord keys, the 7 octaves, NEAR and FILTER, and inversions 0 to 3.
- Host tests of the parts that changed, all PASS:
  - The clip knobs, the chord display (7,050 draws) and the SMC pages: UI 8,238 checks, reachability, clip visibility 4,860, lock 900.
  - The clip latency equivalence, updated for FOLLOW: 20,459,520 key cases and 414,720 arp cases.
  - Held chords, the panic chord (81), the project reset (17), the strum overlap (32), the clip keys, the APC40 map and the USB clear.
  - The USB names, updated for LOOP.Y and the new ids.
- USB descriptors. MIDI only: 2 ports, 133 bytes, id 0x3738. Screen version: 3 ports, 165 bytes, id 0x0005.
- Compiled for the MIDI-only and the screen version, with no errors or warnings.
- Tested by the owner on his keyboard, December 29, 2026. On the website since then, on his OK: the only version there, STABLE for the Elite and the Pro, and SCRNCAST as the ALPHA.

## 1.0.20 ALPHA (the screen version only)

**1.0.20B, its second take (December 29, 2026):** on the owner's iPad, Loopy saw no LOOP.Y Screen. An iPad remembers a USB device by its id with the ports it first had, and 0x3737 had two. The screen version now has an id of its own, 0x0004 (a pid.codes test id, for the ALPHA), so the iPad shows it as a new device with three ports. The MIDI-only packages keep 0x3737. Its version shows as 1.0.20B SC.

**What changed**

- **The screen has a USB port of its own: LOOP.Y Screen.** The screen version (SCRNCAST) now has three ports. The screen goes to the viewer on LOOP.Y Screen, and no longer on LOOP.Y Drums. LOOP.Y Control and LOOP.Y Drums stay as they are.
- **Nothing else on LOOP.Y Screen.** The keyboard takes only the viewer's requests there: its SysEx, and channel 15's CC 103 to 106. The viewer may still ask on LOOP.Y Control.
- **The MIDI-only packages (STABLE) stay 1.0.19.** Nothing in them changed.

**Why**

- On December 29, the owner's MIDI monitor showed a stream of channel-15 messages on LOOP.Y Drums (CC 102, then Poly Aftertouch with random-looking notes and values) while nothing played. It was the screen, sent to a viewer inside Loopy, among the drums. He asked for a separate USB port for the screen.

**How it works**

- The USB descriptor gets a third jack pair on cable 2, named by string 6. It is in the screen version only (`TZR_SCR_PORT`, from `X0X_SEQ_PORT` and `X0X_TZR_SCREEN`). bcdDevice is 3.46 (3.42 before), so a computer reads the new descriptor instead of a cached one.
- `tzr_scr_take()` sends on cable 2. A packet that arrives on cable 2 goes to `tzr_scr_rx()` only. It collects the viewer's SysEx apart from the installer's, so nothing on that port reaches the engine, the clock or the APC40.
- The viewer page picks LOOP.Y Screen first, when it's there. In Loopy, MIDIWeb Player gets LOOP.Y Screen as its MIDI input and output.

**Checked**

- Applied to a clean DnBOX 0.0.26: 98 files, the same list as 1.0.19.
- The USB descriptors, for both versions. MIDI only: 2 ports, 133 bytes, bcdDevice 3.42, as before. Screen version: 3 ports, 165 bytes, bcdDevice 3.46. In both, the lengths, the jacks and the strings match.
- Compiled for the MIDI-only and the screen version, with no errors or warnings.
- Tested by the owner on his keyboard and iPad, December 29, 2026 (1.0.20B): LOOP.Y Screen shows in Loopy, and nothing from the screen reaches LOOP.Y Drums anymore. On the website as the ALPHA package since then, on his OK. STABLE stays 1.0.19.

## 1.0.19

**What changed**

- **Flashing clips no longer flicker.** A clip that Loopy flashes, waiting to start or to stop, shows as a dashed ring that blinks once a beat, on the screen and on the pads. Before, it jumped between its colour and an empty cell about 5 times a second.
- **Recording and recorded clips look as they are.** A clip that records shows as recording: REC in the strip, and the recording ring. A clip with a recording that doesn't play keeps its centre dot.
- **The clip rows stay put when you play high.** A note from the keys between A#6 and G7 goes to Loopy one octave lower, whether it comes from a raised octave, CHORD or the arp. The TRS jack gets every note as played. The ports, the channels and the setup in Loopy are the same.
- **SCALE, CHORD and ARP at a long press.** A long press (0.6 s) turns the mode on or off, without its page, and the screen says so. A short press opens or closes the page, when you let go. Each button is lit while its mode is on.
- **The modes stay on.** SCALE, CHORD, ARP and LATCH stay as they were when you go to the drum machine and come back.
- **PATCH is the way out of every screen.** It closes a SCALE, CHORD or ARP page too. With a GLOBE menu open, it closes the menu first.
- **K8 is RATE on the ARP page.** Turn it for the arp's rate, with no field to pick first.
- **< and > are Loopy's undo and redo** when no page and no menu is open, like PATCH + SEQ REC and PATCH + SEQ PLAY.

**Why**

- In the owner's videos, flashing clips flickered, and a recording clip looked like a red clip that plays. He asked for a stopped clip with a recording to keep its dot.
- Playing the arp with its octaves up moved Loopy's clips down a row, until Loopy or the keyboard restarted. Loopy reads notes 94 to 97 on LOOP.Y Control as the APC40's bank arrows, on any channel.
- The owner asked for a quick way to switch the modes, a light that shows what's on, modes that stay on, one way out of every screen, a knob for the arp's rate, and undo and redo under the arrows.

**How it works**

- A message that repeats a cell's state changes nothing, and a flash's lit and dark phases may be up to 320 ms long. A steady red now means recording, except in a column whose own colour is red, where it still means the clip plays.
- Loopy sends the same darkest shade for an empty slot and for a stopped clip, so the keyboard remembers the clips it saw play or record: until the cell goes dark, Loopy shows a new page, the USB link ends, or a double press on the pad deletes the clip.
- Notes 94 to 103 (the APC40's arrows, SHIFT, TAP TEMPO, NUDGE, SESSION and BANK) from the keys go out 12 lower, note-offs too.
- The three buttons' lights come from the modes, in Loopy mode only. A PATCH press with another button, like undo or redo, closes nothing.
- < sends note 112 and > note 113 on channel 16, as PATCH + SEQ REC and PATCH + SEQ PLAY do. On a page the arrows still step the field, and in a menu they still move in it.

**Checked**

- 28 host tests of the parts that changed: PASS. 5 of them are new or have new checks: the flash, recording and the dot, the fold, a long and a short press, the lights for every mode and button, the modes across the drum machine, PATCH, K8, and the arrows.
- Compiled for the MIDI-only and the screen version: no errors or warnings. Applied to a clean DnBOX 0.0.26: 98 files, none different.
- The simulator, built from 1.0.19, starts and shows 1.0.19.
- On the website since December 24, 2026, on the owner's OK.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from [`5e4529f`](https://github.com/tzrmes-max/TzR-Flows/commit/5e4529f), on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (98 files).
- 5 files of the firmware's source, +194 −31 lines. Tests: 6 files, +489 −7.

**Files**

- `firmware/src/app/main_fm1.c` (+136 −13): `tzr_ck_fold()` in `ck_send()` and `ck_q_run()`. In `ck_controls()`: the long press (`CK_LONG_MS`, `ck_lp_t`, `ck_lp_pend`), the page on release, PATCH (`ck_patch_st`), K8 as `CK_E_RATE` on the ARP page, and < > through `smk_clip_history_button()` (`ck_hist_on`). `smk_ck_stage_on()`. At clip mode exit, `ck.on` and LATCH stay.
- `firmware/src/app/plat_fm1.c` (+9): `plat_leds()` lights SCALE, CHORD and ARP from `smk_ck_stage_on()` in clip mode.
- `firmware/src/app/smk_apc40.h` (+32 −16): a repeated cell state changes nothing, and the flash phases.
- `firmware/src/app/tzr_loopy_screen.h` (+16 −1): recording from steady red, and `TZR_CELL_HAS_CLIP` for the recorded dot.
- `firmware/src/app/tzr_brand.h` (+1 −1): `TZR_VERSION` is `"1.0.19"`.
- `tests/host/smk_clip_knob_test.c` (+259 −1): K13 to K18. `tests/host/tzr_stage_leds_test.py` (new): `plat_leds()` in 320 cases. `tests/host/tzr_loopy_rec_test.c` and `tzr_loopy_screen_test.c`: the flash, recording and the dot. `tests/host/clip_key_project_reset_test.py`: stubs for the TRS jack and the fold.
- `BEHAVIOR.md`: CLP-52, CLP-60, CLP-75 and CLP-76.

**Outside the firmware** (in this repository only)

- `tools/simulator/page_template.html`: the keys and menus lines for 1.0.19.
- `web/requests.html`: 1.0.19 is done on the roadmap. `web/RELEASED`: 1.0.19.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.19-build.sh`, without the Bluetooth controller. Checked after upload: each package's product name, no Bluetooth controller, and the version inside it (`1.0.19`, and `1.0.19 SC` in SCRNCAST).

- `LOOP.Y-Flow-1.0.19-SMK37-Elite-midi-only.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `16a1179b3dc0feaa1d3df940028ae71b9dc6eb1a7c47f01fde6e16012af6a55b`
- `LOOP.Y-Flow-1.0.19-SMK37-Pro-midi-only.fwsc`: SMK-37 Pro_900, 651,730 bytes.<br>SHA-256 `520f3880913d8080570b434a412aae3157cafb28d138086528d0ef733ea2e111`
- `LOOP.Y-Flow-1.0.19-SMK37-Elite-SCRNCAST.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `7ad0fb9638c10c9ada4fc38f57d1cf3de7b33db4c497b9c8b64cefc39a3361bf`

</details>

## 1.0.18 (in testing)

**What changed**

- **The bars stop with Loopy.** On the Loopy screen, the bar strip stands still while Loopy is stopped, even when Loopy goes on sending its clock. Start begins it again from the downbeat, and Continue goes on from where it stopped.
- **SCRNCAST sends far less.** Inside Loopy the screen now takes about 1,400 MIDI messages a second at most, where 1.0.17B could send 20,000. The viewer page asks for a speed: at Normal, about 60 screen messages a second inside Loopy and 250 in the MIDIWeb Browser app. Fast and Light are under ⚙︎.
- SCRNCAST shows its version as 1.0.18 SC.

**Why**

- The bars kept running after Stop in Loopy, which was confusing.
- Inside Loopy the mirror froze after 3 to 4 minutes, and only switching the keyboard off and on brought it back. With many clips playing, the screen changes about 1,000 messages' worth a second, and on channel 15 each message is some 20 MIDI messages, all of them through Loopy and the plugin.

**How it works**

- The keyboard follows MIDI Stop and Continue from the input that holds the clock. Stopped, the strip shows the position where it stopped; Song Position moves it too.
- Only the tiles whose pixels really changed go out. The screens draw whole bands again, the Loopy screen all of it at least once a second.
- The viewer's START asks for one message every N USB batches, of 2,000 a second: 32 inside Loopy and 8 in the app, at Normal. What changed once still goes first, so a knob turn shows within about a tenth of a second, and the animations catch up when they can.
- A viewer that stops acknowledging gets one message every 300 ms, not a whole window, so a slow viewer never falls behind.

**Checked**

- In the simulator: the bars move with Start and the clock, stand still after Stop while the clock goes on, and go on with Continue.
- A new ten-minute host test with a slow viewer inside Loopy (40 messages a second, one ACK in ten lost): never more than 24 messages waiting, and something reached the viewer at least every 2 seconds.
- End to end on the simulator, both ways: every scene pixel for pixel, with no gaps. At Normal, a knob turned while a clip played showed within 64 ms in the app and 99 ms inside Loopy. A whole new screen takes about 3 seconds in the app, and 12 inside Loopy.
- Applied cleanly to DnBOX 0.0.26 (92 files), and compiled for the Elite and the Pro, with and without the screen, with sound and reduced. 41 tests of the parts that changed passed (the Pro package tests need the JieLi tools, and were skipped here).

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from [`10a58b7`](https://github.com/tzrmes-max/TzR-Flows/commit/10a58b7), on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (92 files). The firmware change is [`92e8bea`](https://github.com/tzrmes-max/TzR-Flows/commit/92e8bea). Against 1.0.17B: [`9db39b6...92e8bea`](https://github.com/tzrmes-max/TzR-Flows/compare/9db39b6...92e8bea).
- 13 files of the firmware's source, +165 −48 lines. Outside it, the viewer page and its test: 2 files, +19 −14.

**Files**

- `firmware/src/app/engine.c` (+7 −1): in `midi_in()`, 0xFB (Continue) calls `smk_apc_clock_continue()`, and 0xFC (Stop) calls `smk_apc_clock_stop()` as well.
- `firmware/src/app/main_fm1.c` (+23 −1): `tzr_run` and `tzr_stop_at`, and the new `smk_apc_clock_stop()` and `smk_apc_clock_continue()`. Continue moves the anchor by the time stopped, and Song Position sets `tzr_stop_at` too. The strip draws from `(tzr_run ? tzr_ticks : tzr_stop_at) − tzr_anchor`.
- `firmware/src/app/tzr_brand.h` (+1 −5): `TZR_VERSION` is `"1.0.18"` in both builds (it was 1.0.17, and 1.0.17B with the screen).
- `firmware/src/app/tzr_screen.h` (+55 −36): `tzr_scr_paint()` copies a blit or a fill into the panel's copy row by row (`tzr_scr_put_row()`), and `tzr_scr_mark1()` marks a tile only where a pixel differs. START takes a rate of 1 to 127 (was 1 to 16); without one, 32 on channel 15 and 8 by SysEx. 300 ms with no ACK frees one message (was the whole window of 24).
- `firmware/src/app/ui.c` (+1 −1): a comment only.
- `tests/host/tzr_screen_test.c` (+64 −4): a slow viewer (its own rate, lost ACKs, a queue), and a ten-minute run with it.
- 7 other host tests (+2 each): stubs for the two new clock functions.

**Outside the firmware** (in this repository only)

- `web/loopy_screen.html` (+18 −13): speeds for each way, the canvas at most 1,200 px, and what goes in and out in the stats.
- `tools/simulator/screen_e2e_test.mjs` (+1 −1): expects 1.0.18.

**Screen protocol v2: what changed**

| | 1.0.17B | 1.0.18 |
| --- | --- | --- |
| START's rate | 1 to 16; by default 1 with ACKs, 4 without | 1 to 127; by default 32 on channel 15, 8 by SysEx |
| 300 ms without an ACK | frees the whole window (24) | frees one message |
| A tile goes out again when | anything is drawn on it | a pixel on it changes |

**Measured in the simulator** (many clips playing; 1.0.18 at Normal)

| | 1.0.17B | 1.0.18 |
| --- | --- | --- |
| Screen messages a second | about 960 | 63 inside Loopy, 250 in the app |
| MIDI messages a second inside Loopy | about 20,000 | about 1,400 |
| A knob turn shows in | 68 ms inside Loopy, 21 ms in the app | 99 ms inside Loopy, 64 ms in the app |
| A whole new screen | 0.66 s inside Loopy, 0.36 s in the app | 12 s inside Loopy, 3 s in the app |

**Checks**

- `tzr_screen_test`: PASS. The ten-minute run, at 40 messages a second with one ACK in ten lost: never more than 24 messages waiting, no gaps, and the viewer's copy matched the panel pixel for pixel at the end.
- `screen_e2e_test.mjs`: PASS, both ways. At the fastest rate: 25,841 messages, no gaps, HELLO 1.0.18. At 8 and at 32: every scene pixel for pixel.
- The 41 host tests of the parts that changed: PASS. Six compile checks of the firmware's build variants: no errors or warnings.
- Applied to a clean DnBOX 0.0.26: 92 files, none different. The 20 locked settings and the original inputs: PASS.
- The viewer page in a browser with a simulated keyboard (as an app, as the plugin, and reloaded): live, with no errors.
- On the keyboard: not yet (in testing).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.18-build.sh`. Checked after upload: each package's product name, and the version inside it (`1.0.18`, and `1.0.18 SC` in SCRNCAST).

- `LOOP.Y-Flow-1.0.18-SMK37-Elite-midi-only.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `93de5a55398465dcf2c5c405913a9de35c140ff69f934f1f3b9359f2d12e20bc`
- `LOOP.Y-Flow-1.0.18-SMK37-Pro-midi-only.fwsc`: SMK-37 Pro_900, 651,730 bytes.<br>SHA-256 `95d4f61858169865a2dac561098cf8df3f8caa6625b9f27d11e7a6299304c4f0`
- `LOOP.Y-Flow-1.0.18-SMK37-Elite-SCRNCAST.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `014aa2c29545b7eabc50942c560c8a13c60ee016f88e2ecb15d1352e797b22ac`

On the website since December 22, 2026, without the Bluetooth controller (`tools/add_ctl.py --remove`). The firmware is the same: only the Bluetooth block is empty, and the checksums are new:

- `LOOP.Y-Flow-1.0.18-SMK37-Elite-midi-only.fwsc`: SHA-256 `5727386ff1edec284b7f991c6fa8489be3c2ce5b1c9609bfd2d514f5656cb0cf`
- `LOOP.Y-Flow-1.0.18-SMK37-Pro-midi-only.fwsc`: SHA-256 `601f29ca6e7c705d9f43eace300fe1a2f064b0416021e189996f86f1b02b9259`
- `LOOP.Y-Flow-1.0.18-SMK37-Elite-SCRNCAST.fwsc`: SHA-256 `3ad694eb3dc7cbc6f2eb4d27de337287cea2157245e892d6b4b0d04d45330bdb`

</details>

## 1.0.17B (in testing)

The screen version's second take. Only the screen version changed: the MIDI-only packages stay 1.0.17, and their code is identical.

**What changed**

- **Faster.** The viewer confirms what it gets, so the keyboard sends as fast as the iPad takes it, and never more. 1.0.17's viewer asked for a quarter of the speed by default. The new one asks for full speed.
- **Steadier.** The keyboard keeps sending for 10 seconds after the viewer's last word (it was 4), and a confirmation counts as a word. The viewer looks for the keyboard again by itself when the screen goes quiet, and asks for the whole screen again at most every 5 seconds.
- **Floating inside Loopy Pro.** The viewer page also works in MIDIWeb Player, the AUv3 plugin, as a window over Loopy. iOS doesn't pass SysEx to plugins, so there the screen comes on channel 15.
- The screen version is now called SCRNCAST: its file is `LOOP.Y-Flow-1.0.17B-SMK37-Elite-SCRNCAST.fwsc`. The keyboard shows its version as 1.0.17B SC (SC: screen cast), on the boot screen and in ABOUT, and the viewer as 1.0.17B.

**Why**

- On the keyboard, 1.0.17's screen was slow and lagged behind, and every so often it stopped until everything was reset. And it worked only in the MIDIWeb Browser app, not floating in Loopy.

**How it works**

- **Confirmations.** The viewer confirms the newest message it got, after every 8 messages or 25 ms. The keyboard keeps at most 24 messages unconfirmed. If no confirmation comes for 300 ms, it goes on anyway, so a lost confirmation never stops the screen.
- **Palettes.** A tile with 16 colours or fewer goes as its colours plus a few bits for each pixel, when that's shorter than RLE. Text and icons, with 2 to 4 colours, shrink the most.
- **What changed once goes first.** Each tile has a heat that rises when it changes and cools over time. The coolest changed tile goes first, so a pad you press shows before the bars that move all the time. Every fourth pick goes in turn, so the moving tiles keep up too. Less than 640 bytes wait in line, so what goes out is always fresh.
- **Channel 15, for the plugin.** The viewer asks with CC 103 to 106 on channel 15. The keyboard sends each message as CC 102 with its length, then its bytes two at a time as Poly Aftertouch, on channel 15 of LOOP.Y Drums. The viewer tries SysEx first, and switches to channel 15 when nothing comes.
- **In Loopy:** MIDIWeb Player's MIDI in from LOOP.Y Drums, channel 15 only, and its MIDI out to LOOP.Y Drums. The drum app stays on its own channel, so it never hears the screen.

**Checked**

- The host test, rewritten for this: the viewer's decoder ends with exactly the panel's pixels, by SysEx and on channel 15; at most 24 messages wait unconfirmed; a lost confirmation stops nothing; confirmations keep the screen on, and 11 seconds without a word stop it; a tile that changed once waits at most 33 ms behind 60 that move all the time.
- End to end on the simulator, with the firmware's own screens and the viewer page's own code, both ways: in 8 scenes the viewer showed the keyboard's screen pixel for pixel, with no gaps. The whole screen took 0.36 s by SysEx and 0.66 s on channel 15 (1.0.17: 0.5 to 1 s at the Fast speed). A knob turned while a clip played showed in 21 ms by SysEx and 68 ms on channel 15.
- The MIDI-only code is identical to 1.0.17's, line for line. Applied cleanly to DnBOX 0.0.26 (85 files), and compiled for the Elite and the Pro, with and without the screen, with sound and reduced. 34 tests of the parts that changed passed (the Pro package tests need the JieLi tools, and were skipped here).

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.17B-SC-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (85 files). In the repository: [`d1e371e`](https://github.com/tzrmes-max/TzR-Flows/commit/d1e371e), and [`9db39b6`](https://github.com/tzrmes-max/TzR-Flows/commit/9db39b6) for the name SCRNCAST and SC on the screen ([`8d5c24e...9db39b6`](https://github.com/tzrmes-max/TzR-Flows/compare/8d5c24e...9db39b6)).
- Against 1.0.17: 6 files, +427 −122 lines, in the firmware's source.

**Files**

- `firmware/src/app/tzr_brand.h` (+13): `TZR_VERSION` `"1.0.17B"` in the screen build (`"1.0.17"` in the others), and the new `TZR_VERSION_SHOWN`, which adds `SC` in the screen build.
- `firmware/src/app/tzr_screen.h` (+223 −65): new `tzr_scr_tile_fb()`, `tzr_scr_rle()`, `tzr_scr_colours()`, `tzr_scr_bits()`, `tzr_scr_pal()`, `tzr_scr_pick()`, `TZR_SCR_WIN 24u`, `TZR_SCR_AHEAD 640u`; changed `tzr_scr_mark()`, `tzr_scr_cmd()`, `tzr_scr_tile()`, `tzr_scr_poll()`, `tzr_scr_take()`, `TZR_SCR_KEEP_MS` `4000u` → `10000u`, `TZR_SCR_PX`; removed `tzr_scr_flush()`. Acknowledgements (at most `TZR_SCR_WIN` 24 waiting), palette tiles, the coolest tile first (`tzr_scr_pick()`), and channel 15.
- `firmware/src/app/ui.c` (+1 −1): changed `run_action()`. ABOUT shows `TZR_VERSION_SHOWN`.
- `firmware/src/gfx.c` (+1 −1): changed `draw_boot_screen()`. The boot screen shows `TZR_VERSION_SHOWN`.
- `firmware/src/usb.c` (+10 −2): changed `sysex_byte()`, `ep1_rx()`. The viewer's commands by SysEx, or as CC 103 to 106 on channel 15, ACK included.
- Tests, in `tests/`: changed `host/tzr_screen_test.c` (+179 −53).

**Outside the firmware** (in this repository only)

- `web/loopy_screen.html` (+141 −60): acknowledgements, palette tiles, and channel 15 inside Loopy; SysEx first, then channel 15 when nothing comes.
- `tools/simulator/screen_e2e_test.mjs` (+92 −47): both ways, with acknowledgements.
- `tools/simulator/sim_wasm.c` (+1 −1): `sim_scr_cmd()` passes the way and the flags.
- `tools/simulator/build.sh` (+5 −2): the simulator page shows its own build's `TZR_VERSION`.

**Screen protocol: what changed**

| | 1.0.17 | 1.0.17B |
| --- | --- | --- |
| HELLO's protocol | 1 | 2 |
| Messages | TILE (RLE) and HELLO | also PALETTE (op 2) and PALETTE, more (op 3) |
| Ways | SysEx | SysEx, or channel 15: CC 102 and Poly Aftertouch; the viewer asks with CC 103 to 106 |
| Acknowledgements | none | ACK (op 73); at most 24 messages waiting for one; 300 ms without one: it goes on |
| Order | in turn | the coolest changed tile first, every fourth pick in turn, at most 640 bytes queued |
| No word from the viewer | stops after 4 s | stops after 10 s; an ACK counts |

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.17B-SC-build.sh`. The MIDI-only packages stay 1.0.17's. Checked after upload: the product name, and `1.0.17B SC` inside.

- `LOOP.Y-Flow-1.0.17B-SMK37-Elite-SCRNCAST.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `b9349668a026feb072d202512ca46530a9b6007a90905f4a0fc6d2e6021202d4`

</details>

## 1.0.17

**What changed**

- **The screen version, ALPHA (experimental, for testing only).** A package of its own, `…-SMK37-Elite-screen.fwsc`: the keyboard works as usual, and while the viewer page is open (on iPad in the MIDIWeb Browser app, next to Loopy Pro, or in Chrome or Edge on a computer), its screen shows there, live.
- The regular packages are 1.0.16's, with the new number. They have none of the screen code.

**Why**

- To see everything on the keyboard's screen in a window on the iPad, while playing in Loopy Pro.

**How it works**

- The screen version keeps a copy of the panel, and marks each 16 × 16 tile that changes. While the viewer asks for it (on LOOP.Y Control, again every second), the keyboard sends the changed tiles as SysEx on LOOP.Y Drums, newest pixels first in line.
- MIDI always goes first: a screen message only fills the room left in a USB batch after the MIDI, and is never split, so no note can land inside it and none waits for it. Nothing goes to Bluetooth or the TRS jack.
- With no viewer, nothing goes out. Closing the viewer stops it within 4 seconds.

**Checked**

- A new host test: the panel's copy follows every blit and fill; the viewer's decoder ends with exactly the panel's pixels; every message is whole within one USB batch, after its MIDI, on LOOP.Y Drums, at most 48 bytes, in order; START, STOP, REFRESH and the viewer's silence work; nothing goes out without a viewer.
- End to end on the simulator, with the firmware's own screens: in 8 scenes (the boot flower, Loopy mode waiting and with 40 clips, a clip playing, the drum machine, a menu, a refresh at the lightest speed) the viewer showed the keyboard's screen pixel for pixel. A whole-screen change took 0.5 to 1 second at the Fast speed.
- The regular package's code is identical to 1.0.16's apart from the version number. Applied cleanly to DnBOX 0.0.26 (85 files), and compiled for the Elite and the Pro, with and without the screen, with sound and reduced. 29 tests of the parts that changed passed (the Pro package tests need the JieLi tools, and were skipped here).

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.17-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (85 files). In the repository: [`a9cbd89`](https://github.com/tzrmes-max/TzR-Flows/commit/a9cbd89); the published packages name [`8d5c24e`](https://github.com/tzrmes-max/TzR-Flows/commit/8d5c24e), with the same firmware source.
- Against 1.0.16: 9 files, +548 −5 lines, in the firmware's source.

**Files**

- `firmware/src/app/main_fm1.c` (+3): changed `fm1_main()`. The main loop calls `tzr_scr_poll()`.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.16"` → `"1.0.17"`.
- `firmware/src/app/tzr_screen.h` (new, +284): new `tzr_scr_mark()`, `tzr_scr_blit()`, `tzr_scr_fill()`, `tzr_scr_cmd()`, `tzr_scr_room()`, `tzr_scr_put()`, `tzr_scr_flush()`, `tzr_scr_tile()`, `tzr_scr_all()`, `tzr_scr_poll()`, `tzr_scr_take()`, `X0X_TZR_SCREEN 0`, and 11 more. The screen version: a copy of the panel, dirty 16 × 16 tiles, and the messages to the viewer.
- `firmware/src/lcd.c` (+7): changed `lcd_fill()`, `lcd_blit()`. Every pixel the panel gets also goes to the copy.
- `firmware/src/usb.c` (+19 −2): new `TZR_SCR_IDLE 1`; changed `sysex_byte()`, `ep1_tx()`. `ep1_tx()` adds one screen message after the MIDI of a batch; `sysex_byte()` takes the viewer's START, STOP and REFRESH.
- `host/x0x_host.c` (+7): changed `lcd_fill()`, `lcd_blit()`.
- `tools/build.py` (+4 −2): changed `build_app()`. Passes `X0X_TZR_SCREEN`.
- Tests, in `tests/`: new `host/tzr_screen_test.c` (+218); changed `run_tests.sh` (+5).

**Outside the firmware** (in this repository only)

- `web/loopy_screen.html` (new, +223): the viewer page.
- `tools/simulator/screen_e2e_test.mjs` (new, +99): the firmware's own screens in the simulator, and the viewer's picture checked pixel for pixel.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.17-build.sh`.

- `LOOP.Y-Flow-1.0.17-SMK37-Elite-midi-only.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `319863b2d4cbf50b6272c219d427869971165e346667895b85d1da4f04a2cd5f`
- `LOOP.Y-Flow-1.0.17-SMK37-Pro-midi-only.fwsc`: SMK-37 Pro_900, 651,730 bytes.<br>SHA-256 `83163d801d47fc26c50229792a5e8622cbd7848ababa6153983ea6277ddc4522`
- `LOOP.Y-Flow-1.0.17-SMK37-Elite-screen.fwsc`: SMK-37 Elite_900, 651,732 bytes.<br>SHA-256 `97948e1562eecf905c659a697a8a8aa4b211fb0ea4e3c6ad2457895140819422`

On the website since December 22, 2026, without the Bluetooth controller (`tools/add_ctl.py --remove`). The firmware is the same: only the Bluetooth block is empty, and the checksums are new:

- `LOOP.Y-Flow-1.0.17-SMK37-Elite-midi-only.fwsc`: SHA-256 `f2b6e910f788d3d85acb48d31fdeaace5c9fb8f358cb02cd2ada2dfbc5a5034f`
- `LOOP.Y-Flow-1.0.17-SMK37-Pro-midi-only.fwsc`: SHA-256 `992e6868906569ec7b7bca3b975a80bafa0d14ae15683ba4ccbc3055479cb3e0`

</details>

## 1.0.16

**What changed**

- The keyboard has its own USB ID for the public release, 0x1209/0x3737, to be registered with pid.codes. 1.0.4 to 1.0.15 used 0x0003.

**Why**

- 0x0003 is a pid.codes test ID, for private use only. A public release needs an ID of its own.

**Good to know**

- An iPad sees the keyboard as a new device once: set up Loopy Pro again. The update loader is unchanged (ID 0x0002), so updating works as before.

**Checked**

- The USB descriptors (133 bytes) carry the new ID, and the USB names test passes.
- Compiled for the Elite and the Pro, and applied cleanly to DnBOX 0.0.26 (82 files).

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.16-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (82 files). The repository starts here: [`36a9944`](https://github.com/tzrmes-max/TzR-Flows/commit/36a9944).
- Against 1.0.15: 3 files, +9 −7 lines.

**Files**

- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.15"` → `"1.0.16"`.
- `firmware/src/usb.c` (+5 −4): `FELUCCA_USB_PID` `0x0003` → `0x3737`, for the public release.
- Tests, in `tests/`: changed `host/usb_product_names_test.py` (+3 −2).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.16-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.16-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.16-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.15

**What changed**

- CLIP KEYS CH starts at 11 in a new or reset project, instead of 2. A saved project keeps its own channel.
- IDLE PADS starts at 2, instead of 3: empty slots and stopped clips glow less.

**Why**

- On channel 2, the low keys (C3 to E3) reached Loopy as the APC40's track 2 buttons. The keys instrument also heard the clip pads, which send notes on channels 1 to 8. With the keys on channel 11, Loopy's Channel Filter keeps them apart: the keys instrument listens to channel 11 only.
- In Loopy mode, the pads were too bright when nothing was recording. 2 was picked on the keyboard.

**Checked**

- 35 tests of the parts that changed passed, and one was skipped.
- Compiled for the Elite and the Pro, with and without sound, and in the reduced build. Applied cleanly to DnBOX 0.0.26 (82 files), with the locked settings and the original inputs intact.
- The full suite: 449 passed, and the only 4 that failed are the known environment failures.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.15-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (82 files).
- Against 1.0.13 (1.0.14 was dropped): 8 files, +20 −19 lines.

**Files**

- `BEHAVIOR.md` (+1 −1): CLP-61: the default channel is 11.
- `firmware/src/app/main_fm1.c` (+2 −2): changed `tzr_idle_pads`. IDLE PADS starts at 2.
- `firmware/src/app/project.c` (+3 −2): changed `CK_DEF`. CLIP KEYS CH starts at 11.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.13"` → `"1.0.15"`.
- `firmware/src/app/ui.c` (+2 −2): changed `IDLEPADS_P`, `CKCH_P`.
- Tests, in `tests/`: changed `host/ble_device_setting_flow_test.py` (+1 −1), `host/project_stage_test.c` (+1 −1), `host/tzr_idle_pads_test.py` (+9 −9).

**Checks**

- Saved logs: 35 tests of the parts that changed passed, and 1 was skipped (the Pro package tests).
- The full suite: 449 passed and 1 was skipped. The 4 that failed fail because of the test environment, on the original DnBOX too: `engine-808-scratch-alias`, `ctl-compile`, `ble` and `offline-touchosc-lua`.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.15-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.15-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.15-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.14 (dropped)

**What it tried**

- A third USB port, LOOP.Y Keys, for the keys alone, with a new USB ID (0x0004).

**Why it was dropped**

- The iPad would show it as one more device to set up. Channel 11 and Loopy's Channel Filter keep the keys apart without one, in 1.0.15.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.14-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (80 files).
- Against 1.0.13: 7 files, +218 −11 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+12 −3): new `X0X_KEYS_PORT 0`, `TZR_KEYS_CABLE`; changed `ck_send()`, `tzr_knob_cc()`, `ck_q_run()`.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.13"` → `"1.0.14"`.
- `firmware/src/app/ui.c` (+1 −1): changed `tzr_mon_draw()`.
- `firmware/src/usb.c` (+51 −5): new `STR6`, `X0X_KEYS_PORT 1`; changed `get_desc()`, `DEV_DESC`, `CFG_DESC`, `CFG_LEN`. A third port, LOOP.Y Keys (`STR6`), and the ID `0x0004`.
- Tests, in `tests/`: new `host/tzr_keys_port_test.py` (+150); changed `host/tzr_knob_sens_test.py` (+2 −1), `run_tests.sh` (+1).

**Checks**

- Saved log: 25 tests of the parts that changed passed, and 1 was skipped (the Pro package tests).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.14-build.sh`. Built, then dropped: never published. The script makes:

- `LOOP.Y-Flow-1.0.14-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.14-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.13

**What changed**

- In Loopy mode the wheels send MIDI on the keys' channel (CLIP KEYS CH). The pitch wheel sends pitch bend, 8192 at rest and 0 to 16383. The mod wheel sends CC 1, 0 to 127. Both go out on LOOP.Y Control, Bluetooth and the TRS jack, so the keys instrument in Loopy gets them with no extra setup.

**Why**

- In DnBOX the wheels only played the bass synths, so in the MIDI-only firmware they did nothing.

**How it works**

- The pitch wheel's centre is learned while it rests, and each wheel's range grows to wherever your hand takes it. There's a dead zone around the centre, and small jitter isn't sent: under 128 for pitch bend, under 3 for CC 1.
- Leaving Loopy mode returns a moved wheel to rest once (8192 and 0). Outside Loopy mode the wheels send nothing.

**Checked**

- A new test runs the firmware's own wheel code on the computer. Nothing goes out while the readings settle, or at rest. The pitch wheel sends 20 rising values to 16383 and 20 falling values to 0, and 8192 once when it comes back to rest. Jitter of up to 5 counts isn't sent. The mod wheel reaches 127 in nine CC 1 messages. Nothing goes out outside Loopy mode, or while a project loads or saves.
- 16 tests of the parts that changed. Applied cleanly to DnBOX 0.0.26 (79 files), and compiled for the Elite and the Pro, with and without sound.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.13-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (79 files).
- Against 1.0.12: 5 files, +213 −1 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+73): new `tzr_wheels_midi()`, `tzr_ck_wheel_send()`; changed `smk_frame()`, `fm1_main()`. The pitch and mod wheels in Loopy mode, on CLIP KEYS CH.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.12"` → `"1.0.13"`.
- Tests, in `tests/`: new `host/tzr_wheels_midi_test.py` (+137); changed `host/smk_clip_isolation_test.py` (+1), `run_tests.sh` (+1).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.13-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.13-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.13-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.12

**What changed**

- KNOB SENS (GLOBE › KEYS + SCREEN) sets how far a value moves per knob click: FINE, NORMAL, FAST (the default) or MAX.
- The knob banks swapped. Bank A, at power-on, sends CC 110 to 117, which used to be bank B. Bank B sends CC 102 to 109.
- PLAY outside Loopy mode no longer sends a note. PLAY NOTE (GLOBE › MIDI + CLOCK), off by default, brings it back.

**Why**

From the 1.0.11 test on the keyboard with Loopy:

- Turning a knob from one end to the other took 127 clicks in Loopy mode. With FAST it takes 64 slow clicks, or about 11 fast ones.
- The CCs of bank B are now the ones at power-on. Mappings already made in Loopy keep working.
- With PLAY, DnBOX also sends note 91 on channel 16. That's the drum channel, so PLAY played a drum.

**How it works**

- FINE moves one step per click. NORMAL moves one step, and up to 8 on a fast turn, like DnBOX's drum machine knobs. FAST moves two steps, and up to 16. MAX moves four steps, and up to 16.
- Lists, values of up to 24 steps, and the tempo still move one step per click.

**Checked**

- A new test turns the firmware's own knob code on the computer. NORMAL matches DnBOX's acceleration at every speed, run of clicks and range. FINE moves one step, FAST two and MAX four. No mode is slower than NORMAL, and none moves more than 16 per click (32 on ranges over 150). A Loopy-mode knob from 0 to 127 takes 127 slow clicks in FINE and NORMAL, 64 in FAST and 32 in MAX. On a fast turn it takes 127, 19, 11 and 11.
- A new test for PLAY NOTE: with it off, PLAY outside Loopy mode sends nothing. With it on, Note On and Note Off always come in pairs, even when PLAY NOTE changes while PLAY is held.
- In the simulator, with the firmware compiled to WebAssembly: a slow click on knob 2 sent CC 111 on channel 16, 66 and then 68. A fast turn reached 127 in 7 clicks. After KNOB BANK, the same knob sent CC 103.
- 30 tests of the parts that changed, including 4 existing tests updated for the change. Applied cleanly to DnBOX 0.0.26 (78 files).

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.12-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (78 files).
- Against 1.0.11: 16 files, +413 −37 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+33 −11): new `tzr_knob_sens`; changed `smk_play_note_button()`, `tzr_knob_cc()`, `smk_clip_mode_poll()`. PLAY NOTE, and the knobs through KNOB SENS.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.11"` → `"1.0.12"`.
- `firmware/src/app/tzr_knob_sens.h` (new, +50): new `tzr_ksens_mult()`, `tzr_ksens_run()`, `TZR_KNOB_CC0()`. KNOB SENS: FINE, NORMAL, FAST and MAX; bank A sends CC 110 to 117.
- `firmware/src/app/tzr_loopy_screen.h` (+2 −1): changed `tzr_loopy_map()`.
- `firmware/src/app/ui.c` (+27 −8): new `KNOBSENS_P`, `PLAYNOTE_P`, `TZR_KSENS TZR_KSENS_NORMAL`; changed `pref_desc()`, `pref_get()`, `pref_set_impl()`, `global_section()`, `accel()`.
- Tests, in `tests/`: new `host/tzr_knob_sens_test.py` (+178), `host/tzr_play_note_test.py` (+83); changed `host/smc_drum_rs_test.c` (+1), `host/smc_part_select_test.c` (+13), `host/smk_clip_knob_test.c` (+9 −7), `host/tzr_drum_key_midi_test.py` (+3 −1), `host/tzr_idle_pads_test.py` (+2 −1), `host/tzr_nosound_test.py` (+3 −3), `host/tzr_nosound_ui_test.c` (+1 −1), `run_tests.sh` (+3 −1), `smk_apc40_test.py` (+4 −2).

**Checks**

- Saved logs: of the 30 tests of the parts that changed, 6 failed at first (`smk-apc40`, `tzr-loopy-rec`, `smk-clip-dark`, `smk-clip-usb-clear`, `smk-clip-knob` and `smk-clip-wait`). After the fixes, and three more runs of the ones that had failed, all 30 passed.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.12-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.12-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.12-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.11 (tested on the keyboard)

**What changed**

- The drum pads behave like drum pads. A hit sends Note On at its velocity, the pressure goes out as polyphonic aftertouch while you hold the pad, and letting go sends Note Off.
- A pad lights up when you hit it: its full colour, a quarter of the way to white, while you hold it and for at least 120 ms.
- The velocity follows a softer curve, the square root of v × 127. A hit of 16 gives 45, 41 gives 72, 83 gives 102, and 127 stays 127.
- The pads are read on every pass of the main loop, not every 16 ms, so a hit goes out at once. A very short hit, between two reads, is kept and played.
- Drums only: CHICAGO and MIAMI, the bass parts, don't show. K3 switches between DRUM MACHINE and DRUM MACHINE 2, and PARTS takes the place of AUDIO in GLOBE.
- The faders send CCs in the drum sequencer too: CC 24 to 27, or 28 to 31 in bank B, on channel 16.
- KEY SOUND starts at ALWAYS, so a black key plays and sends MIDI while the pattern runs, and nothing is recorded without REC.

**Why**

From the 1.0.10 test on the keyboard with Loopy:

- A hit should light the pad for a moment, so it feels like a hit, with velocity and aftertouch kept. In 1.0.10 the Note Off went out right after the Note On.
- The pads didn't feel sensitive enough.
- CHICAGO and MIAMI still showed, though the MIDI version doesn't use them.
- With no sound, the faders' part volumes did nothing.
- The black keys should audition the drums without recording, by default.

**Checked**

- The PADS: DRUMS test was rewritten as 71 checks that run the firmware's own code. They cover Note On on the soft curve and Note Off for all 16 pads, a very short hit, and the aftertouch: not in the first 20 ms, not for a change of 1, at most every 20 ms, back to 0 before the Note Off, and each pad its own when two are held. They also cover a pad held when the pads stop being drums, and the flash.
- The menus without sound, and the keyboard simulator built like the package: in 12 scenarios no bass part and no BREAK sent a note, and the drum machines sent 451.
- In the simulator: a hit at 119 went out as 0x77, and the soft curve turned 30 into 61. Dragging up sent aftertouch from 29 to 127, and letting go sent aftertouch 0, then Note Off.
- The full suite ran 450 tests, and 442 passed the first time. Four tests needed updating for the change, and they pass now. Four fail because of the test environment, as before. Applied cleanly to DnBOX 0.0.26 (73 files).
- Installed and tested with Loopy on the keyboard on December 19. What came up went into 1.0.12.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.11-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (73 files).
- Against 1.0.10: 15 files, +462 −228 lines.

**Files**

- `firmware/hal/smk_input.h` (+2): changed `smk__padq()`. A very short hit, between two reads, is kept.
- `firmware/src/app/engine.c` (+13 −14): new `engine_drum_pad()`; changed `tzr_drum_key_midi()`, `drain()`; removed `engine_drum_note()`.
- `firmware/src/app/engine.h` (+1 −1): declares `engine_drum_pad()`, no longer declares `engine_drum_note()`.
- `firmware/src/app/main_fm1.c` (+110 −27): new `tzr_pad_soft()`, `tzr_pad_out()`, `tzr_pad_note_off()`, `smk_pad_poll()`, `TZR_PAD_FLASH_MS 120u`, `TZR_PAD_AT_MS 20u`, `TZR_PAD_AT_STEP 2u`; changed `tzr_pad_drum_frame()`, `tzr_pad_drum_leds()`, `smk_faders()`, `smk_frame()`, `fm1_main()`. The velocity curve √(v × 127), Note Off on release, polyphonic aftertouch (every 20 ms at most), the 120 ms flash, and the pads read on every pass of the main loop.
- `firmware/src/app/project.c` (+5): `project_settings_defaults()`: KEY SOUND starts at ALWAYS in the MIDI package.
- `firmware/src/app/smc_mixer.c` (+1 −3): changed `smc_select_part()`.
- `firmware/src/app/tzr_brand.h` (+8 −1): new `X0X_TZR_HIDE_BASS X0X_TZR_NOSOUND`; changed `TZR_VERSION` `"1.0.10"` → `"1.0.11"`.
- `firmware/src/app/ui.c` (+45 −23): changed `describe_pages()`, `hdr_name()`, `global_section()`, `ui_pad_drum_note()`, `input_body()`, `tzr_mon_put()`, `tzr_mon_txt()`, `TZR_NPOS`.
- `firmware/src/seq/sequencer.h` (+11 −1): new `X0X_TZR_HIDE_BASS 0`, `SEQ_PART_HIDDEN`; changed `SEQ_PART_OFF`. The bass parts hidden (`X0X_TZR_HIDE_BASS`).
- Tests, in `tests/`: changed `host/smk_clip_isolation_test.py` (+2 −2), `host/smk_fader_pickup_test.c` (+3), `host/tzr_midi_mon_test.py` (+11), `host/tzr_nosound_test.py` (+14 −3), `host/tzr_nosound_ui_test.c` (+30 −9), `host/tzr_pad_drums_test.py` (+206 −144).

**Checks**

- Saved log of the full suite: 442 passed, 8 failed and 1 was skipped. Four of the 8 fail because of the test environment, on the original DnBOX too (`engine-808-scratch-alias`, `ctl-compile`, `ble` and `offline-touchosc-lua`), and four needed updating for the change (`smc-drum-rs`, `smc-part-select`, `tzr-drum-key-midi` and `tzr-nosound`). Updated, those four passed.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.11-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.11-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.11-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.10 (tested on the keyboard)

**What changed**

- PADS: DRUMS plays all 16 pads, each with its own colour and GM note. Bottom row: BD 36, SD 38, CH 42, OH 46, CP 39, RS 37, CR 49 and RD 51. Top row: LT 41, MT 45, HT 50, PH 44 (pedal hi-hat), CB 56 (cowbell), TB 54 (tambourine), RB 53 (ride bell) and CR2 57 (second crash).
- Both drum machines use the same notes. A pad with an instrument in the machine plays it, and with REC while the pattern runs, records it. The other pads send MIDI only.
- Each pad's light stays steady, at the brightness of a lit pad.
- Drum pads in Loopy mode too: hold FADER BANK for 0.6 seconds to switch the pads between clips and drums. Loopy mode and the drum sequencer each remember their choice.
- In Loopy mode too, a short press on FADER BANK switches the fader bank when you let go.

**Why**

From the test on the keyboard:

- The drum pads mode didn't feel finished, and the light looked unstable, as if it followed a clock. In 1.0.9 a pad flashed after a hit, and the flash came back by itself every 4.1 seconds, because its timer restarted.
- Each pad should have its own colour and send MIDI like a drum pad, without extra light shows.

**Checked**

- A new PADS: DRUMS test, 40 checks that run the firmware's own code: 16 different notes and colours, each pad lit like a lit pad, and no change in the light for 9 seconds, even after a hit. FADER BANK held in both modes. Pads without an instrument send MIDI only, at velocity 1 to 127. Nothing goes out when NOTES OUT is off, when the channel or the part is off, when a question is on the screen, or while a project loads.
- In the simulator: all 16 pads sent their notes on LOOP.Y Drums at the hit's velocity, in 16 colours, and the light didn't change after 4.5 seconds.
- The full suite: 442 passed the first time. Four tests needed updating for the change, and four fail because of the test environment, as before. Applied cleanly to DnBOX 0.0.26 (71 files).
- Installed and tested with Loopy on the keyboard on December 16. What came up went into 1.0.11.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.10-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (71 files).
- Against 1.0.9: 11 files, +325 −112 lines.

**Files**

- `firmware/src/app/engine.c` (+15 −5): new `engine_drum_note()`; changed `tzr_drum_key_midi()`, `drain()`.
- `firmware/src/app/engine.h` (+1): declares `engine_drum_note()`.
- `firmware/src/app/main_fm1.c` (+40 −35): new `tzr_drums_on()`, `TZR_PAD_NOTE`; changed `tzr_pad_drum_frame()`, `tzr_pad_drum_leds()`, `smk_pads()`, `tzr_fbank_tap()`, `smk_frame()`, `TZR_PAD_COL`; removed `TZR_PAD_VOICE`. The 16 pads' GM notes (`TZR_PAD_NOTE`) and colours; FADER BANK held in Loopy mode too.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.9"` → `"1.0.10"`.
- `firmware/src/app/ui.c` (+25): new `ui_pad_drum_note()`; changed `tzr_lane_col()`, `tzr_mon_txt()`.
- Tests, in `tests/`: changed `host/smk_clip_isolation_test.py` (+2), `host/smk_fader_pickup_test.c` (+1 −1), `host/tzr_midi_mon_test.py` (+5), `host/tzr_pad_drums_test.py` (+233 −68), `run_tests.sh` (+1 −1), `smk_padcal_wiring_test.py` (+1 −1).

**Checks**

- Saved log of the full suite: 442 passed, 8 failed and 1 was skipped. Four of the 8 fail because of the test environment, on the original DnBOX too (`engine-808-scratch-alias`, `ctl-compile`, `ble` and `offline-touchosc-lua`), and four needed updating for the change (`tzr-loopy-rec`, `smk-padcal-wiring`, `smk-clip-dark` and `smk-clip-usb-clear`).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.10-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.10-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.10-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.9

**What changed**

- **MIDI only.** The sound engines aren't in the firmware: the drums, the bass synth, BREAK, the effects and the master. Nothing makes sound, not even the headphone jack. DRUM MACHINE, DRUM MACHINE 2 (for MIDI) and the two bass parts stay sequencers, with their patterns, settings and menus, and send the same notes at the same times. BREAK doesn't show.
- **PADS: DRUMS.** In the drum sequencer, hold FADER BANK for 0.6 seconds, and the 16 pads play the drums of the part on the screen instead of its steps.
- **The Loopy mode panel** shows all 37 keys: the notes you play in coral, the chord octave in orange when CHORD is on, the keys outside the scale dark, and the tonic marked. Above them: the scale and the chord, the channel and the octave. Below: SCALE, CHORD, ARP and LATCH.
- **The MIDI OUT line** shows the latest messages going out over USB, under the keys in Loopy mode and at the bottom of the drum screen. A drum note shows by its name and colour, such as BD 36.
- **The drum screen** gets a top bar and a panel in the style of the Loopy screen, with the knobs as rings.
- **MIDI MONITOR** (GLOBE › MIDI + CLOCK) shows the last 8 messages, in or out, with the port and the channel, and whether clock is coming in.

**Why**

- The MIDI version doesn't need sound: one drum machine plays, and the second is there for MIDI.
- The code area was almost full. Taking the engines out frees about half of it, and leaves the processor to MIDI.

**Checked**

- The keyboard simulator, built with sound and without, ran 12 scenarios that send notes. Every part except BREAK sent identical MIDI, message for message and to the millisecond: 1,623 notes. The sound output was all zeros. Against the earlier 1.0.9 build, all 58 scenarios sent exactly the same MIDI. The compiled firmware calls no sound engine.
- 133 tests of the parts that changed, and 5 new tests: PADS: DRUMS, playing and recording from a pad, MIDI MONITOR, the drum bar and panel drawn from the code, and BREAK without its engine. The full suite: 445 passed, and 5 fail because of the test environment.
- Built with the JieLi tools on December 16: everything fit, with 244,784 of the code area's 552,672 bytes free on the Elite.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.9-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (69 files).
- Against 1.0.8: 35 files, +1723 −214 lines.

**Files**

- `firmware/src/app/engine.c` (+66): new `render_sub_nosound()`, `X0X_TZR_NOSOUND 0`; changed `apply_param()`, `s_drum()`, `engine_notes_off_apply()`, `engine_render()`, `engine_init()`. With `X0X_TZR_NOSOUND`, no sound engine is called.
- `firmware/src/app/main_fm1.c` (+148 −56): new `tzr_pad_drum_frame()`, `tzr_pad_drum_leds()`, `tzr_fbank_tap()`, `TZR_PAD_VOICE`, `TZR_PAD_COL`, `TZR_KB_Y 19`, `TZR_KB_H 40`, `TZR_PILL_Y 66`; changed `smk_pads()`, `smk_faders()`, `smk_ck_knobs_owned()`, `smk_ck_panel()`, `smk_grid()`, `smk_frame()`. PADS: DRUMS, and the Loopy mode panel with all 37 keys.
- `firmware/src/app/original_runtime.c` (+89 −1): new `X0X_TZR_NOSOUND 0`; second definitions, under `#if`, of `original_runtime_init()`, `original_runtime_prepare()`, `original_runtime_retire()`, `original_runtime_param()`, `runtime_note()`, `original_runtime_all_off()`, `original_runtime_owned()`, `original_runtime_active()`, `original_runtime_render()`. With `X0X_TZR_NOSOUND`, a part keeps its kind and its key counts, and no synth is called.
- `firmware/src/app/plat_fm1.c` (+3 −1): changed `plat_keys()`.
- `firmware/src/app/smc_mixer.c` (+3): changed `smc_select_part()`.
- `firmware/src/app/tzr_brand.h` (+27 −1): new `X0X_TZR_MON 1`, `X0X_TZR_DRUMUI 1`, `X0X_TZR_MIDILINE 1`, `TZR_MON_ON`, `X0X_TZR_NOSOUND 0`, `X0X_TZR_HIDE_BREAK X0X_TZR_NOSOUND`; changed `TZR_VERSION` `"1.0.8"` → `"1.0.9"`. Switches for the reduced builds.
- `firmware/src/app/tzr_draw.h` (new, +106): new `tzr_mix()`, `tzr_px()`, `tzr_cov()`, `tzr_disc()`, `tzr_turn4()`, `tzr_ring()`, `TZR_BG RGB(7, 8, 11)`, `TZR_LINE RGB(29, 33, 43)`, `TZR_DIM RGB(42, 46, 56)`, `TZR_TXT RGB(244, 241, 234)`, `TZR_GREY RGB(163, 166, 178)`, `TZR_MUTED RGB(106, 111, 125)`, and 8 more. The drawing helpers, moved here from `tzr_loopy_screen.h` for the drum screen too.
- `firmware/src/app/tzr_loopy_screen.h` (+1 −96): removed `tzr_mix()`, `tzr_px()`, `tzr_cov()`, `tzr_disc()`, `tzr_turn4()`, `tzr_ring()`, `TZR_BG`, `TZR_LINE`, `TZR_DIM`, `TZR_TXT`, `TZR_GREY`, `TZR_MUTED`, and 8 more.
- `firmware/src/app/ui.c` (+299 −27): new `ui_pad_drum()`, `ui_position_badge_at()`, `tzr_mon_put()`, `tzr_mon_txt()`, `tzr_midi_line()`, `tzr_mon_draw()`, `tzr_drum_knobs()`, `TZR_NPOS NPARTS`; changed `pref_name()`, `describe_pages()`, `global_section()`, `run_action()`, `key_event()`, `list_sub_arrow()`, `input_body()`, `ui_position_badge()`, `draw_header()`, `draw_home()`, `draw_song()`, `draw_fx()`, and 5 more. MIDI MONITOR, the MIDI OUT line, and the drum screen's bar and panel.
- `firmware/src/dsp/breaks.c` (+57 −2): new `X0X_TZR_NO_BREAK 1`; second definitions, under `#if`, of `breaks_bank()`, `breaks_count()`, `breaks_set_loop()`, `breaks_flush()`, `breaks_drop_range()`, `breaks_pin()`, `breaks_slice_on()`, `breaks_slice_hold()`, `breaks_live()`, `breaks_step()`, `breaks_stop()`, `breaks_init()`, and 4 more. BREAK without its engine (`X0X_TZR_NO_BREAK`).
- `firmware/src/usb.c` (+11): new `TZR_MON_PUT()`; changed `midi_out_event()`, `ep1_rx()`. What goes out, and Start, Continue and Stop coming in, reach MIDI MONITOR.
- `host/x0x_host.c` (+6): changed `plat_midi_out()`.
- `tools/build.py` (+5 −2): changed `build_app()`. Passes the `X0X_TZR_*` switches to the compiler.
- Tests, in `tests/`: new `host/tzr_drum_bar_test.c` (+62), `host/tzr_drum_bar_test.sh` (+9), `host/tzr_midi_mon_test.py` (+166), `host/tzr_no_break_test.py` (+99), `host/tzr_nosound_test.py` (+140), `host/tzr_nosound_ui_test.c` (+119), `host/tzr_nosound_ui_test.sh` (+12), `host/tzr_pad_drum_ui_test.c` (+50), `host/tzr_pad_drum_ui_test.sh` (+15), `host/tzr_pad_drums_test.py` (+149); changed `host/clip_latency_equivalence_test.c` (+3 −2), `host/part_order_test.c` (+4 −3), `host/part_order_test.sh` (+3 −1), `host/smk_clip_chord_display_test.c` (+42 −13), `host/smk_clip_isolation_test.py` (+1), `host/smk_fader_pickup_test.c` (+4), `host/smk_fader_pickup_test.sh` (+3 −1), `host/synth_bus_mute_test.c` (+1), `host/synth_bus_mute_test.sh` (+4 −1), `host/tzr_midi_mode_names_test.py` (+3 −2), `host/ui_settings_sections_test.c` (+3 −2), `run_tests.sh` (+10 −3).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.9-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.9-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.9-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.8

**What changed**

- A white clip that isn't playing shows as a dim white ring, and its pad glows softly.
- The loop length is measured again.
- A recording starts the moment its clip turns red.
- On top of the Loopy screen there's a bar for each bar of the loop: the playing bar fills, and the bars before it stay lit.
- In Loopy mode, CHORD plays chords only on the 12 lowest keys (C3 to B3). The keys above play single notes, for solos, in the scale when SCALE is on.
- An animated boot flower: the loops come in one after another, like loops being recorded.

**Why**

- Loopy sends full white for a white clip that isn't playing, and the darkest shade for any other colour. So the keyboard showed the white column as playing: the rings turned and the pads were bright.
- Since something always seemed to be playing, no recording counted as the first loop, and the loop length was never measured.
- A recording used to start when the keyboard saw the clip flash, up to almost half a second late. Starting on red keeps the bar count tied to Loopy's.

**Checked**

- 100 tests of the parts that changed, with 2 new ones: the boot animation, whose last frame is exactly 1.0.7's flower, and CHORD in the lowest octave. The Loopy screen and loop length tests now cover white clips, the bar for each bar, Loopy's flashing, and recording next to playing clips.
- Applied cleanly to DnBOX 0.0.26, and compiled for all four builds. The code grew by about 594 bytes.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.8-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (46 files).
- Against 1.0.7: 15 files, +404 −42 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+48 −14): changed `tzr_rec_track()`, `smk_pads()`, `ck_key_notes()`, `fm1_main()`. A recording starts when its clip turns red; CHORD only on the 12 lowest keys.
- `firmware/src/app/smk_clip_keys.h` (+1): new `CK_CHORD_KEYS 12u`.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.7"` → `"1.0.8"`.
- `firmware/src/app/tzr_loopy_screen.h` (+24 −10): new `tzr_white_idle()`, `tzr_idle_full()`; changed `tzr_cell_state()`, `tzr_loopy_strip()`, `tzr_loopy_cell()`. White clips, and a bar for each bar of the loop.
- `firmware/src/gfx.c` (+31 −12): new `tzr_flower()`, `tzr_flower_frame()`, `TZR_FL_T 890u`; changed `draw_boot_screen()`; removed `tzr_flower_band()`. The animated boot flower.
- Tests, in `tests/`: new `host/tzr_boot_anim_test.c` (+122), `host/tzr_boot_anim_test.sh` (+15), `host/tzr_chord_split_test.c` (+54), `host/tzr_chord_split_test.sh` (+13); changed `host/tzr_idle_pads_test.py` (+2 −2), `host/tzr_loopy_rec_test.c` (+45 −1), `host/tzr_loopy_screen_test.c` (+44), `run_tests.sh` (+2), `smk_apc40_test.py` (+1 −1), `smk_clip_idle_test.py` (+1 −1).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.8-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.8-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.8-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.7

**What changed**

- Empty pads glow less: IDLE PADS starts at 3 instead of 4.
- A drum hit from the black keys, recorded with REC, goes out over MIDI once.

**Why**

- In 1.0.6 the recorded step sent the hit again in the same pass, so it played twice. Hits recorded from external MIDI stay as in DnBOX.

**Checked**

- 124 tests of the sequencer, MIDI, Loopy mode and the interface, with a new test: a recorded key hit goes out once, and external MIDI works as before.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.7-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (41 files).
- Against 1.0.6: 8 files, +154 −19 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+1 −1): changed `tzr_idle_pads`. IDLE PADS starts at 3.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.6"` → `"1.0.7"`.
- `firmware/src/app/ui.c` (+13 −6): changed `drum_rec_write()`, `drum_key()`, `ext_rec_drain()`, `IDLEPADS_P`.
- `firmware/src/seq/sequencer.c` (+8 −3): new `rec_skip_mark()`, `seq_rec_skip_midi()`; changed `fire_drum()`, `seq_rec_skip()`. A step recorded from the keys doesn't send its hit a second time.
- `firmware/src/seq/sequencer.h` (+2): new `SEQ_REC_SKIP_MIDI 0x8000u`.
- Tests, in `tests/`: new `host/tzr_drum_rec_midi_test.c` (+114); changed `host/tzr_idle_pads_test.py` (+9 −8), `run_tests.sh` (+6).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.7-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.7-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.7-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.6

**What changed**

- The clock comes from one port.
- In the drum sequencer, a black key that plays a drum also sends its note, like a sequencer step: on the drum channel (DRUM MIDI CH), over LOOP.Y Drums, when NOTES OUT is on.
- A new drum screen: a colour for each family of instruments, rounded steps, a lit column for the playing step, and the selected row in the panel.
- NO CLOCK shows on the Loopy screen when no clock arrives.
- A new waiting screen that says what to set in Loopy.

**Why**

- When Loopy sent clock to both LOOP.Y Control and LOOP.Y Drums, the keyboard counted every pulse twice, and the drums ran at double tempo. Now the port that sends first holds the clock, and the other takes over only after 300 ms without clock.
- With AUDIO off, the black keys did nothing.

**Checked**

- 107 tests, with 3 new ones: the clock from one port (two ports sending together give one pulse), the black keys' MIDI, and the drum screen drawn from the code on the computer.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.6-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (38 files).
- Against 1.0.5: 12 files, +391 −20 lines.

**Files**

- `firmware/src/app/engine.c` (+16): new `tzr_drum_key_midi()`; changed `drain()`. A black key that plays a drum also sends its note.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.5"` → `"1.0.6"`.
- `firmware/src/app/tzr_loopy_screen.h` (+3 −1): changed `tzr_loopy_strip()`. NO CLOCK when no clock arrives.
- `firmware/src/app/ui.c` (+59 −17): new `tzr_lane_col()`, `TZR_DRUM_BG RGB(7, 8, 11)`, `TZR_DRUM_OFF RGB(22, 26, 35)`, `TZR_DRUM_MUTED RGB(106, 111, 125)`; changed `draw_drum()`, `draw_main()`. The new drum screen.
- `firmware/src/usb.c` (+23): new `usb_rt_port_take()`; changed `ep1_rx()`. The clock from one port: the port that sends first holds it.
- Tests, in `tests/`: new `host/tzr_clock_one_port_test.py` (+90), `host/tzr_drum_key_midi_test.py` (+87), `host/tzr_drum_screen_test.c` (+84), `host/tzr_drum_screen_test.sh` (+15); changed `host/smk_clip_wait_test.py` (+3 −1), `host/tzr_loopy_screen_test.c` (+7), `run_tests.sh` (+3).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.6-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.6-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.6-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.5

**What changed**

- A new Loopy screen shows all 40 of Loopy's clips as rings. A dim ring in the track's colour is an empty slot or a stopped clip. A full ring with a dot that turns with the loop is a playing clip. A dashed, flashing ring is a clip waiting to start. A band marks the two rows that are on the pads.
- A recording clip is a red ring that fills with the loop. REC shows on top, with END and the beats left until the end of the loop.
- The loop length is measured from the first recording, in whole bars. LOOP BARS (GLOBE › KEYS + SCREEN): AUTO, or 1, 2, 4, 8 or 16 bars.
- Moving a knob or a fader shows its CC and value. A short press on KNOB BANK or FADER BANK shows the CC map for two and a half seconds: the knobs, the faders and the keys' channel.

**Why**

- The keyboard shows Loopy's whole clip grid and what each clip is doing, not only the 16 clips on the pads. And while you map a control, you can see which CC it sends.

**Checked**

- 101 tests, with 3 new ones: the Loopy screen drawn from the code on the computer, recording and the loop length, and the CCs.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.5-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (33 files).
- Against 1.0.4: 13 files, +761 −54 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+109 −43): new `tzr_toast_set()`, `tzr_rec_track()`, `tzr_keys_ch`; changed `smk_apc_clock_start()`, `smk_apc_clock_position()`, `smk_apc_clock_tick()`, `smk_clip_lcd_draw()`, `smk_apc_usb_tick()`, `smk_faders()`, `tzr_knob_cc()`, `smk_ck_poll()`, `smk_clip_mode_poll()`. The loop length from the first recording, and the CC shown when a knob or fader moves.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.4"` → `"1.0.5"`.
- `firmware/src/app/tzr_loopy_screen.h` (new, +334): new `tzr_red565()`, `tzr_cell_state()`, `tzr_note_at()`, `tzr_mix()`, `tzr_px()`, `tzr_cov()`, `tzr_disc()`, `tzr_turn4()`, `tzr_ring()`, `tzr_frac()`, `tzr_loopy_strip()`, `tzr_loopy_toast()`, and 20 more. The Loopy screen: Loopy's 40 clips as rings.
- `firmware/src/app/ui.c` (+8 −1): new `LOOPBARS_P`; changed `pref_desc()`, `pref_get()`, `pref_set_impl()`, `global_section()`. LOOP BARS.
- Tests, in `tests/`: new `host/tzr_loopy_rec_test.c` (+110), `host/tzr_loopy_rec_test.sh` (+19), `host/tzr_loopy_screen_test.c` (+131), `host/tzr_loopy_screen_test.sh` (+15); changed `host/smk_clip_isolation_test.py` (+7 −1), `host/tzr_idle_pads_test.py` (+10 −1), `run_tests.sh` (+2), `smk_apc40_test.py` (+10 −5), `smk_clip_idle_test.py` (+5 −2).

**Checks**

- Saved log: 101 tests passed, `smk-clip-isolation` failed, and 1 was skipped. After the fix, the 11 tests of the parts that changed passed, `smk-clip-isolation` among them.

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.5-build.sh`. The build stopped at the USB-audio package, 344 bytes too big for the app's code area. `loopy-flow-1.0.5-finish.sh` then made the Elite MIDI-only package from what was built, without compiling again.

- `LOOP.Y-Flow-1.0.5-SMK37-Elite-midi-only.fwsc`

</details>

## 1.0.4

**What changed**

- A new USB identity (ID 0x0003). The keyboard appears as LOOP.Y Flow SMK37 ELITE, with two ports: LOOP.Y Control and LOOP.Y Drums.
- In Loopy mode the drum sequencer keeps playing on LOOP.Y Drums, in sync with Loopy's clock.
- With AUDIO off, the settings say DRUM and DRUM 2 instead of 909 and 808.

**Why**

- iOS remembered the name X0X FM-1 from DnBOX's USB ID, and showed both ports as one device. Drums on MIDI channel 1 then looked to Loopy like clip presses. 1.0.2 and 1.0.3 silenced the drums in Loopy mode; the new ID fixes the cause.

**Checked**

- 32 tests of MIDI, the pads, USB and Loopy mode, with new tests for the names in MIDI mode and for empty pads. The USB descriptors are valid, with ID 0x0003.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.4-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (27 files).
- Against 1.0.3: 10 files, +99 −13 lines.

**Files**

- `firmware/src/app/plat_fm1.c` (+23 −9): changed `plat_midi_out()`, `plat_midi_pulse()`. The drum sequencer plays again in Loopy mode, on LOOP.Y Drums.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.3"` → `"1.0.4"`.
- `firmware/src/app/ui.c` (+8): changed `pref_name()`. With AUDIO off, DRUM and DRUM 2 instead of 909 and 808.
- `firmware/src/smk_trs_out.c` (+2 −1): comments only.
- `firmware/src/usb.c` (+7): `FELUCCA_USB_PID` `0x0003` with two ports (DnBOX: `0x0001`), a pid.codes test ID.
- Tests, in `tests/`: new `host/tzr_midi_mode_names_test.py` (+35); changed `host/run_adaptive_break_midi_pair.py` (+11 −2), `host/smk_clip_isolation_test.py` (+7), `host/usb_product_names_test.py` (+4), `run_tests.sh` (+1).

**Checks**

- Saved log: 32 tests passed, and 1 was skipped (the Pro package tests).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.4-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.4-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.4-SMK37-Elite-usb-audio.fwsc`
- `LOOP.Y-Flow-1.0.4-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.3

**What changed**

- Empty slots and stopped clips glow in their group's full colour, 5 to 16 times brighter than before. IDLE PADS (GLOBE › KEYS + SCREEN) sets it from 0 to 8, and starts at 4.

**Why**

- So the clip grid stays visible on the pads.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.3-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (26 files).
- Against 1.0.2: 6 files, +148 −7 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+16 −3): new `tzr_idle_pads`; changed `smk_pads()`.
- `firmware/src/app/smk_clip_colour.h` (+7): new `smk_clip_pad_glow()`. The glow of empty slots and stopped clips, set by IDLE PADS (0 to 8).
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.2"` → `"1.0.3"`.
- `firmware/src/app/ui.c` (+18 −2): new `IDLEPADS_P`; changed `pref_desc()`, `pref_get()`, `pref_set_impl()`, `pref_value_of()`, `global_section()`.
- Tests, in `tests/`: new `host/tzr_idle_pads_test.py` (+104); changed `run_tests.sh` (+2 −1).

**Checks**

- Saved log: 31 tests passed, and 1 was skipped (the Pro package tests).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.3-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.3-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.3-SMK37-Elite-usb-audio.fwsc`
- `LOOP.Y-Flow-1.0.3-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.2

**What changed**

- The drum sequencer was silenced in Loopy mode.

**Why**

- The drums reached Loopy as clip presses. 1.0.4 fixed the cause with a new USB ID, and brought the drums back.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.2-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (23 files).
- Against 1.0.1: 4 files, +33 −31 lines.

**Files**

- `firmware/src/app/plat_fm1.c` (+9 −20): changed `plat_midi_out()`, `plat_midi_pulse()`. In Loopy mode the drum sequencer sends nothing.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0.1"` → `"1.0.2"`.
- Tests, in `tests/`: changed `host/run_adaptive_break_midi_pair.py` (+12 −4), `host/smk_clip_isolation_test.py` (+11 −6).

**Checks**

- Saved log: 25 tests passed, and 1 was skipped (the Pro package tests need the JieLi tools).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.2-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.2-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.2-SMK37-Elite-usb-audio.fwsc`
- `LOOP.Y-Flow-1.0.2-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0.1

**What changed**

- The pads went back to DnBOX's behaviour: the "recorded clip" mark is gone.
- In Loopy mode the knobs and faders send CCs that the APC40 mkII doesn't use, on channel 16.
- The USB name has no version number: LOOP.Y Flow SMK37 ELITE.

**Why**

- Over the APC40 protocol, Loopy sends the same dim colour for an empty slot and a stopped clip, and the mark stayed on slots that had been emptied.
- Loopy doesn't map those CCs by itself, so nothing changes by surprise. You connect them with MIDI Learn.
- A name without a version number doesn't change with updates.

**Checked**

- 62 tests of the code that changed (the pads, the screen, the knobs, the faders, USB and Loopy mode), syntax builds of all variants, and the USB descriptors.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0.1-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (22 files).
- Against 1.0: 10 files, +60 −73 lines.

**Files**

- `firmware/src/app/main_fm1.c` (+31 −32): new `tzr_knob_cc()`, `tzr_knob_val`, `TZR_CC_STATUS 0xBFu`; changed `smk_apc_led_set()`, `smk_apc_link_clear()`, `smk_clip_lcd_draw()`, `smk_pads()`, `smk_faders()`, `ck_controls()`, `ck_knob1()`, `smk_clip_mode_poll()`. The knobs and faders send CCs on channel 16 (`TZR_CC_STATUS` 0xBF).
- `firmware/src/app/smk_clip_colour.h` (−6): removed `tzr_clip_pad_level()`. The recorded-clip mark is gone.
- `firmware/src/app/tzr_brand.h` (+1 −1): changed `TZR_VERSION` `"1.0"` → `"1.0.1"`.
- `firmware/src/usb.c` (+3 −3): changed `DEV_DESC`. The device's release number (bcdDevice) goes up by 0.02, so a host reads the new names.
- `firmware/src/usb_product_name.h` (+3 −6): changed `X0X_USB_PRODUCT_TEXT`; removed `TZR_VERSION`. The USB name without the version.
- Tests, in `tests/`: changed `apc40_pad_owner_test.py` (+5 −7), `host/smk_clip_knob_test.c` (+9 −9), `host/usb_product_names_test.py` (+2 −2), `smk_apc40_test.py` (+3 −3), `smk_clip_idle_pad_test.py` (+3 −4).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0.1-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0.1-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0.1-SMK37-Elite-usb-audio.fwsc`
- `LOOP.Y-Flow-1.0.1-SMK37-Pro-midi-only.fwsc`

</details>

## 1.0

**What it is**

- The LOOP.Y Flow name and boot flower. The keyboard starts in Loopy mode.
- KNOB BANK, held, switches Loopy mode on and off. OCT− and OCT+ move the keys an octave, and when held, show other rows of clips on the pads.
- From earlier TzR Flows work: MIDI on the TRS jack and over Bluetooth, and support for the 0xB36014 flash chip.

**Checked**

- The full suite: 429 tests passed. 4 fail on the original DnBOX too, because of the test environment.

<details>
<summary><b>Technical log</b></summary>

**Source**

- Built from `loopy-flow-1.0-build.sh`, on DnBOX 0.0.26 ([`94197fc`](https://github.com/gobbajogger/DnBOX/commit/94197fc839b00aff47b98ca02f3c6396e4a6eabf)), with this version's patch (25 files).
- Against DnBOX 0.0.26: 25 files, +732 −100 lines.

**Files**

- `firmware/hal/fm1_flash_map.h` (+3 −1): `FL_JEDEC_OK()` also accepts the UC25HQ80 flash (JEDEC 0xB36014) of the units sold since autumn 2026.
- `firmware/hal/smk_trs_uart.h` (new, +72): new `smk_trs_uart_init()`, `smk_trs_uart_ready()`, `smk_trs_uart_byte()`, `SMK_TRS_UT1_CON0`, `SMK_TRS_UT1_CON1`, `SMK_TRS_UT1_BAUD`, `SMK_TRS_UT1_BUF`, `SMK_TRS_CLK_CON1`, `SMK_TRS_IOMAP3`, `SMK_TRS_PC_OUT`, `SMK_TRS_PC_DIR`, `SMK_TRS_PC_DIE`, and 4 more. The UART behind the TRS MIDI jack.
- `firmware/src/app/boot_screen.h` (+2 −2): changed `BOOT_FACTORY_0` `"DnBOX"` → `"LOOP.Y Flow"`, `BOOT_FACTORY_1`.
- `firmware/src/app/engine.c` (+5): new `smk_trs_rt()`; changed `midi_in()`. `midi_in()` passes the clock on to the TRS jack; `smk_trs_rt()` is a weak stand-in for host builds without it.
- `firmware/src/app/main_fm1.c` (+202 −45): new `smk_kbank_lit()`, `ck_oct_step()`, `ck_knob1()`, `smk_clip_set()`, `SMK_KBANK_HOLD_MS 600u`; changed `fm1_timer5_irq()`, `smk_apc_led_set()`, `smk_apc_link_clear()`, `smk_clip_lcd_draw()`, `smk_pads()`, `smk_faders()`, `ck_send()`, `ck_q_run()`, `ck_key_notes()`, `ck_controls()`, `smk_clip_mode_poll()`, `smk_frame()`, and 3 more. KNOB BANK held for 600 ms switches Loopy mode; OCT− and OCT+ move the keys, and held, the rows of clips.
- `firmware/src/app/plat_fm1.c` (+38 −7): changed `plat_master()`, `plat_leds()`, `plat_midi_out()`, `plat_midi_pulse()`.
- `firmware/src/app/smk_clip_colour.h` (+6): new `tzr_clip_pad_level()`.
- `firmware/src/app/tzr_brand.h` (new, +22): new `TZR_NAME "LOOP.Y Flow"`, `TZR_BY "By TzR Flows"`, `TZR_VERSION "1.0"`, `TZR_MODEL "SMK37 ELITE"`.
- `firmware/src/app/ui.c` (+40 −6): new `tzr_drum_name()`, `tzr_audio`, `AUDIO_P`, `X0X_AUDIO_ROW 0`; changed `part_display()`, `part_name()`, `part_s()`, `pref_desc()`, `pref_get()`, `pref_set_impl()`, `global_section()`, `run_action()`, `release_label_box()`, `ACT_P`.
- `firmware/src/ble/ble_glue.h` (+2 −1): includes `../app/tzr_brand.h`.
- `firmware/src/gfx.c` (+63 −1): new `tzr_flower_band()`, `TZR_FL_CX 120`, `TZR_FL_CY 74`; changed `draw_boot_screen()`. The boot flower.
- `firmware/src/smk_trs_out.c` (new, +123): new `smk_trs_init()`, `trs_len()`, `smk_trs_put()`, `smk_trs_tick()`, `smk_trs_rt()`, `X0X_TRS_OUT BOARD_SMK37`, `TRS_RING 128u`, `TRS_STUCK_TICKS 30u`, `TRS_STUCK_MAX 4u`. MIDI out on the TRS jack, through a 128-byte ring.
- `firmware/src/usb.c` (+54 −6): new `STR4`, `STR5`, `X0X_SEQ_PORT 0`; changed `get_desc()`, `ep1_rx()`, `DEV_DESC`, `CFG_DESC`, `STR1`, `CFG_LEN`. A second USB-MIDI port (`X0X_SEQ_PORT`) and the ports' names (`STR4`, `STR5`).
- `firmware/src/usb_product_name.h` (+11 −4): new `TZR_NAME "LOOP.Y Flow"`, `TZR_VERSION "1.0"`; changed `X0X_USB_PRODUCT_TEXT`.
- `firmware/src/x0x.c` (+10): new `X0X_SEQ_PORT BOARD_SMK37`, `X0X_AUDIO_ROW BOARD_SMK37`, `X0X_CLIP_FADER_CC BOARD_SMK37`.
- `tools/build.py` (+3 −1): changed `build_app()`.
- Tests, in `tests/`: changed `apc40_pad_owner_test.py` (+7 −5), `boot_screen_test.c` (+1 −1), `host/clip_latency_equivalence_test.c` (+1), `host/smk_clip_isolation_test.py` (+46 −6), `host/smk_clip_knob_test.c` (+1), `host/ui_theme_test.c` (+1 −1), `host/usb_product_names_test.py` (+6 −4), `smk_apc40_test.py` (+9 −6), `smk_clip_idle_pad_test.py` (+4 −3).

**Packages**

Built by the owner with the JieLi tools (Windows, WSL Ubuntu) from `loopy-flow-1.0-build.sh`. The script makes:

- `LOOP.Y-Flow-1.0-SMK37-Elite-midi-only.fwsc`
- `LOOP.Y-Flow-1.0-SMK37-Elite-usb-audio.fwsc`
- `LOOP.Y-Flow-1.0-SMK37-Pro-midi-only.fwsc`

</details>
