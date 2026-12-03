// Lauki — motor DSP.
// Traducción casi literal del AudioWorklet `LaukiDSP` de web/lauki.html.
// No depende de JUCE: se puede probar con un ejecutable simple (tests/dsp_tests.cpp).
//
// Hilos:
//  - Hilo de audio: prepare() y process(). Nunca reserva ni libera memoria.
//  - Hilo de mensajes (UI/Processor): escribe la tabla de pads y de samples (atomics),
//    envía comandos por una cola SPSC y lee el estado publicado (atomics).
//
// Equivalencias con el AudioWorklet:
//   comando 'pads' / 'order' / 'smp' / 'clrS'  → escritura directa en PadTable / samples (atomics)
//   comandos 'trig' / 'stop' / 'stopAll' / 'padDel' → pushCommand()
//   comando 'midi'  → eventos MIDI pasados a process() (con precisión de muestra)
//   mensaje 'st'    → Status (atomics que lee el Editor)
//   'rec'           → lo hace el AudioProcessor (ThreadedWriter)
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace lauki
{

constexpr int MAX_PADS = 1024;        // pads posibles (slots)
constexpr int MAX_SAMPLES = 4096;     // samples en la librería (slots)
constexpr int MAX_VOICES = 64;        // pool fijo de voces
constexpr int MAX_ACTIVE_PADS = 12;   // regla del original: 12 pads sonando (FIFO)
constexpr int MIDI_BASE_NOTE = 36;    // nota 36 = primer pad
constexpr int CHUNK = 32;             // sub-bloque de control

constexpr double TAU_PAD = 0.020;
constexpr double TAU_MASTER = 0.015;
constexpr double ATTACK_S = 0.002;
constexpr double END_FADE_S = 0.002;
constexpr double DECLICK_S = 0.002;
constexpr double REL_ONESHOT_S = 0.020;
constexpr double REL_LOOP_S = 0.025;
constexpr float  REL_FLOOR = 1.0e-4f;
constexpr double XFADE_S = 0.005;
constexpr double XFADE_MAX_FRAC = 0.1;
constexpr double MIN_REGION_FRAC = 0.01;
constexpr double MIN_REGION_S = 0.010;
constexpr int    STATUS_HZ = 20;

float dbToGain (float db) noexcept;

// Sample inmutable. El Processor lo crea y lo destruye en el hilo de mensajes.
struct SampleData
{
    std::vector<float> c0, c1;   // c1 vacío = mono
    int len = 0;
    double sr = 44100.0;
    bool stereo = false;
    std::atomic<bool> retired { false }; // marcado al borrarlo; se libera cuando ninguna voz lo usa
};

struct Params
{
    float masterDb = 0.0f;
    float pitchMin = -12.0f;
    float pitchMax = 12.0f;
    bool loopXfade = false;
};

struct MidiEvent
{
    int pos;          // muestra dentro del bloque
    uint8_t b0, b1, b2;
};

struct Command
{
    enum Type : int32_t { Trig, Stop, StopAll, PadDel };
    Type type = Trig;
    int32_t slot = -1;
    int32_t arg = 0;   // Trig: force (0/1) · Stop: máscara (1 loops, 2 one-shots)
    int32_t cseq = 0;  // nº de secuencia de comandos que cambian qué suena
};

// Cola SPSC sin bloqueos (hilo de mensajes → hilo de audio)
class CommandQueue
{
public:
    bool push (const Command& c) noexcept;
    bool pop (Command& c) noexcept;
private:
    static constexpr int SIZE = 4096;
    std::array<Command, SIZE> buf {};
    std::atomic<uint32_t> head { 0 }, tail { 0 };
};

// Tabla de pads: la escribe el hilo de mensajes, la lee el de audio.
struct PadTable
{
    std::array<std::atomic<uint8_t>, MAX_PADS> used {};
    std::array<std::atomic<float>, MAX_PADS> x {}, y {}, gain {}, ts {}, te {};
    std::array<std::atomic<uint8_t>, MAX_PADS> loop {}, rev {}, retrig {};
    std::array<std::atomic<int32_t>, MAX_PADS> smp {};
};

// Estado publicado por el hilo de audio (STATUS_HZ, o enseguida si algo cambia).
struct Status
{
    std::array<std::atomic<float>, MAX_PADS> loopPhase {};  // <0 = el pad no está en loop
    std::array<std::atomic<float>, MAX_PADS> loopDps {};    // fase por segundo (para extrapolar)
    std::array<std::atomic<uint8_t>, MAX_PADS> oneShot {};  // one-shot sonando
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };      // máximo desde la última lectura
    std::atomic<int32_t> cseq { 0 };                        // último comando procesado
    std::atomic<int32_t> retiredRefs { 0 };                 // voces que usan samples retirados
    std::atomic<uint32_t> serial { 0 };                     // sube en cada publicación
    // Pads disparados por MIDI (one-shot) para el destello de la UI: anillo SPSC
    std::array<std::atomic<int32_t>, 64> flash {};
    std::atomic<uint32_t> flashHead { 0 }, flashTail { 0 };
};

