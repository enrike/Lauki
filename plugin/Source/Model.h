// Lauki — model (message thread).
// Equivalent to the HTML's `state` + the `NewEngine` bridge to the DSP.
// Lives in the AudioProcessor (persists when the Editor is closed).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <optional>
#include <set>
#include <unordered_map>

#include "dsp/LaukiDSP.h"
#include "SampleRecorder.h"
#include "ixi/look/BackImage.h"
#include "ixi/session/SessionStore.h"   // the common session code (ixi-juce-guide §5), copied unchanged

namespace lauki
{

// ---------------------------------------------------------------- parameters
// Single parameter table (== the HTML's PARAMS) → AudioProcessorValueTreeState
struct ParamDef
{
    const char* id;
    const char* name;
    float min, max, def, step;
    const char* unit;
    enum Kind { Float, Int, Bool, Choice } kind;   // Choice: names from choiceNames()
};

inline constexpr ParamDef PARAMS[] = {
    { "masterVolume", "Master Volume",   -60.0f, 6.0f,  0.0f,   0.1f, "dB",     ParamDef::Float },
    { "pitchMin",     "Pitch Range Min", -36.0f, 36.0f, -12.0f, 1.0f, "st",     ParamDef::Int },
    { "pitchMax",     "Pitch Range Max", -36.0f, 36.0f, 12.0f,  1.0f, "st",     ParamDef::Int },
    { "loopXfade",    "Loop Crossfade",  0.0f,   1.0f,  0.0f,   1.0f, "on/off", ParamDef::Bool },
    { "limiter",      "Limiter",         0.0f,   1.0f,  1.0f,   1.0f, "on/off", ParamDef::Bool },   // native only; ixi/source/Limiter.h
    // Native only (the web version has the old Snap to Grid): see dsp/PitchGrid.h
    { "pitchGrid",    "Pitch Grid",      0.0f,   (float) (kNumPitchGrids - 1), 0.0f, 1.0f, "", ParamDef::Choice },
    { "scale",        "Scale",           0.0f,   (float) (kNumScales - 1), (float) kDefaultScale, 1.0f, "", ParamDef::Choice },
};

juce::StringArray choiceNames (const char* paramId);

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

// ---------------------------------------------------------------- constantes de UI
constexpr int FIXED_PAD_SIZE = 28;
constexpr int INITIAL_GRID_GAP = 10;
constexpr int PERIMETER_MARGIN = 20;
constexpr int LEFT_SCALE_CLEARANCE = 56;
constexpr int VERTICAL_LABEL_CLEARANCE = 44;
constexpr float MIN_TRIM_GAP = 0.01f;
constexpr int REFERENCE_ARENA_W = 860;   // deterministic initial grid
constexpr int REFERENCE_ARENA_H = 620;
constexpr int NUM_PEAKS = 120;

juce::String formatDb (float db);
juce::String formatPitch (float st);
juce::String formatPan (float pan);

struct SampleRef
{
    juce::String name;
    double duration = 0;
    juce::String path;
};

struct Pad
{
    int id = 0;
    juce::String name;
    int sampleId = 0;               // 0 = no sample
    float x = 0, y = 0;             // −1..1  (x = pan, y → pitch)
    float homeX = 0, homeY = 0;
    float volumeDb = -1.4f;
    // Gate, Loop and Reverse, as the buttons of the Boss SP-303. Gate: sounds only while pressed (or while its MIDI note is held)
    bool gate = false, loop = true, reverse = false, muted = false;
    bool lockPan = false, lockPitch = false;
    float loopGap = 0;              // seconds of silence after each repetition of a loop
    float detune = 0;               // random detune, +/- semitones (up to 1: 100 cents), new at every start and every repetition
    bool locked() const { return lockPan && lockPitch; }
    void setLocked (bool on) { lockPan = lockPitch = on; }
    float trimStart = 0, trimEnd = 1;
    std::optional<SampleRef> pending;
    int slot = -1;                  // DSP slot
};

struct SampleItem
{
    int id = 0;
    juce::String name, path;
    double duration = 0;
    std::unique_ptr<SampleData> data;
    std::array<float, NUM_PEAKS> peaks {};
    int dspSlot = -1;
};

struct LoopInfo { float ph = 0, dps = 0; double t = 0; float frac = 1; };   // phase of the cycle; frac = region / (region + gap)

class Model : private juce::Timer
{
public:
    Model (LaukiDSP& dsp, juce::AudioProcessorValueTreeState& apvts);
    ~Model() override;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void padsStructureChanged() {}                         // added/removed/reordered
        virtual void padsChanged (const std::vector<int>& /*ids*/) {}  // position, flags, sound
        virtual void libraryChanged() {}
        virtual void selectionChanged() {}
        virtual void settingsChanged() {}
        virtual void sessionsChanged() {}
        virtual void toast (const juce::String&, bool /*isError*/) {}
        virtual void padFlash (int /*padId*/) {}
        virtual void recorderChanged() {}                              // started, waiting, stopped, settings
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    // ---- data ----
    std::vector<Pad> pads;
    std::vector<std::unique_ptr<SampleItem>> library;
    int selectedPadId = -1;
    std::set<int> selectedIds;
    int lastSelectedSampleId = 0;
    int armedSampleId = 0, armedSkipPadId = -1;   // sound just imported: goes to the next pad clicked
    bool guidesVisible = true, padAnimation = true;
    // The cards of the panel (ixi-juce-guide §3): all fold, and the user puts them in order. Plugin state only, not the session files.
    bool foldPad = false, foldControl = false, foldSampling = true, foldSessions = true, foldSettings = false;
    bool& fold (const juce::String& card)
    {
        return card == "pad" ? foldPad : card == "control" ? foldControl : card == "sampling" ? foldSampling : card == "sessions" ? foldSessions : foldSettings;
    }
    juce::StringArray cardOrder;                  // empty: the order of the app
    juce::Colour background { 0xffffffff };

