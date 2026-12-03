# Lauki

Sampler espacial de [ixi-audio](https://www.ixi-audio.net): pads en una superficie 2D (X = panorama, Y = tono).
Versión C++/JUCE: standalone, VST3 y LV2 (Windows, macOS y Linux). Licencia GPL v3.

## Compilar

Requisitos: CMake ≥ 3.22, compilador C++20. JUCE 9.0.6 se descarga solo.
En Linux (Debian/Ubuntu): `sudo apt install libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libfreetype-dev libfontconfig1-dev libjack-jackd2-dev`

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Resultados en `build/Lauki_artefacts/Release/`: `Standalone/`, `VST3/Lauki.vst3`, `LV2/Lauki.lv2`.
Pruebas: `cd build && ctest` (en Linux sin pantalla: `xvfb-run ctest`).

## Contenido

- `plugin/Source/` — código del plugin (DSP en `dsp/`, interfaz en `ui/`).
- `plugin/tests/` — pruebas del DSP, de integración y host de prueba VST3/LV2.

- `web/lauki.html` — versión web con el motor de audio nuevo (AudioWorklet, modelo del `processBlock` de JUCE). Ábrela en Chrome/Edge.
- `web/lauki-original.html` — mockup original (referencia).
- `web/test/` — pruebas del DSP (Node) y del navegador (Playwright).
- `docs/ESTADO.md` — decisiones y estado del proyecto (leer primero).
- `docs/fase1-especificacion.md` — especificación funcional.
