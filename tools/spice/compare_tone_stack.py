#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare sm::amp::ToneStack with an ngspice AC analysis of the same FMV circuit, for the tone
stack of every amp model listed in MODELS (component values are read from the model itself).

usage: compare_tone_stack.py <path to sm_tonestack_probe> [--plot out.png]
"""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

FS = 192000.0
N = 1 << 17
TOLERANCE_DB = 0.2
F_LO, F_HI = 30.0, 8000.0
SETTINGS = [  # treble, middle, bass
    (0.5, 0.5, 0.5),
    (1.0, 1.0, 1.0),
    (0.2, 0.8, 0.5),
    (0.8, 0.2, 0.9),
    (0.0, 0.5, 1.0),
    (1.0, 0.0, 0.0),
]

MODELS = ["amp.us_tweed_bass", "amp.us_clean_twin", "amp.brit_800", "amp.cali_recto_modern"]


def audio_taper(k: float) -> float:
    return (81.0 ** k - 1.0) / 80.0


def spice_response(values, t: float, m: float, b: float, workdir: Path):
    R_SRC, C1, C2, C3, R4, R1, R2, R3, RL = values
    tt = audio_taper(t)
    rv = lambda x: max(x, 1e-3)
    out = workdir / "ac.txt"
    cir = workdir / "ts.cir"
    cir.write_text(f"""* FMV tone stack
Vin in 0 AC 1
Rs in s {R_SRC}
C1 s t {C1}
Rtt t w {rv((1 - tt) * R1)}
Rtb w b {rv(tt * R1)}
R4 s a {R4}
C2 a b {C2}
Rb b c {rv(audio_taper(b) * R2)}
C3 a c {C3}
Rm c 0 {rv(m * R3)}
RL w 0 {RL}
.control
ac dec 40 {F_LO} {F_HI}
wrdata {out} vdb(w)
.endc
.end
""")
    subprocess.run(["ngspice", "-b", str(cir)], check=True, capture_output=True)
    data = np.loadtxt(out)
    return data[:, 0], data[:, 1]


def model_values(probe: str, model: str):
    res = subprocess.run([probe, "--values", model], check=True, capture_output=True, text=True)
    return [float(x) for x in res.stdout.split()]


def model_response(probe: str, model: str, t: float, m: float, b: float, freqs):
    res = subprocess.run([probe, str(FS), str(t), str(m), str(b), str(N), model], check=True, capture_output=True,
                         text=True)
    h = np.array([float(x) for x in res.stdout.split()])
    spectrum = np.fft.rfft(h)
    f = np.fft.rfftfreq(len(h), 1.0 / FS)
    mag = 20 * np.log10(np.maximum(np.abs(spectrum), 1e-12))
    return np.interp(freqs, f, mag)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("probe")
    ap.add_argument("--plot")
    args = ap.parse_args()

    ok = True
    curves = []
    with tempfile.TemporaryDirectory() as tmp:
        for model in MODELS:
            values = model_values(args.probe, model)
            print(model)
            for t, m, b in SETTINGS:
                freqs, ref = spice_response(values, t, m, b, Path(tmp))
                mod = model_response(args.probe, model, t, m, b, freqs)
                err = np.max(np.abs(ref - mod))
                passed = err < TOLERANCE_DB
                ok &= passed
                curves.append((model, (t, m, b), freqs, ref, mod))
                print(f"  treble {t:.1f} mid {m:.1f} bass {b:.1f}: max deviation {err:.3f} dB "
                      f"({F_LO:.0f} Hz - {F_HI / 1000:.0f} kHz)  {'OK' if passed else 'FAIL'}")

    if args.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, axes = plt.subplots(1, len(MODELS), figsize=(6 * len(MODELS), 4.5), squeeze=False)
        for ax, model in zip(axes[0], MODELS):
            for name, (t, m, b), f, r, mo in curves:
                if name != model:
                    continue
                line, = ax.semilogx(f, r, lw=2.5, alpha=0.45, label=f"T{t} M{m} B{b}")
                ax.semilogx(f, mo, "--", lw=1, color=line.get_color())
            ax.set_xlabel("Hz")
            ax.set_ylabel("dB")
            ax.set_title(f"{model}: ngspice (thick) vs ToneStack (dashed)", fontsize=10)
            ax.grid(alpha=0.3, which="both")
            ax.legend(fontsize=8)
        fig.tight_layout()
        fig.savefig(args.plot, dpi=120)

    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
