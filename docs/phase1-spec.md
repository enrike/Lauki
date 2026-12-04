# Lauki — Specification (Phase 1)

Source: the `lauki.html` mockup (v.25th, ixi-audio). This describes **what** the app does, not how the mockup does it.

## 1. What it is

A spatial sampler. A 2D "arena" with **pads** (up to 1024). Each pad plays a region of a sample.
- **X axis → stereo pan** (−1 … +1).
- **Y axis → pitch** in semitones, linear between `pitchMin` (bottom) and `pitchMax` (top).
- A pad is triggered by a click (or a sweep). In **Loop** mode a click starts/stops a loop; without loop it plays the region once (one-shot).
- At most **12 pads sound at once**: starting a 13th stops the one that has been sounding longest.

## 2. Signal chain (implementation-independent)

```
Sample (mono or stereo, at its original sample rate)
 └─ Voice (one per trigger):
     reads the region [start,end], forwards or backwards (reverse),
     resampled: step = 2^(semitones/12) · (fileRate / outputRate)
     loop mode: back to start at end · one-shot mode: ends at end
   → pad gain (dB → linear, ≤ −60 dB = silence), smoothed
   → envelope (fade-out on stop / voice steal)
   → pan with the StereoPannerNode law (see §2.1), smoothed
 └─ Sum of all voices (stereo bus)
   → master gain (dB, ≤ −60 dB = silence), smoothed (τ = 15 ms)
   → stereo output (no limiter: it can exceed 0 dBFS)
     ├─ L/R peak meters (post-master)
     └─ WAV recorder (post-master)
```

### 2.1 Pan law (must be replicated exactly)
`StereoPannerNode`, `x = pan`:
- **Mono sample**: `θ = (x+1)/2 · π/2`; `L = s·cos θ`, `R = s·sin θ` (−3 dB at the centre).
- **Stereo sample**:
  - `x ≤ 0`: `θ = (x+1)·π/2`; `L = inL + inR·cos θ`, `R = inR·sin θ`
  - `x > 0`: `θ = x·π/2`; `L = inL·cos θ`, `R = inR + inL·sin θ`
  (0 dB at the centre; the extremes sum both channels on one side.)

### 2.2 Voice timings and behaviour (as in the original)
| Event | Original |
|---|---|
| Voice start | no fade-in (hard cut) |
| Stop a loop | exponential ramp to −80 dB in 25 ms, silent at 35 ms |
| Stop a one-shot (retrigger / steal / Stop) | exponential ramp to −80 dB in 20 ms, silent at 30 ms |
| Natural end of a one-shot | hard cut at `end` |
| Pitch/pan/volume change on an active loop | one-pole smoothing τ = 20 ms |
| Pitch/pan/volume change while a one-shot sounds | **no effect** (values fixed at trigger time) |
| Region change on an active loop | applied on the fly; if the playhead ends up outside (≥ new end) it jumps to start |
| Toggling Reverse on an active loop | the loop restarts from the start of the region |
| Turning Loop off on an active loop | the loop stops |
| Changing the sample of a sounding pad | the loop stops |
| Minimum region | 1 % of the sample and ≥ 10 ms |

### 2.3 Trigger logic
- Click on a pad: if it is looping → stop it. Otherwise start it (loop or one-shot).
- Pad without a sample: takes the last chosen/loaded sample (or the first in the library), is renamed after it, region = 0–100 %.
- Pad with a "pending" sample (session loaded without the audio): does not sound, shows a warning.
- **Retrigger ON**: a new one-shot trigger cuts that pad's previous voices. OFF: they overlap (unlimited in the original).
- **Sweep** (dragging over pads outside move mode): triggers every pad it touches with *forceStart* (loops restart instead of stopping); the trail keeps the last 12 pads, the oldest one stops.
- **Polyphony**: FIFO queue of sounding pads, max. 12. Triggering a pad moves it to the end of the queue.
- **Stop All** (Esc): stops everything with the fades of §2.2.

## 3. Parameters

