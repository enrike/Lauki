# Lauki → JUCE · Estado del proyecto

Objetivo: port de `lauki.html` (sampler espacial de ixi-audio) a JUCE/CMake. Standalone + VST3 + LV2 en Windows, macOS (universal) y Linux. Licencia GPL.

## Fases
- [x] **Fase 1 – Especificación** → `docs/fase1-especificacion.md`
- [x] **Fase 2 – HTML nuevo** → `web/lauki.html` (aprobada por el usuario; queda revisar el consumo de CPU en su máquina)
- [ ] Fase 3 – Port a C++/JUCE (antes: recomendar UI nativa vs WebView)
- [ ] Fase 4 – GitHub Actions + firma/notarización macOS

## Decisiones tomadas (Fase 1)
- Automatizables solo los globales: `masterVolume` (−60…+6 dB, def. 0), `pitchMin` (−36…36, def. −12), `pitchMax` (def. +12).
- Los pads (0–1024) van como estado en ValueTree, no automatizables.
- Motor nuevo: pool fijo de 64 voces + regla de 12 pads sonando (FIFO) en el hilo de audio; cola de comandos UI→audio y cola de eventos audio→UI; samples cargados en segundo plano a su rate nativo.
- Ley de pan idéntica a StereoPannerNode (casos mono y estéreo distintos). Suavizado one-pole τ 20 ms (pads) y 15 ms (master). Release exponencial a −80 dB en 20/25 ms, como el original.
- La rejilla inicial de pads se genera con un tamaño de referencia fijo (determinista).
- La sesión JSON v1 del mockup sigue siendo compatible; el estado nuevo añade la ruta de cada sample.

## Decisiones del usuario (tras Fase 1)
1. **MIDI In: sí.** Nota 36 = pad 1 (orden de pads), note-on = como un clic; CC 120/123 = Stop All. Plugin de tipo instrumento.
2. **Mejoras activadas siempre:** fade-in de 2 ms, fade de 2 ms al final de un one-shot, interpolación cúbica Hermite. **Crossfade de loop (5 ms, ≤10 % región): opcional**, con botón en la GUI → parámetro `loopXfade` (bool, def. off, automatizable).
3. **One-shots en vivo:** pitch, pan, volumen y región se aplican también a los one-shots que ya suenan.

## Fase 2: cómo está hecho `web/lauki.html`
- `<script type="text/plain" id="lauki-dsp">`: **el DSP** (AudioWorklet `LaukiDSP`). `process()` = `processBlock`, `prepare(sr)` = `prepareToPlay`. Arrays fijos (struct-of-arrays): pads[1024], voces[64], cola de 12 pads activos. Control en sub-bloques de 32 muestras (one-pole al final del sub-bloque + interpolación lineal dentro). Hermite de 4 puntos, ley de StereoPanner como matriz 2×2.
- `PARAMS` + `P`: tabla única de parámetros (= APVTS); se inyecta en el worklet. `state.pitchMin/pitchMax/masterVolumeDb` son alias de `P`.
- `NewEngine`: puente UI↔DSP (= Editor↔Processor). Comandos: `pads`, `padDel`, `order`, `smp`, `clrS`, `trig`, `stop`, `stopAll`, `midi`, `rec`. Estado de vuelta (20 Hz o al cambiar algo): loops con fase y velocidad, one-shots, picos, flashes MIDI, `cseq`.
- `LegacyEngine`: motor viejo intacto para el A/B (botón *Engine* o tecla **B**). MIDI: botón *MIDI*. Crossfade de loop: Settings.
- Sesión JSON v2 (= estado del plugin): v1 + `loopXfade` + `params`; sigue leyendo v1.
- WAV decodificados a su rate nativo; el DSP compensa `srArchivo/srSalida`.
- Worklet cargado con `data:` URL (con `blob:` falla al abrir el HTML como `file://`).
- Pruebas: `web/test/dsp-test.js` (Node, 19 pruebas: pan, pitch, rates, fades, loop, reverse, release, 12 pads, MIDI, 64 voces) y `web/test/browser-test.js` (Playwright: humo + A/B numérico).
- CPU: gráficos a 10 fps; interruptor **Pad animation** (Settings, se guarda en la sesión) para quitar relleno/playhead en ordenadores lentos; pads y vúmetro solo tocan el DOM/canvas si cambia algún píxel; el AudioContext se suspende tras 10 s sin sonido (badge `idle`) y se reanuda solo al disparar, recibir MIDI o grabar.
- Medido en Chromium sin pantalla (software): hilo de audio ≈ 1 %; el resto es dibujo. Original → nuevo: 1 loop 24 → 17 %, 12 loops 36 → 23 %, reposo 8 → 0 % (tras suspender). Scripts: `web/test/cpu-test.js`, `cpu-threads.js`, `ui-prof.js`, `suspend-test.js`.

## Pendiente
- Repo `github.com/enrike/Lauki`: push rechazado (403, Claude sin acceso de escritura). Commits hechos en local en `/home/user/lauki-repo`.
- CPU en la máquina del usuario (Chrome/Linux, ordenador viejo, GPU activa): reposo 4,9 %; varios loops 58,7 % con Pad animation ON → 17,8 % con OFF. Conclusión: el coste son las animaciones de los pads en el DOM; la versión web se queda así. Argumento a favor de UI nativa en JUCE. Medido aquí a 1920×1080 HiDPI, 12 loops: 38 % → 23 % (animación ON) / 14 % (OFF). El coste es dibujar, no el audio (~1 %). Probado y descartado: canvas único para los pads (más caro en Chrome: sube el canvas entero en cada frame).
- Siguiente: Fase 3 (recomendar UI nativa vs WebView y portar a JUCE).
- Repo de GitHub para guardar el trabajo (el contenedor es efímero; hace falta para la Fase 4).
