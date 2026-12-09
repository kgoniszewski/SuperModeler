# US Clean Twin

Reference sound: a mid-1960s 2x12 "blackface" combo, normal channel (the AB763 circuit). Product
names are trademarks of their owners, are not associated with SuperModeler, and are used here only
to identify the sound that served as a reference.

Block id `amp.us_clean_twin`. Knobs: Volume, Treble, Middle, Bass, Bright (switch).

## Signal path

| Stage | Model | Kind |
| --- | --- | --- |
| V1A gain stage (12AX7) | `TriodeStage`: B+ 270 V, Rp 100 k, Rk 1.5 k / 25 µF, 34 k input (two 68 k in parallel) | Circuit (nodal, Newton) |
| Tone stack | FMV fed straight from the plate: 250 pF / 100 nF / 47 nF, 100 k slope, 250 k / 250 k / 10 k pots, source 38 k (plate output resistance) | Circuit (MNA), verified vs ngspice |
| Volume + Bright | 1 M audio pot with a 120 pF cap across its top, switched | Circuit (MNA) |
| V1B gain stage (12AX7) | `TriodeStage`: Rp 100 k, Rk 1.5 k / 25 µF, 22 nF into 1 M | Circuit |
| Mixing network | 220 k mixing resistor into the phase-inverter grid: x0.45 | Linear |
| Phase inverter + 4 x 6L6 | `PowerAmp`: long-tail PI gain 25, fixed bias, push-pull class AB | Grey-box |
| Feedback | Global NFB, stronger than the tweed (4.5 V at full output), no presence control | Grey-box |
| Supply | Solid-state rectifier: little sag (8 %), preamp follows at 30 % | Grey-box |
| Output transformer / speaker | High-pass 45 Hz, +3 dB at 95 Hz, low-pass 10 kHz | Grey-box |

Everything runs at 4x oversampling.

The tone stack loads V1A's plate directly. The stage is modelled unloaded (its open-circuit plate
voltage) and the tone stack sees the plate's output resistance as its source, which is the
Thevenin equivalent of the same connection for the linear part.

## Simplifications to revisit

- Normal channel only: no vibrato channel, reverb or tremolo (those will be separate blocks).
- The mixing network is a fixed gain; the real one also sees the other channel's plate.
- Power section grey-box, as in the tweed model.

## Measured behaviour (sine at 220 Hz, Treble 6, Middle 5, Bass 4, Bright off)

THD, and output level as a fraction of full power:

| Volume | Input 0.1 V | Input 0.2 V | Input 0.5 V |
| --- | --- | --- | --- |
| 2 | 0.4 % / 0.02 | 0.7 % / 0.04 | 1.8 % / 0.09 |
| 4 | 0.3 % / 0.06 | 0.7 % / 0.12 | 1.7 % / 0.30 |
| 6 | 0.7 % / 0.17 | 1.0 % / 0.32 | 7.1 % / 0.69 |
| 8 | 1.3 % / 0.40 | 7.3 % / 0.69 | 28.1 % / 0.83 |
| 10 | 12.2 % / 0.75 | 27.8 % / 0.83 | 37.6 % / 0.84 |

Clean up to the middle of the Volume knob, breakup only near full power: the opposite end of the
scale from the tweed, which is already at 14–17 % THD at Volume 3 with the same input. At the same
knob position the twin is much quieter, like the real amp, whose loudness comes from its headroom.

The Bright switch lifts 4 kHz by about 10 dB at Volume 3 and has no effect at Volume 10, where
the pot's top section (which the cap bypasses) is shorted.