    // The user's image behind the field (guide §3, as SpinDrum): linked in the session, never copied; it does not touch the sound
    struct FieldImage
    {
        juce::String name, path;             // linked, like the samples; the path stays when the file is not there
        juce::String data;                   // a copy inside the session (data URL; the web apps write it): no path
        juce::String id;                     // which picture it is (link and date of the file, or hash of the copy); empty = no image
        float amount = ixi::BackImage::kDefaultAmount;
        bool crop = false;                   // false: Stretch
        juce::Image image;                   // invalid while it is read, or not found
        float brightness = 1.0f, cover = 1.0f;
    };
    FieldImage fieldImage;
    bool hasFieldImage() const { return fieldImage.id.isNotEmpty(); }
    bool isLoadingImage() const { return imageJobs > 0; }
    void loadFieldImage (const juce::File&);
    void removeFieldImage();
    void setImageAmount (float amount)       { fieldImage.amount = juce::jlimit (0.0f, 1.0f, amount); notifySettings(); }
    void setImageCrop (bool crop)            { fieldImage.crop = crop; notifySettings(); }
    /** The field reads as dark (colour and image together): white ink on it. */
    bool isFieldDark() const;

    Pad* getPad (int id);
    int padIndex (int id) const;          // 1-based (as in the UI), 0 = does not exist
    SampleItem* getSample (int id);
    Pad* selectedPad() { return getPad (selectedPadId); }
    std::vector<Pad*> targetPads();       // selected pads
    // What the Pad card acts on (ixi-juce-guide §3): the selected pads, or all of them when none is selected
    std::vector<Pad*> cardTargets();
    /** Vol. of the Pad card: with several pads the slider shows the loudest and moves them all keeping their
        differences in dB, remembered while nothing else changes those volumes (pads that hit -60 dB come back). */
    void setCardVolume (float shownDb);
    bool cardActsOnAll() const { return ! pads.empty() && (selectedIds.empty() || selectedIds.size() >= pads.size()); }

