# Lauki — demo-video pilot

Record the real JUCE Linux standalone, not the web port. The script starts a disposable X11 desktop and a named JACK dummy engine, creates original demo samples, opens Lauki, interacts with the actual GUI with Xdotool, captures its output in stereo, and encodes a 1920 × 1080 H.264 / AAC MP4 with English captions. The captions do not cover the control panel. The separate SRT follows the recorded actions. A short introductory line establishes what ixi audio is. No voiceover, background music, or automatic publishing.

## Run with GitHub Actions (recommended)

Extract this archive into a clean checkout of `enrike/Lauki` on a new branch named `demo-video`. It adds `.github/workflows/demo-video.yml` and `docs/demo/` only, and does not change Lauki's source or `main`.

```sh
git switch -c demo-video
unzip ~/Downloads/Lauki-demo-recorder.zip
git add .github/workflows/demo-video.yml docs/demo/
git commit -m "Add native Lauki demo video pilot"
git push -u origin demo-video
```

Open https://github.com/enrike/Lauki/actions — look for **Lauki demo video (pilot)**. Download the `Lauki-demo-video` artifact once the run succeeds. The existing project CI may also run on this branch as usual. **Do not merge the pilot into main** before review.

The pilot is pinned to official release `v0.3.2`. The only credentials involved in CI are GitHub's normal read-only checkout/release token; it does not access YouTube.

## Optional local run (Ubuntu/Debian; Linux standalone)

Use a dedicated JACK2 environment; a PipeWire-JACK replacement library may not connect to the named dummy JACK2 server. Do not stop or change your existing workstation audio stack. CI is more predictable and isolates the test from your own desktop.

```sh
sudo apt install xvfb xauth xdotool x11-utils x11-xserver-utils openbox zenity dbus-x11 \
  jackd2 libjack-jackd2-0 ffmpeg imagemagick fonts-dejavu-core
bash docs/demo/run-demo.sh /absolute/path/to/Standalone/Lauki ./demo-output
```

## Outputs
- `Lauki-demo.mp4` — real capture with English captions already rendered on screen.
- `Lauki-demo-en.srt` — timed caption track (optional additional YouTube caption track).
- `YouTube.txt` — English title and description, including download links.
- `thumbnail-preview.jpg` — a genuine video frame for review; do not treat as a designed final thumbnail.

The script saves PNGs of each scene and a session proof in `diagnostics/` for inspection. It rejects missing JACK outputs, missing resampling/session export/recording, a missing scale/one-shot/reverse setting, silence, possible clipping, or the wrong video format. Read the failure screenshot and logs if the job fails. No polished MP4 should be delivered without watching the entire recording and checking the stereo sound/subtitle sync. The UI coordinates are based on the v0.3.2 source and may need calibration against the first CI run (screen resolution, JUCE title bar, file chooser, and menu behaviour).

## Status
The script has been checked for Python syntax and offline tests (audio sample generation, JSON layout, captions, controls). The actual native graphical/audio capture could not be run in the current ChatGPT environment. This is a pilot, not a completed demo video.