class LaukiDSP
{
public:
    LaukiDSP();

    // --- hilo de mensajes ---
    PadTable pads;
    std::array<std::atomic<const SampleData*>, MAX_SAMPLES> samples {};
    std::array<std::atomic<int32_t>, MAX_PADS> order {};   // orden visible de pads (MIDI)
    std::atomic<int32_t> orderLen { 0 };
    Status status;
    bool pushCommand (const Command& c) noexcept { return queue.push (c); }

    // --- hilo de audio ---
    void prepare (double sampleRate) noexcept;                       // == prepareToPlay
    void process (float* outL, float* outR, int n, const Params& p,
                  const MidiEvent* midi, int numMidi) noexcept;      // == processBlock
    void reset() noexcept;                                           // corta todo (sin fades)

private:
    void handle (const Command& m) noexcept;
    void midiEvent (uint8_t b0, uint8_t b1, uint8_t b2) noexcept;
    void trigger (int slot, bool force, bool fromMidi) noexcept;
    void registerActive (int slot) noexcept;
    void removeFromAct (int slot) noexcept;
    void removeFromActIfSilent (int slot) noexcept;
    int  findLoopVoice (int slot) const noexcept;
    void stopPad (int slot, int mask) noexcept;
    void stopAll() noexcept;
    void release (int v) noexcept;
    void kill (int v) noexcept;
    int  allocVoice() noexcept;
    void region (int p, const SampleData& d, double& rs, double& re) const noexcept;
    void startVoice (int slot, const SampleData* d, bool isLoop) noexcept;
    void renderVoice (int v, float* outL, float* outR, int n, float pmin, float pmax, bool xfadeOn) noexcept;
    void publishStatus() noexcept;

    CommandQueue queue;

    // Voces (struct-of-arrays, como en el worklet)
    std::array<uint8_t, MAX_VOICES> vOn {}, vLoop {}, vFirst {}, vRls {};
    std::array<int32_t, MAX_VOICES> vPad {};
    std::array<const SampleData*, MAX_VOICES> vData {};
    std::array<double, MAX_VOICES> vPos {}, vAge {};
    std::array<float, MAX_VOICES> vRate {}, vGain {}, vPan {}, vAtt {}, vRel {}, vRelMul {}, vDk {};
    std::array<float, MAX_VOICES * 4> vM {};
    std::array<int8_t, MAX_VOICES> vDkDir {};
    double ageCounter = 0;

    std::array<int32_t, MAX_ACTIVE_PADS> act {};
    int actLen = 0;

    double sr = 44100.0;
    float kPad = 0, kMaster = 0, attStep = 0, dkStep = 0, relMulOne = 0, relMulLoop = 0;
    double endFadeN = 0;
    int statusEvery = 2205;
    float mGain = 1.0f;
    float pkL = 0, pkR = 0;
    int statusCount = 0;
    bool statusDirty = true, lastActive = false;
    int32_t cseq = 0;

    // Scratch para publicar el estado sin reservar memoria
    std::array<float, MAX_PADS> stPhase {}, stDps {};
    std::array<uint8_t, MAX_PADS> stOne {};
};

} // namespace lauki
