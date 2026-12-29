// Lauki — AudioProcessor (== AudioWorkletNode + the audio side of the HTML)
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "dsp/LaukiDSP.h"
#include "Model.h"
#include "TimedMessageLock.h"
#include "ixi/source/Limiter.h"

class LaukiProcessor : public juce::AudioProcessor,
                       private juce::AsyncUpdater,
                       private juce::Timer
{
public:
    LaukiProcessor();
    ~LaukiProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    // Host bypass: silence. JUCE's default leaves the input in the buffer, which would send the sampling input out.
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { b.clear(); m.clear(); }
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Lauki"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- WAV recording (Rec button) ----
    bool startRecording (juce::File& fileOut, juce::String& error);
    juce::int64 stopRecording();   // returns the frames written (0: nothing reached the file)
    bool isRecording() const { return recording.load(); }
    double recordingSeconds() const;

    // Holds the message thread still (with a time limit) while the host destroys the plugin from its own
    // thread. Declared first so that it is released after every other member is gone (see PluginProcessor.cpp).
    std::unique_ptr<ixi::TimedMessageLock> destructionLock;

    lauki::LaukiDSP dsp;
    ixi::Limiter limiter;                    // at the output (ixi guide §6)
    juce::AudioProcessorValueTreeState apvts;
    lauki::Model model { dsp, apvts };

private:
    static BusesProperties makeBuses();   // stereo out + the SAMPLING card's input

    // ---- state from host threads (ixi-juce-guide templates/snippets/TimedMessageLock.h) ----
    void writeState (juce::MemoryBlock&);           // message thread, or with the message thread locked
    void readState (const void* data, int size);    // idem
    void refreshStateCache();                       // message thread
    void handleAsyncUpdate() override;              // applies a state that couldn't be applied at once
    void timerCallback() override { refreshStateCache(); }
    juce::CriticalSection stateCacheLock;
    juce::MemoryBlock stateCache, pendingState;     // under stateCacheLock
    bool hasPendingState = false;
    juce::uint32 stateCounter = 0;                  // one more with every setState, also under stateCacheLock
    void forgetPendingState (juce::uint32 applied);
    void endRecordingsOfAnotherRate();              // message thread

    std::atomic<float>* pMaster = nullptr;
    std::atomic<float>* pPitchMin = nullptr;
    std::atomic<float>* pPitchMax = nullptr;
    std::atomic<float>* pPitchGrid = nullptr;
    std::atomic<float>* pScale = nullptr;
    std::atomic<float>* pXfade = nullptr;
    std::atomic<float>* pLimiter = nullptr;

    std::vector<lauki::MidiEvent> midiEvents;
    std::atomic<double> currentSampleRate { 44100.0 }, recordingRate { 44100.0 };
    juce::File recordFile;
    juce::AudioBuffer<float> monoScratch;

    juce::TimeSliceThread writerThread { "Lauki recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threadedWriter;
    juce::SpinLock writerLock;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> recordedSamples { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaukiProcessor)
};
