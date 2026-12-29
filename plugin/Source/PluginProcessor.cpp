#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

// Audio input for the SAMPLING card. The Standalone opens the sound card's inputs; in a plugin the input bus
// starts disabled and the host enables it when it can feed an instrument (otherwise only Lauki's own output
// can be recorded). The AU (an instrument, aumu) gets no input: auval and most AU hosts expect none.
AudioProcessor::BusesProperties LaukiProcessor::makeBuses()
{
    auto buses = BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true);
    const auto wrapper = PluginHostType::getPluginLoadedAs();
    if (wrapper == AudioProcessor::wrapperType_AudioUnit) return buses;
    return buses.withInput ("Input", AudioChannelSet::stereo(), wrapper == AudioProcessor::wrapperType_Standalone);
}

LaukiProcessor::LaukiProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "PARAMS", lauki::createParameterLayout())
{
    pMaster   = apvts.getRawParameterValue ("masterVolume");
    pPitchMin = apvts.getRawParameterValue ("pitchMin");
    pPitchMax = apvts.getRawParameterValue ("pitchMax");
    pPitchGrid = apvts.getRawParameterValue ("pitchGrid");
    pScale = apvts.getRawParameterValue ("scale");
    pXfade    = apvts.getRawParameterValue ("loopXfade");
    pLimiter  = apvts.getRawParameterValue ("limiter");
    model.takeLimiterDb = [this] { return limiter.takeReductionDb(); };
    midiEvents.reserve (4096);
    writerThread.startThread();
    if (auto* mm = MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
        refreshStateCache();
    else
        triggerAsyncUpdate();          // fills the cache on the message thread
    startTimer (1000);                 // keeps the cache fresh for getState calls that can't lock in time
}

LaukiProcessor::~LaukiProcessor()
{
    // An LV2 host may destroy the plugin from its own thread while our message thread runs the model's
    // timer or pending callbacks: keep it still until every member is destroyed.
    destructionLock = ixi::TimedMessageLock::ifNeeded();
    stopTimer();
    cancelPendingUpdate();
    stopRecording();
    writerThread.stopThread (2000);
}

void LaukiProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sampleRate = sampleRate > 0 ? sampleRate : 44100.0;   // some hosts call with 0 Hz at first
    const bool another = ! exactlyEqual (currentSampleRate.exchange (sampleRate), sampleRate);
    midiEvents.reserve ((size_t) std::max (4096, samplesPerBlock));
    monoScratch.setSize (2, std::max (1, samplesPerBlock) * 2, false, true, false);
    dsp.prepare (sampleRate);
    limiter.prepare (sampleRate);
    setLatencySamples (ixi::Limiter::latency (sampleRate));   // the same with the limiter off
    model.recorder.prepare (sampleRate, samplesPerBlock);
    if (another && (recording.load() || model.recorder.rateChanged())) triggerAsyncUpdate();   // maybe not the message thread
}

void LaukiProcessor::releaseResources() {}

bool LaukiProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    return (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono())
        && (in.isDisabled() || in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
}

void LaukiProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    model.recorder.captureInput (buffer, getTotalNumInputChannels(), n);   // the input is never sent to the output
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);

    // MIDI → positioned events (sample-accurate); no memory allocation
    midiEvents.clear();
    for (const auto meta : midi)
    {
        if (midiEvents.size() == midiEvents.capacity()) break;
        const auto* d = meta.data;
        if (meta.numBytes < 1) continue;
        midiEvents.push_back ({ jlimit (0, n - 1, meta.samplePosition), d[0],
                                (uint8_t) (meta.numBytes > 1 ? d[1] : 0), (uint8_t) (meta.numBytes > 2 ? d[2] : 0) });
    }

    lauki::Params p;
    p.masterDb = pMaster->load (std::memory_order_relaxed);
    p.pitchMin = pPitchMin->load (std::memory_order_relaxed);
    p.pitchMax = std::max (pPitchMax->load (std::memory_order_relaxed), p.pitchMin + 1.0f);
    p.loopXfade = pXfade->load (std::memory_order_relaxed) >= 0.5f;
    p.pitchGrid = lauki::pitchGridFromIndex ((int) std::lround (pPitchGrid->load (std::memory_order_relaxed)));
    p.scale = lauki::clampScale ((int) std::lround (pScale->load (std::memory_order_relaxed)));

    float* L = buffer.getWritePointer (0);
    // getNumChannels() is max(inputs, outputs): with a stereo input and a mono output it is 2, so count the outputs
    float* R = getTotalNumOutputChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    if (R != nullptr)
        dsp.process (L, R, n, p, midiEvents.data(), (int) midiEvents.size());
    else
    {
        // mono output: mix L+R at half gain (buffer prepared in prepareToPlay)
        if (monoScratch.getNumSamples() < n) { buffer.clear(); return; }
        monoScratch.clear (0, n);
        float* sL = monoScratch.getWritePointer (0);
        float* sR = monoScratch.getWritePointer (1);
        dsp.process (sL, sR, n, p, midiEvents.data(), (int) midiEvents.size());
        for (int i = 0; i < n; ++i) L[i] = 0.5f * (sL[i] + sR[i]);
    }
    limiter.on.store (pLimiter->load (std::memory_order_relaxed) >= 0.5f, std::memory_order_relaxed);
    limiter.process (L, R, n);   // after Vol, before the meters, SAMPLING and Rec WAV
    dsp.meter (L, R, n);
    model.recorder.process (L, R, n);

    // a file goes on only at the rate of its header, or it would play at another pitch
    if (recording.load (std::memory_order_relaxed)
        && exactlyEqual (recordingRate.load (std::memory_order_relaxed), currentSampleRate.load (std::memory_order_relaxed)))
    {
        const SpinLock::ScopedTryLockType lock (writerLock);
        if (lock.isLocked() && threadedWriter != nullptr)
        {
            const float* chans[2] = { L, R != nullptr ? R : L };
            if (threadedWriter->write (chans, n)) recordedSamples.fetch_add (n, std::memory_order_relaxed);
        }
    }
    midi.clear();
}

// ---------------------------------------------------------------- recording
bool LaukiProcessor::startRecording (File& fileOut, String& error)
{
    stopRecording();
    auto dir = File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Lauki");
    if (! dir.createDirectory()) { error = "Cannot create " + dir.getFullPathName(); return false; }
    fileOut = dir.getChildFile ("lauki_" + Time::getCurrentTime().formatted ("%Y_%m_%d_%H_%M_%S") + ".wav")
                 .getNonexistentSibling();
    std::unique_ptr<OutputStream> stream = std::make_unique<FileOutputStream> (fileOut);
    if (static_cast<FileOutputStream*> (stream.get())->failedToOpen()) { error = "Cannot write " + fileOut.getFullPathName(); return false; }
    const double rate = currentSampleRate.load();
    WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions{}
                                                   .withSampleRate (rate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer == nullptr) { error = "Cannot create WAV writer"; return false; }
    auto tw = std::make_unique<AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread, 65536);
    {
        const SpinLock::ScopedLockType lock (writerLock);
        threadedWriter = std::move (tw);
    }
    recordedSamples = 0;
    recordFile = fileOut;
    recordingRate = rate;
    recording = true;
    return true;
}

int64 LaukiProcessor::stopRecording()
{
    recording = false;
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> old;
    {
        const SpinLock::ScopedLockType lock (writerLock);
        old = std::move (threadedWriter);
    }
    old.reset(); // flushes the buffer and closes the file
    return recordedSamples.load();
}

double LaukiProcessor::recordingSeconds() const
{
    return (double) recordedSamples.load() / recordingRate.load();
}

