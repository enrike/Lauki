// Lauki — plugin integration test (Processor + Model + Editor) without an audio device.
// A JUCE app with a real message loop: the steps advance on a Timer.
// Usage: lauki_plugin_tests [screenshot_folder]
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/ixi/ui/ReselectComboBox.h"
#include "../Source/ui/ConfirmButton.h"
#include <thread>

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

static int sessIdx (lauki::Model& m, const String& key)   // index in the Session menu (sorted by name, presets first)
{
    int i = 0;
    for (auto& [k, e] : m.sessionStore.sessions) { if (k == key) return i; ++i; }
    return -1;
}

template <typename T> static T* findComp (Component& c)   // the first component of a type, in depth
{
    if (auto* x = dynamic_cast<T*> (&c)) return x;
    for (auto* ch : c.getChildren()) if (auto* r = findComp<T> (*ch)) return r;
    return nullptr;
}

template <typename T> static std::vector<T*> findAll (Component& c)
{
    std::vector<T*> out;
    if (auto* x = dynamic_cast<T*> (&c)) out.push_back (x);
    for (auto* ch : c.getChildren()) for (auto* r : findAll<T> (*ch)) out.push_back (r);
    return out;
}

static void writeFloat (const File& f, const std::function<float (int)>& at)   // 1 s, mono, 48 kHz, 32-bit float
{
    f.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (f);
    auto w = WavAudioFormat().createWriterFor (os, AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (32)
                                                       .withSampleFormat (AudioFormatWriterOptions::SampleFormat::floatingPoint));
    AudioBuffer<float> b (1, 48000);
    for (int i = 0; i < 48000; ++i) b.setSample (0, i, at (i));
    w->writeFromAudioSampleBuffer (b, 0, 48000);
}

struct Runner : private Timer
{
    File dir, shots;
    std::unique_ptr<LaukiProcessor> proc, proc2;
    std::unique_ptr<AudioProcessorEditor> editor;
    AudioBuffer<float> buf { 2, 512 };
    MidiBuffer midi;
    int step = 0, waited = 0, gridTicks = 0;
    File wavA, wavB, rec, recDir;
    MemoryBlock state;
    std::function<void()> onDone;
    File sessDir, sessFile, longWav, imageFile, rateFile;
    int libBefore = 0, dropPad = -1, loopPad = -1, rounds = 0;
    Array<float> levels;
    struct ToastCatcher : lauki::Model::Listener { String last; bool error = false; void toast (const String& t, bool e) override { last = t; error = e; } } toasts;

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

