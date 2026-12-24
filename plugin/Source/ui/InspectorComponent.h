// Lauki — right panel: Pads, Pad Control, Sampling, Sessions, Settings (the last three fold)
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Model.h"
#include "LaukiLookAndFeel.h"
#include "ReselectComboBox.h"
#include "ConfirmButton.h"

namespace lauki
{

class ArenaComponent;

// Sample region with waveform, Start/End handles and a draggable band
class RegionEditor : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setData (const SampleItem* item, float ts, float te);
    std::function<void (float, float)> onChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    std::array<float, NUM_PEAKS> peaks {};
    bool hasPeaks = false;
    float ts = 0, te = 1, startTs = 0, startTe = 1;
    enum Mode { None, Start, End, Band } mode = None;
    Mode hitTest (float x) const;
    juce::Image cache;
    int cacheKey = -1;
    int sampleId = 0;
};

// SAMPLING card meter: the chosen source (one bar if mono), with the Start at level as a white mark
class RecMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void update (float peakL, float peakR, bool stereo, float thresholdDb, double dtSec);
    float heldDb() const { return std::max (chans[0].hold, chans[1].hold); }
    void paint (juce::Graphics&) override;
private:
    struct Ch { float disp = -90, hold = -90; double holdUntil = 0; };
    Ch chans[2];
    bool stereo = true;
    float threshold = -61;
    juce::String lastKey;
    float xOf (float db) const;
};

// Lock axis: PAN and PITCH, two independent switches in one control (both lit = Lock)
class AxisToggle : public juce::Component
{
public:
    enum State { Off, On, Mixed };
    void set (State pan, State pitch) { if (st[0] != pan || st[1] != pitch) { st[0] = pan; st[1] = pitch; repaint(); } }
    std::function<void (bool pan, bool on)> onChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    State st[2] = { Off, Off };
};

class InspectorContent : public juce::Component, private Model::Listener
{
public:
    InspectorContent (Model&, juce::AudioProcessorValueTreeState&, ArenaComponent&);
    ~InspectorContent() override;
    void tick();                       // playback state (~15 Hz)
    void syncFromModel();
    void syncParams();                 // pitch range / crossfade from the APVTS
    int idealHeight() const { return contentHeight; }
    std::function<void()> onToggleGuides, onLoadSamples, onSaveSession, onLoadSession;
    void setGuidesText (bool visible) { guidesBtn.setButtonText (visible ? "Hide Guides (G)" : "Show Guides (G)"); }
    void setMoveMode (bool on);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool toggleFold (int card);        // 0 SAMPLING, 1 SESSIONS, 2 SETTINGS (also for the tests)
    bool isFolded (int card) const;

private:
    void padsStructureChanged() override { syncFromModel(); }
    void padsChanged (const std::vector<int>& ids) override;
    void libraryChanged() override { rebuildSampleList(); syncFromModel(); }
    void selectionChanged() override { syncFromModel(); }
    void settingsChanged() override { syncFromModel(); }
    void sessionsChanged() override { rebuildSessions(); }
    void recorderChanged() override { syncRecorder(); }
    void syncRecorder();

    void rebuildSampleList();
    void rebuildSessions();
    void applyToTargets (std::function<void (Pad&)> fn);
    void setParam (const char* id, float v);
    void updateTrimLabels (const Pad* p);

    Model& model;
    juce::AudioProcessorValueTreeState& apvts;
    ArenaComponent& arena;

    // Pad card
    juce::Label padTitle, multiLabel;
    Badge loopingTag, reverseTag, mutedTag, lockedTag, sourceBadge;   // MUTED / LOCKED: in the title row (Mute | Lock share one line)
    juce::Label gapLbl { {}, "Gap" }, gapValue;
    juce::Slider gapSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label detLbl { {}, "Detune" }, detValue;
    juce::Slider detSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label sampleLbl { {}, "Sample" }, regionLbl { {}, "Region (Start / End)" };
    juce::ComboBox sampleBox;
    juce::TextButton fullBtn { "Full" };
    juce::TextButton loadBtn { "Load Sample(s)" };
    ConfirmButton deleteBtn { "delete", BtnStyle::SmallDanger }, clearBtn { "delete all", BtnStyle::SmallDanger };
    void updateSampleButtons();
    RegionEditor region;
    juce::Label inLbl, durLbl, outLbl;
    juce::Label volLbl { {}, "Vol." }, volValue;
    juce::Slider volSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    struct ToggleRow { juce::Label name; Badge pill; SegToggle seg; ToggleRow (juce::Colour c) : seg (c) {} };
    ToggleRow muteRow { juce::Colour (0xff475569) }, retrigRow { juce::Colour (0xff2563eb) }, revRow { juce::Colour (0xff7c3aed) }, loopRow { juce::Colour (0xff059669) },
              lockRow { juce::Colour (0xffbe123c) }, momentRow { juce::Colour (0xffd97706) };
    juce::Label axisLbl { {}, "Lock axis" };
    AxisToggle axisToggle;

