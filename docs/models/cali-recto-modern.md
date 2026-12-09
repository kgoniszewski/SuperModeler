# Cali Recto Modern

Reference sound: a 1990s high-gain head with selectable diode or tube rectifier, Modern channel.
Product names are trademarks of their owners, are not associated with SuperModeler, and are used here
only to identify the sound that served as a reference.

Block id `amp.cali_recto_modern`. Knobs: Gain, Treble, Middle, Bass, Presence, Master, Tube
Rectifier (switch).

Component values are typical of this family of circuits as described in public analyses, not taken
from one measured unit; the interstage dividers were tuned to the gain structure the reference is
known for (see below).

## Signal path

| Stage | Model | Kind |
| --- | --- | --- |
| V1A input stage (12AX7) | `TriodeStage`: B+ 400 V, Rp 100 k, Rk 1.5 k / 22 µF | Circuit |
| Gain network | 1 M audio pot with a 180 pF bright cap across its top, driven from V1A's plate resistance | Circuit (MNA) |
| V2A gain stage | Rp 100 k, Rk 1.5 k / 1 µF (lows partly unbypassed) | Circuit |
| Divider | x0.3 | Linear, tuned |
| V2B cold stage | Rp 100 k, Rk 10 k unbypassed, 470 k series grid resistor | Circuit |
| Divider | x0.15 | Linear, tuned |
| V3A gain stage | Rp 100 k, Rk 1.5 k / 0.68 µF, 470 k series grid resistor | Circuit |
| Cathode follower | Grey-box limiter | Grey-box |
| Tone stack | FMV: 500 pF / 22 nF / 22 nF, 47 k slope, 250 k / 250 k / 25 k pots | Circuit (MNA), verified vs ngspice |
| Master | 1 M audio pot | Gain with glide |
| PI + 4 x 6L6 | Long-tail PI, fixed bias, push-pull; feedback 2.5 V, presence corner 2.5 kHz | Grey-box |
| Rectifier | Diode: 10 % sag. Tube: 30 % sag (softer attack, less output when cranked) | Grey-box |
| Output transformer / speaker | High-pass 50 Hz, +3 dB at 90 Hz, low-pass 8 kHz | Grey-box |

Raw and Vintage modes of the reference are not modelled yet.

## Measured behaviour (sine at 220 Hz, Treble 6, Middle 4, Bass 6, Presence 5, Master 4)

THD, and output level as a fraction of full power:

| Gain | Input 0.05 V | Input 0.1 V | Input 0.2 V |
| --- | --- | --- | --- |
| 1 | 0.4 % / 0.03 | 0.8 % / 0.06 | 1.9 % / 0.12 |
| 2 | 1.0 % / 0.08 | 4.3 % / 0.15 | 17.7 % / 0.23 |
| 3 | 3.8 % / 0.14 | 17.3 % / 0.23 | 23.6 % / 0.28 |
| 6 | 25.1 % / 0.29 | 29.8 % / 0.29 | 32.0 % / 0.28 |
| 10 | 31.6 % / 0.30 | 31.9 % / 0.31 | 34.1 % / 0.32 |

At Master 10 and a hot input the output reaches 0.84 of full power with the diode rectifier and
0.71 with the tube rectifier.