    float pitchMin() const;
    float pitchMax() const;
    float semitonesOf (const Pad& p) const;           // as positioned
    float soundingSemitonesOf (const Pad& p) const;   // what plays (Scale / Harmonic grids quantise it)
    float normYForSemitones (float st) const;

    // ---- vertical pitch grid (host parameters "pitchGrid" / "scale", see dsp/PitchGrid.h) ----
    PitchGrid pitchGrid() const;
    int scaleIndex() const;
    void setPitchGrid (PitchGrid g);
    void setScale (int index);
    /** Where a dragged pad sticks vertically (ny −1..1) for the current grid; centsStep for the Cents grid. */
    float snapNormY (float ny, int centsStep) const;

    // ---- bridge to the DSP (== NewEngine) ----
    void padChanged (Pad& p);                         // writes the DSP table
    void padsChanged (const std::vector<int>& ids);   // padChanged + notifies the UI
    void syncPads();                                  // added/removed/reordered
    bool isPadLooping (int id) const { return activeLoops.count (id) > 0; }
    bool isPadSounding (int id) const { return activeLoops.count (id) > 0 || activeVoices.count (id) > 0; }
    float getLoopPhase (int id) const;       // in the region, 0..1 (0 during the gap); <0 = not looping
    float getShotPhase (int id) const;       // a one-shot in its region, 0..1; <0 = none sounding
    float getLoopGapPhase (int id) const;    // in the silence between repetitions, 0..1; <0 = not in it
    const std::unordered_map<int, LoopInfo>& loops() const { return activeLoops; }
    const std::unordered_map<int, LoopInfo>& oneShots() const { return activeVoices; }
    bool hasActivity() const { return ! activeLoops.empty() || ! activeVoices.empty(); }
    std::function<float()> takeLimiterDb;          // how much the limiter has turned down since the last call, 0 or less (set by the processor; only the panel asks)
    void takePeaks (float& l, float& r);
    /** Puts the playhead of a sounding pad somewhere and leaves it still, for the tests of the drawing. */
    void setPlayPhaseForTest (int id, float phase, float frac = 1.0f);

    // ---- actions (== the HTML's functions) ----
    void triggerPadAction (int id, bool forceStart = false, float loopPhase = 0.0f);   // loopPhase: where in its cycle a loop starts
    void stopLoop (int id);
    void stopVoice (int id);
    void stopAll();
    /** The Play / Stop button and Space (guide §3): Stop silences everything and remembers the loops that were on,
        Play starts them again. A click on a pad always sounds, whatever this says. */
    bool isPlaying() const { return hasActivity(); }
    void togglePlay();
    void selectPad (int id);
    void togglePadSelection (int id);
    void setSelection (std::set<int> ids, int primary);
    void addNewPad();
    void addNewPadAt (float x, float y);
    void clonePad (int id, float dxNorm);
    void removePads (const std::vector<int>& ids);
    void deleteSelectedPads();
    void randomiseLocations (float minX, float maxX, float minY, float maxY, bool hasSelection);
    void resetPadPositions();
    void setPadReverse (Pad& p, bool on);
    void setPadLoop (Pad& p, bool on);
    void setPadsGate (const std::vector<int>& ids, bool on);
    void assignSampleToTargets (int sampleId);
    // ---- item gestures shared by the ixi apps (guide §3: context menu, right-button drag, files dropped on an item) ----
    std::vector<int> soundTargets (int id) const;     // the selection when the pad is part of it, else that pad alone
    juce::String padLabel (const Pad& p) const;       // "pad 4 (kick)"
    void setPadsMuted (const std::vector<int>& ids, bool muted);
    void setPadsReverse (const std::vector<int>& ids, bool on);
    void copySound (int srcId, const std::vector<int>& targets);   // sample, region, reverse; not place, volume or pitch
    /** The sound and every setting of the pad; the others keep their place, mute and locks (guide §3). */
    void copyAll (int srcId, const std::vector<int>& targetIds);
    static bool hasSound (const Pad& p) { return p.sampleId > 0 || p.pending.has_value(); }
    void clonePads (const std::vector<int>& ids, float dxNorm);
    std::vector<int> soundingOf (const std::vector<Pad*>& targets) const;
    void restartSounding (const std::vector<int>& ids);
    void populateInitialGrid();
    static std::vector<juce::Point<float>> initialGridSlots();   // initial layout, normalised

