// Lauki — DSP engine.
// Near-literal translation of the `LaukiDSP` AudioWorklet in web/lauki.html.
// Does not depend on JUCE: it can be tested with a plain executable (tests/dsp_tests.cpp).
//
// Threads:
//  - Audio thread: prepare() and process(). Never allocates or frees memory.
//  - Message thread (UI/Processor): writes the pad and sample tables (atomics),
//    sends commands through an SPSC queue and reads the published status (atomics).
//
// Equivalences with the AudioWorklet:
//   'pads' / 'order' / 'smp' / 'clrS' commands  → direct writes to PadTable / samples (atomics)
//   'trig' / 'stop' / 'stopAll' / 'padDel' commands → pushCommand()
//   'midi' command  → MIDI events passed to process() (sample-accurate)
//   'st' message    → Status (atomics read by the Editor)
//   'rec'           → done by the AudioProcessor (ThreadedWriter)
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "PitchGrid.h"

namespace lauki
{
using namespace ixi;   // PitchGrid.h: copied from ixi-juce-guide templates/, kept identical

constexpr int MAX_PADS = 1024;        // possible pads (slots)
constexpr int MAX_SAMPLES = 4096;     // samples in the library (slots)
constexpr int MAX_ACTIVE_PADS = 64;   // pads sounding at once: the next one stops the oldest
constexpr int MAX_VOICES = 2 * MAX_ACTIVE_PADS;   // fixed voice pool: one per pad, and as many fading out
constexpr int MIDI_BASE_NOTE = 36;    // note 36 = first pad
constexpr int CHUNK = 32;             // control sub-block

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
constexpr double LOOP_GAP_MAX_S = 4.0;   // longest silence between the repetitions of a loop
constexpr float  DETUNE_MAX_ST = 1.0f;    // random detune: up to +/- 100 cents
constexpr int    STATUS_HZ = 20;

float dbToGain (float db) noexcept;

// Immutable sample. The Processor creates and destroys it on the message thread.
struct SampleData
{
    std::vector<float> c0, c1;   // empty c1 = mono
    int len = 0;
    double sr = 44100.0;
    bool stereo = false;
    std::atomic<bool> retired { false }; // set on deletion; freed once no voice uses it
};

struct Params
{
    float masterDb = 0.0f;
    float pitchMin = -12.0f;
    float pitchMax = 12.0f;
    bool loopXfade = false;
    PitchGrid pitchGrid = PitchGrid::Off;   // Scale / Harmonic quantise every pad's sounding pitch
    int scale = kDefaultScale;              // index in kScales
};

struct MidiEvent
{
    int pos;          // sample offset within the block
    uint8_t b0, b1, b2;
};

struct Command
{
    enum Type : int32_t { Trig, Stop, StopAll, PadDel };
    Type type = Trig;
    int32_t slot = -1;
    int32_t arg = 0;   // Trig: force (0/1) · Stop: mask (1 loops, 2 one-shots)
    int32_t cseq = 0;  // sequence number of commands that change what sounds
    float phase = 0;   // Trig of a loop: where in its cycle (region, then gap) it starts, 0..1
};

// Lock-free SPSC queue (message thread → audio thread)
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

// Pad table: written by the message thread, read by the audio thread.
struct PadTable
{
    std::array<std::atomic<uint8_t>, MAX_PADS> used {};
    std::array<std::atomic<float>, MAX_PADS> x {}, y {}, gain {}, ts {}, te {};
    std::array<std::atomic<float>, MAX_PADS> gap {};        // seconds of silence after each repetition of a loop
    std::array<std::atomic<float>, MAX_PADS> detune {};     // +/- semitones, drawn at every start and every repetition
    std::array<std::atomic<uint8_t>, MAX_PADS> loop {}, rev {};
    std::array<std::atomic<uint8_t>, MAX_PADS> gate {};     // sounds while pressed (note off stops it)
    std::array<std::atomic<int32_t>, MAX_PADS> smp {};
};

// Status published by the audio thread (at STATUS_HZ, or at once if something changes).
struct Status
{
    std::array<std::atomic<float>, MAX_PADS> loopPhase {};  // position in the cycle (region + gap), 0..1; <0 = the pad is not looping
    std::array<std::atomic<float>, MAX_PADS> loopFrac {};   // part of the cycle that is the region (1 = no gap)
    std::array<std::atomic<float>, MAX_PADS> loopDps {};    // phase per second (for extrapolation), loops and one-shots
    std::array<std::atomic<uint8_t>, MAX_PADS> oneShot {};  // one-shot sounding
    std::array<std::atomic<float>, MAX_PADS> shotPhase {};  // where it is in the region, 0..1
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };      // maximum since the last read
    std::atomic<int32_t> cseq { 0 };                        // last command processed
    std::atomic<int32_t> retiredRefs { 0 };                 // voices using retired samples
    std::atomic<uint32_t> serial { 0 };                     // incremented on every publication
    // Pads triggered by MIDI (one-shot) for the UI flash: SPSC ring
    std::array<std::atomic<int32_t>, 64> flash {};
    std::atomic<uint32_t> flashHead { 0 }, flashTail { 0 };
};

