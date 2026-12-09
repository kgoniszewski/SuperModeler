# Brit Top Boost

Reference sound: an early-1960s 2x12 combo with four EL84s and the "top boost" treble/bass circuit.
Product names are trademarks of their owners, are not associated with SuperModeler, and are used here
only to identify the sound that served as a reference.

Block id `amp.brit_top_boost`. Knobs: Volume, Treble, Bass, Cut.

## Signal path

| Stage | Model | Kind |
| --- | --- | --- |
| V1 gain stage (12AX7) | `TriodeStage`: B+ 265 V, Rp 220 k, Rk 1.5 k / 25 µF | Circuit |
| Volume | 1 M audio pot (the channel volume feeds the top boost stage) | Gain with glide |
| Top boost gain stage | `TriodeStage`: Rp 220 k, Rk 1.5 k / 25 µF | Circuit |
| Cathode follower | Grey-box limiter | Grey-box |
| Treble / Bass | `AmpDesign::Network`: 50 pF treble feed, 1 M treble and bass pots, 100 k / 10 k divider, 22 nF caps | Circuit (MNA), **provisional topology** |
| Mixer stage | `TriodeStage`: Rp 220 k, Rk 1.5 k unbypassed | Circuit |
| Mixing network | x0.04 into the phase inverter, tuned (see below) | Linear |
| Cut | 250 k pot + 4.7 nF, modelled as a shelving low-pass before the PI | Circuit (MNA) |
| PI + 4 x EL84 | Cathode bias near class A, no global feedback | Grey-box |
| Supply | Tube rectifier: 25 % sag, preamp follows at 60 % | Grey-box |
| Output transformer / speaker | High-pass 70 Hz, +3 dB at 100 Hz, low-pass 7 kHz | Grey-box |

## Open points

- **Tone network topology.** The part values (50 pF, two 1 M pots, 100 k, 10 k, 22 nF) are the
  commonly quoted ones, but how they connect could not be confirmed from a text source; the original
  drawing is an image. The current network gives a strong treble shelf and a broad bass control. It
  should be checked against the original schematic before the listening tests.
- **Cut** sits across the phase inverter's plates in the real amp, i.e. after the PI's own
  clipping. Here it is before the PI, so it also changes how hard the PI is driven at high
  frequencies.
- **Mixing network gain (x0.04)** was tuned so the amp is clean at Volume 1 with a single-coil level
  (0.1 V), crunches from about 3 and is fully broken up from 5, which is how the reference amp is
  usually described. Without global feedback the power section reaches full output with about 1 V
  at the PI input.

## Measured behaviour (sine at 220 Hz, Treble 6, Bass 5, Cut 3)

THD, and output level as a fraction of full power:

| Volume | Input 0.05 V | Input 0.1 V | Input 0.2 V |
| --- | --- | --- | --- |
| 1 | 0.4 % / 0.11 | 1.2 % / 0.21 | 4.2 % / 0.38 |
| 2 | 1.8 % / 0.26 | 6.1 % / 0.45 | 14.6 % / 0.63 |
| 3 | 5.8 % / 0.44 | 14.2 % / 0.62 | 25.9 % / 0.71 |
| 5 | 20.3 % / 0.68 | 32.0 % / 0.73 | 38.6 % / 0.73 |
| 10 | 41.2 % / 0.73 | 41.7 % / 0.73 | 41.5 % / 0.73 |