    // ---- library ----
    void importAudioFiles (const juce::Array<juce::File>& files, std::vector<int> toPads = {});   // toPads: those pads get the first file
    void deleteSample (int sampleId);
    juce::String removeSample (int sampleId);   // the same, with no toast: gives its name    // pads that use it become empty
    void deleteAllSamples();
    int relinkPendingPads();

    // ---- SAMPLING card (see SampleRecorder.h) ----
    // Every recording is written to recordingsFolder()/rec-NNN.wav while it records, then loaded into the
    // library like an imported file (sessions and the plugin state find it by its path).
    SampleRecorder recorder;               // its audio side runs in LaukiProcessor::processBlock
    bool recIntoPad = false;               // on: the recording goes to the selected pad(s); off: to the next pad clicked
    RecSource recSource() const { return (RecSource) recorder.source.load(); }
    void setRecSource (RecSource s);
    float recThresholdDb() const { return recorder.thresholdDb.load(); }
    void setRecThresholdDb (float db);     // kRecThresholdOff = start at once
    float recGainDb() const { return recorder.gainDb[(int) recSource()].load(); }   // of the current source
    void setRecGainDb (float db);
    void stopRecorderIfRateChanged();
    bool isRecorderActive() const { return recorder.getState() != SampleRecorder::State::Idle; }
    void toggleRecorder();
    void startRecorder();
    void stopRecorder();
    juce::File recordingsDir;              // empty = Music/Lauki/recordings (the tests use another folder)
    juce::File recordingsFolder() const;
    juce::File nextRecordingFile() const;

    // ---- sessions / state ----
    juce::ValueTree toValueTree() const;
    void fromValueTree (const juce::ValueTree& v);
    juce::var toSessionJson() const;
    // sessionFile: where the .json is, to find samples that moved next to it
    bool applySessionJson (const juce::var& data, juce::String& error, const juce::File& sessionFile = {});
    void applyPitchGridJson (const juce::var& global);   // "pitchGrid" / "scale", or the old "snapToGrid"
    static bool isSessionObject (const juce::var& data);   // a Lauki (or app-less) session with pads
    // The Session menu: the common SessionStore (key = file name with .json, sorted by name; kept in the plugin state)
    ixi::SessionStore sessionStore { "Lauki" };
    int activeSession() const { return sessionStore.selectedIndex(); }
    int numSessions() const { return (int) sessionStore.sessions.size(); }
    void loadSessionFiles (const juce::Array<juce::File>& files);
    void addSavedSession (const juce::File& file, const juce::var& data);
    bool applySession (int index);                         // menu entry -> apply (toasts errors)
    juce::String suggestedSessionName() const;             // lauki-<sample>-<date>.json
    juce::String sessionSampleName() const;                // the sample the suggested name is made from
    void notifySessions() { listeners.call ([] (Listener& l) { l.sessionsChanged(); }); }
    void resetToDefault();                                 // params, settings and pad layout; keeps samples and sessions
    void fillField();                                      // reset to default: the cards of the panel as the first time, the pads that are missing on the initial grid come back, and none is left without a sound
    void newSession();                                     // empty pads, defaults; keeps the samples and the menu
    void removeSession (int index);                        // from the menu only (the file stays)
    /** States written before the common session code (v0.3.2 and earlier) keep the menu in a SESSIONS child
        (active index; per SESSION: name, file, json). Turned into SessionStore's properties; public for the tests. */
    static void convertOldSessions (juce::ValueTree& state);

