# Model verification

Each circuit model is checked against an ngspice transient simulation of the same circuit, using the
same component equations. This verifies the solver and its discretisation; how close the tube equations
are to a real tube is a separate question, checked later against measured curves.

## Triode gain stage (`sm::amp::TriodeStage`)

12AX7 common-cathode stage: B+ 330 V, Rp 100 k, Rk 1.5 k bypassed by 22 µF, grid stopper 68 k,
22 nF coupling into 1 M. 1 kHz sine at 192 kHz, last 100 ms compared.

| Input amplitude | Peak output | Relative RMS error vs ngspice |
| --- | --- | --- |
| 0.05 V | 2.55 V | 0.011 % |
| 0.5 V | 25.9 V | 0.011 % |
| 2 V | 76.4 V | 0.018 % |
| 8 V | 90.6 V | 0.128 % |

![TriodeStage vs ngspice](triode_stage_ngspice.png)

Reproduce:

```sh
cmake --build build --target sm_stage_probe
python3 tools/spice/compare_triode_stage.py build/tools/sm_stage_probe --plot stage.png
```

## FMV tone stack (`sm::amp::ToneStack`)

Impulse response of the model at 192 kHz against an ngspice AC analysis, 30 Hz to 8 kHz, at six knob
settings, for the tone stack of each amp model (component values are read from the model, so the
check covers exactly what the plug-in runs). Largest deviation: 0.007 dB (US Tweed Bass),
0.005 dB (US Clean Twin), 0.003 dB (Brit 800) and 0.003 dB (Cali Recto Modern).

![ToneStack vs ngspice](tone_stack_ngspice.png)

```sh
python3 tools/spice/compare_tone_stack.py build/tools/sm_tonestack_probe --plot ts.png
```

Needs `ngspice` and `numpy` (`matplotlib` for `--plot`). CI runs both comparisons on every push.
