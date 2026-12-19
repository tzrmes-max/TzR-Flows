# Changelog

LOOP.Y Flow turns DnBOX 0.0.26 into a MIDI controller for Loopy Pro on the M-VAVE SMK-37. This log keeps every version: what changed, why, and how it was checked.

## The work at a glance

- **19 versions in 9 days,** from 1.0 on December 12 to 1.0.18 on December 20, 2026, with a second take of the screen version, 1.0.17B, between them. One of them, 1.0.14, was built and then dropped.
- **92 files against DnBOX 0.0.26:** 36 new and 56 changed. The firmware gained 2,939 lines and lost 249. The tests gained 3,299 lines, including 21 new host tests.
- **Every version is checked the same way.** It's applied to a clean copy of DnBOX 0.0.26, the locked settings and the original inputs are verified, and the firmware is compiled for the Elite and the Pro. Then the tests for the parts that changed run, and on most versions the full host suite too, about 450 tests. The suite's only failures are 4 or 5 tests that also fail on the original DnBOX, because of the test environment.
- **Tested on the keyboard before the website.** A new version goes on the website only after it has been tested on the keyboard. The website shows the version in `web/RELEASED`.
- **Built alongside the firmware:** the web installer, the website, and a simulator that runs the firmware's own code in the browser.

| Version | In short |
| --- | --- |
| [1.0.18](#1018-in-testing) | The bars stop with Loopy, and SCRNCAST sends far less. In testing |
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
- The full suite ran to 314 tests, with only the known environment failures.

## 1.0.14 (dropped)

**What it tried**

- A third USB port, LOOP.Y Keys, for the keys alone, with a new USB ID (0x0004).

**Why it was dropped**

- The iPad would show it as one more device to set up. Channel 11 and Loopy's Channel Filter keep the keys apart without one, in 1.0.15.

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

## 1.0.7

**What changed**

- Empty pads glow less: IDLE PADS starts at 3 instead of 4.
- A drum hit from the black keys, recorded with REC, goes out over MIDI once.

**Why**

- In 1.0.6 the recorded step sent the hit again in the same pass, so it played twice. Hits recorded from external MIDI stay as in DnBOX.

**Checked**

- 124 tests of the sequencer, MIDI, Loopy mode and the interface, with a new test: a recorded key hit goes out once, and external MIDI works as before.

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

## 1.0.4

**What changed**

- A new USB identity (ID 0x0003). The keyboard appears as LOOP.Y Flow SMK37 ELITE, with two ports: LOOP.Y Control and LOOP.Y Drums.
- In Loopy mode the drum sequencer keeps playing on LOOP.Y Drums, in sync with Loopy's clock.
- With AUDIO off, the settings say DRUM and DRUM 2 instead of 909 and 808.

**Why**

- iOS remembered the name X0X FM-1 from DnBOX's USB ID, and showed both ports as one device. Drums on MIDI channel 1 then looked to Loopy like clip presses. 1.0.2 and 1.0.3 silenced the drums in Loopy mode; the new ID fixes the cause.

**Checked**

- 32 tests of MIDI, the pads, USB and Loopy mode, with new tests for the names in MIDI mode and for empty pads. The USB descriptors are valid, with ID 0x0003.

## 1.0.3

**What changed**

- Empty slots and stopped clips glow in their group's full colour, 5 to 16 times brighter than before. IDLE PADS (GLOBE › KEYS + SCREEN) sets it from 0 to 8, and starts at 4.

**Why**

- So the clip grid stays visible on the pads.

## 1.0.2

**What changed**

- The drum sequencer was silenced in Loopy mode.

**Why**

- The drums reached Loopy as clip presses. 1.0.4 fixed the cause with a new USB ID, and brought the drums back.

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

## 1.0

**What it is**

- The LOOP.Y Flow name and boot flower. The keyboard starts in Loopy mode.
- KNOB BANK, held, switches Loopy mode on and off. OCT− and OCT+ move the keys an octave, and when held, show other rows of clips on the pads.
- From earlier TzR Flows work: MIDI on the TRS jack and over Bluetooth, and support for the 0xB36014 flash chip.

**Checked**

- The full suite: 429 tests passed. 4 fail on the original DnBOX too, because of the test environment.