### 3.1 Global → `AudioProcessorValueTreeState` (automatable)
| id | Name | Min | Max | Default | Unit | Curve | Step | Autom. |
|---|---|---|---|---|---|---|---|---|
| `masterVolume` | Master Volume | −60 | +6 | 0 | dB | linear in dB (−60 = −∞) | 0.1 | Yes |
| `pitchMin` | Pitch Range Min | −36 | +36 | −12 | st | linear, integer | 1 | Yes |
| `pitchMax` | Pitch Range Max | −36 | +36 | +12 | st | linear, integer | 1 | Yes |
| `loopXfade` | Loop Crossfade | 0 | 1 | 0 | on/off | bool | 1 | Yes |

Constraint `pitchMin < pitchMax`: the UI enforces it; the processor uses `max = max(pitchMax, pitchMin+1)` so automation can never break anything.

### 3.2 Per pad → state (ValueTree), **not** automatable
The number of pads varies (0–1024): hosts need a fixed parameter list, so they cannot all be exposed.

| field | Type / range | Default | Notes |
|---|---|---|---|
| `id` | int | auto-increment | |
| `name` | text ≤ 24 | "Pad N" | on sample assignment: the sample's name (≤ 20) |
| `sample` | ref {path, name, duration} | none | relinked by path, else by name (+ closest duration) |
| `x` (pan) | −1 … +1 linear | grid position | |
| `y` | −1 … +1 linear | grid position | → semitones = `pitchMin + (y+1)/2·(pitchMax−pitchMin)` (linear in st = exponential in frequency) |
| `homeX`,`homeY` | −1 … +1 | = position when created/loaded | for *Reset Positions* |
| `volumeDb` | −60 … +6 dB, step 0.1 | −1.4 | −60 = silence |
| `retrigger` | bool | false | |
| `loop` | bool | true | |
| `reverse` | bool | false | |
| `locked` | bool | false | editing only (no audio effect) |
| `trimStart` | 0 … 0.99 | 0 | fraction of the sample |
| `trimEnd` | 0.01 … 1 | 1 | `trimEnd − trimStart ≥ 0.01` |

