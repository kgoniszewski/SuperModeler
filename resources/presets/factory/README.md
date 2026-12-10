# Factory presets

Built into the plug-in (`juce_add_binary_data` in `plugin/CMakeLists.txt`). Written by
`sm_factory_presets` from the list in `tools/factory_presets.cpp`; do not edit the files by hand.

```sh
sm_factory_presets resources/presets/factory
```

- One folder per category (Clean, Crunch, Drive, High Gain, Ambient).
- `index.txt` gives the order the browser shows them in.
- Every preset is levelled to −18 dBFS RMS on a synthetic guitar, so stepping through them
  doesn't jump in volume.
- Names must be unique across folders: the plug-in finds the embedded files by file name.

User presets live in `~/Music/SuperModeler/Presets`, with one level of sub-folders as categories.
Favourites are kept there in `favourites.json`.
