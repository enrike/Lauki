# Lauki — demo-video pilot

Record the official JUCE v0.3.2 Linux standalone (not the web port), with its real stereo JACK audio, on a private X11 desktop. The script generates demonstration sounds and a layout, drives the actual app, and produces a hybrid 1920 × 1080 H.264 / AAC video with fixed English explanations plus four synchronized UTF-8 SubRip caption files: English, Spanish, Icelandic and Basque. There is no voiceover, background music, or automatic publishing. The opening explains ixi audio; the closing states the available standalone, VST3, LV2 and AU (macOS) formats and download URL.

## Local recording (preferred)

Use the `demo-video` branch and the official v0.3.2 Linux release. Install the following dependencies if missing:

```sh
apt -s install xvfb xauth xdotool x11-utils x11-xserver-utils openbox zenity dbus-x11 \
  jackd2 libjack-jackd2-0 ffmpeg imagemagick fonts-dejavu-core
```

Review the simulation before installing. On Ubuntu Studio, do not proceed if APT proposes removing any component of the existing audio stack. A PipeWire-JACK replacement library may not connect to a named JACK2 dummy server; leave the workstation's normal audio setup intact. Install the packages with `sudo apt install` only if the simulation looks safe.

From your checkout of the demo branch:

```sh
git pull --ff-only origin demo-video
bash docs/demo/run-demo.sh /absolute/path/to/Standalone/Lauki ./demo-output-multilingual
```

The launcher creates Xvfb first, then an isolated D-Bus session so the file chooser portal opens in the virtual desktop. Do not select files yourself or run the recorder as root. The private virtual desktop, JACK server and files are used only for the recording. A complete run takes a few minutes on a typical desktop; encoding time depends on CPU performance.

## Convert an existing clean recording (no new capture)

If you already recorded the earlier clean 1080p version, retain it and add the fixed-English layout with:

```sh
python3 docs/demo/record.py --hybrid-from ./demo-output-multilingual/Lauki-demo.mp4
```

This reads the existing English SRT from the same directory, creates `Lauki-demo-hybrid.mp4`, preserves the source MP4 and all four SRTs, and copies the original AAC audio without re-encoding. This conversion expects the prior clean layout produced by this recorder, not arbitrary videos.

## Output files

- `Lauki-demo-hybrid.mp4` — 1080p video with actual Lauki stereo audio and fixed English explanations.
- `Lauki-demo-en.srt` — English.
- `Lauki-demo-es.srt` — Spanish.
- `Lauki-demo-is.srt` — Icelandic.
- `Lauki-demo-eu.srt` — Basque.
- `YouTube.txt` — English title and description, with download links.
- `thumbnail-preview.jpg` — a genuine video frame for review.
- `diagnostics/` — scene screenshots, logs, native session proof, media validation and volume statistics; partial footage is preserved here if a late scene fails.

Upload the hybrid MP4 to YouTube once reviewed; add each SRT as a separate selectable language track. The fixed English text occupies its own band directly beneath the application, and there is a separate lower area for player captions. Viewers can change the size or position of YouTube captions, so overlap cannot be ruled out with unusual player settings. The optional English track duplicates the fixed English text when enabled.

## GitHub Actions (optional)

The pilot can also run remotely on the `demo-video` branch. Its successful first native capture is recorded in [run 51081546270](https://github.com/enrike/Lauki/actions/runs/51081546270), which used the previous English-only burnt-in format. The newer multilingual version is intended for local use. Remote setup can take significantly longer because a fresh runner downloads many packages. The existing CI does not publish to YouTube. Do not merge this pilot into main before review.

## Validation

The script checks generated samples, layout, four caption tracks and their identical timestamps. On a capture run, it checks that Lauki registered two real JACK output ports; that resampling, session export, reverse, one-shot, scale grid and performance recording worked; and that the encoded video is 1920 × 1080 with non-silent stereo audio and no obvious clipping. Watch the complete video and check its sound and subtitle sync before uploading. The Icelandic and Basque translations should be reviewed by fluent speakers before publication.
