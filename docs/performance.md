# CPU cost

`sm_bench` measures the whole M1 chain and each of its parts on a synthetic guitar signal, as a
percentage of one core in real time (48 kHz, 4x oversampling, so the amp runs at 192 kHz). CI runs
it on Linux and on the Apple Silicon runner and writes the numbers to the job summary.

```
cmake --build build --config Release --target sm_bench
./build/tools/Release/sm_bench            # Xcode; ./build/tools/sm_bench with Make/Ninja
./build/tools/Release/sm_bench --block 32 # smaller host buffer
```

## M1 results (US Tweed Bass + built-in cab)

x86 container (Xeon 2.3 GHz), block 128:

| Part | Start of M1e | Solver tuning | + lookup tables |
| --- | --- | --- | --- |
| Whole chain | 21.4 % | 15.4 % | 12.3 % |
| Oversampler up + down | 1.8 % | 1.9 % | 1.9 % |
| Triode V1 | 7.3 % | 4.5 % | 3.3 % |
| Triode V2 | 7.8 % | 4.7 % | 3.5 % |
| Tone stack | 0.5 % | 0.5 % | 0.6 % |
| Power amp | 3.2 % | 3.2 % | 1.8 % |
| Cabinet IR | 0.9 % | 0.9 % | 0.9 % |

Real hardware, Mac mini (Apple Silicon), block 128, after solver tuning (before the tables):

| Part | Mac mini |
| --- | --- |
| Whole chain | 8.6 % |
| Oversampler up + down | 0.7 % |
| Triode V1 | 2.8 % |
| Triode V2 | 3.0 % |
| Tone stack | 0.3 % |
| Power amp | 1.7 % |
| Cabinet IR | 0.5 % |

GitHub's virtual Apple M1 runner after solver tuning: 19–22 % for the whole chain, more than twice the
Mac mini. Shared virtual runners are much slower than a real Mac, so treat their numbers as an upper
bound and compare runs with each other, not with the budget.

## M3a: feedback solved per sample, second amp model

The power amp's feedback loop is now solved within each sample (see
`docs/models/us-tweed-bass.md`), which costs 2.2 iterations of the power-amp transfer per sample.

x86 container, block 128:

| Part | M1 tables | M3a |
| --- | --- | --- |
| Gate + US Tweed Bass + cab | 12.3 % | 13.2–14.1 % |
| Gate + US Clean Twin + cab | – | 13.0 % |
| Power amp | 1.8 % | 4.1–4.4 % |
| Gate + Brit Top Boost + cab (3 triode stages, 2 networks) | – | 18.3 % |
| Gate + Brit 800 + cab (3 triode stages, 1 network) | – | 17.4 % |
| Gate + Cali Recto Modern + cab (4 triode stages, 1 network) | – | 23.5 % |

On the Mac mini that is roughly 9–10 % for amp and cab (scaling the M1 ratio), at the edge of the
budget with no effects yet. The next optimisation candidates, in order: a cheaper saturation in the
power-amp transfer (two tanh per iteration now), the plate-current table, and 2x instead of 4x
oversampling for the clean models.

## M3f: CPU pass

x86 container, block 128, `sm_bench --seconds 20`:

| Chain (gate + amp + cab) | Before M3f | After M3f |
| --- | --- | --- |
| US Clean Twin | 13.0 % | 7.5 % |
| US Tweed Bass | 13.5 % | 9.6 % |
| Brit Top Boost | 18.3 % | 12.2 % |
| Brit 800 | 17.4 % | 11.1 % |
| Cali Recto Modern | 23.5 % | 16.6 % |

With the M1 ratio between this container and the Mac mini (about 0.56), that is roughly 4 % (Twin)
to 9 % (Recto) on Apple Silicon for amp and cab.

1. **Oversampler**: uses the half-band structure (the odd upsampling phase is a delayed copy of the
   input; downsampling needs 16 symmetric pairs plus the centre tap), with contiguous history
   windows instead of a modulo per tap. 1.8 % → 0.3–0.4 %, output identical to float precision.
2. **Linear circuits** (tone stacks, pot networks): the solved system is kept in state-space form
   over the capacitor states, so a sample costs O(c²) for c capacitors instead of O(n²) over all
   nodes plus index lookups.
3. **Triode stages**: Newton stops at a 10 mV step (error left of order 1 µV); when the grid does
   not conduct, the grid equation decouples and a 2x2 system is solved instead of 3x3. Mean
   iterations 1.5–1.9 instead of 2.0–2.2.
4. **Power amp**: the feedback solve stops at a 1e-3 step (error of order 1e-7 of full power); with
   no feedback (Brit Top Boost) there is nothing to solve. Mean iterations 1.7 instead of 2.2.

Checks: all golden tests unchanged within their tolerance, ngspice comparisons unchanged (triode
0.011–0.128 % RMS, tone stacks below 0.01 dB), DI renders differ from before the pass by −133 dB
RMS (−106 dB peak) for the Recto and −118 dB RMS for the Twin.

Next if needed: an eco mode at 2x oversampling (listed in the plan's risks), and SIMD across the
two paths of a split.

## M3d: compressor, drive and EQ

Measured with `sm_bench --block 64`:
- Compressor: 0.12 %.
- Green Drive: 2.4 % (4x oversampled, one Newton solve per sample).
- Parametric EQ: 0.09 %.
- The heaviest budget case (compressor, drive, Cali Recto Modern, cab, EQ, delay): 18.6 % on
  x86. Scaled by the usual ×0.56 for an M1, that is about 10.4 %, just over the 10 % budget.
- With the US Clean Twin the same chain is about 7 % on an M1.

M3e adds chorus (0.15 %), spring (0.6 %) and hall (0.6 %). A Twin chain with drive, chorus,
delay and hall measures 10.2 % on x86, about 5.7 % on an M1.

If the Recto chain must fit too, the next steps are those listed above: an eco mode at 2x
oversampling, or tabulating the plate-current power law. To confirm on a real Mac, read
`sm_bench` in the macOS CI job.

## What was done in M1

1. **Solver tuning.** Newton starts from a linear extrapolation of the last two samples, the step
   tolerance is 1e-4 V instead of 1e-9 V, and softplus and its derivative share one exponential.
   Iterations went from 3.0–3.4 to 2.0–2.2 per sample.
2. **Lookup tables** (`sm::dsp::HermiteTable`): cubic Hermite interpolation of stored values and
   exact derivatives, so the interpolant is smooth and Newton still converges quadratically. Used
   for softplus/sigmoid in the plate current, for the triode grid current and for the power tube
   current. Outside a table's range the direct formula is used.

Every step is checked three ways: unit tests (the tables agree with the formulas to better than 1e-6
relative), the ngspice comparison (unchanged, 0.011–0.128 % RMS error), and renders of a DI at
clean, crunch and drive settings, which differ from the original solver by −173 to −186 dB.

## Decision: circuit solver or tables?

We keep the nodal circuit solver and speed up only its static nonlinear functions with tables.
Tabulating a whole stage (a 2D/3D table of the solved circuit) would lose the per-sample supply sag
and the exact capacitor dynamics, and costs memory per amp, for a gain we don't need now.

The plan's budget is below 10 % of one M1 core for a full chain (amp, cab and 4 effects) at 48 kHz.
Amp and cab already fit on a real Mac (8.6 % before the tables, which save about a fifth more on
x86), leaving room for the effects. Remaining options if
a later amp needs it: tabulate the plate-current power law, run the cathode-bypass stages at 2x
instead of 4x, or vectorise across the stereo or dual-amp paths.