### 3.3 Non-automatable global state (ValueTree)
`snapToGrid` (false), `backgroundColor` (#ffffff), `guidesVisible` (true — the original does not save it), `selectedPadIndex`, `inspectorVisible`. Plus the sample library (paths) and the pad list.

### 3.4 Actions (messages, not parameters)
Trigger/stop pad · Stop All · Rec start/stop · load samples · clear library · add/clone/delete pads · randomise / reset positions · save/load session.

### 3.5 Constants
`MAX_PADS = 1024`, `MAX_ACTIVE_PADS = 12`, sweep trail = 12, `MIN_TRIM_GAP = 0.01`, pad = 28 px, initial grid with 10 px spacing.

## 4. Inputs / outputs
- **Audio in**: none. **Audio out**: stereo.
- **MIDI** (decided: yes): MIDI In triggers pads (note → pad index, note 36 = pad 1), CC 120/123 = Stop All. As a plugin: **instrument** (VST3 Instrument / LV2 InstrumentPlugin).
- **Files**: samples (WAV/AIFF/FLAC/OGG/MP3), `.json` session (the original's v1 format, kept compatible), stereo WAV recording `lauki_YYYY_MM_DD_HH_MM.wav` (16-bit in the original, 24-bit in JUCE).

## 5. User interface

**Needs data from the audio side:** L/R meters (peak with 22 dB/s fall, 1.5 s hold, −48…+6 dB scale, numeric max peak in red above 0 dB, click = reset), engine state (badge), green border + colour fill + playhead on looping pads (real loop phase), pads that stop sounding because of voice stealing.

**Visual / editing only (no audio effect):** arena, semitone grid and cents ruler (10 or 50 ct step depending on height), axis labels, background colour, guides (G), each pad's colour from its position (HSL wheel), 140 ms flash + 430 ms ring on one-shots, tooltip and guide lines while dragging, selection marquee, context menu, toasts, help, move mode (M / Space / middle button), lock, snap (only quantises Y while editing), waveform (120 peaks) with region, multi-selection inspector, hideable panel.

**Depends on the window size (a problem for a plugin):** the initial pad grid (number of pads from the pixels), the snap step (10/50 ct) and the *Clone* offset (36 px). In JUCE the initial grid is generated from a fixed reference size, in the model and not in the editor, so that the state is deterministic.

## 6. Problems of the original engine

**Nodes with no direct JUCE equivalent**
- `AudioBufferSourceNode` (loop with loopStart/End, playbackRate, offset/duration): JUCE has nothing similar (`SamplerVoice` has no regions, loop or reverse) → own voice.
- `StereoPannerNode`: `dsp::Panner` does not implement the stereo case of §2.1 → own panner.
- `AudioParam.setTargetAtTime` / `exponentialRampToValueAtTime`: `SmoothedValue` is a linear/multiplicative ramp, not a one-pole → own smoother.
- `AnalyserNode` (meter over 2048 samples read from the UI) → per-block peak on the audio thread.
- `decodeAudioData` resamples to the context rate with browser-dependent quality → in JUCE samples load at their own rate and the voice compensates.
- "Keep-alive" oscillator at 30 Hz × 3e-6 and `ScriptProcessor` fallback: browser workarounds, not needed.

**Logic outside the audio thread**
- The polyphony queue, voice stealing, the `activeLoops/activeVoices` maps and retrigger live on the UI thread; with `await init()` on each trigger the order is not guaranteed.
- The loop phase (fill and playhead) is **estimated** in the UI by integrating `playbackRate`; it does not model smoothing or region changes → it drifts from the real audio.
- Reversing a sample creates a full copy on the UI thread (blocks with long samples). No copy is needed: read backwards.
- Each trigger creates 3 new nodes (GC, CPU spikes).

**Clicks / zipper noise**
- No fade-in: starting mid-sample, restarting a loop (sweep, reverse) or a region jump clicks.
- One-shot end and loop wrap without fade or crossfade → click unless at a zero crossing.
- Pitch and pan rounded to 0.01 on each mouse move (small steps, smoothed over 20 ms: acceptable).

**Other**
- One-shots with Retrigger OFF: unlimited number of voices.
- Scattered state: pads (UI), voices (engine), DOM cache, library with buffers in the UI; "is it sounding?" is asked of the engine from the render code.
- Session without audio: relink by name only (no path saved).
- No limiter: the sum of 12 loops easily saturates (the WAV hard-clips at 16 bit).

## 7. Proposed DSP architecture (new engine)

Designed to translate 1:1 to `processBlock`:

- **Processor**
  - `params`: master, pitchMin, pitchMax, loopXfade (APVTS).
  - `pads[MAX_PADS]`: plain struct with each pad's audio fields (pan, y, gain, loop, reverse, retrigger, trim, sampleSlot), updated by the UI; the audio thread reads it every block.
  - `samples[]`: bank of immutable samples (float, mono/stereo, native rate). Loaded on a background thread and published with an atomic pointer; never freed on the audio thread.
  - `voices[64]`: fixed pool, no memory allocation in the loop.
  - `activeQueue[12]`: FIFO of sounding pads (the 12-pad rule), on the audio thread.
  - **Lock-free command queue** (UI → audio) and **status** back (audio → UI): loop phase per pad, sounding one-shots, L/R peaks. The UI reads it at 15–20 Hz.
- **Voice** (per sample): pitch, pan and gain with one-pole (τ 20 ms) → read step → interpolation → loop/end → gain × envelope → §2.1 panner → sum.
- **Envelope**: exponential release identical to the original (−80 dB in 20/25 ms). Improvement (always on): 2 ms fade-in on start and 2 ms fade at the end of a one-shot.
- **Loop**: improvement: short crossfade at the wrap point (≈ 5 ms, at most 10 % of the region), switchable (`loopXfade`).
- **Interpolation**: 4-point cubic Hermite (Chrome uses linear).
- **Sample-rate independent**: all times in seconds, coefficients recomputed in `prepare(sr)`; the step includes `fileRate/outputRate`.
- **Master**: one-pole τ 15 ms, per-block peaks, recording on a background thread (`ThreadedWriter`).
- **Polyphony**: the original's 12 pads are kept, plus a 64-voice cap (the oldest is stolen).
- **State**: a single `ValueTree` (params + pads + library + UI) serialised to XML for the host and exportable/importable to the mockup's JSON.
