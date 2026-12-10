# SuperModeler

A free, open-source guitar amp modeler for macOS: a standalone app and an Audio Unit (AUv3/AUv2),
VST3 and (later) CLAP plug-in, with a block-based signal chain (amp, cab, dynamics, drive, modulation,
delay, reverb, EQ).

Amps are modelled as circuits (wave digital filters and grey-box models of tube stages, tone stacks,
power amps and power supplies) and cabs with impulse responses. **No neural networks or captures.**

> Status: milestone **M4** in progress (editor, presets, tuner). The plug-in runs an editable chain
> of blocks (noise gate, compressor, Green Drive overdrive, amps, cab IR, parametric EQ, chorus,
> digital delay, spring and hall reverbs, volume, A/B splits) with 128 host-automatable
> controls mapped onto the blocks and the whole chain saved as JSON in the project. Amp models:
> US Tweed Bass, US Clean Twin, Brit Top Boost, Brit 800 and Cali Recto Modern; each is a circuit description run by one shared tube-amp engine.

## Requirements

- Mac with Apple Silicon, macOS 15 or later (developed for macOS 27)
- Xcode (the Xcode generator is required to build the AUv3 extension)
- CMake 3.25+

## Build

```sh
cmake -S . -B build -G Xcode
cmake --build build --config Release
ctest --test-dir build -C Release
```

Artefacts land in `build/plugin/SuperModeler_artefacts/Release/` (`AU`, `AUv3`, `VST3`, `Standalone`).

If a binary built by Xcode is killed as soon as it starts ("Subprocess killed"), check its
signature with `codesign -dv --verbose=2 <binary>`; local builds are signed ad hoc by default.

The DSP core and its tests also build on Linux without JUCE:

```sh
cmake -S . -B build -DSM_BUILD_PLUGIN=OFF && cmake --build build && ctest --test-dir build
```

## Presets

The plug-in ships 17 factory presets (Clean, Crunch, Drive, High Gain, Ambient), all levelled to the
same loudness. Step through them with **<** and **>** or pick one from the list. **Save...** keeps
the current sound in `~/Music/SuperModeler/Presets` (optionally in a sub-folder); **Import...** and
**Export...** read and write a `.smpreset` file anywhere. See `resources/presets/factory/README.md`.

## Tuner

**Tuner** in the editor shows the note, cents and frequency of the dry input (40 Hz to 1.4 kHz, so
drop tunings and bass work too) and mutes the output while it is open. A4 can be set from 430 to
450 Hz. The analysis (YIN) runs only while the tuner is open.

## Offline rendering

`sm_render` runs a WAV file (or a generated sine) through a model and prints the CPU cost:

```sh
cmake --build build --target sm_render
./build/tools/sm_render guitar_di.wav out.wav --input-volts 1.0 --normalize
./build/tools/sm_render sine:440 out.wav --volume 0.5 --treble 0.6
./build/tools/sm_render di.wav twin.wav --model twin --volume 0.6 --bright 1
python3 tools/make_test_di.py di.wav   # synthetic dry guitar for quick listening tests
```

Input WAVs may be PCM 16/24/32-bit or float; stereo is mixed to mono. Output is 32-bit float.

## Layout

| Path | What it is |
| --- | --- |
| `core/` | DSP core in plain C++20, no JUCE dependency. Everything audible lives here. |
| `plugin/` | Thin JUCE shell: formats, parameters, state, UI. |
| `tests/` | Catch2 unit tests for the core. |
| `tools/` | Developer tools: `sm_render`, SPICE comparison scripts. |
| `docs/` | Design notes. |
| `resources/presets/` | Factory presets (built into the plug-in) and the blind-test set. |

## Licence

GPL-3.0-only. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