    // input in the buffer (a 220 Hz sine, both channels) then processBlock, as a host with an audio input does
    void renderInput (int blocks, float amp)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < buf.getNumSamples(); ++i, ++inPhase)
            {
                const float v = amp * std::sin (2.0f * MathConstants<float>::pi * 220.0f * (float) inPhase / 48000.0f);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            proc->processBlock (buf, midi);
            midi.clear();
        }
    }
    int64 inPhase = 0;

    void start()
    {
        dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("lauki_plugin_tests");
        dir.createDirectory();
        wavA = writeSine (dir, "toneA.wav", 44100, 1.0, 440);
        wavB = writeSine (dir, "toneB.wav", 48000, 0.5, 660);
        proc = std::make_unique<LaukiProcessor>();
        proc->prepareToPlay (48000, 512);
        {   // the first start: the sound inside the app, on every pad, and nothing sounding
            auto& m = proc->model;
            check (m.library.size() == 1 && m.library.front()->name == "brickslow" && m.library.front()->duration > 0.5, "first start: a sound in the library");
            bool all = ! m.pads.empty();
            for (auto& p : m.pads) all &= p.sampleId == m.library.front()->id;
            const float before = render (20, *proc);
            m.triggerPadAction (m.pads.front().id);
            const float after = render (40, *proc);
            check (all && before == 0.0f && after > 0.02f && after < 0.3f, "first start: silent, and a click on any pad sounds, at a moderate level (" + String (after, 3) + ")");
            m.stopAll(); render (10, *proc);
            m.togglePlay();
            check (render (40, *proc) > 0.02f, "first start: Play sounds too");
            m.stopAll(); render (10, *proc);

            // kept as built in, with no file
            const auto js = m.toSessionJson();
            const auto path = js["samples"][0]["path"].toString();
            check (path == "builtin:brickslow" && js["pads"][0]["sample"]["path"].toString() == path, "a session writes it as built in: " + path);
            check (! File::isAbsolutePath (path) && ! File::isAbsolutePath ("builtin:Some later sound"), "an older version does not take its path for a file");
            MemoryBlock withIt; proc->getStateInformation (withIt);
            struct T : lauki::Model::Listener { String last; void toast (const String& t, bool) override { last = t; } } t;
            {
                auto pOwn = std::make_unique<LaukiProcessor>(); auto& p = *pOwn; p.setStateInformation (withIt.getData(), (int) withIt.getSize());
                check (p.model.library.size() == 1 && p.model.pads[5].sampleId == p.model.library.front()->id && ! p.model.pads[5].pending, "a state with it finds it in the app");
                p.model.addListener (&t);
                p.model.deleteAllSamples();
                MemoryBlock without; p.getStateInformation (without);
                auto qOwn = std::make_unique<LaukiProcessor>(); auto& q = *qOwn; q.model.addListener (&t); t.last.clear(); q.setStateInformation (without.getData(), (int) without.getSize());
                check (q.model.library.empty() && q.model.pads[5].sampleId == 0 && ! t.last.contains ("Deleted"), "deleted: it does not come back at the next start");
                String err;
                check (q.model.applySessionJson (js, err) && q.model.library.size() == 1 && q.model.pads[5].sampleId > 0 && ! t.last.contains ("issing"), "...only with a session that uses it: " + t.last);
                // one that this version does not have: missing, and it says so
                auto later = JSON::parse (JSON::toString (js).replace ("brickslow", "Some later sound"));
                q.model.deleteAllSamples();
                check (q.model.applySessionJson (later, err) && q.model.library.empty() && q.model.pads[5].pending && t.last.contains ("Some later sound"), "a sound of another version is a missing sample, by name: " + t.last);
                q.model.removeListener (&t); p.model.removeListener (&t);
            }
            m.deleteAllSamples();   // the tests from here start with an empty library
        }
        check (proc->model.pads.size() > 100, "initial grid: " + String ((int) proc->model.pads.size()) + " pads");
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
                if (! waitFor (m.library.size() == 1, "WAV load")) return;
                check (m.library.size() == 1, "WAV imported into the library");
                check (m.pads.front().sampleId == m.library.front()->id, "one file -> assigned to the selected pad");
                check (m.isPadLooping (m.pads.front().id), "and starts looping");
                {
                    // a loop start flashes the pad (flash + expanding ring in the arena), like a one-shot
                    struct FlashCount : lauki::Model::Listener { int n = 0; void padFlash (int) override { ++n; } } fc;
                    m.addListener (&fc);
                    const int id = m.pads.front().id;
                    m.triggerPadAction (id);   // stops the loop: no flash
                    const int afterStop = fc.n;
                    m.triggerPadAction (id);   // starts it again
                    m.removeListener (&fc);
                    check (afterStop == 0 && fc.n == 1 && m.isPadLooping (id), "a loop start flashes the pad, a stop does not");
                }
                check (render (20, *proc) > 0.05f, "processBlock produces the loop audio");
                ++step; return;
            case 1:
                render (4, *proc);  // let the model read the DSP status
                if (! waitFor (m.getLoopPhase (m.pads.front().id) > 0, "loop phase")) return;
                check (m.getLoopPhase (m.pads.front().id) > 0, "the UI receives the loop phase (" + String (m.getLoopPhase (m.pads.front().id), 3) + ")");
                // a second looping pad + a one-shot, for the screenshot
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
                if (++waited < 10) return;   // ~200 ms: animate and refresh
                waited = 0;
                snapshot ("editor_playing.png");
                {
                    // cost of a FULL editor repaint with loops sounding (worst case: normally only changed pads are repainted)
                    for (int i = 2; i < 12; ++i) { m.selectPad (m.pads[(size_t) i * 7].id); m.assignSampleToTargets (m.library.front()->id); }
                    render (10, *proc);
                    const double t0 = Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 20; ++i) { render (1, *proc); editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f); }
                    const double ms = (Time::getMillisecondCounterHiRes() - t0) / 20.0;
                    std::cout << "  info full repaint 1200x760 with " << m.loops().size() << " loops: " << String (ms, 2).toStdString()
                              << " ms/frame (at 15 fps = " << String (ms * 15.0 / 10.0, 1).toStdString() << " % of a core)" << std::endl;
                }
                m.stopAll();
                render (20, *proc);
                check (render (10, *proc) < 1.0e-4f, "Stop All silences (release)");
                ++step; return;
            case 3:
            {
                // MIDI: note 36 = pad 1
                midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 100);
                const float r = render (10, *proc);
                check (r > 0.05f, "MIDI note 36 triggers pad 1");
                midi.addEvent (MidiMessage::controllerEvent (1, 123, 0), 0);
                render (20, *proc);
                check (render (10, *proc) < 1.0e-4f, "MIDI CC123 = Stop All");
                ++step; return;
            }
            case 4:
            {
                // parameters: master at -inf -> silence
                m.triggerPadAction (m.pads.front().id);
                render (10, *proc);
                auto* mv = proc->apvts.getParameter ("masterVolume");
                mv->setValueNotifyingHost (0.0f);
                render (20, *proc);
                check (render (10, *proc) < 1.0e-3f, "masterVolume -60 dB -> silence");
                mv->setValueNotifyingHost (mv->getDefaultValue());
                check (render (20, *proc) > 0.05f, "masterVolume back to 0 dB");
                // recording
                String err;
                check (proc->startRecording (rec, err), "Rec WAV starts " + err);
                for (int b = 0; b < 94; ++b) { render (1, *proc); Thread::sleep (2); }  // ~1 s, without overflowing the FIFO
                check (proc->stopRecording() == 94 * 512, "Rec WAV counts the frames written");
                {
                    File empty; String e2;
                    proc->startRecording (empty, e2);
                    check (proc->stopRecording() == 0, "Rec WAV with no audio block reports nothing recorded");
                    empty.deleteFile();
                }
                AudioFormatManager fm; fm.registerBasicFormats();
                std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (rec));
                check (rd != nullptr && rd->numChannels == 2 && rd->bitsPerSample == 24
                           && std::abs ((int) rd->lengthInSamples - 94 * 512) < 2,
                       "24-bit stereo WAV recording of " + String (rd ? (int) rd->lengthInSamples : 0) + " samples");
                rd.reset();
                rec.deleteFile();
                // host state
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
                if (! waitFor (m2.library.size() == 1 && m2.pads.front().sampleId > 0, "sample reload from the state")) return;
                check (m2.pads.size() == m.pads.size(), "state: same number of pads");
                check (std::abs (m2.pads[3].volumeDb + 7.5f) < 0.01f && m2.pads[3].reverse && std::abs (m2.pads[3].trimStart - 0.25f) < 1e-3f,
                       "state: pad fields restored");
                check (m2.library.size() == 1 && m2.pads.front().sampleId == m2.library.front()->id, "state: sample reloaded from its path and relinked");
                // JSON session (HTML format) round trip
                const String json = JSON::toString (m.toSessionJson());
                String err;
                m2.removePads ({ m2.pads[0].id, m2.pads[1].id });
                check (m2.applySessionJson (JSON::parse (json), err), "JSON session applied " + err);
                check (m2.pads.size() == m.pads.size() && std::abs (m2.pads[3].volumeDb + 7.5f) < 0.01f, "JSON session: same pads");
                // add / clone / delete
                const size_t n0 = m.pads.size();
                m.addNewPad();
                m.clonePad (m.pads.back().id, 0.05f);
                check (m.pads.size() == n0 + 2, "New Pad + Clone");
                m.setSelection ({ m.pads.back().id, m.pads[m.pads.size() - 2].id }, m.pads.back().id);
                m.deleteSelectedPads();
                check (m.pads.size() == n0, "Kill the selected pads");
                // several files -> empty pads in order
                m.importAudioFiles ({ wavB, wavA });
                ++step; return;
            }
            case 6:
            {
                if (! waitFor (m.library.size() == 3, "multiple import")) return;
                int assigned = 0;
                for (auto& p : m.pads) if (p.sampleId > 0) ++assigned;
                check (assigned >= 4, "multiple import assigns to empty pads (" + String (assigned) + " with a sample)");
                // give pad 11 a sample other than the one about to be imported
                m.setSelection ({ m.pads[10].id }, m.pads[10].id);
                m.assignSampleToTargets (m.library.front()->id);
                // one file imported into pad 6 -> becomes the sound of the next pad clicked
                m.stopAll();
                m.setSelection ({ m.pads[5].id }, m.pads[5].id);
                m.importAudioFiles ({ wavB });
                ++step; return;
            }
            case 7:
            {
                if (! waitFor (m.library.size() == 4, "single import")) return;
                const int imported = m.library.back()->id;
                check (m.pads[5].sampleId == imported, "single import -> selected pad");
                m.triggerPadAction (m.pads[5].id);   // its own pad again: does not use up the armed sound
                m.triggerPadAction (m.pads[10].id, true);   // it was sounding with another sample
                m.triggerPadAction (m.pads[10].id);  // next pad clicked
                check (m.pads[10].sampleId == imported && m.isPadLooping (m.pads[10].id), "imported sound goes to the next pad clicked, and starts, also if the pad was sounding");
                m.setSelection ({ m.pads[12].id }, m.pads[12].id);
                m.assignSampleToTargets (m.library.front()->id);
                m.triggerPadAction (m.pads[12].id);
                check (m.pads[12].sampleId == m.library.front()->id, "...only the next one");
                m.stopAll();
                m.setSelection ({ m.pads[30].id }, m.pads[30].id);
                m.assignSampleToTargets (m.library.front()->id);          // pad 31 plays, pad 32 stays stopped
                m.setSelection ({ m.pads[30].id, m.pads[31].id }, m.pads[30].id);
                m.assignSampleToTargets (m.library[1]->id);
                check (m.pads[30].sampleId == m.library[1]->id && m.pads[31].sampleId == m.library[1]->id
                       && m.isPadSounding (m.pads[30].id) && ! m.isPadSounding (m.pads[31].id),
                       "Sample menu with several pads selected: all take it, the playing one goes on, the stopped one stays stopped");
                m.stopAll();
                m.stopAll();
                // Reset Positions -> initial grid (selected pads only, or all)
                const auto slots = lauki::Model::initialGridSlots();
                m.setSelection ({}, m.selectedPadId);
                m.randomiseLocations (-1, 1, -1, 1, false);
                m.setSelection ({ m.pads[3].id }, m.pads[3].id);
                m.resetPadPositions();
                auto atSlot = [&] (size_t i) { return std::abs (m.pads[i].x - slots[i].x) < 1e-5f && std::abs (m.pads[i].y - slots[i].y) < 1e-5f; };
                bool othersMoved = false;
                for (size_t i = 0; i < m.pads.size(); ++i) if (i != 3 && ! atSlot (i)) othersMoved = true;
                check (atSlot (3) && othersMoved, "Reset Positions with a selection: only the selected pad goes back to the grid");
                m.setSelection ({}, m.selectedPadId);
                m.resetPadPositions();
                bool all = true;
                for (size_t i = 0; i < m.pads.size(); ++i) all = all && atSlot (i);
                check (all, "Reset Positions with no selection: every pad back to the initial grid");
                // delete one sample: its pads become empty, the rest of the library and pads stay
                {
                    const size_t before = m.library.size();
                    const int gone = m.library.front()->id;
                    std::vector<std::pair<int, int>> others;   // pad id, sample id
                    for (auto& p : m.pads) if (p.sampleId != gone) others.push_back ({ p.id, p.sampleId });
                    m.pads[0].sampleId = gone;
                    m.triggerPadAction (m.pads[0].id, true);
                    m.deleteSample (gone);
                    bool emptied = true, kept = true;
                    for (auto& p : m.pads) if (p.sampleId == gone) emptied = false;
                    for (auto& [id, sid] : others) if (id != m.pads[0].id && m.getPad (id)->sampleId != sid) kept = false;
                    check (m.library.size() == before - 1 && m.getSample (gone) == nullptr && emptied && kept,
                           "delete one sample: only that sample goes, its pads become empty");
                    check (! m.isPadLooping (m.pads[0].id), "delete one sample: its pads stop");
                }
                m.deleteAllSamples();
                render (8, *proc);
                ++step; return;
            }
            case 8:
                render (2, *proc);
                if (! waitFor (m.library.empty(), "deletion")) return;
                check (render (10, *proc) < 1.0e-4f, "delete all samples: silence and no failures");
                snapshot ("editor_empty.png");
                // ---- sessions: which files are accepted
                {
                    auto obj = [] (const String& json) { return JSON::parse (json); };
                    check (! lauki::Model::isSessionObject (obj (R"({"app":"Slicer","pads":[{}]})")), "sessions of another app are refused");
                    check (lauki::Model::isSessionObject (obj (R"({"pads":[{}]})")) && lauki::Model::isSessionObject (obj (R"({"app":"lauki","pads":[{}]})")),
                           "sessions without \"app\" (or another case) are accepted");
                    String err;
                    check (! m.applySessionJson (obj (R"({"app":"Slicer","pads":[{"name":"x"}]})"), err), "applying a Slicer session fails: " + err);
                    check (m.suggestedSessionName().startsWith ("lauki-") && m.suggestedSessionName().containsChar ('T'), "suggested session name (common format) " + m.suggestedSessionName());
                }
                // a session whose pad sample moved next to the .json, an unused library sample and a missing one
                sessDir = dir.getChildFile ("sessions");
                sessDir.deleteRecursively();
                sessDir.createDirectory();
                wavA.copyFileTo (sessDir.getChildFile ("toneA.wav"));
                {
                    auto pad = [] (const String& sampleJson) { return R"({"name":"P","normX":0,"normY":0,"loop":true,"sample":)" + sampleJson + "}"; };
                    const String json = R"({"app":"Lauki","version":2,"global":{"pitchMin":-12,"pitchMax":12},"pads":[)"
                        + pad (R"({"name":"toneA","duration":1,"path":"/nowhere/old/toneA.wav"})") + ","
                        + pad (R"({"name":"ghost","duration":2,"path":"/nowhere/ghost.wav"})") + "],"
                        + R"("samples":[{"name":"toneB","duration":0.5,"path":)" + JSON::toString (wavB.getFullPathName()) + "}]}";
                    sessFile = sessDir.getChildFile ("s1.json");
                    sessFile.replaceWithText (json);
                }
                m.addListener (&toasts);
                m.loadSessionFiles ({ sessFile });
                ++step; return;
            case 9:
            {
                if (! waitFor (m.library.size() == 2 && m.pads.front().sampleId > 0, "session samples load")) return;
                auto* a = m.getSample (m.pads.front().sampleId);
                check (a != nullptr && File (a->path) == sessDir.getChildFile ("toneA.wav"), "session: moved sample found next to the .json");
                bool hasB = false;
                for (auto& it : m.library) hasB |= File (it->path) == wavB;
                check (hasB, "session: unused library sample loaded too");
                check (m.pads[1].pending && m.pads[1].sampleId == 0, "session: missing sample stays pending");
                check (m.sessionStore.sessions.count ("s1.json") && m.sessionStore.sessions["s1.json"].file == sessFile && m.sessionStore.selected == "s1.json", "session listed in the menu with its file");
                // choosing it again: applied, nothing reloaded
                toasts.last.clear();
                check (m.applySession (sessIdx (m, "s1.json")) && m.library.size() == 2, "re-applying the session does not reload its samples");
                check (toasts.last.contains ("ghost") && ! toasts.last.contains ("loading"), "the missing sample is reported: " + toasts.last);
                // the menu survives the plugin state (closing the app / the plugin window)
                MemoryBlock st;
                proc->getStateInformation (st);
                auto p3 = std::make_unique<LaukiProcessor>();
                p3->setStateInformation (st.getData(), (int) st.getSize());
                check (p3->model.sessionStore.sessions.count ("s1.json") && p3->model.sessionStore.sessions["s1.json"].file == sessFile && p3->model.sessionStore.selected == "s1.json"
                           && p3->model.sessionStore.sessions["s1.json"].data["pads"].size() == 2,
                       "session menu kept in the plugin state");
                p3.reset();
                {   // a state written by v0.3.2 (its own session code: a SESSIONS child) opens with the same list and selection
                    ValueTree old ("MODEL");
                    ValueTree ses ("SESSIONS");
                    ses.setProperty ("active", 1, nullptr);
                    const String js = JSON::toString (m.toSessionJson());
                    for (auto nm : { "zeta", "alpha", "alpha" })   // in the order of loading; two with the same name
                    {
                        ValueTree t ("SESSION");
                        t.setProperty ("name", nm, nullptr);
                        t.setProperty ("file", sessDir.getChildFile (String (nm) + ".json").getFullPathName(), nullptr);
                        t.setProperty ("json", js, nullptr);
                        ses.appendChild (t, nullptr);
                    }
                    old.appendChild (ses, nullptr);
                    auto p6Own = std::make_unique<LaukiProcessor>(); auto& p6 = *p6Own;
                    p6.model.fromValueTree (old);
                    const auto names = p6.model.sessionStore.displayNames();
                    check (names.size() == 7 && names[0] == "1 Calm" && names.contains ("zeta") && names.contains ("alpha") && names.contains ("alpha (2)")
                               && p6.model.activeSession() >= 0 && names[p6.model.activeSession()] == "alpha",
                           "a v0.3.2 state opens with the same sessions and the same one selected: " + names.joinIntoString (", "));
                    MemoryBlock mb6; p6.getStateInformation (mb6);
                    auto p7Own = std::make_unique<LaukiProcessor>(); auto& p7 = *p7Own; p7.setStateInformation (mb6.getData(), (int) mb6.getSize());
                    check (p7.model.sessionStore.displayNames() == names && p7.model.activeSession() == p6.model.activeSession(),
                           "written again in the common format, it reads back the same");
                }
                // saving adds it to the menu
                m.addSavedSession (sessDir.getChildFile ("s2.json"), m.toSessionJson());
                check (m.numSessions() == 6 && m.sessionStore.selected == "s2.json" && m.toSessionJson()["samples"].size() == 2,
                       "saved session added to the menu, with the library samples");
                // Reset to default
                auto setP = [&] (const char* id, float v) { auto* prm = proc->apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
                setP ("masterVolume", -10.0f);
                setP ("pitchMax", 24.0f);
                m.background = Colours::black; setP ("pitchGrid", 2.0f); setP ("scale", 1.0f);
                m.pads[0].x = 0.9f; m.pads[0].setLocked (true);
                m.resetToDefault();
                const auto slots = lauki::Model::initialGridSlots();
                check (std::abs (proc->apvts.getRawParameterValue ("masterVolume")->load()) < 1e-4f
                           && std::abs (proc->apvts.getRawParameterValue ("pitchMax")->load() - 12.0f) < 1e-4f,
                       "reset to default: parameters back to default");
                check (m.background == Colours::white && m.pitchGrid() == lauki::PitchGrid::Off && m.scaleIndex() == lauki::kDefaultScale && std::abs (m.pads[0].x - slots[0].x) < 1e-5f,
                       "reset to default: settings and pad layout");
                check (m.library.size() == 2 && m.numSessions() == 6 && m.pads[0].sampleId > 0, "reset to default keeps samples, sessions and pad sounds");
                // Pitch grid: sessions (native ids + the web version's snapToGrid), sounding pitch, plugin state
                {
                    using lauki::PitchGrid;
                    m.setPitchGrid (PitchGrid::Scale); m.setScale (1);   // Major
                    auto js = m.toSessionJson();
                    check (js["global"]["pitchGrid"] == var ("scale") && js["global"]["scale"] == var ("major") && ! (bool) js["global"]["snapToGrid"],
                           "pitch grid saved in the session");
                    m.pads[0].y = 0.1f;                                    // +1.2 st with the default range
                    check (std::abs (m.semitonesOf (m.pads[0]) - 1.2f) < 1e-4f && std::abs (m.soundingSemitonesOf (m.pads[0]) - 2.0f) < 1e-4f,
                           "Scale grid: the pad sounds on the nearest scale note");
                    check (std::abs (m.snapNormY (0.1f, 10) - m.normYForSemitones (2.0f)) < 1e-5f, "Scale grid: a dragged pad sticks to the scale");
                    m.setPitchGrid (PitchGrid::Harmonic);
                    check (std::abs (m.soundingSemitonesOf (m.pads[0])) < 1e-4f, "Harmonic grid: the pad sounds on the nearest harmonic (h2 = 0 st)");
                    m.setPitchGrid (PitchGrid::Cents);
                    check (std::abs (m.snapNormY (0.1f, 50) - m.normYForSemitones (1.0f)) < 1e-5f
                               && std::abs (m.soundingSemitonesOf (m.pads[0]) - 1.2f) < 1e-4f, "Cents grid: drag snaps, sound as positioned");
                    m.setPitchGrid (PitchGrid::Off); m.setScale (0);
                    String err;
                    check (m.applySessionJson (js, err) && m.pitchGrid() == PitchGrid::Scale && m.scaleIndex() == 1, "pitch grid restored from the session");
                    if (auto* go = js["global"].getDynamicObject()) { go->removeProperty ("pitchGrid"); go->removeProperty ("scale"); go->setProperty ("snapToGrid", true); }
                    check (m.applySessionJson (js, err) && m.pitchGrid() == PitchGrid::Cents && m.scaleIndex() == 1,
                           "web / older session: snapToGrid = the Cents grid");
                    m.setPitchGrid (PitchGrid::Harmonic); m.setScale (4);
                    MemoryBlock gst;
                    proc->getStateInformation (gst);
                    auto p4 = std::make_unique<LaukiProcessor>();
                    p4->setStateInformation (gst.getData(), (int) gst.getSize());
                    check (p4->model.pitchGrid() == PitchGrid::Harmonic && p4->model.scaleIndex() == 4, "pitch grid kept in the plugin state");
                    p4.reset();
                    m.setPitchGrid (PitchGrid::Off); m.setScale (lauki::kDefaultScale);
                }
                // the session menu reloads the current entry when it is chosen again
                ixi::ReselectComboBox combo;
                combo.addItem ("a", 1); combo.addItem ("b", 2);
                combo.setSelectedId (1, dontSendNotification);
                int changed = 0, reselected = 0;
                combo.onChange = [&] { ++changed; };
                combo.onReselect = [&] { ++reselected; };
                combo.itemChosen (1); combo.itemChosen (0); combo.itemChosen (2);
                check (reselected == 1 && changed == 1 && combo.getSelectedId() == 2, "session menu: choosing the selected entry again reloads it");
                // removing a session from the menu
                m.applySession (sessIdx (m, "s2.json"));
                m.removeSession (sessIdx (m, "s1.json"));
                check (m.numSessions() == 5 && m.sessionStore.selected == "s2.json", "remove session: the active index follows");
                m.removeSession (sessIdx (m, "s2.json"));
                check (m.numSessions() == 4 && m.activeSession() == -1 && sessFile.existsAsFile(), "remove session: active cleared, file kept");
                m.addSavedSession (sessFile, m.toSessionJson());
                // New session
                setP ("masterVolume", -10.0f);
                const auto libBefore = m.library.size();
                m.newSession();
                check (m.library.size() == libBefore && libBefore > 0 && ! m.pads.empty() && m.pads[0].sampleId == 0 && m.activeSession() == -1 && m.numSessions() == 5
                           && std::abs (proc->apvts.getRawParameterValue ("masterVolume")->load()) < 1e-4f,
                       "new session: samples kept, empty pads, defaults, menu kept");
                // ConfirmButton: first click arms, second click confirms
                lauki::ConfirmButton cb { "x", lauki::BtnStyle::Small };
                int confirmed = 0; cb.onConfirm = [&] { ++confirmed; };
                cb.onClick(); check (cb.isArmed() && confirmed == 0, "confirm button: first click only arms");
                cb.onClick(); check (! cb.isArmed() && confirmed == 1, "confirm button: second click confirms");
                m.removeListener (&toasts);
                m.deleteAllSamples();
                render (8, *proc);
                ++step; return;
            }
            case 10:
                render (2, *proc);
                if (! waitFor (m.library.empty(), "final deletion")) return;
                // pitch grid on screen (the editor follows the parameters on its timer)
                editor->setSize (1280, 950);
                m.setPitchGrid (lauki::PitchGrid::Scale); m.setScale (1);
                ++step; return;
            case 11:
                if (! waitFor (++gridTicks > 6, "pitch grid on screen")) return;
                snapshot ("editor_grid_scale.png");
                gridTicks = 0;
                m.setPitchGrid (lauki::PitchGrid::Harmonic);
                { auto* prm = proc->apvts.getParameter ("pitchMin"); prm->setValueNotifyingHost (prm->convertTo0to1 (-36.0f)); }
                { auto* prm = proc->apvts.getParameter ("pitchMax"); prm->setValueNotifyingHost (prm->convertTo0to1 (36.0f)); }
                ++step; return;
            case 12:
                if (! waitFor (++gridTicks > 6, "harmonic grid on screen")) return;
                snapshot ("editor_grid_harmonic.png");
                m.setPitchGrid (lauki::PitchGrid::Off);
                { auto* prm = proc->apvts.getParameter ("pitchMin"); prm->setValueNotifyingHost (prm->convertTo0to1 (-12.0f)); }
                { auto* prm = proc->apvts.getParameter ("pitchMax"); prm->setValueNotifyingHost (prm->convertTo0to1 (12.0f)); }
                // SAMPLING card: give the processor an input (the Standalone has one; plugins when the host enables it)
                recDir = dir.getChildFile ("recordings");
                recDir.deleteRecursively();
                m.recordingsDir = recDir;
                proc->releaseResources();
                check (proc->getBus (true, 0) != nullptr && proc->getBus (true, 0)->enable (true), "input bus can be enabled");
                check (proc->getTotalNumInputChannels() == 2, "stereo input");
                proc->prepareToPlay (48000, 512);
                renderInput (1, 0.0f);      // the recorder learns how many inputs there are
                m.setRecSource (lauki::RecSource::Input12);
                m.setRecThresholdDb (-30.0f);
                m.startRecorder();
                check (m.recorder.getState() == lauki::SampleRecorder::State::Waiting, "with Start at: Rec waits for the signal");
                renderInput (10, 0.001f);   // -60 dB: below Start at
                check (m.recorder.getState() == lauki::SampleRecorder::State::Waiting && m.recorder.recordedSeconds() == 0.0,
                       "quiet input: still waiting, nothing written");
                renderInput (47, 0.5f);     // ~0.5 s of sound
                check (m.recorder.getState() == lauki::SampleRecorder::State::Recording, "the signal crosses Start at: recording");
                {
                    float l = 0, r = 0; m.recorder.takePeaks (l, r);
                    check (l > 0.4f && l < 0.6f, "recorder meter reads the input (" + String (l, 2) + ")");
                }
                // the input is never heard
                check (std::abs (buf.getSample (0, 100)) < 1.0e-6f, "the input does not reach the output");
                m.stopRecorder();
                check (! m.isRecorderActive(), "stopped");
                ++step; return;
            case 13:
            {
                if (! waitFor (m.library.size() == 1, "recording loaded")) return;
                if (m.library.empty()) { step = 18; return; }
                auto& it = *m.library.front();
                check (it.name == "rec-001" && File (it.path).getParentDirectory() == recDir, "saved as recordings/rec-001.wav: " + it.path);
                check (it.data->stereo && std::abs (it.duration - 47 * 512 / 48000.0) < 0.02, "stereo, starts at the crossing (+pre-roll): "
                       + String (it.duration, 3) + " s");
                check (it.data->c0[0] > 0.3f || std::abs (it.data->c0[(size_t) (0.01 * 48000) + 2]) > 0.0f, "begins with the sound (pre-roll kept)");
                check (m.armedSampleId == it.id, "Into selected pad off: armed for the next pad clicked");
                const int padId = m.pads[3].id;
                m.triggerPadAction (padId);
                check (m.getPad (padId)->sampleId == it.id, "the next pad clicked takes the recording");
                m.stopAll();
                // mono source
                m.setRecThresholdDb (lauki::kRecThresholdOff);
                m.setRecSource (lauki::RecSource::Input2);
                m.startRecorder();
                check (m.recorder.getState() == lauki::SampleRecorder::State::Recording, "Start at off: records at once");
                renderInput (20, 0.25f);
                m.stopRecorder();
                ++step; return;
            }
            case 14:
            {
                if (! waitFor (m.library.size() == 2, "mono recording loaded")) return;
                if (m.library.size() < 2) { step = 18; return; }
                auto& it = *m.library.back();
                check (it.name == "rec-002" && ! it.data->stereo, "Input 2 gives a mono rec-002");
                // Lauki output, into the selected pad, with the card on screen
                m.selectPad (m.pads[10].id);
                m.assignSampleToTargets (m.library.front()->id);   // starts looping
                m.selectPad (m.pads[21].id);
                m.assignSampleToTargets (m.library.front()->id);   // pad 22 loops; pads 21 and 23 stay stopped
                m.setSelection ({ m.pads[20].id, m.pads[21].id, m.pads[22].id }, m.pads[20].id);
                m.setRecSource (lauki::RecSource::Output);
                m.setRecThresholdDb (-30.0f);
                m.recIntoPad = true;
                m.notifyRecorder();
                m.startRecorder();
                renderInput (60, 0.0f);
                gridTicks = 0;
                ++step; return;
            }
            case 15:
                renderInput (2, 0.0f);
                if (! waitFor (++gridTicks > 40, "record card on screen")) return;
                snapshot ("editor_recording.png");
                if (shots != File())
                {
                    auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
                    FileOutputStream os (shots.getChildFile ("editor_recording_2x.png"));
                    os.setPosition (0); os.truncate();
                    PNGImageFormat().writeImageToStream (img, os);
                }
                m.stopRecorder();
                ++step; return;
            case 16:
            {
                if (! waitFor (m.library.size() == 3, "output recording loaded")) return;
                if (m.library.size() == 3)
                {
                auto& it = *m.library.back();
                check (it.data->stereo && it.duration > 0.6, "Lauki output recorded in stereo (" + String (it.duration, 2) + " s)");
                float mx = 0; for (auto v : it.data->c0) mx = std::max (mx, std::abs (v));
                check (mx > 0.05f, "it has the loop's sound");
                check (m.getPad (m.pads[20].id)->sampleId == it.id && m.getPad (m.pads[21].id)->sampleId == it.id
                       && m.getPad (m.pads[22].id)->sampleId == it.id, "Into selected pad on: every selected pad takes it");
                check (m.isPadSounding (m.pads[21].id) && ! m.isPadSounding (m.pads[20].id) && ! m.isPadSounding (m.pads[22].id),
                       "...the one that was playing goes on with it, the stopped ones stay stopped");
                }
                m.stopAll();
                // the 1 minute limit: writing stops at 60 s and the model's timer stops and loads it
                m.recIntoPad = false;
                m.setRecThresholdDb (lauki::kRecThresholdOff);
                m.startRecorder();
                ++step; return;
            }
            case 17:
                // ~0.6 s of audio per tick, so the writer thread keeps up (as it does in real time)
                renderInput (60, 0.0f);
                if (! waitFor (m.recorder.reachedLimit() || ! m.isRecorderActive(), "recording limit")) return;
                check (std::abs (m.recorder.recordedSeconds() - lauki::kRecMaxSeconds) < 0.001,
                       "recording stops writing at the limit (" + String (m.recorder.recordedSeconds(), 3) + " s)");
                m.setRecThresholdDb (-30.0f);
                m.recIntoPad = true;
                ++step; return;
            case 18:
            {
                if (! waitFor (m.library.size() == 4, "limit recording loaded")) return;
                check (! m.isRecorderActive() && m.library.size() == 4
                       && std::abs (m.library.back()->duration - lauki::kRecMaxSeconds) < 0.001, "at the limit it stops by itself and loads the sample");
                // state round trip of the card's settings
                MemoryBlock mb; proc->getStateInformation (mb);
                auto p3Own = std::make_unique<LaukiProcessor>(); auto& p3 = *p3Own; p3.setStateInformation (mb.getData(), (int) mb.getSize());
                check (p3.model.recSource() == lauki::RecSource::Output && p3.model.recIntoPad
                       && std::abs (p3.model.recThresholdDb() + 30.0f) < 0.01f, "SAMPLING settings kept in the plugin state");

                // Host bypass: silence, the input is not passed through
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) buf.clear (ch, 0, buf.getNumSamples());
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) for (int i = 0; i < buf.getNumSamples(); ++i) buf.setSample (ch, i, 0.5f);
                proc->processBlockBypassed (buf, midi);
                check (buf.getMagnitude (0, buf.getNumSamples()) == 0.0f, "host bypass outputs silence (input not passed through)");

                // Mono output with a stereo input: the buffer has 2 channels, the output must still be the mono mix
                {
                    m.stopAll();
                    render (4, *proc);
                    auto& pad = m.pads[0];
                    pad.sampleId = m.library.front()->id; pad.trimStart = 0; pad.trimEnd = 1;
                    pad.x = 1.0f; pad.y = 0.0f; pad.loop = true;   // fully right
                    m.padsChanged ({ pad.id });
                    proc->releaseResources();
                    AudioProcessor::BusesLayout lay;
                    lay.inputBuses.add (AudioChannelSet::stereo());
                    lay.outputBuses.add (AudioChannelSet::mono());
                    check (proc->setBusesLayout (lay), "stereo in / mono out layout accepted");
                    proc->prepareToPlay (48000, 512);
                    if (! m.isPadLooping (pad.id)) m.triggerPadAction (pad.id);
                    const float rms = render (10, *proc);
                    check (rms > 0.01f, "mono output with a stereo input carries a pad panned fully right (rms " + String (rms, 4) + ")");
                    m.stopAll();
                    render (4, *proc);
                    proc->releaseResources();
                    lay.outputBuses.set (0, AudioChannelSet::stereo());
                    proc->setBusesLayout (lay);
                    proc->prepareToPlay (48000, 512);
                }

                // A recorder that was never prepared returns at once (its block loop would never end)
                {
                    lauki::SampleRecorder r;
                    float l[64] = {}, rr[64] = {};
                    r.process (l, rr, 64);
                    check (true, "unprepared SampleRecorder::process returns");
                }

                // A file longer than 30 minutes is refused with a message
                {
                    longWav = dir.getChildFile ("long.wav");
                    longWav.deleteFile();
                    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (longWav);
                    WavAudioFormat wav;
                    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (1000).withNumChannels (1).withBitsPerSample (8));
                    AudioBuffer<float> z (1, 60000);
                    z.clear();
                    for (int k = 0; k < 31; ++k) w->writeFromAudioSampleBuffer (z, 0, z.getNumSamples());   // 31 min at 1 kHz
                    w.reset();
                    libBefore = (int) m.library.size();
                    toasts.last.clear();
                    m.addListener (&toasts);
                    m.importAudioFiles ({ longWav });
                }
                ++step; return;
            }
            case 19:
            {
                if (! waitFor (toasts.last.isNotEmpty(), "long file refused")) return;
                m.removeListener (&toasts);
                check ((int) m.library.size() == libBefore && toasts.last.contains ("longer than 30 min") && toasts.last.contains ("long.wav"),
                       "a file longer than 30 min is not loaded and the toast says so: " + toasts.last);
                longWav.deleteFile();

                // Item gestures (guide §3): mute, sound targets, copy a sound, files dropped on a pad
                {
                    m.stopAll(); render (4, *proc);
                    auto& a = m.pads[0];
                    a.sampleId = m.library.front()->id; a.trimStart = 0; a.trimEnd = 1; a.loop = true; a.muted = false;
                    a.x = 0; a.volumeDb = 0;
                    m.padsChanged ({ a.id });
                    m.triggerPadAction (a.id, true);
                    const float on = render (10, *proc);
                    m.setPadsMuted ({ a.id }, true);
                    render (20, *proc);   // the pad gain glides (as for a volume change)
                    const float muted = render (10, *proc);
                    check (on > 0.01f && muted < 1.0e-4f && m.isPadLooping (a.id), "mute silences the pad and it keeps looping ("
                           + String (on, 3) + " -> " + String (muted, 5) + ")");
                    m.setPadsMuted ({ a.id }, false);
                    check (render (10, *proc) > 0.01f, "unmute brings it back");
                    { MemoryBlock mb; m.setPadsMuted ({ a.id }, true); proc->getStateInformation (mb);
                      auto p4Own = std::make_unique<LaukiProcessor>(); auto& p4 = *p4Own; p4.setStateInformation (mb.getData(), (int) mb.getSize());
                      check (! p4.model.pads.empty() && p4.model.pads[0].muted, "mute kept in the plugin state"); m.setPadsMuted ({ a.id }, false); }
                    m.stopAll(); render (4, *proc);

                    const int i1 = m.pads[1].id, i2 = m.pads[2].id, i3 = m.pads[3].id, i5 = m.pads[5].id;
                    // The Pad card acts on the selection, or on every pad when none is selected (guide §3)
                    {
                        m.setSelection ({}, -1);
                        check (m.cardActsOnAll() && m.cardTargets().size() == m.pads.size(), "none selected: the card acts on ALL PADS");
                        m.setSelection ({ i1, i2, i3 }, i2);
                        check (! m.cardActsOnAll() && m.cardTargets().size() == 3, "3 selected: the card acts on 3 pads");
                        m.pads[1].volumeDb = 0; m.pads[2].volumeDb = -6; m.pads[3].volumeDb = -12;
                        m.padsChanged ({ i1, i2, i3 });
                        m.setCardVolume (-3);
                        const bool kept = m.pads[1].volumeDb == -3 && m.pads[2].volumeDb == -9 && m.pads[3].volumeDb == -15;
                        m.setCardVolume (-55);   // pad 3 stops at -60...
                        const bool floor = m.pads[3].volumeDb == -60;
                        m.setCardVolume (0);     // ...and comes back to its place
                        check (kept && floor && m.pads[1].volumeDb == 0 && m.pads[2].volumeDb == -6 && m.pads[3].volumeDb == -12,
                               "relative volume keeps the mix, and pads that reached -60 dB come back");
                        m.setSelection ({}, -1);
                        toasts.last.clear(); m.addListener (&toasts);
                        m.assignSampleToTargets (m.library[1]->id);
                        bool allGot = true; for (auto& p : m.pads) allGot &= p.sampleId == m.library[1]->id;
                        check (allGot && toasts.last.contains ("all "), "Sample menu with none selected: every pad: " + toasts.last);
                        m.removeListener (&toasts);
                        const auto n = m.pads.size();
                        m.deleteSelectedPads();
                        check (m.pads.size() == n, "Del (delete selected) with none selected deletes nothing");
                        m.stopAll(); render (4, *proc);
                    }
                    m.setSelection ({ i1, i2, i3 }, i2);
                    const auto t = m.soundTargets (i2);
                    check (t.size() == 3 && m.soundTargets (i5) == std::vector<int> { i5 }, "sound targets: the selection when the pad is in it, else the pad alone");

                    auto& src = m.pads[0];
                    src.sampleId = m.library[1]->id; src.trimStart = 0.2f; src.trimEnd = 0.6f; src.reverse = true;
                    m.padsChanged ({ src.id });
                    const float x2 = m.pads[2].x, v2 = m.pads[2].volumeDb;
                    toasts.last.clear(); m.addListener (&toasts);
                    m.copySound (src.id, t);
                    bool same = true;
                    for (int id : t) if (auto* p = m.getPad (id)) same &= p->sampleId == src.sampleId && p->reverse && std::abs (p->trimStart - 0.2f) < 1e-6f && std::abs (p->trimEnd - 0.6f) < 1e-6f;
                    check (same && m.pads[2].x == x2 && m.pads[2].volumeDb == v2 && toasts.last.contains ("copied to 3 pads"),
                           "copy sound: sample, region and reverse go to the selection, not place or volume: " + toasts.last);
                    m.copySound (src.id, { src.id });
                    check (m.pads[0].sampleId == m.library[1]->id, "copy onto the source itself does nothing");

                    // files dropped on a pad that is not selected: that pad alone gets the first file, the selection stays
                    dropPad = m.pads[7].id;
                    libBefore = (int) m.library.size();
                    toasts.last.clear();
                    m.importAudioFiles ({ wavB }, { dropPad });
                }
                ++step; return;
            }
            case 20:
            {
                if (! waitFor ((int) m.library.size() == libBefore + 1 && toasts.last.isNotEmpty(), "file dropped on a pad")) return;
                m.removeListener (&toasts);
                auto* p = m.getPad (dropPad);
                check (p != nullptr && p->sampleId == m.library.back()->id && m.selectedIds.size() == 3 && ! m.selectedIds.count (dropPad)
                           && toasts.last.contains ("on pad"),
                       "a file dropped on a pad goes to that pad, the selection does not change: " + toasts.last);

                // Ideas from the SuperCollider Lauki: momentary pads, lock per axis, gap, new pad where you click
                {
                    m.stopAll(); render (4, *proc);
                    auto* ed = dynamic_cast<LaukiEditor*> (editor.get());
                    lauki::ArenaComponent* arena = nullptr;
                    lauki::InspectorComponent* panel = nullptr;
                    for (auto* c : ed->getChildren())
                    {
                        if (auto* x = dynamic_cast<lauki::ArenaComponent*> (c)) arena = x;
                        if (auto* x = dynamic_cast<lauki::InspectorComponent*> (c)) panel = x;
                    }
                    auto& a = m.pads[0];
                    const int id = a.id;
                    a.sampleId = m.library.front()->id; a.loop = true; a.muted = false; a.volumeDb = 0;
                    m.padsChanged ({ id });
                    Point<float> on;
                    for (float py = 0; py < (float) arena->getHeight() && on.isOrigin(); py += 4)
                        for (float px = 0; px < (float) arena->getWidth(); px += 4)
                            if (arena->padIdAt ({ px, py }) == id) { on = { px, py }; break; }
                    auto ev = [&] (Point<float> pt, int flags)
                    {
                        return MouseEvent (Desktop::getInstance().getMainMouseSource(), pt, ModifierKeys (flags), 0, 0, 0, 0, 0, arena, arena, Time::getCurrentTime(), pt, Time::getCurrentTime(), 1, false);
                    };
                    auto down = [&] { arena->mouseDown (ev (on, ModifierKeys::leftButtonModifier)); };
                    auto up = [&] { arena->mouseUp (ev (on, 0)); };
                    m.setPadsGate ({ id }, true);
                    down(); const bool d1 = m.isPadLooping (id); const float loud = render (10, *proc);
                    up(); render (10, *proc); const float quiet = render (4, *proc);
                    check (d1 && loud > 0.01f && ! m.isPadLooping (id) && quiet < 1e-5f, "gate pad: sounds while pressed, stops at release");
                    m.assignSampleToTargets (m.library.front()->id);
                    m.selectPad (id); m.assignSampleToTargets (m.library.front()->id);
                    check (! m.isPadSounding (id), "gate pad: a new sound does not leave it sounding");
                    m.stopAll();
                    a.loop = false; m.padsChanged ({ id });
                    down(); const float shot = render (6, *proc); up(); render (10, *proc);
                    check (shot > 0.01f && render (4, *proc) < 1e-5f, "gate one-shot: cut at release");
                    a.loop = true; m.setPadsGate ({ id }, false);
                    down(); up(); render (4, *proc);
                    check (m.isPadLooping (id), "normal pad: goes on after the release");
                    m.setPadsGate ({ id }, true);
                    check (! m.isPadLooping (id), "Gate turned on while it loops: it stops");
                    m.stopAll();

                    // lock per axis: Scramble and Reset Positions move the other one
                    auto &p1 = m.pads[1], &p2 = m.pads[2];
                    p1.setLocked (false); p2.setLocked (false);
                    p1.lockPan = true; p2.lockPitch = true;
                    p1.x = p2.x = 0.123f; p1.y = p2.y = 0.456f;
                    m.setSelection ({ p1.id, p2.id }, p1.id);
                    m.randomiseLocations (-1, 1, -1, 1, true);
                    check (p1.x == 0.123f && p1.y != 0.456f && p2.y == 0.456f && p2.x != 0.123f, "Scramble: pan lock keeps the pan, pitch lock the pitch");
                    m.resetPadPositions();
                    const auto slots = lauki::Model::initialGridSlots();
                    check (p1.x == 0.123f && p1.y == slots[1].y && p2.y == 0.456f && p2.x == slots[2].x, "Reset Positions respects the lock of each axis");

                    a.loopGap = 0.5f; a.detune = 0.25f; m.padsChanged ({ id });
                    {
                        MemoryBlock mb; proc->getStateInformation (mb);
                        auto p4Own = std::make_unique<LaukiProcessor>(); auto& p4 = *p4Own; p4.setStateInformation (mb.getData(), (int) mb.getSize());
                        const auto& q = p4.model.pads;
                        check (q.size() == m.pads.size() && q[0].gate && std::abs (q[0].loopGap - 0.5f) < 1e-4f && std::abs (q[0].detune - 0.25f) < 1e-4f && q[3].detune == 0 && q[1].lockPan && ! q[1].lockPitch
                                   && ! q[2].lockPan && q[2].lockPitch && ! q[3].gate && q[3].loopGap == 0,
                               "gate, gap, detune and axis locks kept in the state");
                        const auto js = m.toSessionJson();
                        check (! (bool) js["pads"][1]["locked"], "a pad locked on one axis is not \"locked\" for the web version");
                    }

                    // left looping with its gap, for the screenshot below
                    m.setPadsGate ({ id }, false);
                    m.triggerPadAction (id, true);

                    const auto n = m.pads.size();
                    m.addNewPadAt (0.7f, 1.5f);
                    check (m.pads.size() == n + 1 && m.pads.back().x == 0.7f && m.pads.back().y == 1.0f && m.selectedPadId == m.pads.back().id,
                           "new pad here: at that place (kept inside) and selected");
                    m.removePads ({ m.pads.back().id });

                    const auto oldSize = ed->getBounds();
                    ed->setSize (1280, 950);
                    check (panel->content.idealHeight() <= panel->getHeight(), "the panel fits 1280x950 without scrolling ("
                           + String (panel->content.idealHeight()) + " of " + String (panel->getHeight()) + ")");
                    if (shots != File())
                    {
                        const auto selBefore = m.selectedIds; const int primBefore = m.selectedPadId;
                        const float gaps[] = { 0.05f, 0.5f, 1.0f, 2.0f, 4.0f };
                        const auto padsBefore = m.pads;
                        for (int i = 0; i < 12; ++i)
                        {
                            auto& p = m.pads[(size_t) (40 + i)];
                            p.x = -0.6f + 0.11f * (float) i; p.y = 0.9f;
                            p.loopGap = i < 5 ? gaps[i] : 0; p.detune = i == 1 ? 0.35f : 0; p.gate = i >= 5 && i < 9; p.reverse = i == 6 || i == 8;
                            p.lockPan = i == 7 || i == 8 || i == 9 || i == 11; p.lockPitch = i == 8 || i == 10 || i == 11;
                        }
                        m.syncPads();
                        m.selectPad (m.pads[41].id);
                        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
                        FileOutputStream os (shots.getChildFile ("editor_sc_ideas_2x.png"));
                        os.setPosition (0); os.truncate();
                        PNGImageFormat().writeImageToStream (img, os);
                        for (int i = 40; i < 52; ++i) { const int s = m.pads[(size_t) i].slot; m.pads[(size_t) i] = padsBefore[(size_t) i]; m.pads[(size_t) i].slot = s; }
                        m.syncPads();
                        m.setSelection (selBefore, primBefore);
                    }
                    ed->setBounds (oldSize);
                    m.stopAll();
                    a.loopGap = 0; a.detune = 0; p1.setLocked (false); p2.setLocked (false);
                    m.syncPads();
                }

                // Sampling Lauki's output again and again into the same pad keeps the level (SAMPLING Gain)
                m.stopAll(); render (4, *proc);
                check (std::abs (m.recorder.gainDb[(int) lauki::RecSource::Output].load() - 1.4f) < 1e-4f
                       && std::abs (m.recorder.gainDb[(int) lauki::RecSource::Input12].load()) < 1e-4f, "SAMPLING Gain defaults: output +1.4 dB, inputs 0 dB");
                {
                    auto& lp = m.pads[30];
                    loopPad = lp.id;
                    lp.x = 0; lp.y = 0; lp.volumeDb = -1.4f; lp.loop = true; lp.reverse = false; lp.muted = false;
                    lp.sampleId = m.library.front()->id; lp.trimStart = 0; lp.trimEnd = 1;
                    m.padsChanged ({ lp.id });
                    m.selectPad (lp.id);
                    m.triggerPadAction (lp.id, true);

                    // Full screen (V / F11): only the arena; the first Esc leaves it and does not stop the sound
                    if (auto* ed = dynamic_cast<LaukiEditor*> (editor.get()))
                    {
                        int visibleBefore = 0;
                        for (auto* c : ed->getChildren()) visibleBefore += c->isVisible() ? 1 : 0;
                        ed->keyPressed (KeyPress ('v', ModifierKeys(), 'v'));
                        ed->keyStateChanged (false);
                        int visibleIn = 0, arenaFull = 0;
                        for (auto* c : ed->getChildren())
                            if (c->isVisible()) { ++visibleIn; arenaFull += c->getBounds() == ed->getLocalBounds() ? 1 : 0; }
                        check (ed->isFullScreenMode() && visibleIn < visibleBefore && arenaFull >= 1, "V: full screen, only the arena (bar and panel hidden)");
                        snapshot ("editor_fullscreen.png");
                        ed->keyPressed (KeyPress (KeyPress::escapeKey));
                        ed->keyStateChanged (false);
                        {   // Cards that fold: SAMPLING and SESSIONS closed the first time, SETTINGS open; plugin state, not sessions
                            std::function<lauki::InspectorContent* (Component&)> findIc = [&] (Component& c) -> lauki::InspectorContent*
                            {
                                if (auto* x = dynamic_cast<lauki::InspectorContent*> (&c)) return x;
                                for (auto* ch : c.getChildren()) if (auto* r = findIc (*ch)) return r;
                                return nullptr;
                            };
                            auto freshOwn = std::make_unique<LaukiProcessor>(); auto& fresh = *freshOwn;
                            check (fresh.model.foldSampling && fresh.model.foldSessions && ! fresh.model.foldSettings,
                                   "first time: SAMPLING and SESSIONS closed, SETTINGS open");
                            if (auto* ic = findIc (*ed))
                            {
                                const int closedH = ic->idealHeight();
                                snapshot ("editor_folded.png");
                                ic->toggleFold ("sampling"); ic->toggleFold ("sessions");
                                check (! m.foldSampling && ! m.foldSessions && ic->idealHeight() > closedH + 150, "a click on the title opens the card: the panel grows");
                                snapshot ("editor_unfolded.png");
                                {   // sliders (guide §3): pixel by pixel, and 1 apart when two slider rows follow each other
                                    std::vector<Slider*> sl;
                                    std::function<void (Component&)> collect = [&] (Component& c)
                                    {
                                        if (auto* x = dynamic_cast<Slider*> (&c); x != nullptr && x->isVisible() && ! x->getBounds().isEmpty() && x->getSliderStyle() == Slider::LinearHorizontal) sl.push_back (x);
                                        for (auto* ch : c.getChildren()) collect (*ch);
                                    };
                                    collect (*ic);
                                    bool fine = ! sl.empty(), pair21 = false;
                                    String steps;
                                    for (auto* x : sl)
                                    {
                                        fine &= x->getInterval() == 0.0;
                                        steps << x->getInterval() << " ";
                                    }
                                    for (auto* a : sl) for (auto* b : sl)
                                        if (a != b && a->getX() == b->getX() && b->getY() - a->getY() == 21) pair21 = true;
                                    check (fine, "the panel's sliders move pixel by pixel (interval 0): " + steps);
                                    check (pair21, "two slider rows in a row (Gain, Start at): 21 from one to the next");
                                    m.setRecGainDb (3.37f);
                                    check (std::abs (m.recGainDb() - 3.37f) < 1e-4f, "SAMPLING Gain is not rounded when applied");
                                    m.setRecGainDb (lauki::kRecGainDefaultDb[(int) m.recSource()]);
                                }
                                {   // Region says why it is off (guide §3)
                                    auto* rs = findComp<ixi::ui::RegionSection> (*ic);
                                    const auto sel = m.selectedIds; const int prim = m.selectedPadId;
                                    m.setSelection ({}, -1);
                                    const bool none = rs != nullptr && rs->editor.getHint() == "Select a pad";
                                    snapshot ("editor_region_hint.png");
                                    m.setSelection ({ m.pads[7].id }, m.pads[7].id);
                                    check (none && rs->editor.getHint().isEmpty(), "Region says \"Select a pad\" when none is selected");
                                    m.pads[7].trimStart = 0.3f; m.padsChanged ({ m.pads[7].id });
                                    rs->editor.reset();
                                    check (m.pads[7].trimStart == 0.0f && m.pads[7].trimEnd == 1.0f, "Region reset: the whole sample again");
                                    m.setSelection (sel, prim);
                                }
                                {   // errors in red (guide §3), and a normal message does not cover one at once
                                    m.addListener (&toasts);
                                    auto& toast = findComp<lauki::ArenaComponent> (*ed)->getToast();
                                    m.importAudioFiles ({ dir.getChildFile ("not there.wav") });
                                    const bool red = toasts.error && toast.isError();
                                    m.notifyToast ("Something normal.");
                                    check (red && ! toasts.error && toast.isError() && toast.text.startsWith ("No valid audio"),
                                           "an error is red and stays when a normal message comes");
                                    m.loadSessionFiles ({ wavA });
                                    check (toasts.error && toasts.last.contains ("Not Lauki sessions"), "a file that is not a session: an error (" + toasts.last + ")");
                                    m.removeListener (&toasts);
                                }
                                MemoryBlock mb; proc->getStateInformation (mb);
                                auto p5Own = std::make_unique<LaukiProcessor>(); auto& p5 = *p5Own; p5.setStateInformation (mb.getData(), (int) mb.getSize());
                                const String js = JSON::toString (m.toSessionJson());
                                check (! p5.model.foldSampling && ! p5.model.foldSessions && ! js.contains ("\"fold"),   // a key: the path of a sample may have it (/var/folders on macOS)
                                       "folds kept in the plugin state, not in the session");
                                const int openH = ic->idealHeight();
                                ic->toggleFold ("settings");
                                check (m.foldSettings && ic->idealHeight() < openH - 150, "SETTINGS folds too");
                                ic->toggleFold ("sampling"); ic->toggleFold ("sessions"); ic->toggleFold ("settings");
                                check (m.foldSampling && m.foldSessions && ! m.foldSettings, "back to the first-time folds");
                            }
                            else check (false, "inspector found");
                        }
                        ed->keyPressed (KeyPress ('v', ModifierKeys(), 'v'));
                        ed->keyStateChanged (false);
                        {   // the Pad card on ALL PADS (amber), then on 3 pads with mixed switches
                            const auto selBefore = m.selectedIds; const int primBefore = m.selectedPadId;
                            ed->keyPressed (KeyPress (KeyPress::escapeKey));
                        ed->keyStateChanged (false);
                            m.setSelection ({}, -1);
                            snapshot ("editor_allpads.png");
                            m.pads[4].reverse = true; m.padsChanged ({ m.pads[4].id });
                            m.setSelection ({ m.pads[4].id, m.pads[5].id, m.pads[6].id }, m.pads[4].id);
                            snapshot ("editor_3pads.png");
                            m.setSelection (selBefore, primBefore);
                            ed->keyPressed (KeyPress ('v', ModifierKeys(), 'v'));
                            ed->keyStateChanged (false);
                        }
                        ed->keyPressed (KeyPress (KeyPress::escapeKey));
                        ed->keyStateChanged (false);
                        check (! ed->isFullScreenMode() && m.isPadLooping (lp.id), "first Esc leaves full screen and the loop goes on");
                        ed->keyPressed (KeyPress (KeyPress::F11Key));
                        check (ed->isFullScreenMode(), "F11: full screen");
                        ed->keyPressed (KeyPress (KeyPress::F11Key));   // auto-repeat while held: ignored
                        check (ed->isFullScreenMode(), "F11 held (key repeat): stays in full screen");
                        ed->keyStateChanged (false);                    // released
                        ed->keyPressed (KeyPress (KeyPress::F11Key));
                        check (! ed->isFullScreenMode(), "F11 again: back");
                        if (! m.isPadLooping (lp.id)) m.triggerPadAction (lp.id, true);

                    }
                    m.setRecSource (lauki::RecSource::Output);
                    m.setRecThresholdDb (lauki::kRecThresholdOff);
                    m.recIntoPad = true;
                    m.notifyRecorder();
                    rounds = 0; levels.clear();
                }
                ++step; return;
            }
            case 21:
            {
                render (8, *proc);   // settle
                const float rms = render (20, *proc);
                levels.add (Decibels::gainToDecibels (rms, -100.0f));
                if (rounds == 4)
                {
                    String txt;
                    for (auto l : levels) txt << String (l, 2) << " ";
                    const float spread = *std::max_element (levels.begin(), levels.end()) - *std::min_element (levels.begin(), levels.end());
                    check (spread <= 1.0f, "sampling the output 4 times into the same pad keeps the level within 1 dB: " + txt + "dB");
                    step = 23; return;
                }
                libBefore = (int) m.library.size();
                m.startRecorder();
                renderInput (60, 0.0f);
                m.stopRecorder();
                ++step; return;
            }
            case 22:
            {
                auto* lp = m.getPad (loopPad);
                if (! waitFor ((int) m.library.size() == libBefore + 1 && lp != nullptr && lp->sampleId == m.library.back()->id
                               && m.isPadLooping (loopPad), "re-sampled output on the pad")) return;
                ++rounds;
                step = 21; return;
            }
            case 23:
            {
                m.stopAll();
                {   // Presets (guide §5): four sessions inside the app, without samples
                    auto freshOwn = std::make_unique<LaukiProcessor>(); auto& fresh = *freshOwn;
                    fresh.prepareToPlay (48000, 512);
                    check (fresh.model.applySession (2), "first start: a preset");
                    fresh.model.triggerPadAction (fresh.model.pads[2].id, true);
                    { const float lvl = render (20, fresh); check (lvl > 0.003f, "...sounds with the sound of the app (" + String (lvl, 4) + ", its pads are at -14 dB)"); }
                    fresh.model.sessionStore.selected = {};
                    const auto names = fresh.model.sessionStore.displayNames();
                    check (names.size() >= 4 && names[0] == "1 Calm" && names[1] == "2 Rhythm" && names[2] == "3 Melody" && names[3] == "4 Extreme"
                               && fresh.model.activeSession() == -1,
                           "the four presets are in the menu from the first start, none picked");
                    bool clean = true;
                    for (auto& [key, e] : fresh.model.sessionStore.sessions)
                        if (e.preset)
                        {
                            const String js = JSON::toString (e.data);
                            clean &= ! e.data.hasProperty ("samples") && ! js.contains ("\"path\"") && ! js.contains ("\"sample\"") && ! js.contains ("/");
                        }
                    check (clean, "no preset has samples, a sample or a path");
                    // applying one keeps the library and the sound of the pads
                    const auto libBefore = m.library.size();
                    const int firstSample = m.pads.empty() ? 0 : m.pads.front().sampleId;
                    toasts.last.clear(); m.addListener (&toasts);
                    std::vector<int> presetIdx;
                    for (int i = 0; i < m.numSessions(); ++i)
                        if (m.sessionStore.sessions[m.sessionStore.keyAt (i)].preset) presetIdx.push_back (i);
                    check (presetIdx.size() == 4, "the presets are in the running app's menu too");
                    float worst = 0;
                    String levels;
                    for (int k : presetIdx)
                    {
                        check (m.applySession (k), "preset " + m.sessionStore.keyAt (k) + " applied");
                        const bool limited = proc->apvts.getRawParameterValue ("limiter")->load() > 0.5f;
                        proc->apvts.getParameter ("limiter")->setValueNotifyingHost (0.0f);   // or this test would always pass
                        bool allSound = true;
                        for (auto& pd : m.pads) allSound &= m.getSample (pd.sampleId) != nullptr;
                        check (m.library.size() == libBefore && allSound && (firstSample == 0 || m.pads.front().sampleId == firstSample),
                               "preset " + m.sessionStore.keyAt (k) + ": samples kept, every pad sounds: " + toasts.last);
                        check (limited, "...and it opens with the limiter on");
                        // every pad at once: the test samples are at -6 dBFS, so the peak is doubled for a full-scale sample
                        for (auto& pd : m.pads) m.triggerPadAction (pd.id, true);
                        float peak = 0;
                        for (int b = 0; b < 200; ++b)
                        {
                            proc->processBlock (buf, midi); midi.clear();
                            peak = std::max (peak, buf.getMagnitude (0, buf.getNumSamples()));
                        }
                        m.stopAll(); render (10, *proc);
                        worst = std::max (worst, 2 * peak);
                        levels << String (Decibels::gainToDecibels (2 * peak), 1) << " ";
                    }
                    check (worst < 1.0f, "every preset stays under 0 dBFS with a full-scale sample (dBFS): " + levels);
                    // a removed preset stays removed after save / restore
                    m.removeSession (presetIdx[0]);
                    MemoryBlock mb; proc->getStateInformation (mb);
                    auto p8Own = std::make_unique<LaukiProcessor>(); auto& p8 = *p8Own; p8.setStateInformation (mb.getData(), (int) mb.getSize());
                    check (! p8.model.sessionStore.displayNames().contains ("1 Calm") && p8.model.sessionStore.displayNames().contains ("2 Rhythm"),
                           "a removed preset stays removed after save / restore");
                    // with nothing loaded, the toast says so
                    auto emptyOwn = std::make_unique<LaukiProcessor>(); auto& empty = *emptyOwn; empty.model.deleteAllSamples();
                    struct T : lauki::Model::Listener { String last; bool error = false; void toast (const String& t, bool e) override { last = t; error = e; } } t2;
                    empty.model.addListener (&t2);
                    empty.model.applySession (0);
                    check (t2.last.contains ("Load a sample to hear it"), "a preset with no samples loaded says so: " + t2.last);
                    empty.model.removeListener (&t2);
                    m.removeListener (&toasts);
                }
                m.deleteAllSamples();
                render (4, *proc);
                recDir.deleteRecursively();
                sessDir.deleteRecursively();
                if (auto* ed = editor.get())
                {
                    // Kill Pad follows the badge: selected pads at once; with none selected all of them, after "Sure?"
                    std::function<TextButton* (Component&)> findKill = [&] (Component& c) -> TextButton*
                    {
                        if (auto* b = dynamic_cast<TextButton*> (&c); b != nullptr && (b->getButtonText() == "Kill Pad" || b->getButtonText() == "Sure?")) return b;
                        for (auto* ch : c.getChildren()) if (auto* r = findKill (*ch)) return r;
                        return nullptr;
                    };
                    if (auto* kill = findKill (*ed))
                    {
                        const auto n = m.pads.size();
                        const int victim = m.pads.back().id;
                        m.setSelection ({ victim }, victim);
                        kill->onClick();
                        check (m.pads.size() == n - 1 && m.getPad (victim) == nullptr, "Kill Pad with one selected: deleted at once");
                        m.setSelection ({}, -1);
                        Thread::sleep (650);
                        kill->onClick();
                        check (m.pads.size() == n - 1 && kill->getButtonText() == "Sure?", "Kill Pad with none selected: asks first (Sure?)");
                        kill->onClick();   // less than 0.6 s later: does not count
                        check (m.pads.size() == n - 1, "a second click less than 0.6 s later does not delete all");
                        Thread::sleep (650);
                        kill->onClick();
                        check (m.pads.empty(), "Sure? clicked again: all pads deleted");
                    }
                    else check (false, "Kill Pad button found");
                }
                {   // Background image (guide §3): dropped on the window, also over a pad
                    Image im (Image::RGB, 400, 200, true, SoftwareImageType());   // left half red, right half blue
                    { Graphics g (im); g.fillAll (Colours::red); g.setColour (Colours::blue); g.fillRect (200, 0, 200, 200); }
                    imageFile = dir.getChildFile ("Score.PNG");
                    { FileOutputStream os (imageFile); os.setPosition (0); os.truncate(); PNGImageFormat().writeImageToStream (im, os); }
                    if (m.pads.empty()) m.addNewPad();
                    m.removeFieldImage();
                    libBefore = (int) m.library.size();
                    m.addListener (&toasts);
                    auto* ed = dynamic_cast<LaukiEditor*> (editor.get());
                    ed->setSize (1280, 950);
                    check (ed->isInterestedInFileDrag ({ imageFile.getFullPathName() }), "an image can be dropped");
                    ed->filesDropped ({ imageFile.getFullPathName() }, 400, 400);
                }
                ++step; return;
            }
            case 24:
            {
                if (! waitFor (m.fieldImage.image.isValid(), "image read")) return;
                auto& ic = *findComp<lauki::InspectorContent> (*editor);
                auto& arena = *findComp<lauki::ArenaComponent> (*editor);
                check (m.fieldImage.name == "Score.PNG" && (int) m.library.size() == libBefore, "a dropped image is the background, not a sound");
                check (std::abs (m.fieldImage.amount - 0.35f) < 0.001f && ! m.fieldImage.crop, "35 %, Stretch");
                check (ic.idealHeight() <= ic.getParentHeight() + 60, "the panel with an image: " + String (ic.idealHeight()) + " px");
                snapshot ("editor_image.png");
                m.setImageAmount (1.0f);
                check (m.isFieldDark(), "a dark image: white guides");
                snapshot ("editor_image_dark.png");
                m.guidesVisible = false; m.notifySettings();
                auto at = [&arena] (float x, float y)
                {
                    const auto shot = arena.createComponentSnapshot (arena.getLocalBounds(), true, 1.0f);
                    return shot.getPixelAt ((int) (x * (float) shot.getWidth()), (int) (y * (float) shot.getHeight()));
                };
                auto isRed = [] (Colour c) { return c.getRed() > 200 && c.getBlue() < 60; };
                auto isBlue = [] (Colour c) { return c.getBlue() > 200 && c.getRed() < 60; };
                check (isRed (at (0.004f, 0.004f)) && isRed (at (0.49f, 0.996f)) && isBlue (at (0.51f, 0.004f)), "Stretch: the whole image, corner to corner; G does not hide it");
                m.setImageCrop (true);
                check (isRed (at (0.004f, 0.004f)) && isBlue (at (0.996f, 0.996f)), "Crop: fills the field");
                m.setImageAmount (0.0f);
                check (at (0.004f, 0.004f) == m.background, "Amount 0: only the colour");
                m.setImageAmount (0.5f);
                m.guidesVisible = true; m.notifySettings();
                // sessions and the plugin state link it, like the samples: no image data
                const auto js = m.toSessionJson();
                check (js["global"]["image"]["path"].toString() == imageFile.getFullPathName() && ! js["global"]["image"].hasProperty ("data"), "the session links the image");
                sessFile = dir.getChildFile ("with image.json");
                sessFile.replaceWithText (JSON::toString (js));
                proc->getStateInformation (state);
                proc2 = std::make_unique<LaukiProcessor>();
                proc2->setStateInformation (state.getData(), (int) state.getSize());
                auto bad = dir.getChildFile ("bad.jpg");
                bad.replaceWithText ("this is not a picture");
                m.loadFieldImage (bad);
                ++step; return;
            }
            case 25:
            {
                auto& m2 = proc2->model;
                if (! waitFor (! m.isLoadingImage() && m2.fieldImage.image.isValid(), "image back from the plugin state")) return;
                check (toasts.last.contains ("Could not read \"bad.jpg\"") && toasts.error && m.fieldImage.name == "Score.PNG", "a bad image file: an error, and the image stays");
                check (m2.fieldImage.crop && std::abs (m2.fieldImage.amount - 0.5f) < 0.001f, "plugin state: the image, Amount and Fit");
                m2.applySession (sessIdx (m2, "1 Calm.json"));
                check (m2.hasFieldImage(), "a preset keeps the user's image");
                m2.resetToDefault();
                check (! m2.hasFieldImage(), "reset to default removes it");
                // the file is gone: the plain colour, an error, and the link stays in the session
                imageFile.deleteFile();
                m.removeFieldImage();
                m.loadSessionFiles ({ sessFile });
                check (toasts.error && toasts.last.contains ("background image not found: Score.PNG") && m.hasFieldImage() && ! m.fieldImage.image.isValid()
                           && m.toSessionJson()["global"]["image"]["path"].toString() == imageFile.getFullPathName(), "image not found: an error, and the link stays: " + toasts.last);
                m.newSession();
                check (! m.hasFieldImage(), "new session removes it");
                m.importAudioFiles ({ wavA });
                ++step; return;
            }
            case 26:
            {
                if (! waitFor (! m.library.empty(), "a sound for the next tests")) return;
                m.stopAll();
                // ---- Play / Stop, moving pads and Esc (guide §3)
                auto* ed = dynamic_cast<LaukiEditor*> (editor.get());
                auto& arena = *findComp<lauki::ArenaComponent> (*ed);
                auto& bar = *findComp<lauki::TopBar> (*ed);
                arena.buttonIsDown = [] { return true; };   // there is no real mouse here
                auto key = [&] (KeyPress k) { ed->keyPressed (k); ed->keyStateChanged (false); };
                const KeyPress esc (KeyPress::escapeKey), space (KeyPress::spaceKey, ModifierKeys(), ' ');
                auto button = [&] (const String& title) -> Button*
                {
                    for (auto* c : bar.getChildren()) if (auto* b = dynamic_cast<Button*> (c)) if (b->getTitle() == title || b->getButtonText() == title) return b;
                    return nullptr;
                };
                const int smp = m.library.front()->id;
                for (int i = 0; i < 6; ++i) { auto& p = m.pads[(size_t) i]; p.sampleId = smp; p.loop = i != 2; p.muted = false; p.gate = false; p.setLocked (false); m.padsChanged ({ p.id }); }
                const int a = m.pads[0].id, b = m.pads[1].id, shot = m.pads[2].id, c = m.pads[3].id;
                auto pump = [&] (int n) { render (n, *proc); ed->createComponentSnapshot ({ 0, 0, 8, 8 }); };

                bar.tick();   // the editor's timer may not have run since the stop
                check (button ("Play") != nullptr && button ("Stop") == nullptr, "in silence the button says Play");
                m.triggerPadAction (a); m.triggerPadAction (b); m.triggerPadAction (shot);
                key (space);
                check (! m.isPlaying() && render (30, *proc) >= 0 && render (6, *proc) < 1.0e-4f, "Space stops everything");
                key (space);
                check (m.isPadLooping (a) && m.isPadLooping (b) && ! m.isPadSounding (shot) && render (10, *proc) > 0.01f, "Space again: the loops that were on, not the one-shot");
                check (button ("Stop") != nullptr, "while something sounds the button says Stop");
                snapshot ("editor_playstop.png");
                ed->keyPressed (space); ed->keyPressed (space); ed->keyPressed (space); ed->keyStateChanged (false);
                check (! m.isPlaying(), "Space held (key repeat): only once");
                m.triggerPadAction (c);
                check (m.isPadLooping (c), "a click on a pad sounds after Stop");
                if (auto* pb = button ("Play")) pb->onClick(); else { bar.tick(); if (auto* sb = button ("Stop")) sb->onClick(); }
                check (! m.isPlaying(), "the button stops too");
                key (space);
                check (m.isPadLooping (c) && ! m.isPadLooping (a), "Play starts the loops of the last Stop, not the earlier ones");
                key (space);
                m.setSelection ({ c }, c); m.deleteSelectedPads();
                toasts.last.clear();
                key (space);
                check (! m.isPlaying() && toasts.last.startsWith ("Nothing to play again"), "the remembered pad was deleted: a message, no sound");

                // Ctrl / Cmd + drag moves; without moving it selects
                m.resetPadPositions();
                m.setSelection ({}, a);
                auto centre = [&] (int id)
                {
                    for (float py = 0; py < (float) arena.getHeight(); py += 4)
                        for (float px = 0; px < (float) arena.getWidth(); px += 4)
                            if (arena.padIdAt ({ px, py }) == id) return Point<float> (px + 8, py + 8);
                    return Point<float>();
                };
                auto ev = [&] (Point<float> pt, int flags)
                {
                    return MouseEvent (Desktop::getInstance().getMainMouseSource(), pt, ModifierKeys (flags), 0, 0, 0, 0, 0, &arena, &arena, Time::getCurrentTime(), pt, Time::getCurrentTime(), 1, false);
                };
                const int ctrl = ModifierKeys::commandModifier | ModifierKeys::leftButtonModifier, left = ModifierKeys::leftButtonModifier;
                const auto pa = centre (a), pb = centre (b);
                auto x = [&] (int id) { return m.getPad (id)->x; };
                arena.mouseDown (ev (pa, ctrl));
                const bool notYet = m.selectedIds.empty();
                arena.mouseDrag (ev (pa.translated (2, 0), ctrl)); arena.mouseUp (ev (pa.translated (2, 0), ctrl));
                check (notYet && m.selectedIds == std::set<int> { a } && ! m.isPlaying(), "Ctrl + click selects at mouse up, without sound");
                arena.mouseDown (ev (pb, ctrl)); arena.mouseUp (ev (pb, ctrl));
                check (m.selectedIds == std::set<int> ({ a, b }), "Ctrl + click adds");
                const float xa = x (a), xb = x (b), xs = x (shot);
                arena.mouseDown (ev (pa, ctrl)); arena.mouseDrag (ev (pa.translated (30, 12), ctrl)); arena.mouseUp (ev (pa.translated (30, 12), ctrl));
                check (x (a) > xa && std::abs ((x (a) - xa) - (x (b) - xb)) < 1e-4f && x (shot) == xs && m.selectedIds.size() == 2 && ! m.isPlaying(),
                       "Ctrl + drag on a selected pad moves the whole selection, without sound");
                const float xa2 = x (a);
                arena.mouseDown (ev (centre (a), ctrl)); arena.mouseDrag (ev (centre (a).translated (60, 0), ctrl));
                const bool moving = x (a) > xa2;
                key (esc);
                check (moving && std::abs (x (a) - xa2) < 1e-6f && m.selectedIds.size() == 2, "Esc while moving: back where they were, still selected");
                arena.mouseUp (ev (pa, ctrl));
                const float xs2 = x (shot);
                const auto ps = centre (shot);
                arena.mouseDown (ev (ps, ctrl)); arena.mouseDrag (ev (ps.translated (0, 20), ctrl)); arena.mouseUp (ev (ps, ctrl));
                check (m.selectedIds == std::set<int> { shot } && std::abs (x (shot) - xs2) < 1e-4f, "Ctrl + drag on a pad that is not selected moves only that one");
                m.getPad (shot)->setLocked (true); toasts.last.clear();
                const float ys = m.getPad (shot)->y;
                arena.mouseDown (ev (centre (shot), ctrl)); arena.mouseDrag (ev (centre (shot).translated (0, 40), ctrl)); arena.mouseUp (ev (ps, ctrl));
                check (m.getPad (shot)->y == ys && toasts.last.isEmpty(), "a locked pad does not move");
                m.getPad (shot)->setLocked (false);

                // Esc: one thing at a time, and it never stops the sound
                m.stopAll(); m.triggerPadAction (a, true);
                m.setSelection ({ a, b }, a);
                ed->keyPressed (KeyPress ('h', ModifierKeys(), 'h')); key (KeyPress ('v', ModifierKeys(), 'v'));   // V does nothing under Help
                if (! ed->isFullScreenMode()) { key (esc); key (KeyPress ('v', ModifierKeys(), 'v')); }
                check (ed->isFullScreenMode() && m.selectedIds.size() == 2, "Esc closes Help and keeps the selection");
                ed->keyPressed (esc); ed->keyPressed (esc); ed->keyPressed (esc);
                check (! ed->isFullScreenMode() && m.selectedIds.size() == 2, "Esc held leaves full screen, and nothing else");
                ed->keyStateChanged (false);
                arena.mouseDown (ev ({ 2, 2 }, left)); arena.mouseDrag (ev ({ (float) arena.getWidth(), (float) arena.getHeight() }, left));
                const bool boxed = m.selectedIds.size() > 2;
                key (esc);
                check (boxed && m.selectedIds.size() == 2, "Esc while box-selecting: the selection of before");
                arena.mouseUp (ev ({ 2, 2 }, 0));
                // a silent pad away from the others: the only thing that changes on it is the blue frame
                const int alone = m.pads[100].id, other = m.pads[140].id;
                const auto area = Rectangle<int> (44, 44).withCentre (centre (alone).toInt());
                auto look = [&] { return arena.createComponentSnapshot (area, true, 1.0f); };
                auto same = [] (const Image& i1, const Image& i2)
                {
                    for (int py = 0; py < i1.getHeight(); ++py) for (int px = 0; px < i1.getWidth(); ++px) if (i1.getPixelAt (px, py) != i2.getPixelAt (px, py)) return false;
                    return true;
                };
                m.setSelection ({ alone }, alone);
                const auto framed = look();
                key (esc);
                const auto cleared = look();
                check (m.selectedIds.empty(), "Esc clears the selection");
                m.setSelection ({ other }, other);
                check (! same (framed, cleared) && same (cleared, look()), "...and no pad keeps the blue frame");
                m.setSelection ({}, a);
                m.triggerPadAction (a, true);
                for (int i = 0; i < 5; ++i) key (esc);
                check (m.isPadLooping (a) && render (10, *proc) > 0.01f, "Esc many times: it goes on sounding");
                key (KeyPress ('m', ModifierKeys(), 'm'));
                arena.mouseDown (ev (centre (b), left));
                const float xb2 = x (b);
                arena.mouseDrag (ev (centre (b).translated (40, 0), left)); arena.mouseUp (ev (pb, 0));
                check (x (b) == xb2, "there is no move mode any more");
                m.stopAll();
                pump (4);

                {   // right-button drag: the sound, or all with Shift; the label at the pointer says which
                    m.stopAll();
                    auto &src = m.pads[0], &dst = m.pads[1], &none = m.pads[4];
                    m.setSelection ({}, src.id);
                    const int right = ModifierKeys::rightButtonModifier, shift = ModifierKeys::shiftModifier;
                    auto prepare = [&]
                    {
                        src.sampleId = smp; src.volumeDb = -9; src.loop = true; src.loopGap = 0.7f; src.detune = 0.5f; src.gate = true; src.reverse = true; src.muted = true;
                        dst.sampleId = 0; dst.volumeDb = -2; dst.loop = false; dst.loopGap = 0; dst.detune = 0; dst.gate = false; dst.reverse = false; dst.muted = false;
                        dst.lockPan = true; src.lockPan = false;
                    };
                    const auto from = centre (src.id), to = centre (dst.id);
                    const float dx = dst.x, dy = dst.y;
                    prepare();
                    arena.mouseDown (ev (from, right)); arena.mouseDrag (ev (to, right));
                    const String l1 = arena.soundLabel();
                    arena.mouseUp (ev (to, right));
                    check (l1 == "copy sound" && dst.sampleId == smp && dst.reverse && dst.volumeDb == -2 && ! dst.loop && ! dst.gate, "right-drag: only the sound: " + toasts.last);
                    prepare();
                    arena.mouseDown (ev (from, right)); arena.mouseDrag (ev (to, right)); arena.mouseDrag (ev (to, right | shift));
                    const String l2 = arena.soundLabel();
                    snapshot ("editor_copy_all.png");
                    arena.mouseUp (ev (to, right));   // what counts is the label at the release
                    check (l2 == "copy all" && dst.sampleId == smp && dst.volumeDb == -9 && dst.loop && dst.loopGap == 0.7f && dst.detune == 0.5f && dst.gate && dst.reverse,
                           "right-drag with Shift: the sound and every setting");
                    check (dst.x == dx && dst.y == dy && ! dst.muted && dst.lockPan && m.selectedIds.empty() && toasts.last == "Pad 1 copied to pad 2.", "...but not the place, the mute, the locks or the selection: " + toasts.last);
                    none.sampleId = 0; none.pending.reset(); none.volumeDb = -5;
                    arena.mouseDown (ev (centre (none.id), right)); arena.mouseDrag (ev (to, right));
                    const String l3 = arena.soundLabel();
                    arena.mouseUp (ev (to, right));
                    check (l3 == "copy all" && dst.sampleId == 0 && dst.volumeDb == -5, "from a pad without a sample: always all");
                    prepare(); src.gate = false; src.muted = false; src.lockPan = dst.lockPan = false;
                    dst.sampleId = smp; dst.loop = true;
                    m.padsChanged ({ src.id, dst.id });
                    m.triggerPadAction (dst.id, true);
                    m.copyAll (src.id, { dst.id });
                    check (m.isPadLooping (dst.id), "a pad that was looping goes on with the new sound");
                    m.stopAll();
                }

                {   // a click on the panel gives the keys to no menu (guide §10)
                    String bad;
                    std::function<void (Component&)> walk = [&] (Component& cc)
                    {
                        if (! cc.getWantsKeyboardFocus() && cc.getMouseClickGrabsKeyboardFocus() && dynamic_cast<ComboBox*> (cc.getParentComponent()) == nullptr) bad << typeid (cc).name() << " ";
                        for (auto* ch : cc.getChildren()) walk (*ch);
                    };
                    walk (*findComp<lauki::InspectorContent> (*ed));   // (the text of a menu passes the click to the menu)
                    check (bad.isEmpty(), "the parts of the panel that take no keys leave the focus where it was " + bad);
                }

                {   // Gate, Loop, Reverse (as the SP-303), sweep, playhead and gap
                    m.stopAll(); m.resetPadPositions(); render (4, *proc);
                    auto &p1 = m.pads[60], &p2 = m.pads[61], &p3 = m.pads[62], &far = m.pads[200];
                    for (auto* p : { &p1, &p2, &p3, &far }) { p->sampleId = smp; p->gate = false; p->loop = true; p->reverse = false; p->loopGap = 0; p->detune = 0; p->muted = false; }
                    p2.loop = false;
                    m.padsChanged ({ p1.id, p2.id, p3.id });
                    const auto c1 = centre (p1.id), c2 = centre (p2.id), c3 = centre (p3.id);
                    const auto away = centre (far.id);
                    // a sweep only starts sounds
                    m.triggerPadAction (p3.id, true);
                    arena.mouseDown (ev (c1, left)); arena.mouseDrag (ev (c2, left)); arena.mouseDrag (ev (c3, left)); arena.mouseDrag (ev (c1, left));
                    check (m.isPadLooping (p1.id) && m.isPadSounding (p2.id) && m.isPadLooping (p3.id), "a sweep over loops that sound does not stop them, back over the first one either");
                    arena.mouseUp (ev (c1, 0));
                    arena.mouseDown (ev (c1, left)); arena.mouseUp (ev (c1, 0));
                    check (! m.isPadLooping (p1.id) && m.isPadLooping (p3.id), "a click on a loop stops that one");
                    m.stopAll();
                    // many pads at once
                    std::vector<int> many;
                    for (int i = 0; i < 40; ++i) { auto& p = m.pads[(size_t) (100 + i)]; p.sampleId = smp; p.loop = true; p.gate = false; p.volumeDb = -30; many.push_back (p.id); }
                    m.padsChanged (many);
                    for (int id : many) m.triggerPadAction (id, true);
                    render (10, *proc);
                    int on = 0; for (int i = 0; i < 40; ++i) on += proc->dsp.status.loopPhase[(size_t) m.getPad (many[(size_t) i])->slot].load() >= 0 ? 1 : 0;
                    check (on == 40, "40 pads loop at once (before, 12): " + String (on));
                    m.stopAll(); render (10, *proc);

                    // 40 loops started one after another; Stop and Play: as spread as they were, not all on the same instant
                    {
                        const auto before = m.pads;
                        for (int id : many) { auto* p = m.getPad (id); p->x = 0; p->y = 0; p->trimStart = 0; p->trimEnd = 1; }
                        m.padsChanged (many);
                        auto peak = [&] { float mx = 0; for (int b = 0; b < 20; ++b) { proc->processBlock (buf, midi); mx = std::max (mx, buf.getMagnitude (0, buf.getNumSamples())); } return mx; };
                        for (int id : many) m.triggerPadAction (id, true);
                        const float together = peak();
                        for (size_t i = 0; i < many.size(); ++i) m.setPlayPhaseForTest (many[i], std::fmod ((float) i * 0.618034f, 1.0f));
                        m.togglePlay(); render (10, *proc);
                        const bool stopped = ! m.isPlaying();
                        m.togglePlay();
                        const float spread = peak();
                        bool places = true;
                        for (size_t i = 0; i < many.size(); ++i)
                        {
                            const float want = std::fmod ((float) i * 0.618034f + 20.0f * 512.0f / 48000.0f, 1.0f);
                            const float d = std::abs (proc->dsp.status.loopPhase[(size_t) m.getPad (many[i])->slot].load() - want);
                            places &= std::min (d, 1.0f - d) < 0.05f;
                        }
                        check (stopped && places, "Play after Stop: each of the 40 loops goes on from where it was");
                        check (spread < together * 0.6f, "...so they do not add up on the same instant: peak " + String (spread, 3) + ", all together " + String (together, 3));
                        m.stopAll(); render (10, *proc);
                        for (int id : many) for (auto& b : before) if (b.id == id) { auto* p = m.getPad (id); p->x = b.x; p->y = b.y; p->trimStart = b.trimStart; p->trimEnd = b.trimEnd; }
                        m.padsChanged (many);
                    }
                    // the playhead, in every mode: x of the red line over the pad
                    auto redAt = [&] (const lauki::Pad& p, int w) -> int
                    {
                        const auto c = arena.padCentre (p.id);
                        const auto img = arena.createComponentSnapshot (Rectangle<int> ((int) c.x - 14, (int) c.y + 6, w, 1), true, 1.0f);
                        for (int px = 0; px < img.getWidth(); ++px) { const auto q = img.getPixelAt (px, 0); if (q.getRed() > 200 && q.getGreen() < 70 && q.getBlue() < 100) return px; }
                        return -1;
                    };
                    struct Case { bool loop, rev, gate; };
                    for (auto k : { Case { false, false, false }, { false, true, false }, { true, false, false }, { true, true, false }, { false, false, true }, { true, true, true } })
                    {
                        p1.loop = k.loop; p1.reverse = k.rev; p1.gate = k.gate; m.padsChanged ({ p1.id });
                        m.triggerPadAction (p1.id, true);
                        m.setPlayPhaseForTest (p1.id, 0.25f);
                        const int x1 = redAt (p1, 28);
                        m.setPlayPhaseForTest (p1.id, 0.75f);
                        const int x2 = redAt (p1, 28);
                        check (x1 >= 0 && x2 >= 0 && (k.rev ? x1 > x2 + 8 : x2 > x1 + 8), String ("playhead: ") + (k.loop ? "loop" : "one-shot") + (k.rev ? ", reverse" : "") + (k.gate ? ", gate" : "") + " (" + String (x1) + ", " + String (x2) + ")");
                        m.stopAll();
                    }
                    m.triggerPadAction (p1.id, true); m.padAnimation = false; m.setPlayPhaseForTest (p1.id, 0.5f);
                    check (redAt (p1, 28) < 0, "no playhead with Pad animation off");
                    m.padAnimation = true; m.stopAll();
                    // the gap: a piece as high as the pad; in reverse the line runs from right to left there too
                    p1.gate = false; p1.loop = true; p1.loopGap = 4.0f;
                    for (bool rev : { false, true })
                    {
                        p1.reverse = rev; m.padsChanged ({ p1.id });
                        m.triggerPadAction (p1.id, true);
                        m.setPlayPhaseForTest (p1.id, 0.6f, 0.5f);
                        const int x1 = redAt (p1, 60);
                        m.setPlayPhaseForTest (p1.id, 0.9f, 0.5f);
                        const int x2 = redAt (p1, 60);
                        check (x1 >= 27 && x2 >= 27 && (rev ? x1 > x2 + 6 : x2 > x1 + 6), String ("the gap") + (rev ? " in reverse" : "") + " (" + String (x1) + ", " + String (x2) + ")");
                        m.stopAll();
                    }
                    const auto pc = arena.padCentre (p1.id);
                    check (arena.padIdAt (pc.translated (13.0f + 8.0f, 12.0f)) == p1.id && arena.padIdAt (pc.translated (13.0f + 8.0f, 16.0f)) != p1.id, "the piece of the gap is part of the pad, as high as it");

                    // the panel: three switches, and PAN | PITCH
                    auto& ic = *findComp<lauki::InspectorContent> (*ed);
                    auto toggles = findAll<lauki::MultiToggle> (ic);
                    check (toggles.size() == 2, "GATE | LOOP | REVERSE and PAN | PITCH");
                    auto press = [&] (lauki::MultiToggle& t, int part)
                    {
                        const auto at = t.part (part).getCentre();
                        t.mouseDown (MouseEvent (Desktop::getInstance().getMainMouseSource(), at, ModifierKeys (left), 0, 0, 0, 0, 0, &t, &t, Time::getCurrentTime(), at, Time::getCurrentTime(), 1, false));
                    };
                    using MT = lauki::MultiToggle;
                    auto &mode = *toggles[0], &lock = *toggles[1];
                    p1.reverse = false; p1.loopGap = 0; p1.setLocked (false); p2.setLocked (false); p2.gate = false; p2.reverse = false;
                    m.setSelection ({ p1.id, p2.id }, p1.id);   // p1 loops, p2 does not
                    check (mode.get (0) == MT::Off && mode.get (1) == MT::Mixed && mode.get (2) == MT::Off, "two pads: Loop is mixed");
                    press (mode, 0); press (mode, 1); press (mode, 2); press (lock, 0);
                    check (p1.gate && p2.gate && p1.loop && p2.loop && p1.reverse && p2.reverse && p1.lockPan && p2.lockPan && ! p1.lockPitch, "a click sets both pads: gate, loop, reverse, pan lock");
                    press (lock, 1);
                    check (p1.locked() && lock.get (0) == MT::On && lock.get (1) == MT::On, "PAN and PITCH: the old Lock");
                    press (mode, 0); press (mode, 1); press (lock, 0); press (lock, 1);
                    check (! p1.gate && ! p2.loop && ! p1.lockPan && ! p1.lockPitch, "and off again");

                    // the title row: the states of the pad and the name of its sample never overlap
                    p1.loop = p1.reverse = p1.muted = true; p1.gate = false; p1.lockPan = true;
                    for (int states = 4; states >= 1; --states)
                    {
                        if (states == 3) p1.lockPan = false;
                        if (states == 2) p1.muted = false;
                        if (states == 1) p1.reverse = false;
                        m.setSelection ({ p1.id }, p1.id); m.triggerPadAction (p1.id, true); m.padsChanged ({ p1.id }); ic.tick();
                        auto badges = findAll<lauki::Badge> (ic);
                        int overlaps = 0, inRow = 0;
                        for (auto* a : badges) for (auto* b : badges)
                            if (a != b && a->isVisible() && b->isVisible() && a->getY() == b->getY() && a->getY() < 30) { ++inRow; overlaps += a->getBounds().intersects (b->getBounds()) ? 1 : 0; }
                        check (inRow > 0 && overlaps == 0, "title row of a pad with " + String (states) + " states: no overlap");
                        if (states == 4) snapshot ("editor_badges4.png");
                        if (states == 2) snapshot ("editor_badges2.png");
                    }
                    m.stopAll(); p1.reverse = false;

                    // sessions of before: momentary is Gate, retrigger goes, the detune stays inside +/-100 cents
                    auto js = JSON::parse (JSON::toString (m.toSessionJson()));
                    auto* o = js["pads"][0].getDynamicObject();
                    check (! o->hasProperty ("retrigger") && ! o->hasProperty ("momentary"), "sessions do not write the old names");
                    o->setProperty ("retrigger", true); o->setProperty ("momentary", true); o->setProperty ("detune", 7.0); o->setProperty ("locked", true); o->setProperty ("loop", true); o->removeProperty ("gate");
                    auto oldOwn = std::make_unique<LaukiProcessor>(); auto& old = *oldOwn; String err;
                    check (old.model.applySessionJson (js, err) && old.model.pads[0].gate && old.model.pads[0].loop && old.model.pads[0].detune == 1.0f && old.model.pads[0].locked(),
                           "a session of v0.3.2 opens: momentary -> Gate, detune limited, locked " + err);
                    const auto back = old.model.toSessionJson();
                    check ((bool) back["pads"][0]["gate"], "and is written with gate");

                    // a picture of every mode
                    m.setSelection ({}, p1.id);
                    for (int i = 0; i < 12; ++i)
                    {
                        auto& p = m.pads[(size_t) (32 + i)];
                        p.sampleId = smp; p.volumeDb = -20; p.x = -0.8f + 0.14f * (float) i; p.y = 0.75f;
                        p.gate = (i & 1) != 0; p.loop = i >= 4; p.reverse = (i & 2) != 0; p.loopGap = i >= 8 ? (i < 10 ? 0.3f : 4.0f) : 0; p.setLocked (false); p.lockPan = i == 5; p.lockPitch = i == 6;
                        m.padsChanged ({ p.id }); m.triggerPadAction (p.id, true); m.setPlayPhaseForTest (p.id, i == 9 || i == 11 ? 0.8f : 0.3f, i >= 8 ? 0.5f : 1.0f);
                    }
                    m.setSelection ({ m.pads[42].id, m.pads[43].id }, m.pads[43].id);
                    snapshot ("editor_modes.png");
                    m.stopAll(); m.setSelection ({}, p1.id);
                    toasts.last.clear();
                }

                // the top bar: the two icons are the last, the numbers go first in a narrow window
                auto *panelB = button ("Hide Panel"), *fullB = button ("Full Screen");
                check (panelB != nullptr && fullB != nullptr && panelB->getButtonText().isEmpty() && fullB->getButtonText().isEmpty()
                           && fullB->getRight() == bar.getWidth() - 14 && panelB->getRight() == fullB->getX() - 8 && panelB->getWidth() == 32, "Panel and Full Screen: icons, the last two of the bar");
                for (int w : { 730, 760, 900, 1000, 1200 })
                {
                    ed->setSize (std::max (w, 760), 700);
                    if (w < 760) bar.setSize (w, bar.getHeight());   // narrower than the window lets: as with the wider fonts of macOS
                    bool ok = true; int left_ = 0;
                    for (auto* ch : bar.getChildren()) if (ch->isVisible())
                    {
                        ok &= bar.getLocalBounds().contains (ch->getBounds()) && ! ch->getBounds().isEmpty();
                        for (auto* o : bar.getChildren()) if (o != ch && o->isVisible()) ok &= ! o->getBounds().intersects (ch->getBounds());
                        ++left_;
                    }
                    check (ok && fullB->isVisible() && panelB->isVisible() && (button ("Play") != nullptr || button ("Stop") != nullptr), "top bar at " + String (w) + ": nothing overlaps (" + String (left_) + " parts)");
                    snapshot ("bar_" + String (w) + ".png");
                    if (w < 760) ed->resized();
                }
                ed->setSize (1280, 950);
                m.newSession();
                m.deleteAllSamples();
                {   // loud: a full-scale square, 1 s
                    const File f = dir.getChildFile ("loud.wav");
                    writeFloat (f, [] (int i) { return (i / 50) % 2 == 0 ? 1.0f : -1.0f; });
                    m.importAudioFiles ({ f });
                }
                step = 30; return;
            }
            case 30:
            {
                if (! waitFor (m.library.size() == 1, "the limiter's sample")) return;
                auto* ed = dynamic_cast<LaukiEditor*> (editor.get());
                auto& ct = *findComp<lauki::InspectorContent> (*ed);
                auto param = [&] (const char* id) { return proc->apvts.getRawParameterValue (id)->load(); };
                auto set = [&] (const char* id, float v) { auto* p = proc->apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
                auto peakOf = [&] (int blocks = 100) { float pk = 0; for (int k = 0; k < blocks; ++k) { render (1, *proc); pk = std::max (pk, buf.getMagnitude (0, 512)); } return pk; };
                // ---- the limiter at the output (ixi guide §6)
                m.stopAll(); render (40, *proc);
                const int late = ixi::Limiter::latency (48000);
                check (param ("limiter") > 0.5f && proc->getLatencySamples() == late, "the limiter is on by default, 3 ms late (" + String (late) + ")");
                for (int i = 0; i < 4; ++i)
                {
                    auto& p = m.pads[(size_t) i]; p.sampleId = m.library.front()->id; p.loop = true; p.gate = p.muted = p.reverse = false; p.volumeDb = -3; p.x = 0; p.y = 0; p.detune = p.loopGap = 0;
                    m.padsChanged ({ p.id }); m.triggerPadAction (p.id, true);
                }
                set ("limiter", 0.0f);
                peakOf (60);
                const float off = peakOf();
                check (off > 1.5f && proc->getLatencySamples() == late, "off: four loud pads go over 0 dBFS (" + String (off, 2) + ")");
                check (! (bool) m.toSessionJson()["global"]["limiter"], "the session says off");
                MemoryBlock offState; proc->getStateInformation (offState);
                set ("limiter", 1.0f);
                peakOf (400);
                float l = 0, r = 0;
                m.takePeaks (l, r);
                File out; String err;
                check (proc->startRecording (out, err), "Rec WAV on " + err);
                const float on = peakOf();
                proc->stopRecording();
                m.takePeaks (l, r);
                check (on <= 1.0f && on > 0.5f, "on: the output stays at 0 dBFS (" + String (on, 4) + ")");
                check (std::abs (std::max (l, r) - on) < 1e-6f, "the meters show what comes out");
                {
                    std::unique_ptr<AudioFormatReader> rd (WavAudioFormat().createReaderFor (out.createInputStream().release(), true));
                    AudioBuffer<float> w (2, 100 * 512);
                    const bool read = rd != nullptr && rd->read (&w, 0, w.getNumSamples(), 0, true, true);
                    check (read && std::abs (w.getMagnitude (0, w.getNumSamples()) - on) < 1e-3f, "Rec WAV records after the limiter");
                }
                if (! ct.cards.isOpen ("settings")) ct.toggleFold ("settings");
                Thread::sleep (1050);   // the label shows the most of the last second
                ct.tick(); peakOf (10); Thread::sleep (1050); ct.tick();
                auto label = [&]() -> lauki::Badge* { for (auto* b : findAll<lauki::Badge> (ct)) if (b->isVisible() && b->getTooltip().startsWith ("The limiter is working")) return b; return nullptr; };
                auto* lb = label();
                check (lb != nullptr && lb->getText().endsWith (" dB") && std::abs (lb->getText().getFloatValue() + Decibels::gainToDecibels (off)) < 2.0f,
                       "the panel says how much the limiter takes off: " + (lb != nullptr ? lb->getText() : String ("nothing")) + " (" + String (-Decibels::gainToDecibels (off), 1) + " dB)");
                if (lb != nullptr)
                {
                    bool alone = ! lb->getBounds().isEmpty() && ct.getLocalBounds().contains (lb->getBounds());
                    for (auto* ch : ct.getChildren()) if (ch != lb && ch->isVisible()) alone &= ! ch->getBounds().intersects (lb->getBounds());
                    check (alone, "and it touches nothing");
                }
                snapshot ("limiter.png");
                ct.toggleFold ("settings");
                lb = label();
                check (lb == nullptr || lb->getBounds().isEmpty(), "SETTINGS closed: no label out of its place");
                ct.toggleFold ("settings");
                m.stopAll(); peakOf (100);   // 1 s: the volume is still coming back, but nothing sounds
                ct.tick(); Thread::sleep (1050); peakOf (4); ct.tick();
                check (label() == nullptr, "in silence: nothing next to its name");
                // off comes back with the state; a state or a session from before it: on
                proc->setStateInformation (offState.getData(), (int) offState.getSize());
                check (param ("limiter") < 0.5f, "off comes back with the plugin state");
                {
                    auto root = ValueTree::fromXml (*AudioProcessor::getXmlFromBinary (offState.getData(), (int) offState.getSize()));
                    auto ps = root.getChildWithName (proc->apvts.state.getType());
                    ps.removeChild (ps.getChildWithProperty ("id", "limiter"), nullptr);
                    MemoryBlock old; AudioProcessor::copyXmlToBinary (*root.createXml(), old);
                    proc->setStateInformation (old.getData(), (int) old.getSize());
                    check (param ("limiter") > 0.5f, "a state from before the limiter: on");
                }
                set ("limiter", 0.0f);
                auto js = JSON::parse (JSON::toString (m.toSessionJson()));
                js["global"].getDynamicObject()->removeProperty ("limiter");
                check (m.applySessionJson (js, err) && param ("limiter") > 0.5f, "a session from before the limiter: on");

                // ---- the wheel over a slider scrolls the panel and changes no value (guide §3)
                int wheel = 0, sliders = 0;
                for (auto* sl : findAll<Slider> (*ed)) { ++sliders; wheel += sl->isScrollWheelEnabled() ? 1 : 0; }
                {
                    const auto was = ed->getBounds();
                    for (auto& n : ct.cards.getShown()) if (! ct.cards.isOpen (n)) ct.toggleFold (n);
                    ed->setSize (was.getWidth(), 560);
                    auto* view = ct.findParentComponentOfClass<Viewport>();
                    int turned = 0, moved = 0, changed = 0;
                    for (auto* sl : findAll<Slider> (ct)) if (sl->isVisible() && ! sl->getBounds().isEmpty() && view != nullptr)
                    {
                        view->setViewPosition (0, 0);
                        auto value = [&] { return sl->isTwoValue() ? sl->getMinValue() + sl->getMaxValue() * 1000 : sl->getValue(); };
                        const double before = value();
                        MouseWheelDetails w; w.deltaX = 0.0f; w.deltaY = -0.5f; w.isReversed = w.isSmooth = w.isInertial = false;
                        const auto pt = sl->getLocalBounds().getCentre().toFloat();
                        sl->mouseWheelMove (MouseEvent (Desktop::getInstance().getMainMouseSource(), pt, ModifierKeys(), 0, 0, 0, 0, 0, sl, sl, Time::getCurrentTime(), pt, Time::getCurrentTime(), 1, false), w);
                        ++turned; moved += view->getViewPositionY() > 0 ? 1 : 0; changed += std::abs (value() - before) > 1e-9 ? 1 : 0;
                    }
                    check (wheel == 0 && turned >= 5 && moved == turned && changed == 0,
                           "the wheel over the panel's " + String (turned) + " sliders scrolls it (" + String (moved) + "), no value changes (" + String (changed) + "); " + String (sliders) + " sliders in all");
                    if (view != nullptr) view->setViewPosition (0, 0);
                    ed->setBounds (was);
                }
                // ---- Pitch Range: dragging between the thumbs moves it whole
                if (auto* rs = findComp<ixi::ui::RangeSlider> (ct))
                {
                    set ("pitchMin", -12.0f); set ("pitchMax", 5.0f); ct.syncParams();
                    auto drag = [&] (float dx)
                    {
                        const float mid = (rs->getPositionOfValue (rs->getMinValue()) + rs->getPositionOfValue (rs->getMaxValue())) * 0.5f;
                        const Point<float> a (mid, (float) rs->getHeight() * 0.5f), b (mid + dx, a.y);
                        auto ev = [&] (Point<float> p, bool dragged) { return MouseEvent (Desktop::getInstance().getMainMouseSource(), p, ModifierKeys (ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, rs, rs, Time::getCurrentTime(), a, Time::getCurrentTime(), 1, dragged); };
                        rs->mouseDown (ev (a, false)); rs->mouseDrag (ev (b, true)); rs->mouseUp (ev (b, true));
                    };
                    const float st = (rs->getPositionOfValue (36) - rs->getPositionOfValue (-36)) / 72.0f;
                    drag (7 * st);
                    const bool whole = param ("pitchMin") == -5.0f && param ("pitchMax") == 12.0f;
                    drag (500);
                    check (whole && param ("pitchMin") == 19.0f && param ("pitchMax") == 36.0f && rs->getMinValue() == 19.0, "Pitch Range dragged by its middle: it moves whole, and stops whole at the end");
                }
                else check (false, "Pitch Range is a RangeSlider");
                set ("pitchMin", -12.0f); set ("pitchMax", 12.0f);

                // ---- the state asked for by another thread while a new one is being applied: the new one, not the old cache
                {
                    struct Asks : lauki::Model::Listener
                    {
                        LaukiProcessor& p; MemoryBlock got; bool done = false;
                        explicit Asks (LaukiProcessor& x) : p (x) {}
                        void padsStructureChanged() override { if (done) return; done = true; std::thread t ([this] { p.getStateInformation (got); }); t.join(); }
                    } asks (*proc);
                    m.addListener (&asks);
                    proc->setStateInformation (offState.getData(), (int) offState.getSize());
                    m.removeListener (&asks);
                    check (asks.done && asks.got == offState, "the state asked for while a new one comes in: the new one");
                    set ("limiter", 1.0f);
                    m.stopAll();
                    MemoryBlock now; proc->getStateInformation (now);
                    check (now != offState, "...and it is not kept after that");
                }

                // ---- SAMPLING stopped just when the sound starts it: it stays stopped (ixi guide §6)
                {
                    lauki::SampleRecorder rec2;
                    rec2.prepare (48000, 256);
                    rec2.source = (int) lauki::RecSource::Output;
                    rec2.thresholdDb = -20.0f;
                    std::atomic<bool> done { false };
                    std::atomic<int> blocks { 0 };
                    std::thread audio ([&] { std::vector<float> x (256, 0.5f); while (! done) { rec2.process (x.data(), x.data(), 256); ++blocks; } });
                    int stuck = 0;
                    Random rnd (1);
                    const File f = dir.getChildFile ("race.wav");
                    for (int i = 0; i < 1500; ++i)
                    {
                        String e;
                        rec2.start (f, e);
                        for (int k = rnd.nextInt (400); --k >= 0;) std::atomic_signal_fence (std::memory_order_seq_cst);
                        rec2.stop();
                        const int b0 = blocks;
                        while (blocks < b0 + 2) Thread::yield();
                        stuck += rec2.getState() != lauki::SampleRecorder::State::Idle ? 1 : 0;
                    }
                    done = true;
                    audio.join();
                    check (stuck == 0, "SAMPLING stopped while it starts by itself: stays stopped (" + String (stuck) + " of 1500)");
                }
                // R held: once
                m.setRecSource (lauki::RecSource::Output);
                m.setRecThresholdDb (0.0f);
                const KeyPress rKey ('r', {}, 'r');
                ed->keyStateChanged (false);
                ed->keyPressed (rKey); ed->keyPressed (rKey);
                check (m.isRecorderActive(), "R held down starts sampling once");
                ed->keyStateChanged (false);
                ed->keyPressed (rKey);
                check (! m.isRecorderActive(), "R again stops it");
                ed->keyStateChanged (false);
                m.setRecThresholdDb (lauki::kRecThresholdOff);

                // ---- the sample rate changes while recording: both files end there
                check (proc->startRecording (rateFile, err), "Rec WAV on " + err);
                m.startRecorder();
                render (20, *proc);
                libBefore = (int) m.library.size();
                proc->prepareToPlay (48000, 512);     // prepared again at the same rate: they go on
                render (20, *proc);
                check (proc->isRecording() && ! m.recorder.rateChanged(), "prepared again at the same rate: the recordings go on");
                proc->prepareToPlay (44100, 512);
                render (20, *proc);                   // before anybody is told
                toasts.last = {}; toasts.error = false;
                ++step; return;
            }
            case 31:
            {
                if (! waitFor (! proc->isRecording() && (int) m.library.size() == libBefore + 1, "the rate changed: the recordings end")) return;
                check (! m.isRecorderActive(), "the sample rate changed: SAMPLING and Rec WAV end");
                {   // in red on the field, also after "Loaded rec-001"
                    auto& told = findComp<lauki::ArenaComponent> (*editor)->getToast();
                    check (told.isError() && told.text.contains ("sample rate changed"), "and it is told in red (" + told.text + ")");
                }
                std::unique_ptr<AudioFormatReader> rd (WavAudioFormat().createReaderFor (rateFile.createInputStream().release(), true));
                check (rd != nullptr && (int) rd->sampleRate == 48000 && rd->lengthInSamples == 40 * 512, "Rec WAV: only what was played at its rate");
                rd.reset (WavAudioFormat().createReaderFor (File (m.library.back()->path).createInputStream().release(), true));
                check (rd != nullptr && (int) rd->sampleRate == 48000 && rd->lengthInSamples == 40 * 512, "SAMPLING: the same");
                // waiting for the threshold: nothing to save, and it ends too
                m.setRecThresholdDb (0.0f);
                m.startRecorder();
                render (4, *proc);
                toasts.last = {}; toasts.error = false;
                proc->prepareToPlay (48000, 512);
                ++step; return;
            }
            case 32:
            {
                if (! waitFor (! m.isRecorderActive(), "the rate changed while waiting")) return;
                check (toasts.error && toasts.last.contains ("sample rate changed"), "also while waiting for Start at");
                m.setRecThresholdDb (lauki::kRecThresholdOff);
                // ---- reset to default: the field full again, every pad with a sound, those that had one keep theirs
                {
                    auto* reset = [&]() -> lauki::ConfirmButton* { for (auto* b : findAll<lauki::ConfirmButton> (*editor)) if (b->getButtonText() == "reset to default") return b; return nullptr; }();
                    const auto slots = lauki::Model::initialGridSlots();
                    auto good = [&]
                    {
                        bool ok = m.pads.size() == slots.size() && m.getPad (m.selectedPadId) != nullptr;
                        std::set<int> ids;
                        for (size_t i = 0; ok && i < m.pads.size(); ++i)
                            ok &= std::abs (m.pads[i].x - slots[i].x) < 1e-6f && std::abs (m.pads[i].y - slots[i].y) < 1e-6f && m.getSample (m.pads[i].sampleId) != nullptr && ids.insert (m.pads[i].id).second;
                        return ok;
                    };
                    m.newSession();
                    const int first = m.library.back()->id, last = m.library.front()->id;   // the back one is a silent recording
                    std::vector<int> gone; for (size_t i = 3; i < m.pads.size(); ++i) gone.push_back (m.pads[i].id);
                    m.removePads (gone);
                    m.pads[0].sampleId = first; m.pads[0].loopGap = 1; m.pads[0].x = 0.9f; m.pads[2].pending = lauki::SampleRef { "lost", 1.0, "lost.wav" }; m.padsChanged ({ m.pads[0].id });
                    m.lastSelectedSampleId = last;
                    check (reset != nullptr && reset->onConfirm != nullptr && first != last && m.pads.size() == 3, "reset to default: 3 pads left");
                    if (reset != nullptr) reset->onConfirm();
                    const bool waits = m.pads[2].sampleId == 0; m.pads[2].pending.reset(); m.pads[2].sampleId = last;
                    check (good() && waits && m.pads[0].sampleId == first && m.pads[0].loopGap == 1 && m.pads[1].sampleId == last && m.pads.back().sampleId == last,
                           "reset to default: the field full of pads, each with a sound: " + toasts.last);
                    render (400, *proc);
                    m.triggerPadAction (m.pads.back().id, true);
                    check (render (40, *proc) > 1e-4f, "...and one that came back sounds");
                    m.stopAll(); render (20, *proc);
                    m.resetToDefault();
                    // no pads and no samples at all: the sound that comes with Lauki
                    auto oOwn = std::make_unique<LaukiProcessor>(); auto& o = oOwn->model;
                    std::vector<int> all; for (auto& p : o.pads) all.push_back (p.id);
                    o.removePads (all); o.deleteAllSamples(); o.fillField();
                    bool built = o.pads.size() == slots.size() && o.library.size() == 1;
                    for (auto& p : o.pads) built &= p.sampleId == o.library.front()->id;
                    check (built, "with nothing left, reset to default brings the pads and the sound of the first start");
                    // a preset leaves few pads; new session stays as it was: empty pads
                    m.newSession();
                    check (m.pads.size() == slots.size() && m.pads[5].sampleId == 0, "new session: the same field, empty");
                }
                // ---- the cards of the panel move, and all of them fold (guide §3)
                {
                    auto* ed = dynamic_cast<LaukiEditor*> (editor.get());
                    auto& ct = *findAll<lauki::InspectorContent> (*ed).front();
                    auto* view = ct.findParentComponentOfClass<Viewport>();
                    const auto was = ed->getBounds();
                    ed->setSize (was.getWidth(), 1100);   // no scrolling meanwhile
                    const StringArray all { "pad", "control", "sampling", "sessions", "settings" };
                    auto openNow = [&] { StringArray o; for (auto& n : all) if (ct.cards.isOpen (n)) o.add (n); return o.joinIntoString (" "); };
                    auto order = [&] { return ct.cards.getShown().joinIntoString (" "); };
                    auto event = [&] (Component* c, Point<float> p, Point<float> from, int clicks, bool moved)
                    {
                        const auto t = Time::getCurrentTime();
                        return MouseEvent (Desktop::getInstance().getMainMouseSource(), p, ModifierKeys (ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, c, c, t, from, t, clicks, moved);
                    };
                    int pointer = 0; ct.cards.pointerY = [&pointer] { return pointer; };
                    auto take = [&] (const String& n, int to)
                    {
                        pointer = to;
                        auto* g = ct.cards.getGrip (n);
                        g->mouseDown (event (g, { 36, 9 }, { 36, 9 }, 1, false)); g->mouseDrag (event (g, { 36, 60 }, { 36, 9 }, 1, true));
                    };
                    auto drop = [&] (const String& n) { auto* g = ct.cards.getGrip (n); g->mouseUp (event (g, { 36, 60 }, { 36, 9 }, 1, true)); };
                    auto dbl = [&] (const String& n) { auto* g = ct.cards.getGrip (n); g->mouseDoubleClick (event (g, { 36, 9 }, { 36, 9 }, 2, false)); };
                    // every card inside the panel, one after another, 6 apart; its widgets inside it; nothing visible outside a card
                    auto tidy = [&]
                    {
                        int y = 6; bool ok = true;
                        for (auto& n : ct.cards.getShown()) { const auto b = ct.cards.getBounds (n); ok &= b.getY() == y && b.getHeight() >= 30; y = b.getBottom() + 6; }
                        ok &= ct.idealHeight() == y;
                        for (auto* c : ct.getChildren())
                        {
                            if (! c->isVisible() || c->getBounds().isEmpty()) continue;
                            bool grip = false, inside = false;
                            for (auto& n : all) { grip |= c == ct.cards.getGrip (n); inside |= ct.cards.getBounds (n).contains (c->getBounds()); }
                            ok &= grip || inside;
                        }
                        return ok;
                    };
                    m.fillField();
                    if (! m.foldSampling) ct.toggleFold ("sampling");
                    if (! m.foldSessions) ct.toggleFold ("sessions");
                    check (order() == all.joinIntoString (" ") && openNow() == "pad control settings" && tidy(), "the cards: the app's own first, the general ones below: " + order() + " (open: " + openNow() + ")");
                    m.setSelection ({ m.pads[7].id }, m.pads[7].id);
                    const int full = ct.idealHeight();
                    for (auto& n : { "pad", "control", "settings" }) ct.toggleFold (n);
                    check (openNow().isEmpty() && ct.idealHeight() == 6 + 5 * 36 && tidy(), "all of them fold: " + String (full) + " px, closed " + String (ct.idealHeight()));
                    snapshot ("cards_closed.png");
                    auto shows = [&] (const String& card, const String& text) { for (auto* b : findAll<lauki::Badge> (ct)) if (b->isVisible() && ct.cards.getBounds (card).contains (b->getBounds()) && ! b->getBounds().isEmpty() && b->getText().contains (text)) return true; return false; };
                    check (shows ("pad", m.getSample (m.pads[7].sampleId)->name.substring (0, 8)) && shows ("control", "PAD #8"), "closed, PAD tells its sample and PAD CONTROL its pads");
                    dbl ("pad"); check (openNow() == "pad", "double-click on the bar opens the card");
                    // a click on the title line, or on a badge there
                    {
                        const auto p = ct.cards.getBounds ("control").getTopLeft().toFloat() + Point<float> (30, 14);
                        ct.mouseDown (event (&ct, p, p, 1, false)); check (openNow() == "pad control", "a click on the title of PAD CONTROL opens it");
                        const auto q = ct.cards.getBounds ("control").getCentre().toFloat();
                        ct.mouseDown (event (&ct, q, q, 1, false)); check (openNow() == "pad control", "...and one on its body does nothing");
                    }
                    ct.toggleFold ("settings");
                    // the drag
                    take ("settings", ct.cards.getBounds ("pad").getY() + 5);
                    snapshot ("cards_drag.png");
                    check (order() == all.joinIntoString (" "), "nothing moves until the card is dropped");
                    ed->keyPressed (KeyPress (KeyPress::escapeKey)); ed->keyStateChanged (false);
                    drop ("settings");
                    check (order() == all.joinIntoString (" ") && m.cardOrder.isEmpty() && ! m.selectedIds.empty(), "Esc leaves the card where it was, and the pads selected");
                    take ("settings", ct.cards.getBounds ("pad").getY() + 5); drop ("settings");
                    check (order() == "settings pad control sampling sessions" && m.cardOrder == ct.cards.getShown() && tidy(), "SETTINGS dragged to the top: " + order());
                    take ("pad", ct.idealHeight() + 20); drop ("pad");
                    check (order() == "settings control sampling sessions pad" && tidy(), "PAD dragged to the end: " + order());
                    snapshot ("cards_moved.png");
                    // the state of the app, not the sessions
                    const auto js2 = JSON::toString (m.toSessionJson());
                    check (! js2.contains ("cardOrder") && ! js2.contains ("\"fold"), "the order is not in the session");
                    MemoryBlock moved; proc->getStateInformation (moved);
                    m.newSession();
                    check (order() == "settings control sampling sessions pad", "new session leaves the panel as it is");
                    m.fillField();
                    check (order() == all.joinIntoString (" ") && openNow() == "pad control settings" && m.cardOrder.isEmpty() && tidy(), "reset to default: the first order, open what is open the first time");
                    proc->setStateInformation (moved.getData(), (int) moved.getSize());
                    check (order() == "settings control sampling sessions pad" && openNow() == "pad control settings" && tidy(), "a state brings order and folds to the open panel: " + order());
                    {   // a state from v0.4.0: its three folds, no order
                        auto root = ValueTree::fromXml (*AudioProcessor::getXmlFromBinary (moved.getData(), (int) moved.getSize()));
                        auto mt = root.getChildWithName ("MODEL").isValid() ? root.getChildWithName ("MODEL") : root;
                        const bool found = mt.hasProperty ("cardOrder");
                        for (auto* p : { "cardOrder", "foldPad", "foldControl" }) mt.removeProperty (p, nullptr);
                        mt.setProperty ("foldSampling", false, nullptr); mt.setProperty ("foldSettings", true, nullptr);
                        MemoryBlock old; AudioProcessor::copyXmlToBinary (*root.createXml(), old);
                        proc->setStateInformation (old.getData(), (int) old.getSize());
                        check (found && order() == all.joinIntoString (" ") && openNow() == "pad control sampling" && tidy(), "a state of v0.4.0 keeps its three folds: " + openNow());
                        mt.setProperty ("cardOrder", "sessions,gone,pad,pad", nullptr);
                        AudioProcessor::copyXmlToBinary (*root.createXml(), old);
                        proc->setStateInformation (old.getData(), (int) old.getSize());
                        check (ct.cards.getShown().size() == 5 && order().startsWith ("sessions") && tidy(), "an order with unknown or missing cards loses none: " + order());
                    }
                    m.fillField();
                    ct.cards.pointerY = nullptr;
                    ed->setBounds (was);
                    if (view != nullptr) view->setViewPosition (0, 0);
                }
                // ---- three things that made NaN in another app's engine: 0 Hz, a parameter that is NaN, a sample with huge values
                m.newSession();
                auto finite = [&] (LaukiProcessor& p) { bool ok = true; for (int k = 0; k < 60; ++k) { render (1, p); for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) ok &= std::isfinite (buf.getSample (c, i)); } return ok; };
                auto& pad = m.pads.front();
                pad.sampleId = m.library.front()->id; pad.loop = true; pad.volumeDb = -12;
                m.padsChanged ({ pad.id }); m.triggerPadAction (pad.id, true);
                proc->prepareToPlay (0, 512);
                check (finite (*proc), "0 Hz: the output is finite");
                proc->prepareToPlay (48000, 512);
                String bad;
                for (const auto& d : lauki::PARAMS)
                {
                    auto* p = proc->apvts.getParameter (d.id);
                    p->setValueNotifyingHost (std::numeric_limits<float>::quiet_NaN());
                    const bool ok = finite (*proc);
                    p->setValueNotifyingHost (p->getDefaultValue());
                    if (! ok || ! finite (*proc) || render (60, *proc) < 1.0e-3f) bad << d.id << " ";
                }
                check (bad.isEmpty(), "a parameter that is NaN: the output is finite, and it sounds after it " + bad);
                const File f = dir.getChildFile ("huge.wav");
                writeFloat (f, [] (int i) { return i == 700 ? std::numeric_limits<float>::quiet_NaN() : (i / 50) % 2 == 0 ? 1.0e30f : -1.0e30f; });
                libBefore = (int) m.library.size();
                m.importAudioFiles ({ f });
                ++step; return;
            }
            case 33:
            {
                if (! waitFor ((int) m.library.size() == libBefore + 1, "the huge sample")) return;
                m.stopAll(); render (40, *proc);
                auto& pad = m.pads[1];
                pad.sampleId = m.library.back()->id; pad.loop = true;
                m.padsChanged ({ pad.id }); m.triggerPadAction (pad.id, true);
                float pk = 0; bool ok = true;
                for (int k = 0; k < 200; ++k) { render (1, *proc); for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float v = buf.getSample (c, i); ok &= std::isfinite (v); pk = std::max (pk, std::abs (v)); } }
                check (ok && pk <= 1.0f, "a file with 1e30 and a NaN: never over 0 dBFS (" + String (pk, 3) + ")");
                m.stopAll();
                pad.sampleId = m.library.front()->id; m.padsChanged ({ pad.id });
                render (2000, *proc);
                m.triggerPadAction (pad.id, true);
                check (render (60, *proc) > 0.05f, "...and the next sound is heard");
                m.stopAll();
                m.removeListener (&toasts);
                step = 40; return;
            }
            case 40:
            {
                editor.reset();
                proc2.reset();
                proc.reset();
                stopTimer();
                if (onDone) onDone();
                return;
            }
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
            std::cout << (failures == 0 ? String ("ALL OK") : String (failures) + " FAILURES").toStdString() << std::endl;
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
