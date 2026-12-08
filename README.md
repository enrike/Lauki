# Lauki

A spatial sampler by [ixi audio](https://www.ixi-audio.net): pads on a 2D surface (X = stereo pan, Y = pitch).
Standalone app plus VST3 and LV2 instrument plugins for Windows, macOS and Linux (and AU on macOS), built with JUCE. License: GPL v3.

![Lauki: the pad surface on the left, the pad and session panel on the right](docs/screenshot.png)

## Download

Tagged versions are published under *Releases* (`Lauki-vX.Y.Z-<Linux|macOS|Windows>.zip`); test builds are under
*Actions* → run → *Artifacts*. Each package has the folders `Standalone/`, `VST3/`, `LV2/` (and `AU/` if present),
plus this README and the license.

## Install

Lauki is an instrument: put it on a MIDI/instrument track and rescan plugins in your DAW.
MIDI note 36 plays pad 1, 37 pad 2…; CC 120/123 stops everything.

- **Linux:** run `Standalone/Lauki` (if it does not start after downloading from *Actions*, make it executable:
  `chmod +x Standalone/Lauki`). Copy `VST3/Lauki.vst3` to `~/.vst3/` and `LV2/Lauki.lv2` to `~/.lv2/`
  (or `/usr/lib/vst3/`, `/usr/lib/lv2/` for all users).
- **Windows:** run `Standalone/Lauki.exe`. Copy `VST3/Lauki.vst3` to `C:\Program Files\Common Files\VST3\` and
  `LV2/Lauki.lv2` to `%APPDATA%\LV2\`. The files are not signed: SmartScreen may warn the first time
  (*More info* → *Run anyway*).
- **macOS** (universal: Apple Silicon and Intel, macOS 10.13 or later): drag `Standalone/Lauki.app` to
  `/Applications`, copy `VST3/Lauki.vst3` to `~/Library/Audio/Plug-Ins/VST3/`, `AU/Lauki.component` to
  `~/Library/Audio/Plug-Ins/Components/` (Logic, GarageBand…) and `LV2/Lauki.lv2` to `~/Library/Audio/Plug-Ins/LV2/`.
  If the build is not notarized, macOS says it "cannot be opened" or "is damaged", and a DAW may fail to load the
  plugins (Logic reports the AU as failing validation): remove the download quarantine once, in Terminal, then rescan
  the plugins (in Logic: *Plug-in Manager → Reset & Rescan Selection*):
  `xattr -dr com.apple.quarantine /Applications/Lauki.app ~/Library/Audio/Plug-Ins/VST3/Lauki.vst3 ~/Library/Audio/Plug-Ins/Components/Lauki.component ~/Library/Audio/Plug-Ins/LV2/Lauki.lv2`

## Build

Requirements: CMake ≥ 3.22 and a C++20 compiler. JUCE 9.0.6 is downloaded automatically.
On Linux (Debian/Ubuntu): `sudo apt install libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libfreetype-dev libfontconfig1-dev libjack-jackd2-dev`

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Output in `build/Lauki_artefacts/Release/`: `Standalone/`, `VST3/Lauki.vst3`, `LV2/Lauki.lv2` and, on macOS, `AU/Lauki.component`.
For a universal macOS build add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
Tests: `ctest --test-dir build -C Release` (on a headless Linux: `xvfb-run ctest …`).

## Contents

- `plugin/Source/` — plugin code (DSP in `dsp/`, user interface in `ui/`).
- `plugin/tests/` — DSP tests, integration tests and a VST3/LV2 test host.
- `packaging/` — macOS signing script used by the CI (packaging itself is a step of the workflow).
- `web/lauki.html` — web version with the new audio engine (AudioWorklet modelled on JUCE's `processBlock`). Open it in Chrome/Edge.
- `web/lauki-original.html` — the original mockup (reference).
- `web/test/` — DSP (Node) and browser (Playwright) tests of the web version.
- `docs/STATUS.md` — decisions and project status (read first).
- `docs/phase1-spec.md` — functional specification.
- `docs/macos-signing.md` — how to sign and notarize the macOS builds.
