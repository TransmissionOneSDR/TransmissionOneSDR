# DeepFilterNet3 (noise reduction on received audio)

`deep_filter_ladspa.dll` is the LADSPA plugin from the official release, unchanged, with the model built in:

- https://github.com/Rikorose/DeepFilterNet/releases/tag/v0.5.6
  (asset `deep_filter_ladspa-0.5.6-x86_64-pc-windows-msvc.dll`, saved under the shorter name)
- SHA-256 `f97e34275eb884b6076a96d261683d2a43c6b2d97ddf9e346bc06f7c8057eb04`
- Copyright Hendrik Schroeter and contributors. Licence: MIT or Apache-2.0, at your choice.

The DLL is loaded at run time by `src/hl2/audio/deep_filter.cpp`. Without it the DFN box stays off.
