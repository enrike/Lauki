// Lauki — prueba de integracion del plugin (Processor + Model + Editor) sin dispositivo de audio.
// Es una app JUCE con bucle de mensajes real: los pasos avanzan con un Timer.
// Uso: lauki_plugin_tests [carpeta_para_capturas]
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << what.toStdString() << std::endl;
    if (! ok) ++failures;
}

static File writeSine (const File& dir, const String& name, double sr, double secs, float freq)
{
    auto f = dir.getChildFile (name);
    f.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (f);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (16));
    const int n = (int) (sr * secs);
    AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = 0.5f * std::sin (2.0f * MathConstants<float>::pi * freq * (float) i / (float) sr);
        b.setSample (0, i, v); b.setSample (1, i, v);
    }
    w->writeFromAudioSampleBuffer (b, 0, n);
    return f;
}

struct Runner : private Timer
{
    File dir, shots;
    std::unique_ptr<LaukiProcessor> proc, proc2;
    std::unique_ptr<AudioProcessorEditor> editor;
    AudioBuffer<float> buf { 2, 512 };
    MidiBuffer midi;
    int step = 0, waited = 0;
    File wavA, wavB, rec;
    MemoryBlock state;
    std::function<void()> onDone;

    float render (int blocks, LaukiProcessor& p)
    {
        double sum = 0; int n = 0;
        for (int b = 0; b < blocks; ++b)
        {
            p.processBlock (buf, midi);
            midi.clear();
            for (int i = 0; i < buf.getNumSamples(); ++i) { sum += buf.getSample (0, i) * buf.getSample (0, i); ++n; }
        }
        return (float) std::sqrt (sum / std::max (1, n));
    }

    void start()
    {
        dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("lauki_plugin_tests");
        dir.createDirectory();
        wavA = writeSine (dir, "toneA.wav", 44100, 1.0, 440);
        wavB = writeSine (dir, "toneB.wav", 48000, 0.5, 660);
        proc = std::make_unique<LaukiProcessor>();
        proc->prepareToPlay (48000, 512);
        check (proc->model.pads.size() > 100, "rejilla inicial: " + String ((int) proc->model.pads.size()) + " pads");
        editor.reset (proc->createEditor());
        editor->setSize (1200, 760);
        proc->model.importAudioFiles ({ wavA });
        startTimer (20);
    }

    bool waitFor (bool cond, const String& what)
    {
        if (cond) { waited = 0; return true; }
        if (++waited > 250) { check (false, "timeout: " + what); waited = 0; return true; }
        return false;
    }

    void snapshot (const String& name)
    {
        if (shots == File()) return;
        auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        FileOutputStream os (shots.getChildFile (name));
        os.setPosition (0); os.truncate();
        PNGImageFormat().writeImageToStream (img, os);
    }

