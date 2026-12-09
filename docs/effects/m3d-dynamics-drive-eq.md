# Compressor, Green Drive and Parametric EQ (M3d)

## Compressor (`dyn.compressor`)

Feed-forward compressor, stereo with a linked detector (the louder channel drives both).

- Detector: per-sample peak in dB.
- Static curve: threshold, ratio, fixed 6 dB soft knee.
- Attack and release smooth the gain reduction in dB, so the release sounds even at any depth.
- Level is manual make-up gain (−12 to +24 dB).

| Knob | Range | Default |
|---|---|---|
| Threshold | −60…0 dB | −20 dB |
| Ratio | 1…20 (log) | 4 |
| Attack | 0.1…100 ms (log) | 10 ms |
| Release | 10…1000 ms (log) | 150 ms |
| Level | −12…+24 dB | 0 dB |

`CompressorBlock::getGainReductionDb()` is ready for a meter in the UI.

## Green Drive (`drive.green`)

The clipping stage of a classic green overdrive, as a circuit, plus a grey-box tone section.
Mono, 4x oversampled like the amps; latency is reported to the host.

Clipping stage (`sm::fx::GreenDriveStage`): a non-inverting op-amp.
- Input leg: 4.7 kΩ + 47 nF to ground. This is what gives the mid hump: gain rises above about 720 Hz.
- Feedback: 51 kΩ + Drive (500 kΩ audio-taper pot), in parallel with 51 pF and two anti-parallel
  silicon diodes (Is 2.52 nA, n 1.752).
- The op-amp is ideal, except for a soft clamp at ±4.5 V rails.
- Each sample:
  - The input-leg current comes from the leg's trapezoidal capacitor state, with no iteration.
  - The feedback voltage solves `gF·v + Cf·dv/dt + 2·Is·sinh(v/nVt) = i` by Newton's method,
    bracketed so it always converges.
  - Output = input + feedback voltage. The clean signal is always mixed in, as in the pedal.

After the stage, at the base rate:
- The pedal's 1 kΩ / 0.22 µF low-pass (723 Hz).
- Tone as a high shelf at 1.2 kHz, 0 to +20 dB. This is grey-box: the real tone circuit is an
  active filter, and this approximates its range from dark to near-flat up to about 3 kHz.
- Level: audio taper, ×2 at full. With Level at 5, small signals come out at about unity.

Measured (500 Hz sine, Tone and Level at 5):

| Input peak | Drive 0 | Drive 5 | Drive 10 |
|---|---|---|---|
| 0.03 V | +0.2 dB | +3.4 dB | +5.2 dB |
| 0.3 V | −8.6 dB | −8.5 dB | −8.4 dB |

With Drive at 10, H3/H1 on a 50 mV, 220 Hz tone is about 20 %.

Open points for the listening tests:
- The tone section is grey-box. It can be replaced by the real active tone network as a
  `Network` once the voicing is confirmed by ear.
- There is no input buffer or output stage colouring yet.

## Parametric EQ (`eq.parametric`)

Studio EQ, stereo, built from RBJ biquads (shelves with slope 1). In order:

| Band | Knobs | Ranges |
|---|---|---|
| Low cut | frequency | 20…500 Hz, 12 dB/oct |
| Low shelf | frequency, gain | 40…500 Hz, ±15 dB |
| Mid 1 | frequency, gain, Q | 100…2000 Hz, ±15 dB, Q 0.3…5 |
| Mid 2 | frequency, gain, Q | 500…8000 Hz, ±15 dB, Q 0.3…5 |
| High shelf | frequency, gain | 1…16 kHz, ±15 dB |
| High cut | frequency | 2…20 kHz, 12 dB/oct |
| Level | gain | ±12 dB |

At the defaults the EQ is flat within 0.1 dB from 100 Hz to 5 kHz. Settings glide in
normalised-knob space, with coefficients updated every 32 samples, so sweeps don't click.
`magnitudeAt()` gives the current curve for a future EQ display.

## CPU (x86 cloud runner, 48 kHz, 64-sample blocks)

| Chain | % of one core |
|---|---|
| Compressor alone | 0.12 |
| Green Drive alone | 2.4 |
| Parametric EQ alone | 0.09 |
| Compressor, Green Drive, Cali Recto Modern, cab, EQ, delay | 18.6 |