void LaukiProcessor::endRecordingsOfAnotherRate()
{
    model.stopRecorderIfRateChanged();
    if (! recording.load() || exactlyEqual (recordingRate.load(), currentSampleRate.load())) return;
    const bool any = stopRecording() > 0;
    if (! any) recordFile.deleteFile();
    model.notifyToast ("Rec WAV stopped: the sample rate changed." + (any ? " Saved: " + recordFile.getFileName() : String()), true);
}

// ---------------------------------------------------------------- state
// The model lives on the message thread. Hosts may save or restore the state from another thread
// (JUCE's LV2 wrapper on Linux has its own message thread, so the host thread is never it): then the
// message thread is held still while the model is read or written. Posting the work with callAsync,
// as at first, let it run at the same time as the next host call and corrupted the heap. Waiting for
// the lock without a limit can deadlock in hosts that block their message thread while they ask for
// the state (seen by Slicer with JUCE's VST3 host), so the lock gives up after 200 ms: getState then
// returns the cached state (refreshed every second and after every setState) and setState is applied
// just after on the message thread. Same pattern as Slicer (ixi-juce-guide, TimedMessageLock.h).
void LaukiProcessor::writeState (MemoryBlock& destData)
{
    ValueTree root ("LAUKISTATE");
    root.setProperty ("version", 1, nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (model.toValueTree(), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary (*xml, destData);
}

void LaukiProcessor::readState (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto root = ValueTree::fromXml (*xml);
    if (! root.hasType ("LAUKISTATE")) return;
    auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid()) apvts.replaceState (params);
    auto m = root.getChildWithName ("MODEL");
    if (m.isValid()) model.fromValueTree (m);
}

void LaukiProcessor::refreshStateCache()
{
    MemoryBlock mb;
    writeState (mb);
    const ScopedLock sl (stateCacheLock);
    stateCache = std::move (mb);
}

void LaukiProcessor::getStateInformation (MemoryBlock& destData)
{
    const auto mm = ixi::TimedMessageLock::ifNeeded();
    if (mm == nullptr || mm->isLocked())
    {
        {   // a setState still waiting for the message thread is the newest state
            const ScopedLock sl (stateCacheLock);
            if (hasPendingState) { destData = pendingState; return; }
        }
        writeState (destData);
        return;
    }
    const ScopedLock sl (stateCacheLock);
    destData = hasPendingState ? pendingState : stateCache;
}

void LaukiProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto mm = ixi::TimedMessageLock::ifNeeded();
    if (mm == nullptr || mm->isLocked())
    {
        uint32 mine;
        {   // pending while it is applied, here too: another thread that asks meanwhile must not get the old cache
            const ScopedLock sl (stateCacheLock);
            mine = ++stateCounter; pendingState.replaceAll (data, (size_t) sizeInBytes); hasPendingState = true;
        }
        readState (data, sizeInBytes);
        refreshStateCache();
        forgetPendingState (mine);
        return;
    }
    { const ScopedLock sl (stateCacheLock); ++stateCounter; pendingState.replaceAll (data, (size_t) sizeInBytes); hasPendingState = true; }
    triggerAsyncUpdate();
}

void LaukiProcessor::handleAsyncUpdate()
{
    endRecordingsOfAnotherRate();
    MemoryBlock mb;
    uint32 mine = 0;
    bool pending = false;
    {
        const ScopedLock sl (stateCacheLock);
        pending = hasPendingState;
        if (pending) { mb = pendingState; mine = stateCounter; }   // a copy: until the cache is new, getState needs it
    }
    if (pending) readState (mb.getData(), (int) mb.getSize());
    refreshStateCache();                                           // also asked for by a constructor off the message thread
    if (pending) forgetPendingState (mine);
}

void LaukiProcessor::forgetPendingState (uint32 applied)      // only after refreshStateCache()
{
    const ScopedLock sl (stateCacheLock);
    if (applied != stateCounter) return;                       // another state came meanwhile, with its own async update
    hasPendingState = false;
    pendingState.reset();
}

AudioProcessorEditor* LaukiProcessor::createEditor() { return new LaukiEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LaukiProcessor(); }