    void timerCallback() override
    {
        auto& m = proc->model;
        switch (step)
        {
            case 0:
                if (! waitFor (m.library.size() == 1, "carga del WAV")) return;
                check (m.library.size() == 1, "WAV importado en la libreria");
                check (m.pads.front().sampleId == m.library.front()->id, "un fichero -> asignado al pad seleccionado");
                check (m.isPadLooping (m.pads.front().id), "y empieza a sonar en loop");
                check (render (20, *proc) > 0.05f, "processBlock produce audio del loop");
                ++step; return;
            case 1:
                render (4, *proc);  // deja que el modelo lea el estado del DSP
                if (! waitFor (m.getLoopPhase (m.pads.front().id) > 0, "fase del loop")) return;
                check (m.getLoopPhase (m.pads.front().id) > 0, "la UI recibe la fase del loop (" + String (m.getLoopPhase (m.pads.front().id), 3) + ")");
                // un segundo pad en loop + uno one-shot, para la captura
                m.selectPad (m.pads[25].id);
                m.assignSampleToTargets (m.library.front()->id);
                m.pads[40].sampleId = m.library.front()->id;
                m.pads[40].loop = false;
                m.padsChanged ({ m.pads[40].id });
                m.triggerPadAction (m.pads[40].id);
                render (30, *proc);
                ++step; return;
            case 2:
                render (2, *proc);
                if (++waited < 10) return;   // ~200 ms: anima y refresca
                waited = 0;
                snapshot ("editor_playing.png");
                {
                    // coste de un repintado COMPLETO del editor con loops sonando (peor caso: normalmente solo se repintan los pads que cambian)
                    for (int i = 2; i < 12; ++i) { m.selectPad (m.pads[(size_t) i * 7].id); m.assignSampleToTargets (m.library.front()->id); }
                    render (10, *proc);
                    const double t0 = Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 20; ++i) { render (1, *proc); editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f); }
                    const double ms = (Time::getMillisecondCounterHiRes() - t0) / 20.0;
                    std::cout << "  info repintado completo 1200x760 con " << m.loops().size() << " loops: " << String (ms, 2).toStdString()
                              << " ms/frame (a 15 fps = " << String (ms * 15.0 / 10.0, 1).toStdString() << " % de un nucleo)" << std::endl;
                }
                m.stopAll();
                render (20, *proc);
                check (render (10, *proc) < 1.0e-4f, "Stop All silencia (release)");
                ++step; return;
            case 3:
            {
                // MIDI: nota 36 = pad 1
                midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 100);
                const float r = render (10, *proc);
                check (r > 0.05f, "MIDI nota 36 dispara el pad 1");
                midi.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0);
                render (20, *proc);
                check (render (10, *proc) < 1.0e-4f, "MIDI CC123 = Stop All");
                ++step; return;
            }
            case 4:
            {
                // parametros: master a -inf -> silencio
                m.triggerPadAction (m.pads.front().id);
                render (10, *proc);
                auto* mv = proc->apvts.getParameter ("masterVolume");
                mv->setValueNotifyingHost (0.0f);
                render (20, *proc);
                check (render (10, *proc) < 1.0e-3f, "masterVolume -60 dB -> silencio");
                mv->setValueNotifyingHost (mv->getDefaultValue());
                check (render (20, *proc) > 0.05f, "masterVolume vuelve a 0 dB");
                // grabacion
                String err;
                check (proc->startRecording (rec, err), "Rec WAV empieza " + err);
                for (int b = 0; b < 94; ++b) { render (1, *proc); Thread::sleep (2); }  // ~1 s, sin desbordar el FIFO
                proc->stopRecording();
                AudioFormatManager fm; fm.registerBasicFormats();
                std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (rec));
                check (rd != nullptr && rd->numChannels == 2 && rd->bitsPerSample == 24
                           && std::abs ((int) rd->lengthInSamples - 94 * 512) < 2,
                       "grabacion WAV 24 bit estereo de " + String (rd ? (int) rd->lengthInSamples : 0) + " muestras");
                rd.reset();
                rec.deleteFile();
                // estado del host
                m.pads[3].volumeDb = -7.5f; m.pads[3].reverse = true; m.pads[3].trimStart = 0.25f;
                m.padsChanged ({ m.pads[3].id });
                proc->getStateInformation (state);
                proc2 = std::make_unique<LaukiProcessor>();
                proc2->prepareToPlay (44100, 256);
                proc2->setStateInformation (state.getData(), (int) state.getSize());
                ++step; return;
            }
            case 5:
            {
                auto& m2 = proc2->model;
                if (! waitFor (m2.library.size() == 1 && m2.pads.front().sampleId > 0, "recarga de samples desde el estado")) return;
                check (m2.pads.size() == m.pads.size(), "estado: mismo numero de pads");
                check (std::abs (m2.pads[3].volumeDb + 7.5f) < 0.01f && m2.pads[3].reverse && std::abs (m2.pads[3].trimStart - 0.25f) < 1e-3f,
                       "estado: campos del pad restaurados");
                check (m2.library.size() == 1 && m2.pads.front().sampleId == m2.library.front()->id, "estado: sample recargado desde su ruta y re-enlazado");
                // sesion JSON (formato del HTML) ida y vuelta
                const String json = JSON::toString (m.toSessionJson());
                String err;
                m2.removePads ({ m2.pads[0].id, m2.pads[1].id });
                check (m2.applySessionJson (JSON::parse (json), err), "sesion JSON aplicada " + err);
                check (m2.pads.size() == m.pads.size() && std::abs (m2.pads[3].volumeDb + 7.5f) < 0.01f, "sesion JSON: pads iguales");
                // anadir / clonar / borrar
                const size_t n0 = m.pads.size();
                m.addNewPad();
                m.clonePad (m.pads.back().id, 0.05f);
                check (m.pads.size() == n0 + 2, "New Pad + Clone");
                m.setSelection ({ m.pads.back().id, m.pads[m.pads.size() - 2].id }, m.pads.back().id);
                m.deleteSelectedPads();
                check (m.pads.size() == n0, "Kill de los pads seleccionados");
                // varios ficheros -> pads vacios en orden
                m.importAudioFiles ({ wavB, wavA });
                ++step; return;
            }
            case 6:
            {
                if (! waitFor (m.library.size() == 3, "importacion multiple")) return;
                int assigned = 0;
                for (auto& p : m.pads) if (p.sampleId > 0) ++assigned;
                check (assigned >= 4, "importacion multiple asigna a pads vacios (" + String (assigned) + " con sample)");
                m.deleteAllSamples();
                render (8, *proc);
                ++step; return;
            }
            case 7:
                render (2, *proc);
                if (! waitFor (m.library.empty(), "borrado")) return;
                check (render (10, *proc) < 1.0e-4f, "delete all samples: silencio y sin fallos");
                snapshot ("editor_empty.png");
                editor.reset();
                proc2.reset();
                proc.reset();
                stopTimer();
                if (onDone) onDone();
                return;
            default: return;
        }
    }
};

class TestApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "lauki_plugin_tests"; }
    const String getApplicationVersion() override { return "1"; }
    void initialise (const String& cmd) override
    {
        runner.shots = cmd.trim().isNotEmpty() ? File (cmd.trim().unquoted()) : File();
        if (runner.shots != File()) runner.shots.createDirectory();
        runner.onDone = [this]
        {
            std::cout << (failures == 0 ? String ("TODO OK") : String (failures) + " FALLOS").toStdString() << std::endl;
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
        };
        std::cout << "Lauki plugin tests" << std::endl;
        runner.start();
    }
    void shutdown() override {}
private:
    Runner runner;
};

START_JUCE_APPLICATION (TestApp)
