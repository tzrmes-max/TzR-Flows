<img src="web/assets/tzr-flows-256.png" width="96" align="right" alt="TzR Flows">

# LOOP.Y Flow

Full native integration between the M-VAVE SMK-37 and Loopy Pro, in free firmware. By TzR Flows: [YouTube](https://www.youtube.com/@tzrflows4237) · [Facebook](https://www.facebook.com/p/Tzr-Flows-100083032037176/)

![LOOP.Y Flow on an SMK-37 Elite, with Loopy Pro on the iPad](docs/images/loopy-flow-rig.jpg)

> [!NOTE]
> **Coming next.** The sound engines aren't in LOOP.Y Flow yet: this release is MIDI-only. A whole project of original analog samples is underway for it, and there are many more surprises to come.

## What it does

- **Clips, in sync with Loopy.** The keyboard talks to Loopy Pro as an APC40 mkII. The 16 pads launch and record clips in Loopy's colours. The screen finds the clips in your Loopy project automatically, and shows each one as it plays, records or waits to start, with a counter for the bars of the loop.
- **Keys for your instruments.** Scales, chords and an arpeggiator, with latch. Chords play from the lowest octave, single notes above it. The wheels send pitch bend and modulation (CC 1).
- **Drum pads.** Hold FADER BANK and the 16 pads become drum pads, each with its own colour and GM note, with velocity and aftertouch.
- **Drum sequencer.** A built-in step sequencer plays your drum app in time with Loopy's clock, on its own USB port.
- **Knobs and faders.** Eight knobs and four faders, each in two banks, send CCs for MIDI Learn. KNOB SENS sets how fast the knobs move.
- **MIDI only, for now.** There's no sound engine yet. The keyboard sends MIDI over USB and the TRS jack, and a MIDI monitor shows what goes out. There's no Bluetooth support for now.

Every version, what changed in it and why: [CHANGELOG](CHANGELOG.md).

## Install

1. Open the installer in Chrome or Edge on a computer, or in Chrome on Android: **https://tzrmes-max.github.io/TzR-Flows/install/**
2. Connect the keyboard straight to the computer with a USB cable.
3. Follow the six steps on the page. It shows how far the install is, and what to do if it gets stuck.

Rather use an app? **M-Flasher**, free for Windows, macOS and Linux, installs the same `.fwsc` file: **https://tzrmes-max.github.io/TzR-Flows/flasher/**

The SMK-37 Elite is supported. The package for the SMK-37 Pro is included, but it hasn't been tried on a Pro yet.

Want to see it first? The simulator runs LOOP.Y Flow's own code in your browser: **https://tzrmes-max.github.io/TzR-Flows/#try**

## The screen version (alpha)

**ALPHA, experimental, for testing only.** SCRNCAST, `LOOP.Y-Flow-…-SMK37-Elite-SCRNCAST.fwsc` (1.0.17: `…-screen.fwsc`), is the Elite firmware plus its screen, live in a viewer page: on iPad in the free MIDIWeb Browser app next to Loopy Pro, or floating inside Loopy in its plugin, MIDIWeb Player; or in Chrome or Edge on a computer. MIDI always goes first, and nothing is sent while no viewer is open. If anything goes wrong, install the STABLE version, `…-midi-only.fwsc`, again.

To float it inside Loopy Pro: load **MIDIWeb Player**, set its MIDI in to **LOOP.Y Drums, channel 15 only** and its MIDI out to **LOOP.Y Drums**, and open the viewer page in it. Keep your drum app on its own channel, not all channels. iOS doesn't pass SysEx to plugins, so there the screen comes on channel 15.

The whole guide, a side project of its own: **https://tzrmes-max.github.io/TzR-Flows/mirror/**

## Set up Loopy Pro

The keyboard shows up as **LOOP.Y**, with two USB MIDI ports: **LOOP.Y Control** and **LOOP.Y Drums** (the screen version adds **LOOP.Y Screen**). Since 1.0.21; before, it was LOOP.Y Flow SMK37 ELITE.

Tested in December 2026 with Loopy Pro 2.1 and 2.0.5.

1. Add an **APC40 mkII** controller on **LOOP.Y Control**.
2. **Synchronization › MIDI Clock Destinations:** LOOP.Y Drums.
3. Your drum app: MIDI source **LOOP.Y Drums**, channel 10.
4. Your keys instrument: MIDI source **LOOP.Y Control**, **Channel Filter 11**. The keys and wheels play it, and the clip pads don't.

## Controls in Loopy mode

| Control | What it does |
| --- | --- |
| KNOB BANK, hold | Switch between Loopy mode and the drum sequencer |
| KNOB BANK, press | Knob bank A (CC 110–117) or B (CC 102–109), on channel 16 |
| FADER BANK, press | Fader bank A (CC 24–27) or B (CC 28–31), on channel 16 |
| FADER BANK, hold | Pads: clips or drums |
| OCT− or OCT+ | Move the keys an octave. Hold: show other rows of clips on the pads |
| GLOBE | Settings: KNOB SENS, IDLE PADS, LOOP BARS, CLIP KEYS CH, MIDI MONITOR and more |
| OCT− and OCT+ together, 5 seconds | Update mode |

## Back to the original firmware

Download the M-VAVE firmware from [m-vave.com/download](https://www.m-vave.com/download), then install it with the installer's option for a file from your computer.

## Build it yourself

The firmware builds on Ubuntu, or in WSL on Windows, with the JieLi toolchain. `bash tools/loopy-flow-build.sh` makes the packages for the Elite and the Pro (`.fwsc`).

The website, with the installer and the simulator: `sh tools/simulator/build.sh /tmp/sim.html`, then `python3 tools/make_loopy_site.py site --sim /tmp/sim.html`. The site shows the version in `web/RELEASED`, and its simulator must be that version: each new version is tested on the keyboard before it goes on the site.

## Made with thanks

LOOP.Y Flow is my thank-you to [Loopy Pro](https://loopypro.com), the DAW that changed my world over the last few years, and to Michael Tyson, its developer. I made it for the wonderful community that has grown around Loopy Pro.

All the work was done with love, and LOOP.Y Flow is offered free to the whole community. The many hours that went into it were for that community. Thank you, too, to everyone who has already given their own time to it, for free. I'm open to interesting collaborations, and LOOP.Y Flow will keep getting better, for all of us.

Missing something? [Ask for it on the roadmap page](https://tzrmes-max.github.io/TzR-Flows/requests/): every request reaches me, and what many of you ask for moves up the list.

The open-source revolution is changing the rules of the game again. Together, we can build really impressive tools, made to fit each one of us.

— TzR Flows

Demo videos, live looping and ways to get in touch: [TzR Flows on YouTube](https://www.youtube.com/@tzrflows4237) · [TzR Flows on Facebook](https://www.facebook.com/p/Tzr-Flows-100083032037176/)

### Thanks

- [Loopy Pro](https://loopypro.com), the looper and DAW that LOOP.Y Flow was made for, and [the community](https://loopypro.com/community/) around it.
- [DnBOX](https://github.com/gobbajogger/DnBOX), the firmware LOOP.Y Flow is built on, and [Felucca](https://github.com/hugelton/Felucca), which DnBOX grew from. Thank you to their authors, whose notices are in the source. The other open-source code in the firmware, and its authors, are listed in [LICENSING](LICENSING.md).
- M-VAVE, for the SMK-37.
- [M-Flasher](https://jvitkauskas.github.io/m-apps/flasher/), a separate app by jvitkauskas, for a second way to install.
- [MIDIWeb Browser](https://apps.apple.com/app/midiweb-browser/id6757226617), the iPad app that shows the Screen Mirror.

## License

LOOP.Y Flow is free software under the GNU General Public License v3: see [LICENSE](LICENSE). It's a modified version of DnBOX, as [NOTICE](NOTICE.md) says. It comes with no warranty, and you install it at your own risk. Where each part of the code comes from, and its authors and license: [LICENSING](LICENSING.md). The licenses that come with each package are also on the website, next to the packages: [firmware/licenses](https://tzrmes-max.github.io/TzR-Flows/firmware/licenses/).

M-VAVE, SMK-37, Loopy Pro and APC40 are trademarks of their owners. LOOP.Y Flow isn't affiliated with them.
