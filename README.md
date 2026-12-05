# Lauki

A spatial sampler by [ixi audio](https://www.ixi-audio.net): pads on a 2D surface (X = stereo pan, Y = pitch).
Standalone app plus VST3 and LV2 instrument plugins for Windows, macOS and Linux, built with JUCE. License: GPL v3.

![Lauki: the pad surface on the left, the pad and session panel on the right](docs/screenshot.png)

## Download

Builds for every platform are produced by GitHub Actions (*Actions* tab → latest run → *Artifacts*),
and tagged versions are published under *Releases*. Each package includes an `INSTALL.txt`.

## Build

Requirements: CMake ≥ 3.22 and a C++20 compiler. JUCE 9.0.6 is downloaded automatically.
On Linux (Debian/Ubuntu): `sudo apt install libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libfreetype-dev libfontconfig1-dev libjack-jackd2-dev`

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Output in `build/Lauki_artefacts/Release/`: `Standalone/`, `VST3/Lauki.vst3`, `LV2/Lauki.lv2`.
For a universal macOS build add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
Tests: `ctest --test-dir build -C Release` (on a headless Linux: `xvfb-run ctest …`).

## Contents

- `plugin/Source/` — plugin code (DSP in `dsp/`, user interface in `ui/`).
- `plugin/tests/` — DSP tests, integration tests and a VST3/LV2 test host.
- `packaging/` — packaging, macOS signing and install notes used by the CI.
- `web/lauki.html` — web version with the new audio engine (AudioWorklet modelled on JUCE's `processBlock`). Open it in Chrome/Edge.
- `web/lauki-original.html` — the original mockup (reference).
- `web/test/` — DSP (Node) and browser (Playwright) tests of the web version.
- `docs/STATUS.md` — decisions and project status (read first).
- `docs/phase1-spec.md` — functional specification.
- `docs/macos-signing.md` — how to sign and notarize the macOS builds.
