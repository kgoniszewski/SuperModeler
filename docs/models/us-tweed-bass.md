# US Tweed Bass

Reference sound: a late-1950s 4x10 tweed bass/guitar amp (the 5F6-A circuit). Product names are
trademarks of their owners, are not associated with SuperModeler, and are used here only to identify
the sound that served as a reference.

## Signal path

| Stage | Model | Kind |
| --- | --- | --- |
| V1 gain stage (12AX7) | `TriodeStage`: Rp 100 k, Rk 820 / 25 µF, grid stopper 68 k, 20 nF into 1 M | Circuit (nodal, Newton) |
| Volume | 1 M audio-taper pot as a divider | Circuit (approx.: no loading change) |
| V2 gain stage (12AX7) | `TriodeStage`: Rp 100 k, Rk 820 / 25 µF | Circuit, see simplifications |
| Cathode follower | Asymmetric soft limit (grid current on positive swings) | Grey-box |
| Tone stack | `ToneStack`: FMV, 250 pF / 20 nF / 20 nF, 56 k slope, 250 k / 1 M / 25 k pots | Circuit (MNA), verified vs ngspice |
| Phase inverter + 2 x 6L6 | `PowerAmp`: push-pull class AB, crossover, plate saturation | Grey-box |
| Supply | Sag from average current draw; preamp supply follows at half depth | Grey-box |
| Feedback + presence | Global NFB, presence removes highs from the feedback | Grey-box |
| Output transformer / speaker | High-pass 55 Hz, +3 dB at 110 Hz, low-pass 9 kHz | Grey-box |

Everything runs at 4x oversampling (192 kHz at a 48 kHz session).

Since M3a the model is a description (`sm::amp::designs::usTweedBass()`) run by the shared
`sm::amp::TubeAmp`; block id `amp.us_tweed_bass`, knobs Volume, Treble, Middle, Bass, Presence.

## Simplifications to revisit

- V2 is AC-coupled into a 1 M load; in the real circuit it is DC-coupled to the cathode follower,
  which sets its own bias and clipping. A combined V2 + follower circuit model is the next step.
- The power section is grey-box. A circuit model of the long-tail pair and output stage would
  improve the feel of power-amp breakup.
- Only the "Normal" channel; the bright channel and channel jumping come later.

## Power-amp feedback fix (M3a)

Up to M2 the global feedback used the previous output sample. At these loop gains (above 1 at the
idle point) that loop oscillates at the Nyquist frequency; the oscillation was filtered out before
the output, so it was not audible directly, but it used up part of the power section's headroom.
From M3a the feedback loop is solved within each sample (Newton on one equation, 2.2 iterations per
sample on average). The tweed's measured THD changed by less than 0.5 percentage points, and the
golden test values were updated.

## Measured behaviour (sine at 220 Hz, Volume knob 0..1)

| Volume | Input 0.05 V: THD | Input 0.2 V: THD |
| --- | --- | --- |
| 0.1 | 0.2 % | 1.3 % |
| 0.3 | 1.5 % | 16.6 % |
| 0.5 | 9.4 % | 34.1 % |
| 0.8 | 34.3 % | 39.8 % |

Clean at low volume, early breakup from the middle of the knob: the expected tweed character.
