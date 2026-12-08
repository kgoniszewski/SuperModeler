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

Needs `ngspice` and `numpy` (`matplotlib` for `--plot`). CI runs the comparison on every push.
