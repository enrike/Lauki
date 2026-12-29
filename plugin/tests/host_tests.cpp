// Lauki — test host: loads the built VST3 and LV2 binaries and exercises them like a DAW would.
// Usage: lauki_host_tests <path/Lauki.vst3> <path/Lauki.lv2>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cctype>
#include <string>

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << what.toStdString() << std::endl;
    if (! ok) ++failures;
}

static File makeTone (const File& dir)
{
    auto f = dir.getChildFile ("host_tone.wav");
    f.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (f);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (1).withBitsPerSample (16));
    AudioBuffer<float> b (1, 22050);
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * std::sin (0.0627f * (float) i));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

// Minimal state with one pad pointing at the WAV (same format as the plugin's getStateInformation)
static MemoryBlock makeState (const File& wavFile)
{
    auto session = std::make_unique<DynamicObject>();
    session->setProperty ("app", "Lauki");
    session->setProperty ("version", 2);
    auto pad = std::make_unique<DynamicObject>();
    pad->setProperty ("name", "Tone");
    auto s = std::make_unique<DynamicObject>();
    s->setProperty ("name", "host_tone");
    s->setProperty ("duration", 0.5);
    s->setProperty ("path", wavFile.getFullPathName());
    pad->setProperty ("sample", var (s.release()));
    pad->setProperty ("normX", 0.0); pad->setProperty ("normY", 0.0);
    pad->setProperty ("loop", true);
    Array<var> pads; pads.add (var (pad.release()));
    session->setProperty ("pads", pads);
    ValueTree root ("LAUKISTATE");
    ValueTree model ("MODEL");
    model.setProperty ("session", JSON::toString (var (session.release())), nullptr);
    root.appendChild (model, nullptr);
    MemoryBlock mb;
    AudioProcessor::copyXmlToBinary (*root.createXml(), mb);
    return mb;
}

// The host wraps the plugin blob (copyXmlToBinary: "VC2!"...) in JUCE base64 ("size.data"),
// inside XML (VST3) or Turtle (LV2). Replaces that blob with another one, keeping whatever follows it.
static String replaceBlobInText (const String& juceText, const MemoryBlock& newBlob)
{
    // std::string: juce::String is UTF-8, so operator[] and length() walk from the start (O(n²) on big states)
    const std::string text = juceText.toStdString();
    const size_t p = text.find ("VMjLg");                 // "VC2!" in JUCE base64
    if (p == std::string::npos || p == 0 || text[p - 1] != '.') return {};
    size_t a = p - 1;
    while (a > 0 && std::isdigit ((unsigned char) text[a - 1])) --a;
    const size_t b = text.find_first_not_of (".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+", p);
    const size_t end = b == std::string::npos ? text.size() : b;
    MemoryBlock old;
    if (! old.fromBase64Encoding (String (text.substr (a, end - a)))) return {};
    const auto* d = static_cast<const uint8*> (old.getData());
    const size_t oldLen = 8 + (size_t) ByteOrder::littleEndianInt (d + 4);
    MemoryBlock repl (newBlob);
    if (old.getSize() > oldLen) repl.append (d + oldLen, old.getSize() - oldLen);   // the wrapper's private data
    return String (text.substr (0, a)) + repl.toBase64Encoding() + String (text.substr (end));
}

static MemoryBlock injectState (const MemoryBlock& hosted, const MemoryBlock& newBlob)
{
    if (auto xml = AudioProcessor::getXmlFromBinary (hosted.getData(), (int) hosted.getSize()))
    {
        for (auto* e : xml->getChildIterator())
        {
            const String r = replaceBlobInText (e->getAllSubText(), newBlob);
            if (r.isEmpty()) continue;
            e->deleteAllTextElements();
            e->addTextElement (r);
            MemoryBlock out;
            AudioProcessor::copyXmlToBinary (*xml, out);
            return out;
        }
        return {};
    }
    const String r = replaceBlobInText (hosted.toString(), newBlob);
    if (r.isEmpty()) return {};
    MemoryBlock out (r.toRawUTF8(), r.getNumBytesAsUTF8());
    return out;
}

