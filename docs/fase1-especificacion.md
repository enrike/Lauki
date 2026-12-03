# Lauki — Especificación (Fase 1)

Fuente: mockup `lauki.html` (v.25th, ixi-audio). Esto describe **qué** hace la app, no cómo lo hace el mockup.

## 1. Qué es

Sampler espacial. Una "arena" 2D con **pads** (hasta 1024). Cada pad reproduce una región de un sample.
- **Eje X → pan** estéreo (−1 … +1).
- **Eje Y → pitch** en semitonos, lineal entre `pitchMin` (abajo) y `pitchMax` (arriba).
- Un pad se dispara con clic (o barrido). En modo **Loop** el clic arranca/para un loop; sin loop toca la región una vez (one-shot).
- Como mucho **12 pads suenan a la vez**: al arrancar el 13.º se para el que lleva más tiempo sonando.

## 2. Cadena de señal (independiente de la implementación)

```
Sample (mono o estéreo, a su sample rate original)
 └─ Voz (una por disparo):
     lectura de la región [start,end], hacia delante o hacia atrás (reverse),
     con remuestreo: paso = 2^(semitonos/12) · (srArchivo / srSalida)
     modo loop: vuelve a start al llegar a end · modo one-shot: termina en end
   → ganancia del pad (dB → lineal, ≤ −60 dB = silencio), suavizada
   → envolvente (fade-out al parar/robar voz)
   → panorama con la ley de StereoPannerNode (ver §2.1), suavizado
 └─ Suma de todas las voces (bus estéreo)
   → ganancia master (dB, ≤ −60 dB = silencio), suavizada (τ = 15 ms)
   → salida estéreo  (sin limitador: puede pasar de 0 dBFS)
     ├─ medidores de pico L/R (post-master)
     └─ grabador WAV (post-master)
```

### 2.1 Ley de panorama (hay que replicarla exactamente)
`StereoPannerNode`, `x = pan`:
- **Sample mono**: `θ = (x+1)/2 · π/2`; `L = s·cos θ`, `R = s·sin θ` (−3 dB en el centro).
- **Sample estéreo**:
  - `x ≤ 0`: `θ = (x+1)·π/2`; `L = inL + inR·cos θ`, `R = inR·sin θ`
  - `x > 0`: `θ = x·π/2`; `L = inL·cos θ`, `R = inR + inL·sin θ`
  (0 dB en el centro; los extremos suman los dos canales en un lado).

### 2.2 Tiempos y comportamientos de la voz (los del original)
| Evento | Original |
|---|---|
| Inicio de voz | sin fade-in (corte seco) |
| Parar loop | rampa exponencial a −80 dB en 25 ms, silencio a 35 ms |
| Parar one-shot (retrigger / robo / Stop) | rampa exponencial a −80 dB en 20 ms, silencio a 30 ms |
| Fin natural de one-shot | corte seco en `end` |
| Cambio de pitch/pan/volumen en loop activo | suavizado one-pole τ = 20 ms |
| Cambio de pitch/pan/volumen con one-shot sonando | **no afecta** (valores fijados al disparar) |
| Cambio de región en loop activo | aplica al vuelo; si la cabeza queda fuera (≥ nuevo end) salta a start |
| Activar/desactivar Reverse en loop activo | el loop se reinicia desde el principio de la región |
| Desactivar Loop en loop activo | el loop se para |
| Cambiar sample de un pad que suena | el loop se para |
| Región mínima | 1 % del sample y ≥ 10 ms |

### 2.3 Lógica de disparo
- Clic en pad: si está en loop → lo para. Si no, arranca (loop o one-shot).
- Pad sin sample: toma el último sample elegido/cargado (o el primero de la librería), se renombra con él y región = 0–100 %.
- Pad con sample "pendiente" (sesión cargada sin el audio): no suena, avisa.
- **Retrigger ON**: un nuevo disparo one-shot corta las voces anteriores de ese pad. OFF: se solapan (sin límite en el original).
- **Barrido** (arrastrar sobre pads sin modo mover): dispara cada pad que se pisa con *forceStart* (los loops se reinician en vez de pararse); la estela mantiene los últimos 12 pads, el más antiguo se para.
- **Polifonía**: cola FIFO de pads sonando, máx. 12. Al disparar un pad se mueve al final de la cola.
- **Stop All** (Esc): para todo con los fades de §2.2.

## 3. Parámetros

