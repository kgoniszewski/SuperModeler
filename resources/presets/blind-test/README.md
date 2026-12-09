# Blind listening test presets (M3)

Fourteen presets, `Test 01` to `Test 14`, written by `sm_blind_presets` (seed 2026).
- Each preset is levelled to −20 dBFS RMS on a synthetic guitar.
- Two sounds appear twice under different codes, to check how consistent each listener is.
- No two neighbours use the same amp.

The key (code → sound) is deliberately **not** in this folder: give testers only the presets.
To regenerate the presets and the key:

```sh
sm_blind_presets <out-dir> [--seed N]
```

In the plug-in:
- Load a preset with **Load preset...**.
- Switch on **Blind**, so blocks show their category (Amp, Drive, Reverb) instead of the model name.
  Blind mode is not saved in presets.