struct Runner : private Timer
{
    AudioPluginFormatManager formats;
    StringArray paths;
    int current = -1, step = 0, waited = 0;
    std::unique_ptr<AudioPluginInstance> inst;
    std::unique_ptr<DocumentWindow> window;
    File tone;
    std::function<void()> onDone;

    float run (int blocks, int bs, MidiBuffer* first = nullptr, bool* finite = nullptr)
    {
        AudioBuffer<float> buf (std::max (2, inst->getTotalNumOutputChannels()), bs);
        double sum = 0; int n = 0;
        for (int b = 0; b < blocks; ++b)
        {
            MidiBuffer midi;
            if (b == 0 && first != nullptr) midi = *first;
            buf.clear();
            inst->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bs; ++i)
                {
                    const float v = buf.getSample (ch, i);
                    if (finite != nullptr && ! std::isfinite (v)) *finite = false;
                    sum += v * v; ++n;
                }
        }
        return (float) std::sqrt (sum / std::max (1, n));
    }

    void start()
    {
        addDefaultFormatsToManager (formats);
        tone = makeTone (File::getSpecialLocation (File::tempDirectory));
        next();
    }

    void next()
    {
        inst.reset();
        if (++current >= paths.size()) { stopTimer(); if (onDone) onDone(); return; }
        step = 0;
        std::cout << "== " << paths[current].toStdString() << std::endl;
        OwnedArray<PluginDescription> types;
        for (auto* f : formats.getFormats())
        {
            if (! f->fileMightContainThisPluginType (paths[current])) continue;
            f->findAllTypesForFile (types, paths[current]);
            if (! types.isEmpty()) break;
        }
        check (types.size() == 1, "the binary contains one plugin");
        if (types.isEmpty()) { next(); return; }
        const auto& d = *types[0];
        // JUCE's LV2 host only infers the plugin class when the LV2 core spec is installed (not on
        // Windows/macOS runners), so for LV2 the bundle's own declaration also counts.
        const bool instrument = d.isInstrument
            || (d.pluginFormatName == "LV2"
                && File (paths[current]).getChildFile ("dsp.ttl").loadFileAsString().contains ("InstrumentPlugin"));
        check (d.name == "Lauki" && instrument, "name '" + d.name + "', instrument (" + d.pluginFormatName + ")");
        String err;
        inst = formats.createPluginInstance (d, 48000, 512, err);
        check (inst != nullptr, "instance created " + err);
        if (inst == nullptr) { next(); return; }
        startTimer (20);
    }

    void timerCallback() override
    {
        switch (step)
        {
            case 0:
            {
                check (inst->acceptsMidi(), "accepts MIDI");
                check (inst->getTotalNumOutputChannels() == 2, "stereo output");
                {
                    // SAMPLING card: an optional stereo input that the host can enable; it is never heard
                    auto layout = inst->getBusesLayout();
                    const bool hasIn = inst->getBusCount (true) == 1 && layout.getMainInputChannelSet().isDisabled();
                    check (hasIn, "optional audio input, disabled by default");
                    auto withIn = layout;
                    if (hasIn) withIn.inputBuses.getReference (0) = AudioChannelSet::stereo();
                    const bool enabled = hasIn && inst->setBusesLayout (withIn) && inst->getTotalNumInputChannels() == 2;
                    check (enabled, "the host can enable the stereo input");
                    if (enabled)
                    {
                        inst->prepareToPlay (48000, 256);
                        AudioBuffer<float> b (2, 256);
                        float leak = 0;
                        for (int k = 0; k < 8; ++k)
                        {
                            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) b.setSample (ch, i, 0.5f);
                            MidiBuffer mb;
                            inst->processBlock (b, mb);
                            leak = std::max (leak, b.getMagnitude (0, 256));
                        }
                        check (leak < 1.0e-6f, "the input does not reach the output");
                        inst->releaseResources();
                        inst->setBusesLayout (layout);
                    }
                }
                check (inst->getParameters().size() >= 4, String (inst->getParameters().size()) + " parameters exposed");
                bool finite = true;
                for (double sr : { 44100.0, 96000.0, 48000.0 })
                    for (int bs : { 64, 1023, 512 })
                    {
                        inst->releaseResources();   // like a DAW changing the configuration
                        inst->setRateAndBufferSizeDetails (sr, bs);
                        inst->prepareToPlay (sr, bs);
                        run (8, bs, nullptr, &finite);
                    }
                check (finite, "silence without NaN at 44.1/96/48 kHz and blocks 64/1023/512");
                check (inst->getLatencySamples() == 143, "latency told to the host: the limiter's 3 ms (" + String (inst->getLatencySamples()) + " samples)");
                // parameters through the host
                for (auto* p : inst->getParameters()) { p->setValueNotifyingHost (1.0f); p->setValueNotifyingHost (p->getDefaultValue()); }
                MemoryBlock hosted;
                inst->getStateInformation (hosted);
                MemoryBlock st = injectState (hosted, makeState (tone));
                check (st.getSize() > 0, "host-wrapped state located (" + inst->getPluginDescription().pluginFormatName + ")");
                inst->setStateInformation (st.getData(), (int) st.getSize());
                ++step; return;
            }
            case 1:
            {
                // samples load in the background: retry until it sounds
                MidiBuffer m; m.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 3);
                const float r = run (6, 512, &m);
                if (r < 0.01f && ++waited < 150) { MidiBuffer off; off.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0); run (8, 512, &off); return; }
                waited = 0;
                check (r > 0.01f, "state with a sample by path -> MIDI note 36 sounds (rms " + String (r, 3) + ")");
                MidiBuffer off; off.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0);
                run (20, 512, &off);
                check (run (10, 512) < 1.0e-4f, "CC123 -> silence");
                MemoryBlock saved;
                inst->getStateInformation (saved);
                check (saved.getSize() > 100, "getStateInformation returns " + String ((int) saved.getSize()) + " bytes");
                inst->setStateInformation (saved.getData(), (int) saved.getSize());
                ++step; return;
            }
            case 2:
            {
                // Editor in a real window
                auto* ed = inst->createEditorIfNeeded();
                check (ed != nullptr, "editor created");
                if (ed != nullptr)
                {
                    window = std::make_unique<DocumentWindow> ("host", Colours::black, 0);
                    window->setContentNonOwned (ed, true);
                    window->setVisible (true);
                    check (ed->getWidth() >= 760 && ed->getHeight() >= 480, "editor size " + String (ed->getWidth()) + "x" + String (ed->getHeight()));
                }
                ++step; return;
            }
            case 3:
            {
                if (++waited < 25) { run (1, 512); return; }  // ~0.5 s with the editor open and audio
                waited = 0;
                if (window != nullptr)
                {
                    auto* ed = dynamic_cast<AudioProcessorEditor*> (window->getContentComponent());
                    window->clearContentComponent();
                    window.reset();
                    delete ed;
                }
                check (true, "editor closed");
                inst->releaseResources();
                stopTimer();
                next();
                return;
            }
            default: return;
        }
    }
};

class HostApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "lauki_host_tests"; }
    const String getApplicationVersion() override { return "1"; }
    void initialise (const String&) override
    {
        runner.paths = getCommandLineParameterArray();
        runner.onDone = [this]
        {
            std::cout << (failures == 0 ? String ("ALL OK") : String (failures) + " FAILURES").toStdString() << std::endl;
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
        };
        runner.start();
    }
    void shutdown() override {}
private:
    Runner runner;
};

START_JUCE_APPLICATION (HostApp)