### 3.1 Globales → `AudioProcessorValueTreeState` (automatizables)
| id | Nombre | Mín | Máx | Defecto | Unidad | Curva | Paso | Autom. |
|---|---|---|---|---|---|---|---|---|
| `masterVolume` | Master Volume | −60 | +6 | 0 | dB | lineal en dB (−60 = −∞) | 0.1 | Sí |
| `pitchMin` | Pitch Range Min | −36 | +36 | −12 | st | lineal, entero | 1 | Sí |
| `pitchMax` | Pitch Range Max | −36 | +36 | +12 | st | lineal, entero | 1 | Sí |
| `loopXfade` | Loop Crossfade | 0 | 1 | 0 | on/off | bool | 1 | Sí |

Restricción `pitchMin < pitchMax`: la UI la impone; el procesador usa `max = max(pitchMax, pitchMin+1)` para que la automatización nunca rompa nada.

### 3.2 Por pad → estado (ValueTree), **no** automatizable
Hay un número variable de pads (0–1024): los hosts necesitan una lista fija de parámetros, así que no se pueden exponer todos.

| campo | Tipo / rango | Defecto | Notas |
|---|---|---|---|
| `id` | int | autoincremental | |
| `name` | texto ≤ 24 | "Pad N" | al asignar sample: nombre del sample (≤ 20) |
| `sample` | ref {ruta, nombre, duración} | ninguno | relink por nombre (+ duración más cercana) |
| `x` (pan) | −1 … +1 lineal | posición de rejilla | |
| `y` | −1 … +1 lineal | posición de rejilla | → semitonos = `pitchMin + (y+1)/2·(pitchMax−pitchMin)` (lineal en st = exponencial en frecuencia) |
| `homeX`,`homeY` | −1 … +1 | = posición al crearse/cargar | para *Reset Positions* |
| `volumeDb` | −60 … +6 dB, paso 0.1 | −1.4 | −60 = silencio |
| `retrigger` | bool | false | |
| `loop` | bool | true | |
| `reverse` | bool | false | |
| `locked` | bool | false | solo edición (no audio) |
| `trimStart` | 0 … 0.99 | 0 | fracción del sample |
| `trimEnd` | 0.01 … 1 | 1 | `trimEnd − trimStart ≥ 0.01` |

