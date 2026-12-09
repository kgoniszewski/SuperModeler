# Brit 800

Reference sound: an early-1980s 100 W master-volume head (the 2203 circuit), high input. Product
names are trademarks of their owners, are not associated with SuperModeler, and are used here only
to identify the sound that served as a reference.

Block id `amp.brit_800`. Knobs: Gain (preamp volume), Treble, Middle, Bass, Presence, Master.

## Signal path

| Stage | Model | Kind |
| --- | --- | --- |
| V1B input stage (12AX7) | `TriodeStage`: B+ 300 V, Rp 100 k, Rk 2.7 k / 0.68 µF (bass partly unbypassed), 68 k grid stopper | Circuit |
| Gain network | 470 k with a 470 pF treble peaker, in series with the 1 M audio Gain pot; driven from V1B's plate resistance | Circuit (MNA) |
| V1A "cold clipper" | `TriodeStage`: Rp 100 k, Rk 10 k unbypassed: biased cold, clips the negative half early | Circuit |
| V2A gain stage | `TriodeStage`: Rp 100 k, Rk 820 / 0.68 µF, 470 k series grid resistor | Circuit |
| V2B cathode follower | Grey-box limiter | Grey-box |
| Tone stack | FMV: 470 pF / 22 nF / 22 nF, 33 k slope, 220 k / 1 M / 25 k pots | Circuit (MNA), verified vs ngspice |
| Master | 1 M audio pot | Gain with glide |
| PI + 4 x EL34 | Long-tail PI, fixed bias, push-pull | Grey-box |
| Feedback + presence | Global NFB 3 V at full output, presence corner 2.5 kHz | Grey-box |
| Supply | Solid-state rectifier: 12 % sag | Grey-box |
| Output transformer / speaker | High-pass 60 Hz, +3 dB at 110 Hz, low-pass 8 kHz | Grey-box |

## Simplifications to revisit

- V2A is AC-coupled into the follower; in the real amp it is DC-coupled, which shifts the
  follower's bias and clipping (the same simplification as in the tweed model).
- The 2203 uses four EL34s; the grey-box power section does not distinguish tube count except
  through its constants.

## Measured behaviour (sine at 220 Hz, Treble 6, Middle 5, Bass 5, Presence 5, Master 5)

THD, and output level as a fraction of full power:

| Gain | Input 0.05 V | Input 0.1 V | Input 0.2 V |
| --- | --- | --- | --- |
| 2 | 1.0 % / 0.05 | 1.3 % / 0.10 | 2.1 % / 0.20 |
| 4 | 1.4 % / 0.17 | 3.4 % / 0.32 | 12.8 % / 0.44 |
| 6 | 7.2 % / 0.38 | 16.2 % / 0.48 | 21.8 % / 0.54 |
| 8 | 18.3 % / 0.51 | 22.9 % / 0.55 | 24.4 % / 0.57 |
| 10 | 23.5 % / 0.56 | 24.6 % / 0.56 | 25.6 % / 0.55 |

Distortion comes from the preamp; the power section stays below clipping at Master 5 and joins in
above about Master 7.
