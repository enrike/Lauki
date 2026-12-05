// Lauki — AudioProcessor (== AudioWorkletNode + the audio side of the HTML)
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "dsp/LaukiDSP.h"
#include "Model.h"

class LaukiProcessor : public juce::AudioProcessor
{
public:
    LaukiProcessor();
    ~LaukiProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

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
    void stopRecording();
    bool isRecording() const { return recording.load(); }
    double recordingSeconds() const;

    // Holds the message thread still while a host thread touches the model (see PluginProcessor.cpp).
    // Declared first so that, when taken in the destructor, it is released after every other member is gone.
    struct MessageThreadLock
    {
        std::unique_ptr<juce::MessageManagerLock> lock;
        void acquireIfNeeded()
        {
            auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            if (lock == nullptr && mm != nullptr && ! mm->isThisTheMessageThread())
                lock = std::make_unique<juce::MessageManagerLock>();
        }
    };
    MessageThreadLock destructionLock;

    lauki::LaukiDSP dsp;
    juce::AudioProcessorValueTreeState apvts;
    lauki::Model model { dsp, apvts };

private:
    std::atomic<float>* pMaster = nullptr;
    std::atomic<float>* pPitchMin = nullptr;
    std::atomic<float>* pPitchMax = nullptr;
    std::atomic<float>* pXfade = nullptr;

    std::vector<lauki::MidiEvent> midiEvents;
    double currentSampleRate = 44100.0;
    juce::AudioBuffer<float> monoScratch;

    juce::TimeSliceThread writerThread { "Lauki recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threadedWriter;
    juce::SpinLock writerLock;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> recordedSamples { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaukiProcessor)
};
