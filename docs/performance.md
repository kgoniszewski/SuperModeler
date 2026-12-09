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
