#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare sm::amp::TriodeStage with an ngspice transient simulation of the same circuit.

Both sides use the same tube equations (Koren plate current, Cohen-Helie grid current), so the
comparison checks the nodal solver and its discretisation, not the tube model itself.

usage: compare_triode_stage.py <path to sm_stage_probe> [--plot out.png]
"""
import argparse
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

FS = 192000.0
FREQ = 1000.0
SECONDS = 0.3
SETTLE = 0.2  # compare only the last 100 ms, after the coupling and cathode caps settle
AMPLITUDES = [0.05, 0.5, 2.0, 8.0]
TOLERANCE = 0.01  # 1 % relative RMS error

NETLIST = """* common-cathode 12AX7 stage, same values as TriodeStageParams defaults
.param mu=100 ex=1.4 kg1=1060 kp=600 kvb=300
.param gg=6.06e-4 cg=13.9 xi=1.354 ig0=3.917e-8
Vcc vcc 0 330
Vin in 0 SIN(0 {amp} {freq})
Rs in g 68k
Rp vcc p 100k
Rk k 0 1.5k
Ck k 0 22u
Cc p o 22n
RL o 0 1meg
Bp p k I = pwr(uramp((V(p,k)/kp)*ln(1+exp(kp*(1/mu+V(g,k)/sqrt(kvb+V(p,k)*V(p,k)))))), ex)/kg1
Bg g k I = gg*pwr(ln(1+exp(cg*V(g,k)))/cg, xi) + ig0
.options method=trap interp reltol=1e-6 vntol=1e-9 abstol=1e-15
.control
tran {step} {stop} 0 {step}
wrdata {out} v(o)
.endc
.end
"""


def run_spice(amp: float, workdir: Path) -> np.ndarray:
    out = workdir / f"spice_{amp}.txt"
    cir = workdir / f"stage_{amp}.cir"
    cir.write_text(NETLIST.format(amp=amp, freq=FREQ, step=1.0 / FS, stop=SECONDS, out=out))
    subprocess.run(["ngspice", "-b", str(cir)], check=True, capture_output=True)
    data = np.loadtxt(out)
    t, v = data[:, 0], data[:, 1]
    grid = np.arange(int(round(SECONDS * FS)) + 1) / FS
    return np.interp(grid, t, v)


def run_model(probe: str, amp: float) -> np.ndarray:
    res = subprocess.run([probe, str(amp), str(FREQ), str(FS), str(SECONDS)], check=True, capture_output=True,
                         text=True)
    return np.array([float(x) for x in res.stdout.split()])


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("probe")
    ap.add_argument("--plot")
    args = ap.parse_args()

    ok = True
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        for amp in AMPLITUDES:
            ref = run_spice(amp, Path(tmp))
            mod = run_model(args.probe, amp)
            n = min(len(ref), len(mod))
            start = int(SETTLE * FS)
            r, m = ref[start:n], mod[start:n]
            err = math.sqrt(np.mean((r - m) ** 2)) / math.sqrt(np.mean(r ** 2))
            passed = err < TOLERANCE
            ok &= passed
            results.append((amp, r, m))
            print(f"amplitude {amp:5.2f} V  peak out {np.max(np.abs(r)):7.2f} V  "
                  f"relative RMS error {err * 100:6.3f} %  {'OK' if passed else 'FAIL'}")

    if args.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, axes = plt.subplots(len(results), 1, figsize=(8, 2.2 * len(results)), sharex=True)
        for ax, (amp, r, m) in zip(axes, results):
            t = np.arange(len(r)) / FS * 1e3
            span = int(2 * FS / FREQ)
            ax.plot(t[:span], r[:span], label="ngspice", lw=2, alpha=0.6)
            ax.plot(t[:span], m[:span], "--", label="TriodeStage", lw=1)
            ax.set_ylabel(f"{amp} V in")
            ax.grid(alpha=0.3)
        axes[0].legend(loc="upper right")
        axes[-1].set_xlabel("ms")
        fig.tight_layout()
        fig.savefig(args.plot, dpi=120)

    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
