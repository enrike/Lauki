// Lauki — host de prueba: carga los binarios VST3 y LV2 compilados y los ejercita como lo haria un DAW.
// Uso: lauki_host_tests <ruta/Lauki.vst3> <ruta/Lauki.lv2>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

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

// Estado minimo con un pad que apunta al WAV (mismo formato que getStateInformation del plugin)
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

// El host envuelve el blob del plugin (copyXmlToBinary: "VC2!"...) en base64 de JUCE ("tamano.datos"),
// dentro de XML (VST3) o de Turtle (LV2). Sustituye ese blob por otro, conservando lo que lo siga.
static String replaceBlobInText (const String& text, const MemoryBlock& newBlob)
{
    const int p = text.indexOf ("VMjLg");                 // "VC2!" en base64 de JUCE
    if (p < 0) return {};
    int a = p - 1;
    if (a < 0 || text[a] != '.') return {};
    while (a > 0 && CharacterFunctions::isDigit (text[a - 1])) --a;
    int b = p;
    static const String alpha (".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+");
    while (b < text.length() && alpha.containsChar (text[b])) ++b;
    MemoryBlock old;
    if (! old.fromBase64Encoding (text.substring (a, b))) return {};
    const auto* d = static_cast<const uint8*> (old.getData());
    const size_t oldLen = 8 + (size_t) ByteOrder::littleEndianInt (d + 4);
    MemoryBlock repl (newBlob);
    if (old.getSize() > oldLen) repl.append (d + oldLen, old.getSize() - oldLen);   // datos privados del wrapper
    return text.substring (0, a) + repl.toBase64Encoding() + text.substring (b);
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
        check (types.size() == 1, "el binario contiene un plugin");
        if (types.isEmpty()) { next(); return; }
        const auto& d = *types[0];
        check (d.name == "Lauki" && d.isInstrument, "nombre '" + d.name + "', instrumento (" + d.pluginFormatName + ")");
        String err;
        inst = formats.createPluginInstance (d, 48000, 512, err);
        check (inst != nullptr, "instancia creada " + err);
        if (inst == nullptr) { next(); return; }
        startTimer (20);
    }

    void timerCallback() override
    {
        switch (step)
        {
            case 0:
            {
                check (inst->acceptsMidi(), "acepta MIDI");
                check (inst->getTotalNumOutputChannels() == 2, "salida estereo");
                check (inst->getParameters().size() >= 4, String (inst->getParameters().size()) + " parametros expuestos");
                bool finite = true;
                for (double sr : { 44100.0, 96000.0, 48000.0 })
                    for (int bs : { 64, 1023, 512 })
                    {
                        inst->releaseResources();   // como un DAW al cambiar la configuracion
                        inst->setRateAndBufferSizeDetails (sr, bs);
                        inst->prepareToPlay (sr, bs);
                        run (8, bs, nullptr, &finite);
                    }
                check (finite, "silencio sin NaN a 44.1/96/48 kHz y bloques 64/1023/512");
                // parametros por el host
                for (auto* p : inst->getParameters()) { p->setValueNotifyingHost (1.0f); p->setValueNotifyingHost (p->getDefaultValue()); }
                MemoryBlock hosted;
                inst->getStateInformation (hosted);
                MemoryBlock st = injectState (hosted, makeState (tone));
                check (st.getSize() > 0, "estado envuelto por el host localizado (" + inst->getPluginDescription().pluginFormatName + ")");
                inst->setStateInformation (st.getData(), (int) st.getSize());
                ++step; return;
            }
            case 1:
            {
                // los samples se cargan en segundo plano: probar hasta que suene
                MidiBuffer m; m.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 3);
                const float r = run (6, 512, &m);
                if (r < 0.01f && ++waited < 150) { MidiBuffer off; off.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0); run (8, 512, &off); return; }
                waited = 0;
                check (r > 0.01f, "estado con sample por ruta -> MIDI nota 36 suena (rms " + String (r, 3) + ")");
                MidiBuffer off; off.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0);
                run (20, 512, &off);
                check (run (10, 512) < 1.0e-4f, "CC123 -> silencio");
                MemoryBlock saved;
                inst->getStateInformation (saved);
                check (saved.getSize() > 100, "getStateInformation devuelve " + String ((int) saved.getSize()) + " bytes");
                inst->setStateInformation (saved.getData(), (int) saved.getSize());
                ++step; return;
            }
            case 2:
            {
                // Editor en una ventana real
                auto* ed = inst->createEditorIfNeeded();
                check (ed != nullptr, "editor creado");
                if (ed != nullptr)
                {
                    window = std::make_unique<DocumentWindow> ("host", Colours::black, 0);
                    window->setContentNonOwned (ed, true);
                    window->setVisible (true);
                    check (ed->getWidth() >= 760 && ed->getHeight() >= 480, "tamano del editor " + String (ed->getWidth()) + "x" + String (ed->getHeight()));
                }
                ++step; return;
            }
            case 3:
            {
                if (++waited < 25) { run (1, 512); return; }  // ~0.5 s con el editor abierto y audio
                waited = 0;
                if (window != nullptr)
                {
                    auto* ed = dynamic_cast<AudioProcessorEditor*> (window->getContentComponent());
                    window->clearContentComponent();
                    window.reset();
                    delete ed;
                }
                check (true, "editor cerrado");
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
            std::cout << (failures == 0 ? String ("TODO OK") : String (failures) + " FALLOS").toStdString() << std::endl;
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