    // Pad Control card
    Badge controlBadge;                          // PAD CONTROL acts on the same pads as the PADS card: PAD #N / 3 PADS / ALL PADS
    double killAskAt = 0, lastKillClick = 0;     // Kill Pad with none selected: "Sure?" (3 s), clicks < 0.6 s apart do not count
    void killPressed();
    std::vector<juce::Colour> padCols;           // the colour of the selected pad(s), before the PADS title (one to three)
    std::vector<juce::Colour> currentPadCols();
    juce::Rectangle<int> padColsArea;
    juce::TextButton newBtn { "+ New Pad" }, killBtn { "Kill Pad" }, moveBtn { "Move (M)" }, stopAllBtn { "Stop All (Esc)" },
                     randBtn { "Scramble" }, resetBtn { "Reset Positions" };

    // Sampling card
    Badge recBadge;
    juce::Label recSourceLbl { {}, "Source" }, recStartLbl { {}, "Start at" }, recStartVal, recGainLbl { {}, "Gain" }, recGainVal;
    juce::Slider recGain { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::ComboBox recSourceBox;
    RecMeter recMeter;
    juce::Slider recThreshold { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ToggleRow intoPadRow { juce::Colour (0xff2563eb) };
    juce::TextButton recBtn;
    double lastRecTick = 0;
    bool recBlink = false;

    // Sessions and Settings cards
    juce::TextButton saveSessBtn { "Save" }, loadSessBtn { "Import" };
    juce::Label sessionLbl { {}, "Session" }, pitchLbl { {}, "Pitch Range" }, pitchVal, pitchScale;
    ReselectComboBox sessionBox;
    juce::TextButton removeSessBtn { juce::String::fromUTF8 ("\xc3\x97") };
    ConfirmButton newSessBtn { "new session", BtnStyle::Small }, resetDefaultBtn { "reset to default", BtnStyle::SmallDanger };
    juce::Slider pitchRange { juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox };
    juce::Label gridLbl { {}, "Grid" };
    juce::ComboBox gridBox, scaleBox;
    juce::Label bgLbl { {}, "Background" };
    juce::TextButton bgBtn;
    ToggleRow xfadeRow { juce::Colour (0xff1e293b) }, animRow { juce::Colour (0xff1e293b) };
    juce::TextButton guidesBtn { "Hide Guides (G)" };

    std::vector<juce::Rectangle<int>> cards;
    juce::Rectangle<int> foldHeads[3];             // the title lines of SAMPLING, SESSIONS, SETTINGS: a click folds / opens
    Badge sessTag, settingsTag;                    // what a closed SESSIONS / SETTINGS still tells
    int foldAt (juce::Point<int> p) const;
    void updateFoldTags();
    void applyRelativeVolume (float shown);
    std::vector<int> separators;
    int contentHeight = 800;
    int lastPadState = -1;
    bool updating = false;
};

class InspectorComponent : public juce::Component
{
public:
    InspectorComponent (Model& m, juce::AudioProcessorValueTreeState& a, ArenaComponent& ar) : content (m, a, ar)
    {
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        addAndMakeVisible (viewport);
    }
    void paint (juce::Graphics& g) override { g.fillAll (Pal::panel); }
    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        content.setSize (viewport.getMaximumVisibleWidth() > 0 ? getWidth() - (getHeight() < content.idealHeight() ? 8 : 0) : getWidth(),
                         content.idealHeight());
    }
    InspectorContent content;
private:
    juce::Viewport viewport;
};

} // namespace lauki
