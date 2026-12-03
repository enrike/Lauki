# Lauki → JUCE · Estado del proyecto

Objetivo: port de `lauki.html` (sampler espacial de ixi-audio) a JUCE/CMake. Standalone + VST3 + LV2 en Windows, macOS (universal) y Linux. Licencia GPL.

## Fases
- [x] **Fase 1 – Especificación** → `docs/fase1-especificacion.md`
- [x] **Fase 2 – HTML nuevo** → `web/lauki.html` (aprobada por el usuario)
- [x] **Fase 3 – Port a C++/JUCE** → `plugin/`, `CMakeLists.txt` (compila y pasa las pruebas en Linux; **pendiente de que el usuario lo pruebe**)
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

## Fase 3: port a JUCE
- **UI nativa** (componentes JUCE, sin WebView ni OpenGL), aprobada por el usuario. WebView descartado: WebKitGTK en Linux, embebido frágil en hosts LV2, y la CPU de dibujar en un navegador.
- **JUCE 9.0.6** (FetchContent; licencia AGPLv3 para proyectos abiertos, compatible con la GPLv3 de Lauki). JUCE 9 en Linux necesita `libxi-dev`.
- Compilar: `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release` (opcional `-DFETCHCONTENT_SOURCE_DIR_JUCE=/ruta/JUCE`) y `cmake --build build`. Salen `build/Lauki_artefacts/Release/{Standalone,VST3,LV2}`. Pruebas: `cd build && xvfb-run ctest` (`-DLAUKI_BUILD_TESTS=OFF` para no compilarlas).
- Dependencias Linux (apt): `libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libfreetype-dev libfontconfig1-dev libjack-jackd2-dev` (+ `xvfb` para las pruebas).
- Archivos (`plugin/Source/`):
  - `dsp/LaukiDSP.{h,cpp}` — traducción casi literal del worklet, sin JUCE. Mismas constantes y algoritmo. Diferencias con el worklet: la tabla de pads (`PadTable`) y la de samples son **atomics que escribe el hilo de mensajes** (sustituyen a los comandos `pads/padDel/order/smp/clrS`); la cola de comandos (SPSC sin locks) solo lleva `Trig/Stop/StopAll/PadDel`; el estado vuelve por atomics (`Status`: fase y velocidad de loops, one-shots, picos, `cseq`, anillo de destellos MIDI, `serial`, `retiredRefs`).
  - `Model.{h,cpp}` — el `state` del HTML + el puente `NewEngine` (hilo de mensajes; vive en el Processor, sobrevive al cierre del Editor). Timer a 15 Hz: lee el estado del DSP (solo confía en la pertenencia si `status.cseq >= cseqSent`), destellos, y libera samples borrados cuando el DSP ya no los usa (`graveyard`). Carga de samples en un `ThreadPool` + `callAsync`. Importar/asignar, sesiones JSON v1/v2 (compatibles con la web, + `path` del sample), estado del plugin.
  - `PluginProcessor.{h,cpp}` — APVTS desde la tabla `PARAMS` (`Model.h`); `processBlock` pasa el `MidiBuffer` a eventos con posición (precisión de muestra). Grabación WAV 24 bit con `ThreadedWriter` a `~/Music/Lauki/lauki_AAAA_MM_DD_HH_MM_SS.wav`. Estado: `<LAUKISTATE>` = APVTS + `MODEL` (sesión JSON + rutas de la librería); al restaurar, los samples se recargan desde su ruta en segundo plano y se re-enlazan.
  - `PluginEditor.{h,cpp}` + `ui/` — `TopBar` (vúmetro L/R con picos, Vol master, Rec WAV, Help, Hide Panel), `ArenaComponent` (rejilla cacheada en imagen, pads, barrido, arrastre en modo mover, selección con recuadro, menú contextual, guías y etiqueta, toasts), `InspectorComponent` (Pad, Pad Control, Settings & Samples), `LaukiLookAndFeel` (colores de la hoja de estilo del HTML). Atajos: M, tap/hold Space, G, H/?, Esc, Del/Backspace. Arrastrar ficheros de audio, carpetas o `.json` a la ventana.
- Redibujado: timer del Editor a 15 Hz; solo se repintan los pads que cambian (fase del loop cuantizada a 32 pasos / 1 px de cabezal), destellos y anillos. Medido aquí: reposo 1,6 % CPU; repintado **completo** del editor con 12 loops 5 ms/frame (≈ 7,6 % de un núcleo a 15 fps, peor caso).
- DSP: 64 voces estéreo ≈ 4,5 % de un núcleo a 44,1 kHz (9 % a 96 kHz).
- Cambios respecto a la web: sin botón Engine/A-B ni botón MIDI (el host da el MIDI); el badge de estado muestra `active`/`idle`; la rejilla de pitch se alinea exactamente con la posición de los pads (en el HTML había un desfase de hasta 12 px en los extremos); Rec WAV a 24 bit; el estado del host guarda las rutas de los samples.
- Pruebas (`plugin/tests/`, `ctest`): `lauki_dsp_tests` (las 19 del worklet + 2, a 44,1/48/96 kHz), `lauki_plugin_tests` (Processor+Model+Editor sin tarjeta de sonido: carga de WAV, loop, fase en la UI, Stop All, MIDI nota 36/CC123, master, grabación WAV, estado del host con recarga de samples, sesión JSON, New/Clone/Kill, importación múltiple, borrar samples; guarda capturas si se le pasa una carpeta) y `lauki_host_tests` (host JUCE que carga **los binarios VST3 y LV2**: tipo instrumento, MIDI, estéreo, parámetros, 3 sample rates × 3 tamaños de bloque sin NaN, estado envuelto por el host → sample por ruta → suena por MIDI, editor en ventana). Valgrind: 0 errores en el plugin (VST3, LV2 e integración).
- No probado aquí: sonido real por tarjeta (el contenedor no tiene), `pluginval` (no se permitió ejecutar el binario descargado; irá en la CI de la Fase 4), Windows y macOS.

## Pendiente
- El usuario debe probar la Fase 3 en su máquina (Standalone y plugins en su DAW).
- Fase 4: GitHub Actions (Windows, macOS universal, Linux) + pluginval en CI + guía de firma/notarización.
- CPU en la máquina del usuario (Chrome/Linux, ordenador viejo, GPU activa): reposo 4,9 %; varios loops 58,7 % con Pad animation ON → 17,8 % con OFF. Conclusión: el coste son las animaciones de los pads en el DOM; la versión web se queda así. Argumento a favor de UI nativa en JUCE. Medido aquí a 1920×1080 HiDPI, 12 loops: 38 % → 23 % (animación ON) / 14 % (OFF). El coste es dibujar, no el audio (~1 %). Probado y descartado: canvas único para los pads (más caro en Chrome: sube el canvas entero en cada frame).
- Repo: `github.com/enrike/Lauki` (rama `main`).
