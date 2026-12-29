// Lauki — right panel: Pads, Pad Control, Sampling, Sessions, Settings (cards that move and fold)
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Model.h"
#include "LaukiLookAndFeel.h"
#include "../ixi/session/SessionRow.h"
#include "../ixi/ui/RegionEditor.h"
#include "../ixi/ui/CardStack.h"
#include "ConfirmButton.h"

namespace lauki
{

class ArenaComponent;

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

// Switches that are independent, side by side in one control: GATE | LOOP | REVERSE, PAN | PITCH (lit = on)
class MultiToggle : public juce::Component, public juce::TooltipClient
{
public:
    enum State { Off, On, Mixed };
    struct Item { juce::String text; juce::Colour colour; juce::String tooltip; };
    explicit MultiToggle (std::vector<Item> i) : items (std::move (i)), st (items.size(), Off) {}
    void set (std::vector<State> s) { if (st != s) { st = std::move (s); repaint(); } }
    std::function<void (int index, bool on)> onChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    State get (int i) const { return st[(size_t) i]; }
    juce::Rectangle<float> part (int i) const;
private:
    int partAt (juce::Point<float>) const;
    std::vector<Item> items;
    std::vector<State> st;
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
    std::function<void()> onToggleGuides, onLoadSamples, onLoadImage, onSaveSession, onLoadSession;
    void setGuidesText (bool visible) { guidesBtn.setButtonText (visible ? "Hide Guides (G)" : "Show Guides (G)"); }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics& g) override { cards.paintOver (g); }
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void toggleFold (const juce::String& card);   // "pad", "control", "sampling", "sessions", "settings"
    ixi::ui::CardStack cards { *this };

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
    void showRegion (const Pad* p);          // the waveform and region of this pad (nullptr: none)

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
    juce::Label sampleLbl { {}, "Sample" };
    juce::ComboBox sampleBox;
    juce::TextButton loadBtn { "Load Sample(s)" };
    ConfirmButton deleteBtn { "delete", BtnStyle::SmallDanger }, clearBtn { "delete all", BtnStyle::SmallDanger };
    void updateSampleButtons();
    ixi::ui::RegionSection region;
    juce::Label volLbl { {}, "Vol." }, volValue;
    juce::Slider volSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    struct ToggleRow { juce::Label name; Badge pill; SegToggle seg; ToggleRow (juce::Colour c) : seg (c) {} };
    ToggleRow muteRow { juce::Colour (0xff475569) };
    // how a press plays the pad, as the three buttons of the Boss SP-303
    MultiToggle modeToggle { {
        { "GATE", juce::Colour (0xffd97706), "Gate: the pad sounds only while you press it (or hold its MIDI note), and is drawn round. "
                                             "Off: it goes on after you let go. Also in the right-click menu" },
        { "LOOP", juce::Colour (0xff059669), "Loop: it repeats until you press again (with Gate, until you let go). "
                                             "Off: it plays once, and a new press starts it again. Also in the right-click menu" },
        { "REVERSE", juce::Colour (0xff7c3aed), "Reverse: it plays backwards. Also in the right-click menu" } } };
    juce::Label lockLbl { {}, "Lock" };
    MultiToggle lockToggle { {
        { "PAN", juce::Colour (0xffbe123c), "Lock the pan: the pad only moves up and down. Scramble and Reset Positions respect it. Also in the right-click menu" },
        { "PITCH", juce::Colour (0xffbe123c), "Lock the pitch: the pad only moves left and right. Scramble and Reset Positions respect it. Also in the right-click menu" } } };

    // Pad Control card
    Badge controlBadge;                          // PAD CONTROL acts on the same pads as the PADS card: PAD #N / 3 PADS / ALL PADS
    double killAskAt = 0, lastKillClick = 0;     // Kill Pad with none selected: "Sure?" (3 s), clicks < 0.6 s apart do not count
    void killPressed();
    std::vector<juce::Colour> padCols;           // the colour of the selected pad(s), before the PADS title (one to three)
    std::vector<juce::Colour> currentPadCols();
    juce::Rectangle<int> padColsArea;
    juce::TextButton newBtn { "+ New Pad" }, killBtn { "Kill Pad" },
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
    ixi::SessionRow sessionRow { "Lauki" };
    juce::Label pitchLbl { {}, "Pitch Range" }, pitchVal, pitchScale;
    ConfirmButton resetDefaultBtn { "reset to default", BtnStyle::SmallDanger };
    ixi::ui::RangeSlider pitchRange;
    juce::Label gridLbl { {}, "Grid" };
    juce::ComboBox gridBox, scaleBox;
    juce::Label bgLbl { {}, "Background" };
    juce::TextButton bgBtn;
    // the image behind the field (guide §3): Image row; with one, Amount and Fit too
    juce::Label imageLbl { {}, "Image" }, amountLbl { {}, "Amount" }, amountVal, fitLbl { {}, "Fit" };
    juce::TextButton imageBtn { "Load Image" }, imageXBtn { juce::String::fromUTF8 ("\xc3\x97") };
    juce::Slider imageAmount { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    ixi::ui::SegmentedToggle imageFit { "Stretch", "Crop", ixi::ui::slate700 };
    bool shownImage = false;
    void syncImage();
    ToggleRow limiterRow { juce::Colour (0xff1e293b) }, xfadeRow { juce::Colour (0xff1e293b) }, animRow { juce::Colour (0xff1e293b) };
    float shownReduction = 0;                      // of the limiter, in dB: the most of the last second
    double shownReductionAt = 0;
    void placeLimiterPill();
    juce::TextButton guidesBtn { "Hide Guides (G)" };

    // Each places its card at the top left corner given, and returns its bottom
    int layOutPad (juce::Rectangle<int>);
    int layOutControl (juce::Rectangle<int>);
    int layOutSampling (juce::Rectangle<int>);
    int layOutSessions (juce::Rectangle<int>);
    int layOutSettings (juce::Rectangle<int>);
    void layOutRow (ToggleRow&, int ix, int iw, int& y);
    int sep (int y);
    void addCards();
    void relayout();                               // the height of the panel may be another
    Badge sessTag, settingsTag;                    // what a closed SESSIONS / SETTINGS still tells
    juce::String cardTitleAt (juce::Point<int> p) const;   // the title line of a card: a click opens or closes it
    void updateFoldTags();
    void applyRelativeVolume (float shown);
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
        // a click on the panel must not give the keys to its first menu (guide §10)
        setMouseClickGrabsKeyboardFocus (false);
        viewport.setMouseClickGrabsKeyboardFocus (false);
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
