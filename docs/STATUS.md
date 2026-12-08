# Lauki → JUCE · Project status

Goal: port `lauki.html` (ixi-audio's spatial sampler) to JUCE/CMake. Standalone + VST3 + LV2 on Windows, macOS (universal) and Linux, + AU on macOS. GPL v3.

**Conventions:** everything in the project (code, comments, UI, help, docs, CI) is in English. The conversation with the owner is in Spanish. When asked for changes, modify only the affected part. Update this file at the end of each phase. **Workflow (see `CLAUDE.md`):** work on a branch; build, test and commit locally; push the branch only when the owner wants to try a build (a branch push builds the Linux Standalone only; `main` and PRs build nothing; `v*` tags and manual runs build everything on the three platforms); open the PR and merge with `gh` only when the owner asks, then start the next branch from `main`. The CI skips docs-only pushes and can be started by hand (*Actions → Build → Run workflow*).

## Phases
- [x] **Phase 1 – Specification** → `docs/phase1-spec.md`
- [x] **Phase 2 – New HTML** → `web/lauki.html` (approved)
- [x] **Phase 3 – C++/JUCE port** → `plugin/`, `CMakeLists.txt` (builds and passes the tests; **the owner still has to try it**)
- [x] **Phase 4 – GitHub Actions + macOS signing/notarization** → `.github/workflows/build.yml`, `packaging/`, `docs/macos-signing.md`

## Decisions (Phase 1)
- Only the globals are automatable: `masterVolume` (−60…+6 dB, def. 0), `pitchMin` (−36…36, def. −12), `pitchMax` (def. +12), `loopXfade`; later also `pitchGrid` and `scale` (see the pitch grid below).
- Pads (0–1024) are state, not automatable.
- New engine: fixed pool of 64 voices + the 12-sounding-pads rule (FIFO) on the audio thread; UI→audio command queue and audio→UI status; samples loaded in the background at their native rate.
- Pan law identical to StereoPannerNode (separate mono and stereo cases). One-pole smoothing τ 20 ms (pads) and 15 ms (master). Exponential release to −80 dB in 20/25 ms, as in the original.
- The initial pad grid is generated from a fixed reference size (deterministic).
- The mockup's JSON session v1 stays compatible; the new state adds each sample's path.

## Owner decisions (after Phase 1)
1. **MIDI In: yes.** Note 36 = pad 1 (pad order), note-on = like a click; CC 120/123 = Stop All. Instrument plugin.
2. **Improvements always on:** 2 ms fade-in, 2 ms fade at the end of a one-shot, cubic Hermite interpolation. **Loop crossfade (5 ms, ≤10 % of the region): optional**, with a GUI switch → parameter `loopXfade` (bool, default off, automatable).
3. **Live one-shots:** pitch, pan, volume and region also apply to one-shots already sounding.

## Phase 2: how `web/lauki.html` is built
- `<script type="text/plain" id="lauki-dsp">`: **the DSP** (AudioWorklet `LaukiDSP`). `process()` = `processBlock`, `prepare(sr)` = `prepareToPlay`. Fixed arrays (struct-of-arrays): pads[1024], voices[64], queue of 12 active pads. Control in 32-sample sub-blocks (one-pole at the end of the sub-block + linear interpolation inside). 4-point Hermite, StereoPanner law as a 2×2 matrix.
- `PARAMS` + `P`: single parameter table (= APVTS), injected into the worklet.
- `NewEngine`: UI↔DSP bridge (= Editor↔Processor). `LegacyEngine`: the old engine for the A/B (*Engine* button or key **B**).
- JSON session v2 (= plugin state): v1 + `loopXfade` + `params`; still reads v1.
- Brought up to date with the app (v0.1.0): Session row `Session | menu | × | Save | Import` + `new session` / `reset to default` (click-twice "Sure?"), menu kept in `localStorage`, `samples` list in the JSON, files without `"app"` accepted and other apps refused, a single imported sound arms the next clicked pad, Reset Positions = initial grid (selection-aware). Not ported: re-picking the current menu entry does not reload it (native `<select>`).
- Worklet loaded from a `data:` URL (`blob:` fails when the HTML is opened as `file://`).
- Tests: `web/test/dsp-test.js` (Node, 19 tests) and `web/test/browser-test.js` (Playwright: smoke + numeric A/B).
- CPU: graphics at 10 fps; **Pad animation** switch; the AudioContext suspends after 10 s of silence. On the owner's old machine (Chrome/Linux): idle 4.9 %; several loops 58.7 % with animation ON → 17.8 % OFF. The cost is drawing, not audio (~1 %) — the main argument for a native UI.

## Phase 3: JUCE port
- **Native UI** (JUCE components, no WebView, no OpenGL), approved by the owner. WebView rejected: WebKitGTK on Linux, fragile embedding in LV2 hosts, and the CPU cost of drawing in a browser.
- **JUCE 9.0.6** (FetchContent; AGPLv3 for open-source projects, compatible with Lauki's GPLv3). JUCE 9 on Linux needs `libxi-dev`.
- Build: `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release` (optional `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/JUCE`), `cmake --build build`. Output in `build/Lauki_artefacts/Release/{Standalone,VST3,LV2}` (+ `AU` on macOS). Tests: `cd build && xvfb-run ctest` (`-DLAUKI_BUILD_TESTS=OFF` to skip them).
- Files (`plugin/Source/`):
  - `dsp/LaukiDSP.{h,cpp}` — near-literal translation of the worklet, no JUCE. Differences: the pad table (`PadTable`) and the sample table are **atomics written by the message thread** (replacing the `pads/padDel/order/smp/clrS` commands); the lock-free SPSC command queue only carries `Trig/Stop/StopAll/PadDel`; status comes back through atomics (`Status`: loop phase and speed, one-shots, peaks, `cseq`, MIDI flash ring, `serial`, `retiredRefs`).
  - `Model.{h,cpp}` — the HTML's `state` + the `NewEngine` bridge (message thread; lives in the Processor, survives closing the Editor). 15 Hz timer: reads the DSP status (trusts membership only when `status.cseq >= cseqSent`), flashes, frees deleted samples once the DSP no longer uses them (`graveyard`). Samples load on a `ThreadPool` + `callAsync`. Import/assign, JSON sessions v1/v2 (web-compatible, + sample `path`), plugin state.
  - `PluginProcessor.{h,cpp}` — APVTS from the `PARAMS` table (`Model.h`); `processBlock` turns the `MidiBuffer` into positioned events (sample-accurate). 24-bit WAV recording with `ThreadedWriter` to `~/Music/Lauki/lauki_YYYY_MM_DD_HH_MM_SS.wav`. State: `<LAUKISTATE>` = APVTS + `MODEL` (JSON session + library paths); on restore the samples reload from their paths in the background and relink.
  - `PluginEditor.{h,cpp}` + `ui/` — `TopBar`, `ArenaComponent`, `InspectorComponent`, `LaukiLookAndFeel` (colours from the HTML's stylesheet), help overlay. Shortcuts: M, tap/hold Space, G, H/?, Esc, Del/Backspace. Drop audio files, folders or `.json` on the window.
- Redraw: Editor timer at 15 Hz; only changed pads are repainted. Measured: idle 1.6 % CPU; **full** repaint with 12 loops 5 ms/frame (≈ 7.6 % of a core at 15 fps, worst case). DSP: 64 stereo voices ≈ 4.5 % of a core at 44.1 kHz.
- Differences from the web version: no Engine/A-B or MIDI buttons (the host provides MIDI); the status badge shows `active`/`idle`; the pitch grid lines up exactly with the pads (the HTML was off by up to 12 px at the edges); Rec WAV is 24-bit; the host state stores sample paths.
- Tests (`plugin/tests/`, `ctest`): `lauki_dsp_tests` (the worklet's 19 + 2, at 44.1/48/96 kHz), `lauki_plugin_tests` (Processor+Model+Editor without a sound card; saves screenshots when given a folder) and `lauki_host_tests` (a JUCE host that loads **the built VST3 and LV2**). Valgrind: 0 errors in the plugin.

## Phase 4: CI and releases
- CI on demand (owner decision, same in every ixi app): work branches build the Linux Standalone only (`--target Lauki_Standalone`, no tests or pluginval, package with `Standalone/` only); pushes to `main` and pull requests build nothing; `v*` tags and manual runs do the full build below.
- `.github/workflows/build.yml` (full build): Linux (`ubuntu-22.04`, glibc 2.35), Windows (`windows-2022`, MSVC, static runtime) and macOS (`macos-latest`, universal arm64+x86_64, minimum macOS 10.13). Steps: build → `ctest` (Linux under `xvfb-run`) → `lipo` check (macOS) → **pluginval** strictness 5 on the VST3 → sign/notarize (macOS) → **auval** on the AU (macOS) → package → upload artifact. Pushing a `v*` tag creates a GitHub Release with the three packages.
- Packaging (workflow step, same as Slicer): folder `Lauki-<branch|tag>-<platform>/` with JUCE's `Standalone/`, `VST3/`, `LV2/` (`AU/` if present), LICENSE and README (install notes are in the README). Actions gets the loose folder (zipped once by GitHub; Unix permissions are lost there, hence `chmod +x` in the README); tags also upload `Lauki-vX.Y.Z-<platform>.zip` (made with `zip -y` / `ditto` / 7z) for the Release.
- CI status: all three platforms green (build, tests, pluginval, packaging). On Windows/macOS the test host checks the LV2 instrument class from the bundle's `dsp.ttl` (JUCE needs the LV2 spec installed to infer it; Linux installs `lv2-dev`).
- `packaging/macos-sign.sh`: with secrets → Developer ID signature + notarization + staple; without → ad-hoc signature. Instructions and secret names: `docs/macos-signing.md`.

## Owner requests after Phase 4
- A sound imported as a single file goes to the selected pad and also to the next pad clicked (even if it had another sample); later clicks behave as before.
- Reset Positions puts the selected pads (or all if none is selected) back on the initial grid: pad N → grid slot N (`Model::initialGridSlots()`). The pads' `homeX/homeY` stay in the state for compatibility but are no longer used by Reset.
- Standalone window: maximise button added (JUCE's window only has minimise/close by default).
- Maximise toggles back to the previous size (own handling: JUCE on Linux loses the maximised flag with non-native title bars). Confirmed by the owner on KDE.
- Stuck MOVE mode with a trackpad (Space + left click, release lost): stale drags are reset on mouseDown, mouseDrag checks the real button state, the timer catches a missed Space key-up. The owner still saw it: reproduced under Xvfb by releasing Space while another window has focus (JUCE on Linux only knows key state from the events it receives, so a lost key-up kept Space "held" and move mode on whatever the Move button said). Fix: on Linux the editor asks the X server (`XQueryKeymap` through the libX11 that JUCE already loaded) whether Space is really down, both on key events and in the timer; a release noticed late never counts as a tap.
- ixi audio logo next to the site link (as in Slicer). Fixed leftover pad fragments after Randomise Loc (now **Scramble**, same name as in Slicer).
- Touchpad bug (Space + drag, then click: stuck moving pads): a new click always ends a stale drag, a drag ends when the system says no button is down, a missed Space key-up is caught by the editor timer, and a stuck middle-button flag no longer turns clicks into moves.

- Sessions (requested via the Slicer session, same design there): the session JSON also lists the library (`samples: [{name, path, duration}]`; the web version reads the names to list missing samples); on load each sample is found by path, else by file name next to the .json (`Model::resolveSampleFile`), missing ones are listed in the toast; samples already in the library are not reloaded. `Model::sessions` (name, file, JSON) + `activeSession` are stored in the plugin state (`SESSIONS` child of `MODEL`). Saving adds the session to the menu. `ReselectComboBox` reloads the current entry when picked again. Suggested file name `lauki-<sample>-<date>.json`; JSON with another `"app"` is refused, JSON without `"app"` accepted.
- `reset to default` button (Session section, click twice): `Model::resetToDefault()` = APVTS defaults, background/guides/animation defaults (the pitch grid is a parameter), every pad to the initial grid; keeps samples, pad sounds and sessions.
- `new session` button (click twice): `Model::newSession()` = stop all, fresh initial grid of empty pads, defaults; `activeSession = -1`; the loaded samples and the session menu are kept (owner decision). A pad without a sample still takes the last selected sample, whole region, default fields (owner decision).
- `×` button next to the session menu: `Model::removeSession(index)` removes the selected entry from the menu (the file is kept); enabled only with a session selected.
- Default editor size 1280x950 (clamped to the screen) so the right panel needs no scroll bar.
- README shows a screenshot (`docs/screenshot.png`, made with a generated demo session under Xvfb).
- Session section laid out exactly like Slicer's (agreed between both sessions): row `Session | menu | × | Save | Import`, then `new session` (left) / `reset to default` (right); same tooltips. × enabled from the menu's current selection. Import applies and selects the first imported session and reports files that are not Lauki sessions. Lauki's new session keeps the samples (Slicer's removes them; owner undecided, keep as is for now).
- Version next to the title: "v" + the CMake project version (`LAUKI_VERSION` define), same as Slicer; the 25th anniversary stays in the help's about line.
- Fixed an intermittent heap corruption in the LV2 plugin (seen once in CI, ~1 in 8 runs of the host test): the state was restored with `callAsync` on JUCE's LV2 message thread while the host thread was already saving it again. Now a host thread holds the message thread still (`MessageManagerLock`) while it reads or writes the model, and also while the processor is destroyed. Later moved to the lock shared with Slicer (`TimedMessageLock.h`, from ixi-juce-guide `templates/snippets/`): it gives up after 200 ms, because hosts that block their message thread while asking for the state would deadlock an unbounded lock; then getState returns the cached state (refreshed every second and after every setState) and setState is applied just after on the message thread. Host test 30/30.
- Panel field labels (Sample, Region, Vol., Retrigger…, Session, Vertical Pitch Range, Background…) no longer bold, as in the web version and Slicer (owner decision); card titles and values stay semibold.
- The session menu no longer auto-selects: "None selected" / "No sessions".
- `ConfirmButton` (ui/ConfirmButton.h): shared click-twice-to-confirm button (shows "Sure?" for 3 s, same as Slicer) for new session, reset to default and delete all samples.
- Own Standalone app (`plugin/Source/StandaloneApp.cpp`, `JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1`): copy of JUCE's StandaloneFilterApp whose window overrides the private `buttonClicked` so Options = "Audio/MIDI Settings..." only. The plugins are unchanged.
- Vertical pitch grid (same design as Slicer, owner decision): the **Grid** selector (Off / Cents / Scale / Harmonic) + **Scale** selector replace Snap to Grid. Host parameters `pitchGrid` / `scale` (choices; same 9 scales, ids and names as Slicer and SonicPen, default Minor pentatonic). Off: free; Cents: the old snap to the tick marks; Scale: dragged pads stick to the scale's notes and **the DSP quantises every pad's sounding pitch** to the nearest scale note (root = each sample's own pitch, 0 st; ties go up, as in Slicer); Harmonic: same with the harmonic series of the lowest pitch of the range (±12 → h1..h4; ±36 → h1..h64). Quantised pitches stay inside the range; pads are not moved when the grid or the range changes, they just sound on the grid. Pad labels and the context menu show the sounding pitch. Code: `dsp/PitchGrid.h` (no JUCE, shared by the DSP and the UI), `Model::snapNormY` / `soundingSemitonesOf`. Lines: scale notes (root/octaves stronger) or harmonics with h labels, over the semitone lines. Sessions: `global.pitchGrid` / `global.scale` (ids); `snapToGrid` still written (true = Cents) and read from the web version / older sessions and v0.1.0 plugin states. The web version keeps Snap to Grid (not ported).
- v0.2.0: pitch grid, plugin state lock with a time limit, CI on demand.

- AU on macOS (as in Slicer and the guide): `AU_MAIN_TYPE kAudioUnitType_MusicDevice` (instrument, `aumu Lauk Ixia`); signed/notarized with the rest (`packaging/macos-sign.sh`); CI checks it is universal (`lipo`) and runs `auval -strict` on it. LV2 stays on all three platforms (Lauki's choice; Slicer builds LV2 on Linux only). README: install path and the quarantine command include the AU.

## Pending
- The owner has to try Phase 3/4 builds on their machines (Standalone and plugins in their DAW).
- Optional: Windows code signing; a macOS `.pkg` installer.
- Repo: `github.com/enrike/Lauki` (branch `main`).