    void notifySettings() { listeners.call ([] (Listener& l) { l.settingsChanged(); }); }
    void notifyRecorder() { listeners.call ([] (Listener& l) { l.recorderChanged(); }); }
    void notifySelection() { listeners.call ([] (Listener& l) { l.selectionChanged(); }); }
    /** isError: something could not be done or found; red and 5 s (guide §3). */
    void notifyToast (const juce::String& s, bool isError = false)
    {
        // a load note (files refused as too long) rides on the next toast of that load
        const auto text = loadNote.isEmpty() ? s : s + juce::String::fromUTF8 (" \xc2\xb7 ") + loadNote;
        const bool red = isError || loadNote.isNotEmpty();
        loadNote.clear();
        listeners.call ([&text, red] (Listener& l) { l.toast (text, red); });
    }
    juce::String loadNote;
    std::vector<std::pair<int, float>> volBase;   // setCardVolume: volumes when the move started
    float volBaseMax = 0, volLastSet = 0;

    juce::AudioFormatManager formats;

private:
    void timerCallback() override;
    double cyclePhase (const LoopInfo&) const;
    Pad& createPad (const juce::String& name, float x, float y);
    int allocSlot();
    void freeSlot (int s);
    void sendCmd (Command::Type t, int slot, int arg, float phase = 0.0f);
    enum class LoadKind { Restore, User, Recording, RecordingIntoPad };
    void loadFilesAsync (juce::Array<juce::File> files, LoadKind kind, std::vector<int> toPads = {});
    // The sound inside the app (guide §4): in the library and on the pads the first time, a sample like any other after that.
    // It has no file: its path is "builtin:<name>", which an older version takes for a missing file.
    SampleItem* addBuiltInSound();
    static bool isBuiltIn (const juce::String& path);
    bool builtInOnly (const Pad&) const;        // still with the sound of the first start: free for a file, as an empty pad
    SampleItem* addToLibrary (std::unique_ptr<SampleItem>);
    void onFilesLoaded (std::vector<std::unique_ptr<SampleItem>> items, LoadKind kind, int numFiles, juce::StringArray refused, std::vector<int> toPads);
    void addLoadedFiles (std::vector<std::unique_ptr<SampleItem>> items, LoadKind kind, int numFiles, const std::vector<int>& toPads);
    SampleItem* findSampleForRef (const SampleRef& ref);
    void restorePads (const juce::var& padsVar, int selectedIndex, bool loadMissing = true,
                      const juce::File& sessionFile = {}, const juce::var& librarySamples = {});
    void copyPad (int srcId, const std::vector<int>& targetIds, bool all);
    struct StoppedLoop { int id; float phase; };
    std::vector<StoppedLoop> stoppedLoops;        // loops that Stop silenced, and where they were: Play goes on from there
    int imageJobs = 0, imageRequest = 0;
    void setImage (const ixi::BackImage::Picture&);
    juce::var imageToJson() const;
    void imageFromJson (const juce::var&, const juce::File& sessionFile);
    juce::String missingImage;                    // the last session's image was not found: its name
    void readImage (std::function<ixi::BackImage::Picture()> read, std::function<void (ixi::BackImage::Picture)> done);
    static juce::File resolveSampleFile (const SampleRef& ref, const juce::File& sessionFile);

    LaukiDSP& dsp;
    juce::AudioProcessorValueTreeState& apvts;
    juce::ListenerList<Listener> listeners;

    int nextPadId = 1, nextSampleId = 1;
    std::vector<int> freeSlots, freeSampleSlots;
    int32_t cseqSent = 0;
    uint32_t lastSerial = 0;
    std::unordered_map<int, LoopInfo> activeLoops;
    std::unordered_map<int, LoopInfo> activeVoices;   // one-shots (they do not come round)

    // Retired samples: freed once the DSP confirms no voice uses them
    std::vector<std::unique_ptr<SampleItem>> graveyard;
    uint32_t graveyardSerial = 0;

    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Lauki loader") };

    JUCE_DECLARE_WEAK_REFERENCEABLE (Model)
    JUCE_DECLARE_NON_COPYABLE (Model)
};

} // namespace lauki