### 3.3 Estado global no automatizable (ValueTree)
`snapToGrid` (false), `backgroundColor` (#ffffff), `guidesVisible` (true — el original no lo guarda), `selectedPadIndex`, `inspectorVisible`. Más la librería de samples (rutas) y la lista de pads.

### 3.4 Acciones (mensajes, no parámetros)
Trigger/stop pad · Stop All · Rec start/stop · cargar samples · borrar librería · añadir/clonar/borrar pads · randomizar / reset posiciones · guardar/cargar sesión.

### 3.5 Constantes
`MAX_PADS = 1024`, `MAX_ACTIVE_PADS = 12`, estela de barrido = 12, `MIN_TRIM_GAP = 0.01`, pad = 28 px, rejilla inicial con 10 px de separación.

## 4. Entradas / salidas
- **Audio in**: ninguna. **Audio out**: estéreo.
- **MIDI** (decidido: sí): MIDI In para disparar pads (nota → índice de pad, p. ej. nota 36 = pad 1), CC 120/123 = Stop All. En plugin: tipo **instrumento** (VST3 Instrument / LV2 InstrumentPlugin).
- **Ficheros**: samples (WAV/AIFF/FLAC/OGG/MP3), sesión `.json` (formato v1 del original, a mantener compatible), grabación WAV 16 bit estéreo `lauki_AAAA_MM_DD_HH_MM.wav`.

## 5. Interfaz

**Necesita datos del audio:** medidores L/R (pico con caída 22 dB/s, hold 1.5 s, escala −48…+6 dB, pico máximo numérico en rojo > 0 dB, clic = reset), estado del motor (badge), borde verde + relleno de color + playhead en pads en loop (fase real del loop), pads que dejan de sonar por robo de voz.

**Solo visual / edición (no afecta al audio):** arena, rejilla de semitonos y regla de cents (paso 10 o 50 ct según altura), etiquetas de ejes, color de fondo, guías (G), color de cada pad según posición (rueda HSL), flash de 140 ms + anillo de 430 ms en one-shots, tooltip y líneas guía al arrastrar, marquee de selección, menú contextual, toasts, ayuda, modo mover (M / Space / botón central), lock, snap (solo cuantiza Y al editar), forma de onda (120 picos) con región, inspector multi-selección, panel ocultable.

**Dependen del tamaño de la ventana (problema para plugin):** la rejilla inicial de pads (número de pads según los píxeles), el paso de snap (10/50 ct) y el desplazamiento de *Clone* (36 px). En JUCE la rejilla inicial debe generarse con un tamaño de referencia fijo, en el modelo y no en el editor, para que el estado sea determinista.

## 6. Problemas del motor actual

**Nodos sin equivalente directo en JUCE**
- `AudioBufferSourceNode` (loop con loopStart/End, playbackRate, offset/duration): JUCE no tiene nada igual (`SamplerVoice` no hace regiones, loop ni reverse) → voz propia.
- `StereoPannerNode`: `dsp::Panner` no implementa el caso estéreo de §2.1 → panner propio.
- `AudioParam.setTargetAtTime` / `exponentialRampToValueAtTime`: `SmoothedValue` es una rampa lineal/multiplicativa, no one-pole → suavizador propio.
- `AnalyserNode` (medidor sobre 2048 muestras leído desde la UI) → pico por bloque en el hilo de audio.
- `decodeAudioData` remuestrea al rate del contexto con calidad dependiente del navegador → en JUCE se carga a su rate y se compensa en la voz.
- Oscilador "keep-alive" a 30 Hz × 3e-6 y fallback a `ScriptProcessor`: parches del navegador, sobran.

**Lógica fuera del hilo de audio**
- La cola de polifonía, el robo de voces, los mapas `activeLoops/activeVoices` y el retrigger viven en el hilo de la UI; con `await init()` en cada disparo el orden no está garantizado.
- La fase del loop (relleno y playhead) se **estima** en la UI integrando `playbackRate`; no modela el suavizado ni los cambios de región → deriva respecto al audio real.
- Invertir un sample crea una copia completa en el hilo de la UI (bloquea con samples largos). No hace falta copia: se lee hacia atrás.
- Cada disparo crea 3 nodos nuevos (GC, picos de CPU).

**Clicks / zipper**
- Sin fade-in: arrancar en mitad del sample, reiniciar un loop (barrido, reverse) o el salto de región producen click.
- Fin de one-shot y vuelta del loop sin fade ni crossfade → click si no cae en cruce por cero.
- Pitch y pan redondeados a 0.01 en cada movimiento del ratón (escalones pequeños, suavizados a 20 ms: aceptable).

**Otros**
- One-shots con Retrigger OFF: número de voces ilimitado.
- Estado repartido: pads (UI), voces (motor), caché DOM, librería con buffers en la UI; "¿está sonando?" se pregunta al motor desde el render.
- Sesión sin audio: relink solo por nombre (no guarda ruta).
- No hay limitador: la suma de 12 loops satura fácilmente (el WAV hace clip duro a 16 bit).

## 7. Arquitectura DSP propuesta (motor nuevo)

Pensada para traducirse 1:1 a `processBlock`:

- **Processor**
  - `params`: master, pitchMin, pitchMax (APVTS).
  - `pads[MAX_PADS]`: struct plano con los campos de audio de cada pad (pan, y, gain, loop, reverse, retrigger, trim, sampleSlot). Lo actualiza la UI por una **cola de comandos lock-free**; el hilo de audio la vacía al principio de cada bloque.
  - `samples[]`: banco de samples inmutables (float, mono/estéreo, rate nativo). Se cargan en un hilo de fondo y se publican con un puntero atómico; nunca se liberan en el hilo de audio.
  - `voices[64]`: pool fijo, sin reservas de memoria en el bucle.
  - `activeQueue[12]`: FIFO de pads sonando (la regla de 12 pads), en el hilo de audio.
  - Cola de **eventos de salida** (audio → UI): voz iniciada/terminada/robada, fase de loop por pad, picos L/R. La UI la lee a 20–30 Hz.
- **Voz** (por muestra): pitch, pan y ganancia con one-pole (τ 20 ms) → paso de lectura → interpolación → loop/fin → ganancia × envolvente → panner §2.1 → suma.
- **Envolvente**: release exponencial idéntico al original (−80 dB en 20/25 ms). Propuesta de mejora: fade-in de 2 ms al arrancar y fade de 2 ms al final de un one-shot.
- **Loop**: propuesta de mejora: crossfade corto en el punto de vuelta (≈ 5 ms, como mucho 10 % de la región), desactivable.
- **Interpolación**: cúbica Hermite de 4 puntos (Chrome usa lineal: suena algo más brillante y limpia al bajar el pitch). Lineal disponible para el A/B.
- **Sin dependencia del sample rate**: todos los tiempos en segundos, coeficientes recalculados en `prepare(sr)`; el paso incluye `srArchivo/srSalida`.
- **Master**: one-pole τ 15 ms, picos por bloque, tap de grabación a un ring buffer → escritura en un hilo de fondo (`ThreadedWriter`).
- **Polifonía**: se mantienen los 12 pads del original y además un tope de 64 voces (se roba la más antigua).
- **Estado**: un único `ValueTree` (params + pads + librería + UI) serializado a XML para el host y exportable/importable al JSON v1 del mockup.