class LaukiDSP
{
public:
    LaukiDSP();

    // --- message thread ---
    PadTable pads;
    std::array<std::atomic<const SampleData*>, MAX_SAMPLES> samples {};
    std::array<std::atomic<int32_t>, MAX_PADS> order {};   // visible pad order (MIDI)
    std::atomic<int32_t> orderLen { 0 };
    Status status;
    bool pushCommand (const Command& c) noexcept { return queue.push (c); }

    // --- audio thread ---
    void prepare (double sampleRate) noexcept;                       // == prepareToPlay
    void process (float* outL, float* outR, int n, const Params& p,
                  const MidiEvent* midi, int numMidi) noexcept;      // == processBlock
    /** The L/R meters: call it with what goes out, after the limiter. R = nullptr: mono. */
    void meter (const float* L, const float* R, int n) noexcept;
    void reset() noexcept;                                           // cuts everything (no fades)

private:
    void handle (const Command& m) noexcept;
    void midiEvent (uint8_t b0, uint8_t b1, uint8_t b2) noexcept;
    void trigger (int slot, bool force, bool fromMidi, float phase = 0.0f) noexcept;
    void registerActive (int slot) noexcept;
    void removeFromAct (int slot) noexcept;
    void releasePad (int slot) noexcept;        // what sounds of the pad fades out
    void removeFromActIfSilent (int slot) noexcept;
    int  findLoopVoice (int slot) const noexcept;
    void stopPad (int slot, int mask) noexcept;
    void stopAll() noexcept;
    void release (int v) noexcept;
    void kill (int v) noexcept;
    int  allocVoice() noexcept;
    void region (int p, const SampleData& d, double& rs, double& re) const noexcept;
    void startVoice (int slot, const SampleData* d, bool isLoop, float phase) noexcept;
    void renderVoice (int v, float* outL, float* outR, int n, const Params& prm) noexcept;
    void publishStatus() noexcept;

    CommandQueue queue;

    // Voices (struct-of-arrays, as in the worklet)
    std::array<uint8_t, MAX_VOICES> vOn {}, vLoop {}, vFirst {}, vRls {};
    std::array<int32_t, MAX_VOICES> vPad {};
    std::array<const SampleData*, MAX_VOICES> vData {};
    std::array<double, MAX_VOICES> vPos {}, vAge {};
    std::array<float, MAX_VOICES> vRate {}, vGain {}, vPan {}, vAtt {}, vRel {}, vRelMul {}, vDk {};
    std::array<float, MAX_VOICES * 4> vM {};
    std::array<int8_t, MAX_VOICES> vDkDir {};
    std::array<float, MAX_VOICES> vStart {};     // phase of the cycle a loop starts at
    std::array<float, MAX_VOICES> vRnd {};       // detune draw of this repetition, -1..1 (times the pad's detune)
    std::array<double, MAX_VOICES> vGapPos {};   // output samples into the silence between repetitions, <0 = not in it
    std::array<uint8_t, MAX_VOICES> vGapOn {};   // this repetition ends in a gap (fade out, no crossfade)
    // Loop crossfade: the pass that ended goes on under the new one, over what comes after its end, so a pass lasts exactly its length
    std::array<double, MAX_VOICES> vTailPos {}, vTailStep {}, vTailLeft {}, vTailLen {};   // frames of the sample; left <= 0: none
    double ageCounter = 0;
    uint32_t rng = 0x9e3779b9u;
    float nextRandom() noexcept;                 // -1..1, uniform

    std::array<int32_t, MAX_ACTIVE_PADS> act {};
    int actLen = 0;
    std::array<int32_t, 128> noteSlot {};        // gate pad held by each MIDI note, -1 = none

    double sr = 44100.0;
    float kPad = 0, kMaster = 0, attStep = 0, dkStep = 0, relMulOne = 0, relMulLoop = 0;
    double endFadeN = 0;
    int statusEvery = 2205;
    float mGain = 1.0f;
    Params good;                                 // the last values that were numbers
    int statusCount = 0;
    bool statusDirty = true, lastActive = false;
    int32_t cseq = 0;

    // Scratch for publishing the status without allocating
    std::array<float, MAX_PADS> stPhase {}, stDps {}, stFrac {}, stShot {};
    std::array<uint8_t, MAX_PADS> stOne {};
};

} // namespace lauki
