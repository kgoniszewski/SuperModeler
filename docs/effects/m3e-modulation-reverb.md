# Chorus, Spring Reverb and Hall Reverb (M3e)

All three blocks are stereo. A mono signal is copied to both sides before the block runs.
Mix works as in the delay: dry = 1 − mix, wet = mix.

## Chorus (`mod.chorus`)

- Two delay lines, one per side, each modulated by a sine LFO. The right LFO runs 90° after the
  left one, so the sides move apart.
- Centre delay is 7 ms. Depth swings it by up to ±4 ms.
- Reads use cubic interpolation, followed by a one-pole Tone low-pass on the wet signal (BBD-like
  darkening when Tone is turned down).

| Knob | Range | Default |
|---|---|---|
| Rate | 0.1…5 Hz (log) | 0.8 Hz |
| Depth | 0…100 % | 50 % |
| Mix | 0…100 % (100 % = vibrato) | 50 % |
| Tone | 2…20 kHz (log) | 8 kHz |

## Spring Reverb (`reverb.spring`)

A grey-box tank with one spring per side (round trips of 33.3 ms and 39.7 ms). Each spring is:

1. **Dwell**: a soft clipper, `tanh(g·x)/√g` with g from 1 to 10. This plays the role of the tank
   driver tube. Higher Dwell means a louder tank that compresses more.
2. **Dispersion**: 30 stretched first-order all-passes, `y[n] = a·x[n] + x[n−K] − a·y[n−K]`, with
   a = 0.6 and K = fs / 8 kHz.
   - Group delay rises with frequency up to about 4 kHz. This gives the spring's chirp ("drip").
   - The approach follows Välimäki, Parker and Abel's dispersive all-pass spring models.
3. **Round-trip loop**:
   - A delay line, then a Tone low-pass (the spring's high-frequency loss on every pass).
   - A 40 Hz high-pass, so the loop does not build up rumble.
   - Feedback set so that the level falls 60 dB in Decay seconds.

| Knob | Range | Default |
|---|---|---|
| Dwell | 0…10 | 5 |
| Decay | 0.5…6 s (log) | 2 s |
| Tone | 1.5…6 kHz (log) | 3.5 kHz |
| Mix | 0…100 % | 25 % |

Decay is exact at low frequencies. Higher frequencies decay faster, as in a real tank: measured
on a 300 Hz burst with Tone at 6 kHz, Decay 1 s gives 1.0 s and Decay 4 s gives 3.5 s.

Open points for the listening tests:
- The chirp strength (a, number of all-passes).
- The spring lengths.
- Whether to add the "ripple" of a second, shorter spring per side.

## Hall Reverb (`reverb.hall`)

Signal path:
1. Mono input (L+R)/2.
2. Pre-delay (it glides when changed).
3. Four series Schroeder all-pass diffusers (4.8, 3.6, 12.7 and 9.3 ms, g 0.6).
4. An 8-line feedback delay network:
   - Lines of 31–74 ms, mixed by an orthonormal Hadamard matrix (fast Walsh-Hadamard transform).
   - A per-line gain for the set RT60.
   - A per-line one-pole Damping low-pass.
   - Four lines are slowly modulated (±0.25 ms, 0.5–0.9 Hz), so the tail doesn't ring metallic.
5. Outputs: left takes the even lines and right the odd lines, with alternating signs, which
   makes the two sides decorrelated.

| Knob | Range | Default |
|---|---|---|
| Decay | 0.5…10 s (log) | 2.5 s |
| Pre-delay | 0…200 ms | 20 ms |
| Damping | 1…16 kHz (log) | 6 kHz |
| Mix | 0…100 % | 25 % |

Measured (300 Hz burst, Damping 16 kHz): Decay 1 s gives 0.92 s, and Decay 3 s gives 3.09 s.

## CPU (x86 cloud runner, 48 kHz, 64-sample blocks)

| Chain | % of one core |
|---|---|
| Chorus alone | 0.15 |
| Spring Reverb alone | 0.57 |
| Hall Reverb alone | 0.57 |
| Green Drive, US Clean Twin, cab, chorus, delay, hall | 10.2 (about 5.7 % on an M1) |
