# Changelog

## 1.0.16 (in testing)

- The keyboard's own USB ID, 0x1209/0x3737, for the public release. 1.0.4 to 1.0.15 used 0x0003, a test ID for private use. An iPad shows the keyboard as a new device once: set up Loopy Pro again.

## 1.0.15

- CLIP KEYS CH starts at 11 in a new or reset project. On channel 2, the low keys reached Loopy as the APC40's track 2 buttons. A saved project keeps its own channel.
- IDLE PADS starts at 2, down from 3: empty slots and stopped clips glow less.

## 1.0.13

- In Loopy mode the wheels send MIDI on the keys' channel: pitch bend, and the mod wheel as CC 1.

## 1.0.12

- KNOB SENS (GLOBE › KEYS + SCREEN): FINE, NORMAL, FAST or MAX. FAST is the default.
- The knob banks swapped: bank A, at power-on, is CC 110–117, and bank B is CC 102–109.
- PLAY NOTE (GLOBE › MIDI + CLOCK), off by default: PLAY outside Loopy mode sends its note only when it's on.

## 1.0.11

- The drum pads behave like drum pads. A pad lights up when you hit it, sends Note On at the hit's velocity, sends aftertouch while you press, and sends Note Off when you let go. Velocity follows a softer curve.
- Drums only: the bass parts don't show, and PARTS takes the place of AUDIO in GLOBE.
- The faders send CCs in the drum sequencer too.
- KEY SOUND starts at ALWAYS.

## 1.0.10

- PADS: DRUMS uses all 16 pads, each with its own colour and GM note, in Loopy mode too (hold FADER BANK).
- The pads' light stays steady.

## 1.0.9

- The pads can play the drums (PADS: DRUMS).
- In Loopy mode the lower panel shows the keyboard, with a MIDI OUT line under it.
- A new top bar and panel for the drum screen, and a MIDI MONITOR page.
- MIDI only: no sound engine. One drum machine, and a second one for MIDI.

## 1.0.8

- White clips that don't play no longer look as if they do. The loop length is measured again.
- One bar on the Loopy screen for each bar of the loop.
- CHORD plays chords in the lowest octave only.
- An animated boot flower.

## 1.0.7

- Empty pads glow less (IDLE PADS 3).
- A drum hit recorded with REC goes out over MIDI once.

## 1.0.6

- The clock comes from one port only, so the drums no longer run at double tempo when Loopy sends clock to both ports.
- The black keys send MIDI in the drum sequencer.
- A new drum screen, NO CLOCK on the Loopy screen, and a new waiting screen.

## 1.0.5

- A new Loopy screen: all 40 clips as rings, with recording, waiting and playing clips told apart.
- The loop length (LOOP BARS), and CC values and the CC map on the screen.

## 1.0.4

- A new USB identity with two ports, LOOP.Y Control and LOOP.Y Drums. The drum sequencer plays alongside Loopy.

## 1.0.3

- Empty pads glow in their colour (IDLE PADS).

## 1.0.1

- In Loopy mode the knobs and faders send CCs on channel 16, for MIDI Learn.
- The USB name has no version number.

## 1.0

- The LOOP.Y Flow name and boot flower. The keyboard starts in Loopy mode.
- KNOB BANK, held, switches Loopy mode on and off. OCT− and OCT+ move the keys, and when held, the pad rows.
- MIDI on the TRS jack and over Bluetooth, and support for the 0xB36014 flash chip.
