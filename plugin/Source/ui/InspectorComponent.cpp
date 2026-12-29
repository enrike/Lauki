#include "InspectorComponent.h"
#include "ArenaComponent.h"
#include "ArenaComponent.h"

namespace lauki
{
using namespace juce;

// ---------------------------------------------------------------- RecMeter
static constexpr float RM_MIN = -60, RM_MAX = 6, RM_FLOOR = -90, RM_FALL = 22;

float RecMeter::xOf (float db) const
{
    return 1.0f + (jlimit (RM_MIN, RM_MAX, db) - RM_MIN) / (RM_MAX - RM_MIN) * ((float) getWidth() - 2.0f);
}

void RecMeter::update (float pl, float pr, bool st, float thr, double dt)
{
    const double now = Time::getMillisecondCounterHiRes();
    const float lv[2] = { pl > 0 ? 20.0f * std::log10 (pl) : RM_FLOOR, pr > 0 ? 20.0f * std::log10 (pr) : RM_FLOOR };
    for (int i = 0; i < 2; ++i)
    {
        auto& c = chans[i];
        const float v = std::max (RM_FLOOR, lv[i]);
        c.disp = v > c.disp ? v : std::max (RM_FLOOR, c.disp - RM_FALL * (float) dt);
        if (v >= c.hold) { c.hold = v; c.holdUntil = now + 1500; }
        else if (now > c.holdUntil) c.hold = std::max (c.disp, c.hold - RM_FALL * (float) dt);
    }
    stereo = st; threshold = thr;
    String key;
    key << (int) st << roundToInt (xOf (thr)) << "|";
    for (auto& c : chans) key << roundToInt (xOf (c.disp)) << ":" << roundToInt (xOf (c.hold)) << "|";
    if (key != lastKey) { lastKey = key; repaint(); }
}

void RecMeter::paint (Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    g.setColour (Colour (0xff171b22));
    g.fillRoundedRectangle (0, 0, w, h, 2.0f);
    ColourGradient grad (Colour (0xff15803d), xOf (RM_MIN), 0, Colour (0xffb91c1c), xOf (RM_MAX), 0, false);
    const std::pair<float, uint32> stops[] = { { -18.f, 0xff22c55e }, { -9.f, 0xffa3e635 }, { -6.f, 0xfffacc15 }, { -3.f, 0xfffb923c }, { 0.f, 0xffef4444 } };
    for (auto& [db, col] : stops) grad.addColour ((xOf (db) - xOf (RM_MIN)) / (xOf (RM_MAX) - xOf (RM_MIN)), Colour (col));
    const int rows = stereo ? 2 : 1;
    const float gap = 2, bh = (h - 2 - gap * (float) (rows - 1)) / (float) rows;
    for (int i = 0; i < rows; ++i)
    {
        const auto& c = chans[i];
        const float y = 1 + (float) i * (bh + gap);
        if (c.disp > RM_MIN)
        {
            g.setGradientFill (grad);
            g.fillRect (1.0f, y, xOf (c.disp) - 1.0f, bh);
        }
        if (c.hold > RM_MIN)
        {
            g.setColour (c.hold > 0 ? Colour (0xffef4444) : Colours::white.withAlpha (0.8f));
            g.fillRect (xOf (c.hold) - 1.0f, y, 2.0f, bh);
        }
    }
    // 0 dBFS and the Start at level
    g.setColour (Colours::white.withAlpha (0.25f));
    g.fillRect (xOf (0) , 1.0f, 1.0f, h - 2);
    if (threshold > kRecThresholdOff + 0.5f)
    {
        const float x = xOf (threshold);
        g.setColour (Colour (0xfffbbf24));
        g.fillRect (x - 1.0f, 0.0f, 2.0f, h);
    }
}

// ---------------------------------------------------------------- MultiToggle
Rectangle<float> MultiToggle::part (int index) const
{
    // each part as wide as its text asks for
    std::vector<float> w;
    float sum = 0;
    for (auto& it : items) { w.push_back (ixi::ui::textWidth (monoFont (10.0f), it.text) + 8.0f); sum += w.back(); }
    auto r = getLocalBounds().toFloat().reduced (2.5f);
    const float extra = (r.getWidth() - sum) / (float) items.size();
    for (int i = 0; i < index; ++i) r.removeFromLeft (w[(size_t) i] + extra);
    return r.removeFromLeft (w[(size_t) index] + extra);
}

int MultiToggle::partAt (Point<float> p) const
{
    for (int i = 0; i < (int) items.size(); ++i) if (p.x < part (i).getRight()) return i;
    return (int) items.size() - 1;
}

String MultiToggle::getTooltip() { return items[(size_t) partAt (getMouseXYRelative().toFloat())].tooltip; }

void MultiToggle::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::slate100); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (Pal::borderLt); g.drawRoundedRectangle (r, 3.0f, 1.0f);
    g.setFont (monoFont (10.0f));
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto c = part (i);
        const auto s = st[(size_t) i];
        const auto& it = items[(size_t) i];
        if (s == On) { g.setColour (it.colour); g.fillRoundedRectangle (c.reduced (0.5f, 0), 2.0f); }
        else if (i > 0 && st[(size_t) i - 1] != On) { g.setColour (Pal::borderLt); g.fillRect (c.getX() - 0.5f, c.getY() + 3.0f, 1.0f, c.getHeight() - 6.0f); }
        g.setColour (s == On ? Colours::white : Pal::muted);
        g.drawText (it.text, c, Justification::centred, false);
        if (s == Mixed) { g.setColour (it.colour); g.fillRect (c.withSizeKeepingCentre (14.0f, 1.0f).withY (c.getBottom() - 2.0f)); }   // on in some of the pads
    }
}

void MultiToggle::mouseDown (const MouseEvent& e)
{
    if (! isEnabled() || ! e.mods.isLeftButtonDown()) return;
    const int i = partAt (e.position);
    if (onChange) onChange (i, st[(size_t) i] != On);
}

// ---------------------------------------------------------------- InspectorContent
static void styleLabel (Label& l, float size, bool bold, Colour c, bool mono = false)
{
    l.setFont (mono ? monoFont (size, bold) : uiFont (size, bold));
    l.setColour (Label::textColourId, c);
    l.setBorderSize ({ 0, 0, 0, 0 });
    l.setInterceptsMouseClicks (false, false);
}

// compact metrics (owner request: as much as possible fits without scrolling)
static constexpr int cardGap = ixi::ui::CardStack::kGap, cardPad = 8, btnH = 24, btnGap = 5, bigBtnH = 26, rowH = 24;
static constexpr int kTriW = 14;   // the 8 px triangle before the title of a card, and its gap

InspectorContent::InspectorContent (Model& m, AudioProcessorValueTreeState& a, ArenaComponent& ar)
    : model (m), apvts (a), arena (ar)
{
    styleLabel (padTitle, 10, false, Pal::muted);
    padTitle.setFont (uiFont (10.0f).withExtraKerningFactor (0.06f));   // a card title, as the others
    styleLabel (multiLabel, 10, false, Pal::blue);
    for (auto* c : std::initializer_list<Component*> { &padTitle, &multiLabel, &loopingTag, &reverseTag, &mutedTag, &lockedTag, &sourceBadge })
        addAndMakeVisible (c);
    loopingTag.set ("LOOPING", Badge::Green);
    reverseTag.set (String::fromUTF8 ("\xe2\x97\x80 REV"), Badge::Violet);
    mutedTag.set ("MUTED", Badge::Grey);
    lockedTag.set ("LOCKED", Badge::Red);

    styleLabel (sampleLbl, 11, false, Pal::text2);
    addAndMakeVisible (sampleLbl);
    sampleBox.setTextWhenNothingSelected (String::fromUTF8 ("\xe2\x80\x94 Choose or import audio \xe2\x80\x94"));
    sampleBox.onChange = [this]
    {
        if (updating) return;
        model.assignSampleToTargets (sampleBox.getSelectedId() > 1 ? sampleBox.getSelectedId() - 1 : 0);
    };
    addAndMakeVisible (sampleBox);

    // Load Sample(s) | delete | delete all, under the Sample menu
    setBtnStyle (loadBtn, BtnStyle::Dark);
    loadBtn.setTooltip ("Load one audio file, or select several to add them all");
    loadBtn.onClick = [this] { if (onLoadSamples) onLoadSamples(); };
    addAndMakeVisible (loadBtn);
    deleteBtn.setTooltip ("Remove the sample shown in the menu from the library; pads that use it become empty (click twice to confirm)");
    deleteBtn.onConfirm = [this] { if (sampleBox.getSelectedId() > 1) model.deleteSample (sampleBox.getSelectedId() - 1); };
    addAndMakeVisible (deleteBtn);
    clearBtn.setTooltip ("Remove every sample from the library (click twice to confirm)");
    clearBtn.onConfirm = [this] { model.deleteAllSamples(); };
    addAndMakeVisible (clearBtn);
    // Region (Start / End): the common section (ixi-juce-guide §3)
    region.editor.onChange = [this] (float s, float e) { applyToTargets ([s, e] (Pad& p) { p.trimStart = s; p.trimEnd = e; }); };
    region.editor.onReset = [this] { model.notifyToast (String::fromUTF8 ("Region reset to the whole sample (0% \xe2\x80\x93 100%).")); };
    addAndMakeVisible (region);

    styleLabel (volLbl, 11, false, Pal::text2);
    styleLabel (volValue, 10, false, Pal::text2, true);
    volValue.setJustificationType (Justification::centredRight);
    volSlider.setRange (-60.0, 6.0, 0.0);   // pixel by pixel (guide §3): the value shown is rounded, the one applied is not
    // several pads: the slider shows the loudest and moves them all keeping their differences in dB;
    // double-click puts them all back to the default (mouseDoubleClick)
    volSlider.addMouseListener (this, false);
    volSlider.onValueChange = [this]
    {
        volValue.setText (formatDb ((float) volSlider.getValue()), dontSendNotification);
        if (updating) return;
        applyRelativeVolume ((float) volSlider.getValue());
    };
    for (auto* c : std::initializer_list<Component*> { &volLbl, &volValue, &volSlider }) addAndMakeVisible (c);

    styleLabel (gapLbl, 11, false, Pal::text2);
    gapLbl.setTooltip ("Silence after each repetition of the loop (0 to 4 s; double-click: off). Only for pads with Loop on");
    gapLbl.setInterceptsMouseClicks (true, false);
    styleLabel (gapValue, 10, false, Pal::text2, true);
    gapValue.setJustificationType (Justification::centredRight);
    gapSlider.setRange (0.0, LOOP_GAP_MAX_S, 0.0);
    gapSlider.setSkewFactorFromMidPoint (0.5);
    gapSlider.setDoubleClickReturnValue (true, 0.0);
    gapSlider.setTooltip (gapLbl.getTooltip());
    gapSlider.onValueChange = [this]
    {
        if (updating) return;
        const float s = (float) gapSlider.getValue();
        applyToTargets ([s] (Pad& p) { p.loopGap = s; });
    };
    for (auto* c : std::initializer_list<Component*> { &gapLbl, &gapValue, &gapSlider }) addAndMakeVisible (c);

    styleLabel (detLbl, 11, false, Pal::text2);
    detLbl.setTooltip ("Random detune, up to +/- 100 cents around the pad's pitch: a new one every time it starts and at every "
                       "repetition of a loop. With the Scale and Harmonic grids, around the note that sounds. Double-click: off");
    detLbl.setInterceptsMouseClicks (true, false);
    styleLabel (detValue, 10, false, Pal::text2, true);
    detValue.setJustificationType (Justification::centredRight);
    detSlider.setRange (0.0, DETUNE_MAX_ST * 100.0, 0.0);   // cents
    detSlider.setDoubleClickReturnValue (true, 0.0);
    detSlider.setTooltip (detLbl.getTooltip());
    detSlider.onValueChange = [this]
    {
        if (updating) return;
        const float st = (float) detSlider.getValue() / 100.0f;
        applyToTargets ([st] (Pad& p) { p.detune = st; });
    };
    for (auto* c : std::initializer_list<Component*> { &detLbl, &detValue, &detSlider }) addAndMakeVisible (c);

    auto initRow = [this] (ToggleRow& r, const String& name, const String& tip)
    {
        r.name.setText (name, dontSendNotification);
        styleLabel (r.name, 11, false, Pal::text2);
        r.name.setTooltip (tip);
        r.name.setInterceptsMouseClicks (true, false);
        addAndMakeVisible (r.name);
        addAndMakeVisible (r.pill);
        addAndMakeVisible (r.seg);
    };
    initRow (muteRow, "Mute", "Silence the pad without changing its volume. Also in the right-click menu");
    styleLabel (lockLbl, 11, false, Pal::text2);
    for (auto* c : std::initializer_list<Component*> { &modeToggle, &lockLbl, &lockToggle }) addAndMakeVisible (c);
    muteRow.pill.setVisible (false);   // MUTED / LOCKED show in the title row instead
    muteRow.seg.onChange = [this] (bool on)
    {
        std::vector<int> ids;
        for (auto* p : model.cardTargets()) ids.push_back (p->id);
        model.setPadsMuted (ids, on);
        syncFromModel();
    };
    modeToggle.onChange = [this] (int which, bool on)
    {
        std::vector<int> ids;
        for (auto* p : model.cardTargets()) ids.push_back (p->id);
        if (which == 0) model.setPadsGate (ids, on);
        else if (which == 2) model.setPadsReverse (ids, on);
        else { for (auto* p : model.cardTargets()) model.setPadLoop (*p, on); syncFromModel(); }
    };
    lockToggle.onChange = [this] (int which, bool on) { applyToTargets ([which, on] (Pad& p) { (which == 0 ? p.lockPan : p.lockPitch) = on; }); };

    // Pad Control
    setBtnStyle (newBtn, BtnStyle::Dark);
    setBtnStyle (killBtn, BtnStyle::Danger);
    killBtn.setTooltip ("Kill the selected pad(s), or all pads when none is selected (asks first). Del: only the selected ones. Also in the right-click menu");
    addAndMakeVisible (controlBadge);
    addChildComponent (sessTag);
    addChildComponent (settingsTag);
    for (auto* c : std::initializer_list<Component*> { &loopingTag, &reverseTag, &mutedTag, &lockedTag, &sourceBadge, &controlBadge, &recMeter, &recBadge, &sessTag, &settingsTag })
        c->addMouseListener (this, false);   // a click anywhere on the title line folds the card
    randBtn.setTooltip ("Scramble the locations inside the selected pads' region, or across the whole arena if none are selected (locked pads stay in place)");
    resetBtn.setTooltip ("Put the selected pads (or all of them if none are selected) back on the initial grid (locked pads stay in place)");
    newBtn.onClick = [this] { model.addNewPad(); };
    killBtn.onClick = [this] { killPressed(); };
    randBtn.onClick = [this] { arena.randomise(); };
    resetBtn.onClick = [this] { model.resetPadPositions(); };
    for (auto* b : { &newBtn, &killBtn, &randBtn, &resetBtn }) addAndMakeVisible (b);

    // Sampling
    addAndMakeVisible (recBadge);
    recBadge.setTooltip ("Recordings are saved in " + model.recordingsFolder().getFullPathName() + " and added to the samples");
    styleLabel (recSourceLbl, 11, false, Pal::text2);
    addAndMakeVisible (recSourceLbl);
    for (int i = 0; i < kNumRecSources; ++i) recSourceBox.addItem (kRecSourceNames[i], i + 1);
    recSourceBox.setTooltip ("What to record: an audio input (Options > Audio/MIDI Settings; in a plugin, the host's input), "
                             "Lauki's own output, or both mixed");
    recSourceBox.onChange = [this]
    {
        if (updating || recSourceBox.getSelectedId() < 1) return;
        model.setRecSource ((RecSource) (recSourceBox.getSelectedId() - 1));
    };
    addAndMakeVisible (recSourceBox);
    styleLabel (recGainLbl, 11, false, Pal::text2);
    recGainLbl.setTooltip ("Gain of the source before the meter and Start at, one value per source (double-click: default). "
                           "Lauki output starts at +1.4 dB, what a pad at its default volume takes off, so sampling the "
                           "output again and again keeps the level");
    addAndMakeVisible (recGainLbl);
    recGain.setRange (kRecGainMinDb, kRecGainMaxDb, 0.0);
    recGain.setTooltip (recGainLbl.getTooltip());
    recGain.onValueChange = [this]
    {
        if (updating) return;
        model.setRecGainDb ((float) recGain.getValue());
    };
    addAndMakeVisible (recGain);
    styleLabel (recGainVal, 10, false, Pal::text2, true);
    recGainVal.setJustificationType (Justification::centredRight);
    addAndMakeVisible (recGainVal);
    recMeter.setTooltip ("Level of the source (-60 to +6 dBFS). The amber mark is the Start at level");
    addAndMakeVisible (recMeter);
    styleLabel (recStartLbl, 11, false, Pal::text2);
    recStartLbl.setTooltip ("Sample waits until the source reaches this level, so the sample starts with the sound. "
                            "All the way left: off, recording starts at once");
    addAndMakeVisible (recStartLbl);
    recThreshold.setRange (kRecThresholdOff, 0.0, 0.0);   // the first half dB (about a pixel) is off
    recThreshold.setDoubleClickReturnValue (true, kRecThresholdOff);
    recThreshold.setTooltip (recStartLbl.getTooltip());
    recThreshold.onValueChange = [this]
    {
        if (updating) return;
        model.setRecThresholdDb ((float) recThreshold.getValue());
    };
    addAndMakeVisible (recThreshold);
    styleLabel (recStartVal, 10, false, Pal::text2, true);
    recStartVal.setJustificationType (Justification::centredRight);
    addAndMakeVisible (recStartVal);
    initRow (intoPadRow, "Into selected pad", "On: the new recording goes to the selected pad(s) at once. "
                                              "Off: it waits for the next pad you click");
    intoPadRow.seg.onChange = [this] (bool on) { model.recIntoPad = on; syncRecorder(); };
    recBtn.setTooltip ("Start / stop sampling (R)");
    recBtn.onClick = [this] { model.toggleRecorder(); };
    addAndMakeVisible (recBtn);

    // Sessions and Settings cards

    // the Session rows: the common SessionRow (ixi-juce-guide §5), copied unchanged
    sessionRow.onSelect = [this] (int index) { model.applySession (index); };
    sessionRow.onRemove = [this] (int index) { model.removeSession (index); };
    sessionRow.onSave   = [this] { if (onSaveSession) onSaveSession(); };
    sessionRow.onImport = [this] { if (onLoadSession) onLoadSession(); };
    sessionRow.onNew    = [this] { model.newSession(); };
    sessionRow.setNewSessionTooltip ("Start from scratch: empty pads and the default settings (the loaded samples, saved sessions and the list are kept)");
    addAndMakeVisible (sessionRow);
    resetDefaultBtn.setTooltip ("Back to the default settings and order of the cards, with the field full of pads, each with a sound (keeps the samples, the sounds of the pads and the session list)");
    resetDefaultBtn.onConfirm = [this] { model.fillField(); };
    addAndMakeVisible (resetDefaultBtn);

    styleLabel (pitchLbl, 11, false, Pal::text2);
    styleLabel (pitchVal, 10, false, Pal::text2, true);
    pitchVal.setJustificationType (Justification::centredRight);
    styleLabel (pitchScale, 9, false, Pal::muted, true);
    pitchRange.setRange (-36, 36, 1);
    pitchRange.setTooltip ("Bottom = minimum, Top = maximum. Double-click: reset to +/-12 st");
    pitchRange.onValueChange = [this]
    {
        if (updating) return;
        int lo = (int) pitchRange.getMinValue(), hi = (int) pitchRange.getMaxValue();
        if (hi <= lo) { if (pitchRange.getThumbBeingDragged() == 1) lo = hi - 1; else hi = lo + 1; }
        setParam ("pitchMin", (float) lo);
        setParam ("pitchMax", (float) hi);
        syncParams();
    };
    pitchRange.onDragEnd = [this] { syncParams(); };
    for (auto* c : std::initializer_list<Component*> { &pitchLbl, &pitchVal, &pitchRange }) addAndMakeVisible (c);
    pitchRange.addMouseListener (this, false);

    // Pitch grid: same selectors, texts and tooltips as Slicer
    styleLabel (gridLbl, 11, false, Pal::text2);
    for (int i = 0; i < kNumPitchGrids; ++i) gridBox.addItem (kPitchGridNames[i], i + 1);
    gridBox.setTooltip ("What a dragged pad sticks to. Scale and Harmonic also keep every pad's pitch on the grid.");
    gridBox.onChange = [this]
    {
        const int g = gridBox.getSelectedId() - 1;
        if (updating || g < 0) return;
        model.setPitchGrid ((PitchGrid) g);
        static const char* msg[] = { "Pitch grid off: pads move freely.",
                                     "Pads snap to the cent marks.",
                                     "Every pad plays in the scale (root = each sample's own pitch).",
                                     "Every pad plays on the harmonic series of the lowest pitch of the range." };
        model.notifyToast (msg[g]);
        syncParams();
    };
    for (int i = 0; i < kNumScales; ++i) scaleBox.addItem (kScales[i].name, i + 1);
    scaleBox.setTooltip ("Scale for the Scale grid. Its root is each sample's own pitch (0 st).");
    scaleBox.onChange = [this]
    {
        const int sc = scaleBox.getSelectedId() - 1;
        if (updating || sc < 0) return;
        model.setScale (sc);
        model.notifyToast (String ("Scale: ") + kScales[sc].name + ".");
        syncParams();
    };
    for (auto* c : std::initializer_list<Component*> { &gridLbl, &gridBox, &scaleBox }) addAndMakeVisible (c);
    styleLabel (bgLbl, 11, false, Pal::text2);
    addAndMakeVisible (bgLbl);
    bgBtn.onClick = [this]
    {
        auto cs = std::make_unique<ColourSelector> (ColourSelector::showColourspace | ColourSelector::showSliders);
        cs->setCurrentColour (model.background, dontSendNotification);
        cs->setSize (240, 260);
        ixi::ui::wheelOnlyScrolls (*cs);
        struct L : ChangeListener
        {
            InspectorContent& o;
            explicit L (InspectorContent& x) : o (x) {}
            void changeListenerCallback (ChangeBroadcaster* b) override
            {
                o.model.background = static_cast<ColourSelector*> (b)->getCurrentColour().withAlpha (1.0f);
                o.arena.invalidateGrid();
                o.syncFromModel();
            }
        };
        static std::unique_ptr<L> listener;
        listener = std::make_unique<L> (*this);
        cs->addChangeListener (listener.get());
        CallOutBox::launchAsynchronously (std::move (cs), bgBtn.getScreenBounds(), nullptr);
    };
    addAndMakeVisible (bgBtn);

    for (auto* l : { &imageLbl, &amountLbl, &fitLbl }) styleLabel (*l, 11, false, Pal::text2);
    styleLabel (amountVal, 10, false, Pal::text2, true);
    amountVal.setJustificationType (Justification::centredRight);
    imageBtn.onClick = [this] { if (onLoadImage) onLoadImage(); };
    setBtnStyle (imageXBtn, BtnStyle::Danger);
    imageXBtn.setTooltip ("Remove the image");
    imageXBtn.onClick = [this] { model.removeFieldImage(); };
    imageAmount.setRange (0, 100, 0);              // pixel by pixel (guide §3); the text is rounded
    imageAmount.setDoubleClickReturnValue (true, ixi::BackImage::kDefaultAmount * 100.0);
    imageAmount.setTooltip ("How much of the image is seen over the background colour (double-click: 35 %)");
    imageAmount.onValueChange = [this] { if (! updating) model.setImageAmount ((float) imageAmount.getValue() / 100.0f); };
    fitLbl.setTooltip ("Stretch: the whole image, each pad stays on the same point of it when the window changes size. "
                         "Crop: fills the field and keeps the proportions");
    imageFit.onChange = [this] (bool crop) { if (! updating) model.setImageCrop (crop); };
    for (auto* c : std::initializer_list<Component*> { &imageLbl, &imageBtn }) addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &imageXBtn, &amountLbl, &imageAmount, &amountVal, &fitLbl, &imageFit }) addChildComponent (c);

    initRow (xfadeRow, "Loop crossfade", "5 ms equal-power crossfade at the loop point (max 10% of the region)");
    initRow (limiterRow, "Limiter", "On: when the output goes over 0 dB it is turned down for a moment, so it does not distort. Under 0 dB it changes nothing");
    limiterRow.pill.setTooltip ("The limiter is working: this is how much it turns the output down. Lower Vol, or the volume of the pads, and it goes");
    limiterRow.pill.setVisible (false);
    limiterRow.seg.onChange = [this] (bool on) { setParam ("limiter", on ? 1.0f : 0.0f); syncParams(); };
    if (model.takeLimiterDb != nullptr) model.takeLimiterDb();   // what it did before the window was open says nothing
    initRow (animRow, "Pad animation", "Colour fill and playhead on looping pads. Turn off to save CPU on slow computers");
    animRow.pill.setVisible (false);
    xfadeRow.seg.onChange = [this] (bool on) { setParam ("loopXfade", on ? 1.0f : 0.0f); syncParams(); };
    animRow.seg.onChange = [this] (bool on) { model.padAnimation = on; arena.repaint(); };

    guidesBtn.setTooltip ("Show or hide the background grid, the left ruler and the pitch/pan labels (G)");
    guidesBtn.onClick = [this] { if (onToggleGuides) onToggleGuides(); };
    addAndMakeVisible (guidesBtn);

    addCards();
    model.addListener (this);
    rebuildSampleList();
    rebuildSessions();
    syncRecorder();
    setSize (300, 800);
    resized();
    syncFromModel();
    syncParams();

    // the parts that take no keys (background, labels, switches): a click on them leaves the focus where it was. If not,
    // JUCE gives it to the panel's first menu, which takes the arrows and Return (guide §10)
    std::function<void (Component&)> keepFocus = [&] (Component& c)
    {
        if (! c.getWantsKeyboardFocus()) c.setMouseClickGrabsKeyboardFocus (false);
        for (auto* child : c.getChildren()) keepFocus (*child);
    };
    keepFocus (*this);
}

void InspectorContent::addCards()
{
    // The order of the app: its own cards first. The names are in the saved states: they never change
    cards.add ("pad", { &sampleLbl, &sampleBox, &loadBtn, &deleteBtn, &clearBtn, &region, &volLbl, &volSlider, &volValue, &modeToggle, &gapLbl, &gapSlider, &gapValue,
                        &detLbl, &detSlider, &detValue, &muteRow.name, &muteRow.seg, &lockLbl, &lockToggle },
               [this] (Rectangle<int> c) { return layOutPad (c); });
    cards.add ("control", { &newBtn, &killBtn, &randBtn, &resetBtn }, [this] (Rectangle<int> c) { return layOutControl (c); });
    cards.add ("sampling", { &recSourceLbl, &recSourceBox, &recGainLbl, &recGain, &recGainVal, &recStartLbl, &recThreshold, &recStartVal,
                             &intoPadRow.name, &intoPadRow.pill, &intoPadRow.seg, &recBtn },
               [this] (Rectangle<int> c) { return layOutSampling (c); });
    cards.add ("sessions", { &sessionRow }, [this] (Rectangle<int> c) { return layOutSessions (c); });
    cards.add ("settings", { &pitchLbl, &pitchVal, &pitchRange, &pitchScale, &gridLbl, &gridBox, &scaleBox, &bgLbl, &bgBtn, &guidesBtn,
                             &imageLbl, &imageBtn, &imageXBtn, &amountLbl, &imageAmount, &amountVal, &fitLbl, &imageFit,
                             &limiterRow.name, &limiterRow.pill, &limiterRow.seg, &xfadeRow.name, &xfadeRow.pill, &xfadeRow.seg,
                             &animRow.name, &animRow.pill, &animRow.seg, &resetDefaultBtn },
               [this] (Rectangle<int> c) { return layOutSettings (c); });
    cards.onHeight = [this] { relayout(); };
    cards.onOrder  = [this] { model.cardOrder = cards.getOrder(); };
    cards.onFold   = [this] (const String& name) { toggleFold (name); };
}

InspectorContent::~InspectorContent() { model.removeListener (this); }

void InspectorContent::setParam (const char* id, float v)
{
    if (auto* p = apvts.getParameter (id))
    {
        const float n = p->convertTo0to1 (v);
        if (std::abs (p->getValue() - n) < 1.0e-6f) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (n);
        p->endChangeGesture();
    }
}

void InspectorContent::applyToTargets (std::function<void (Pad&)> fn)
{
    std::vector<int> ids;
    for (auto* p : model.cardTargets()) { fn (*p); ids.push_back (p->id); }
    if (ids.empty()) return;
    model.padsChanged (ids);
    syncFromModel();
}

void InspectorContent::padsChanged (const std::vector<int>& ids)
{
    if (std::find (ids.begin(), ids.end(), model.selectedPadId) != ids.end()) syncFromModel();
}

void InspectorContent::rebuildSampleList()
{
    const ScopedValueSetter<bool> svs (updating, true);
    sampleBox.clear (dontSendNotification);
    sampleBox.addItem (String::fromUTF8 ("\xe2\x80\x94 Choose or import audio \xe2\x80\x94"), 1);
    for (auto& s : model.library)
        sampleBox.addItem (s->name + " (" + String (s->duration, 2) + "s)", s->id + 1);
    updateSampleButtons();
}

void InspectorContent::updateSampleButtons()
{
    clearBtn.setEnabled (! model.library.empty());
    deleteBtn.setEnabled (sampleBox.getSelectedId() > 1);
    if (! deleteBtn.isEnabled()) deleteBtn.disarm();
    if (! clearBtn.isEnabled()) clearBtn.disarm();
}

void InspectorContent::rebuildSessions()
{
    const ScopedValueSetter<bool> svs (updating, true);
    sessionRow.setSessions (model.sessionStore.displayNames(), model.activeSession());
    updateFoldTags();
}

void InspectorContent::showRegion (const Pad* p)
{
    const SampleItem* s = p != nullptr ? model.getSample (p->sampleId) : nullptr;
    region.editor.setPeaks (s != nullptr ? s->id : 0, s != nullptr ? std::vector<float> (s->peaks.begin(), s->peaks.end()) : std::vector<float>());
    region.setValues (p != nullptr ? p->trimStart : 0.0f, p != nullptr ? p->trimEnd : 1.0f, s != nullptr ? s->duration : 0.0);
}

void InspectorContent::syncParams()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int lo = (int) apvts.getRawParameterValue ("pitchMin")->load();
    const int hi = (int) model.pitchMax();
    pitchRange.setMinAndMaxValues (lo, hi, dontSendNotification);
    auto f = [] (int v) { return (v > 0 ? "+" : "") + String (v); };
    pitchVal.setText (f (lo) + " to " + f (hi) + " st", dontSendNotification);
    limiterRow.seg.setOn (apvts.getRawParameterValue ("limiter")->load() >= 0.5f);
    const bool xf = apvts.getRawParameterValue ("loopXfade")->load() >= 0.5f;
    xfadeRow.seg.setOn (xf);
    xfadeRow.pill.set (xf ? "5 ms ON" : "5 ms OFF", xf ? Badge::Green : Badge::Grey);
    const auto grid = model.pitchGrid();
    gridBox.setSelectedId ((int) grid + 1, dontSendNotification);
    scaleBox.setSelectedId (model.scaleIndex() + 1, dontSendNotification);
    ixi::ui::enableMenu (scaleBox, grid == PitchGrid::Scale);   // these menus may have the keyboard
    updateFoldTags();
}

void InspectorContent::killPressed()
{
    const double now = Time::getMillisecondCounterHiRes();
    const bool quick = now - lastKillClick < 600.0;   // a double click, or deleting one after another
    lastKillClick = now;
    if (! model.selectedIds.empty()) { killAskAt = 0; model.deleteSelectedPads(); return; }
    if (model.pads.empty() || quick) return;
    // none selected: all of them, but only after "Sure?"
    if (killAskAt > 0 && now - killAskAt < 3000.0)
    {
        killAskAt = 0;
        setBtnStyle (killBtn, BtnStyle::Danger); killBtn.setButtonText ("Kill Pad");
        std::vector<int> ids;
        for (auto& p : model.pads) ids.push_back (p.id);
        model.removePads (ids);
        model.notifyToast ("Deleted all " + String ((int) ids.size()) + " pads");
        return;
    }
    killAskAt = now;
    killBtn.setButtonText ("Sure?");
    setBtnStyle (killBtn, BtnStyle::DangerArmed);
    Timer::callAfterDelay (3000, [safe = Component::SafePointer<InspectorContent> (this), at = now]
    {
        if (safe != nullptr && safe->killAskAt == at)
        {
            safe->killAskAt = 0;
            safe->killBtn.setButtonText ("Kill Pad");
            setBtnStyle (safe->killBtn, BtnStyle::Danger);
        }
    });
}

std::vector<Colour> InspectorContent::currentPadCols()
{
    std::vector<Colour> out;
    if (model.cardActsOnAll()) return out;
    const auto t = model.cardTargets();
    if (t.size() > 3) return out;
    for (auto* p : t)
    {
        const auto c = padColourFromPosition (p->x, p->y);
        if (std::find (out.begin(), out.end(), c) == out.end()) out.push_back (c);   // a colour that repeats, once
    }
    return out;
}

void InspectorContent::syncFromModel()
{
    const ScopedValueSetter<bool> svs (updating, true);
    // The Pad card acts on the selected pads, or on all of them when none is selected (ixi-juce-guide §3)
    const auto targets = model.cardTargets();
    const bool all = model.cardActsOnAll();
    padCols = currentPadCols();
    Pad* pad = targets.size() == 1 ? targets.front() : nullptr;   // one pad: its own values and state badges
    multiLabel.setText ({}, dontSendNotification);
    lastPadState = -1;
    for (auto* c : std::initializer_list<Component*> { &sampleLbl, &volLbl, &volSlider, &volValue,
                                                       &muteRow.seg, &modeToggle, &lockToggle, &detLbl, &detSlider, &detValue })
        c->setEnabled (! targets.empty());
    ixi::ui::enableMenu (sampleBox, ! targets.empty());
    const bool anyLoop = std::any_of (targets.begin(), targets.end(), [] (const Pad* p) { return p->loop; });
    for (auto* c : std::initializer_list<Component*> { &gapLbl, &gapSlider, &gapValue }) c->setEnabled (anyLoop);   // the gap is of the loops
    // Region needs one waveform: with none selected it says so (guide §3)
    const bool hasSel = ! model.selectedIds.empty();
    region.setHint (targets.empty() ? "No pads" : hasSel ? "" : "Select a pad");
    killBtn.setEnabled (! targets.empty());
    if (targets.empty())
    {
        padTitle.setText ("PAD", dontSendNotification);
        loopingTag.setVisible (false); reverseTag.setVisible (false); mutedTag.setVisible (false); lockedTag.setVisible (false);
        sourceBadge.set ("No pads", Badge::Grey);
        controlBadge.set ({}, Badge::Grey);
        sampleBox.setSelectedId (1, dontSendNotification);
        showRegion (nullptr);
    }
    else
    {
        if (pad != nullptr && ! all)
        {
            padTitle.setText ("PAD #" + String (model.padIndex (pad->id)), dontSendNotification);
            const SampleItem* s = model.getSample (pad->sampleId);
            if (s != nullptr) sourceBadge.set (s->name.substring (0, 22) + " " + String (s->duration, 2) + "s", Badge::Blue);
            else sourceBadge.set (pad->pending ? "Missing: " + pad->pending->name.substring (0, 18) : "No sample", Badge::Amber);
        }
        else
        {
            padTitle.setText ("PADS", dontSendNotification);
            sourceBadge.set (all ? String ("ALL PADS") : String ((int) targets.size()) + " PADS", all ? Badge::AmberSolid : Badge::Blue);
        }
        if (all) controlBadge.set ("ALL PADS", Badge::AmberSolid);
        else if (pad != nullptr) controlBadge.set ("PAD #" + String (model.padIndex (pad->id)), Badge::Blue);
        else controlBadge.set (String ((int) targets.size()) + " PADS", Badge::Blue);
        // the values: the same in every target, or "mixed"
        auto same = [&targets] (auto get) { for (auto* p : targets) if (get (*p) != get (*targets.front())) return false; return true; };
        const bool sameSample = same ([] (const Pad& p) { return p.sampleId; });
        const SampleItem* s = model.getSample (targets.front()->sampleId);
        sampleBox.setSelectedId (sameSample && s != nullptr ? s->id + 1 : 1, dontSendNotification);
        // Region: the primary pad's waveform (one pad, or the selection's main one)
        Pad* regionPad = pad != nullptr ? pad : model.selectedPad();
        showRegion (hasSel ? regionPad : nullptr);
        float vmax = -60.0f;
        for (auto* p : targets) vmax = std::max (vmax, p->volumeDb);
        volSlider.setValue (vmax, dontSendNotification);
        volValue.setText (formatDb (vmax), dontSendNotification);
        auto setSeg = [&] (ToggleRow& r, auto get)
        {
            if (same (get)) r.seg.setOn (get (*targets.front())); else r.seg.setMixed();
        };
        setSeg (muteRow, [] (const Pad& p) { return p.muted; });
        using MT = MultiToggle;
        auto state = [&] (auto get) { return ! same (get) ? MT::Mixed : get (*targets.front()) ? MT::On : MT::Off; };
        modeToggle.set ({ state ([] (const Pad& p) { return p.gate; }), state ([] (const Pad& p) { return p.loop; }), state ([] (const Pad& p) { return p.reverse; }) });
        lockToggle.set ({ state ([] (const Pad& p) { return p.lockPan; }), state ([] (const Pad& p) { return p.lockPitch; }) });
        const float det = targets.front()->detune;
        detSlider.setValue (det * 100.0f, dontSendNotification);
        detValue.setText (! same ([] (const Pad& p) { return p.detune; }) ? String ("mixed")
                          : det <= 0 ? String ("off") : String::fromUTF8 ("\xc2\xb1") + String (roundToInt (det * 100.0f)) + " ct", dontSendNotification);
        const float gap = targets.front()->loopGap;
        gapSlider.setValue (gap, dontSendNotification);
        gapValue.setText (! same ([] (const Pad& p) { return p.loopGap; }) ? String ("mixed")
                          : gap <= 0 ? String ("off") : String (gap, 2) + " s", dontSendNotification);
    }
    // another state, or reset to default: the cards too
    cards.setOrder (model.cardOrder);
    for (auto& name : cards.getShown()) if (cards.isOpen (name) == model.fold (name)) { relayout(); break; }
    animRow.seg.setOn (model.padAnimation);
    bgBtn.setTooltip ("Field colour #" + model.background.toDisplayString (false).toLowerCase() + ". Click to change it");
    bgBtn.setColour (TextButton::buttonColourId, model.background);
    setGuidesText (model.guidesVisible);
    syncImage();
    updateSampleButtons();
    tick();
    repaint();
}

void InspectorContent::syncImage()
{
    const ScopedValueSetter<bool> svs (updating, true);
    if (shownImage != model.hasFieldImage())
    {
        shownImage = model.hasFieldImage();
        for (auto* c : std::initializer_list<Component*> { &imageXBtn, &amountLbl, &imageAmount, &amountVal, &fitLbl, &imageFit }) c->setVisible (shownImage);
        resized();
        if (auto* panel = findParentComponentOfClass<InspectorComponent>()) panel->resized();   // two rows more, or less
    }
    const auto& im = model.fieldImage;
    String t = shownImage ? im.name : String ("Load Image");
    for (int n = im.name.length() - 1; shownImage && n > 0 && ixi::ui::textWidth (uiFont (12.0f), t) > (float) imageBtn.getWidth() - 14.0f; --n)
        t = im.name.substring (0, n).trimEnd() + String::fromUTF8 ("\xe2\x80\xa6");
    imageBtn.setButtonText (t);
    imageBtn.setTooltip (shownImage ? im.name + ". Click to choose another image"
                                    : String ("A picture of yours behind the field (PNG or JPG): a score, a graphic score, a map, a photo to play over. "
                                              "You can also drop it on the window"));
    imageAmount.setValue (im.amount * 100.0f, dontSendNotification);
    amountVal.setText (String (roundToInt (im.amount * 100.0f)) + " %", dontSendNotification);
    imageFit.setState (im.crop);
}

void InspectorContent::applyRelativeVolume (float shown)
{
    model.setCardVolume (shown);
    syncFromModel();
}

void InspectorContent::relayout()
{
    updateFoldTags();
    resized();
    if (auto* panel = findParentComponentOfClass<InspectorComponent>()) panel->resized();   // the viewport takes the new height
}

void InspectorContent::toggleFold (const String& card)
{
    bool& f = model.fold (card);
    f = ! f;
    relayout();
}

String InspectorContent::cardTitleAt (Point<int> p) const
{
    for (auto& name : cards.getShown()) if (cards.getBounds (name).withHeight (ixi::ui::FoldHead::kHeight).contains (p)) return name;
    return {};
}

void InspectorContent::mouseDown (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    if (const auto card = cardTitleAt (p); card.isNotEmpty()) toggleFold (card);
}

void InspectorContent::mouseMove (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    setMouseCursor (cardTitleAt (p).isNotEmpty() ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void InspectorContent::updateFoldTags()
{
    // SESSIONS: the session's name (no .json); SETTINGS: the scale or the grid, none when Off. Only while closed.
    const auto names = model.sessionStore.displayNames();
    const int active = model.activeSession();
    String sess = names.isEmpty() ? "No sessions" : (active >= 0 ? names[active] : String ("None selected"));
    if (sess.length() > 24) sess = sess.substring (0, 23) + String::fromUTF8 ("\xe2\x80\xa6");
    sessTag.set (sess, Badge::Grey);
    sessTag.setVisible (model.foldSessions);
    const auto grid = model.pitchGrid();
    settingsTag.set (grid == PitchGrid::Scale ? String (kScales[model.scaleIndex()].name) : String (kPitchGridNames[(int) grid]), Badge::Grey);
    settingsTag.setVisible (model.foldSettings && grid != PitchGrid::Off);
}

void InspectorContent::mouseDoubleClick (const MouseEvent& e)
{
    if (e.eventComponent == &volSlider)
    {
        applyToTargets ([] (Pad& p) { p.volumeDb = -1.4f; });
        return;
    }
    if (e.eventComponent != &pitchRange) return;
    setParam ("pitchMin", -12.0f);
    setParam ("pitchMax", 12.0f);
    syncParams();
}

void InspectorContent::syncRecorder()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const bool active = model.isRecorderActive();
    recSourceBox.setSelectedId ((int) model.recSource() + 1, dontSendNotification);
    ixi::ui::enableMenu (recSourceBox, ! active);   // with R just after using it
    const float gdb = model.recGainDb();
    recGain.setDoubleClickReturnValue (true, kRecGainDefaultDb[(int) model.recSource()]);
    recGain.setValue (gdb, dontSendNotification);
    recGainVal.setText ((gdb > 0.04f ? "+" : "") + String (gdb, 1) + " dB", dontSendNotification);
    const float thr = model.recThresholdDb();
    recThreshold.setValue (thr, dontSendNotification);
    recStartVal.setText (thr <= kRecThresholdOff + 0.5f ? String ("off") : String (roundToInt (thr)) + " dB", dontSendNotification);
    intoPadRow.seg.setOn (model.recIntoPad);
    intoPadRow.pill.set (model.recIntoPad ? "SELECTED PAD" : "NEXT PAD CLICKED", model.recIntoPad ? Badge::Blue : Badge::Grey);
    lastRecTick = 0;
    tick();
    resized();
}

void InspectorContent::placeLimiterPill()
{
    const auto n = limiterRow.name.getBounds();   // empty while SETTINGS is folded
    limiterRow.pill.setBounds (n.isEmpty() ? Rectangle<int>() : Rectangle<int> (n.getRight() + 4, n.getY() + 2, limiterRow.pill.idealWidth(), 16));
}

void InspectorContent::tick()
{
    {   // the limiter: how much it takes off, the most of the last second, so that it can be read
        const double now = Time::getMillisecondCounterHiRes();
        const float reduction = model.takeLimiterDb != nullptr ? model.takeLimiterDb() : 0.0f;
        if (reduction <= shownReduction || now - shownReductionAt > 1000.0)
        {
            shownReduction = reduction;
            shownReductionAt = now;
            const bool works = reduction <= -0.1f;
            if (works) { limiterRow.pill.set (String (reduction, 1) + " dB", Badge::Amber); placeLimiterPill(); }
            limiterRow.pill.setVisible (works);
        }
    }
    {
        // SAMPLING card: meter, state, time (the button blinks twice a second while recording)
        const double now = Time::getMillisecondCounterHiRes();
        float l = 0, r = 0;
        model.recorder.takePeaks (l, r);
        recMeter.update (l, r, model.recorder.sourceIsStereo (model.recSource()), model.recThresholdDb(), 1.0 / 15.0);
        if (now - lastRecTick >= 250)
        {
            lastRecTick = now;
            const auto st = model.recorder.getState();
            const double secs = model.recorder.recordedSeconds();
            const String t = String ((int) secs / 60) + ":" + String (std::fmod (secs, 60.0), 1).paddedLeft ('0', 4);
            recBlink = ! recBlink;
            if (st == SampleRecorder::State::Recording)
            {
                recBadge.set (String::fromUTF8 ("\xe2\x97\x8f REC ") + t, Badge::Red);
                setBtnStyle (recBtn, BtnStyle::Rec);
                recBtn.setButtonText (String::fromUTF8 (recBlink ? "\xe2\x96\xa0 " : "   ") + "Stop (R)");
            }
            else if (st == SampleRecorder::State::Waiting)
            {
                recBadge.set ("WAITING", Badge::Amber);
                setBtnStyle (recBtn, BtnStyle::Active);
                recBtn.setButtonText (String::fromUTF8 ("Waiting\xe2\x80\xa6 (R to cancel)"));
            }
            else
            {
                recBadge.set ("READY", Badge::Grey);
                setBtnStyle (recBtn, BtnStyle::Danger);
                recBtn.setButtonText (String::fromUTF8 ("\xe2\x97\x8f Sample (R)"));
            }
            const int bw = recBadge.idealWidth();
            if (recBadge.getWidth() != bw && ! recBadge.getBounds().isEmpty())
                recBadge.setBounds (recBadge.getRight() - bw, recBadge.getY(), bw, recBadge.getHeight());
            recBtn.repaint();
        }
    }

    if (auto cols = currentPadCols(); cols != padCols) { padCols = std::move (cols); resized(); repaint(); }   // a pad was moved
    const auto ct = model.cardTargets();
    Pad* pad = ct.size() == 1 && ! model.cardActsOnAll() ? ct.front() : nullptr;   // state badges: one pad only
    const bool looping = pad != nullptr && model.isPadLooping (pad->id);
    const int state = pad == nullptr ? 0 : (looping ? 1 : (pad->loop ? 2 : 3)) + (pad->reverse ? 10 : 0)
                                              + (pad->muted ? 100 : 0) + (pad->lockPan ? 1000 : 0) + (pad->lockPitch ? 2000 : 0);
    if (state != lastPadState)
    {
        lastPadState = state;
        loopingTag.setVisible (looping);
        reverseTag.setVisible (pad != nullptr && pad->reverse);
        mutedTag.setVisible (pad != nullptr && pad->muted);
        lockedTag.setVisible (pad != nullptr && (pad->lockPan || pad->lockPitch));
        if (pad != nullptr) lockedTag.set (pad->locked() ? "LOCKED" : pad->lockPan ? "PAN LOCK" : "PITCH LOCK", Badge::Red);
        resized();
    }
}

void InspectorContent::paint (Graphics& g)
{
    cards.paint (g);   // ALL PADS: only the badge is amber, the card stays white (ixi-juce-guide §3)
    if (! padCols.empty())
    {
        auto r = padColsArea.toFloat().withHeight (14.0f).translated (0, 0.5f);
        const float w = padCols.size() == 1 ? 14.0f : 9.0f;
        for (auto& c : padCols) { g.setColour (c); g.fillRoundedRectangle (r.removeFromLeft (w), 3.0f); r.removeFromLeft (2.0f); }
    }
    // pitch range scale
    g.setColour (Pal::muted);
    g.setFont (monoFont (9.0f));
    const auto sr = pitchScale.getBounds();
    g.drawText ("-36", sr, Justification::centredLeft);
    g.drawText ("0 st", sr, Justification::centred);
    g.drawText ("+36", sr, Justification::centredRight);
    g.setColour (Pal::muted);
    g.setFont (uiFont (10.0f).withExtraKerningFactor (0.06f));   // card titles as ixi::ui::Heading: not bold
    for (const auto& [name, title] : { std::pair { "pad", "" }, { "control", "PAD CONTROL" }, { "sampling", "SAMPLING" }, { "sessions", "SESSIONS" }, { "settings", "SETTINGS" } })
    {
        const auto c = cards.getBounds (name);
        // the triangle (8 px): closed, open
        const float tx = (float) c.getX() + 11.0f, ty = (float) c.getY() + 15.0f;
        Path tri;
        if (cards.isOpen (name)) tri.addTriangle (tx - 1.0f, ty - 2.5f, tx + 7.0f, ty - 2.5f, tx + 3.0f, ty + 3.0f);
        else                     tri.addTriangle (tx, ty - 4.0f, tx, ty + 4.0f, tx + 6.0f, ty);
        g.fillPath (tri);
        g.drawText (title, c.getX() + 10 + kTriW, c.getY() + 8, 200, 14, Justification::centredLeft);   // PAD: a label, its text changes
    }
}

void InspectorContent::resized()
{
    for (auto& name : cards.getShown()) cards.setOpen (name, ! model.fold (name));
    contentHeight = cards.layOut (8, cardGap, getWidth() - 16);
    repaint();
}

/** 5 above and below; returns where the next widget goes. */
int InspectorContent::sep (int y) { cards.separator (y + 6); return y + 11; }

void InspectorContent::layOutRow (ToggleRow& r, int ix, int iw, int& y)
{
    const int nw = (int) GlyphArrangement::getStringWidth (r.name.getFont(), r.name.getText()) + 6;
    r.name.setBounds (ix, y + 2, nw, 20);
    if (r.pill.isVisible()) r.pill.setBounds (ix + nw + 4, y + 4, r.pill.idealWidth(), 16);
    r.seg.setBounds (ix + iw - 76, y + 2, 76, 20);
    y += rowH;
}

int InspectorContent::layOutPad (Rectangle<int> c)
{
    const int ix = c.getX() + 10, iw = c.getWidth() - 20;
    int y = c.getY() + cardPad;
    const int tw = (int) GlyphArrangement::getStringWidth (padTitle.getFont(), padTitle.getText()) + 4;
    // the colour of the selected pad(s) before the title: one 14 x 14 square, or 9 wide per colour (2 to 3), 2 apart
    padColsArea = { ix + kTriW, y, padCols.empty() ? 0 : (padCols.size() == 1 ? 14 : (int) padCols.size() * 11 - 2), 15 };
    const int tx = ix + kTriW + (padCols.empty() ? 0 : padColsArea.getWidth() + 6);
    padTitle.setBounds (tx, y, tw, 15);
    int bx = tx + tw;
    const int mw = multiLabel.getText().isEmpty() ? 0 : (int) GlyphArrangement::getStringWidth (multiLabel.getFont(), multiLabel.getText()) + 6;
    multiLabel.setBounds (bx, y, mw, 15); bx += mw + 4;
    if (loopingTag.isVisible()) { loopingTag.setBounds (bx, y, loopingTag.idealWidth(), 15); bx += loopingTag.idealWidth() + 4; }
    for (auto* t : { &loopingTag, &reverseTag, &mutedTag, &lockedTag })
        if (t != &loopingTag && t->isVisible()) { t->setBounds (bx, y, t->idealWidth(), 15); bx += t->idealWidth() + 4; }
    // the name of the sample takes what the states leave (it is in the Sample menu too), and goes when that is too little
    const int sbw = std::min ({ iw / 2, sourceBadge.idealWidth(), ix + iw - bx });
    sourceBadge.setBounds (ix + iw - std::max (0, sbw), y, sbw < 40 ? 0 : sbw, 15);
    y += 15 + 6;
    sampleLbl.setBounds (ix, y, 46, 24);
    sampleBox.setBounds (ix + 52, y, iw - 52, 24);
    y += 24 + 5;
    {
        // Load Sample(s) | delete | delete all
        auto r = Rectangle<int> (ix, y, iw, btnH);
        const int small = (iw - 12) / 4;
        clearBtn.setBounds (r.removeFromRight (small));
        r.removeFromRight (6);
        deleteBtn.setBounds (r.removeFromRight (small));
        r.removeFromRight (6);
        loadBtn.setBounds (r);
        y += btnH;
    }
    y = sep (y);
    region.setBounds (ix, y, iw, ixi::ui::RegionSection::kHeight);
    y += ixi::ui::RegionSection::kHeight;
    y = sep (y);
    volLbl.setBounds (ix, y, 32, 20);
    volValue.setBounds (ix + iw - 56, y, 56, 20);
    volSlider.setBounds (ix + 40, y, iw - 40 - 64, 20);
    y += 20;
    y = sep (y);
    // GATE | LOOP | REVERSE, over the whole width; then what depends on them, and the detune
    modeToggle.setBounds (ix, y, iw, 22);
    y += 22 + 4;
    for (auto& [name, slider, value] : { std::tuple<Label&, Slider&, Label&> { gapLbl, gapSlider, gapValue }, { detLbl, detSlider, detValue } })
    {
        name.setBounds (ix, y, 44, 20);
        value.setBounds (ix + iw - 56, y, 56, 20);
        slider.setBounds (ix + 44, y, iw - 44 - 64, 20);
        y += 21;   // two slider rows in a row: 1 px between them (guide §3)
    }
    y += 4;
    {
        // Mute | Lock share one line (ixi-juce-guide §3): two halves, 18 apart, label left and switch right, no pill
        cards.separator (y);
        const int half = (iw - 18) / 2;
        muteRow.name.setBounds (ix, y + 2, 40, 20);
        muteRow.seg.setBounds (ix + half - 76, y + 2, 76, 20);
        lockLbl.setBounds (ix + half + 18, y + 2, 34, 20);
        lockToggle.setBounds (ix + iw - 84, y + 2, 84, 20);
        y += rowH;
    }
    return y + 4;
}

int InspectorContent::layOutControl (Rectangle<int> c)
{
    const int ix = c.getX() + 10, iw = c.getWidth() - 20;
    int y = c.getY() + cardPad;
    const int cbw = controlBadge.idealWidth();
    controlBadge.setBounds (ix + iw - cbw, y, cbw, 15);
    y += 14 + 6;
    auto grid2 = [&] (Button& a, Button& b)
    {
        const int w2 = (iw - 6) / 2;
        a.setBounds (ix, y, w2, btnH);
        b.setBounds (ix + iw - w2, y, w2, btnH);
        y += btnH + btnGap;
    };
    grid2 (newBtn, killBtn);
    grid2 (randBtn, resetBtn);
    return y + cardPad - btnGap;
}

// title | meter | status badge (the meter takes the room the widest badge leaves)
int InspectorContent::layOutSampling (Rectangle<int> c)
{
    const int ix = c.getX() + 10, iw = c.getWidth() - 20;
    int y = c.getY() + cardPad;
    {
        const int bw = recBadge.idealWidth();
        recBadge.setBounds (ix + iw - bw, y - 1, bw, 16);
        const int titleW = kTriW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SAMPLING") + 10;
        const int slotW = (int) std::ceil (GlyphArrangement::getStringWidth (monoFont (9.0f), String::fromUTF8 ("\xe2\x97\x8f REC 0:00.0"))) + 14;
        recMeter.setBounds (ix + titleW, y + 2, iw - titleW - slotW - 8, 10);
    }
    y += 14 + 6;
    {
        auto r = Rectangle<int> (ix, y, iw, 22);
        recSourceLbl.setBounds (r.removeFromLeft (52));
        recSourceBox.setBounds (r);
        y += 22 + 5;   // 5 between widgets (guide §3)
        r = Rectangle<int> (ix, y, iw, 20);
        recGainLbl.setBounds (r.removeFromLeft (52));
        recGainVal.setBounds (r.removeFromRight (56));
        r.removeFromRight (8);
        recGain.setBounds (r);
        y += 20 + 1;   // sliders in a row: 1 apart, 21 from one to the next (guide §3)
        r = Rectangle<int> (ix, y, iw, 20);
        recStartLbl.setBounds (r.removeFromLeft (52));
        recStartVal.setBounds (r.removeFromRight (56));
        r.removeFromRight (8);
        recThreshold.setBounds (r);
        y += 20;
    }
    y = sep (y);
    y -= 2;
    layOutRow (intoPadRow, ix, iw, y);
    y += 2;
    recBtn.setBounds (ix, y, iw, bigBtnH);
    return y + bigBtnH + cardPad;
}

// the two Session rows, alone in their card
int InspectorContent::layOutSessions (Rectangle<int> c)
{
    const int ix = c.getX() + 10, iw = c.getWidth() - 20;
    int y = c.getY() + cardPad;
    {
        const int tw2 = kTriW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SESSIONS") + 12;
        const int bw = std::min (iw - tw2, sessTag.idealWidth());
        sessTag.setBounds (ix + iw - bw, y - 1, bw, 16);
    }
    y += 14 + 6;
    {
        sessionRow.setBounds (ix, y, iw, ixi::SessionRow::idealHeight);
        y += ixi::SessionRow::idealHeight;
    }
    return y + cardPad - 2;
}

int InspectorContent::layOutSettings (Rectangle<int> c)
{
    const int ix = c.getX() + 10, iw = c.getWidth() - 20;
    int y = c.getY() + cardPad;
    {
        const int tw2 = kTriW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SETTINGS") + 12;
        const int bw = std::min (iw - tw2, settingsTag.idealWidth());
        settingsTag.setBounds (ix + iw - bw, y - 1, bw, 16);
    }
    y += 14 + 6;
    pitchLbl.setBounds (ix, y, iw - 100, 16);
    pitchVal.setBounds (ix + iw - 100, y, 100, 16);
    y += 16;
    pitchRange.setBounds (ix - 5, y, iw + 10, 22);
    y += 21;
    pitchScale.setBounds (ix, y, iw, 12);
    y += 12;
    y += 4;
    {
        auto gridRow = Rectangle<int> (ix, y, iw, 22);
        gridLbl.setBounds (gridRow.removeFromLeft (GlyphArrangement::getStringWidthInt (gridLbl.getFont(), gridLbl.getText()) + 2));
        gridRow.removeFromLeft (6);
        gridBox.setBounds (gridRow.removeFromLeft (92));
        gridRow.removeFromLeft (6);
        scaleBox.setBounds (gridRow);
        y += 22;
    }
    y = sep (y);
    {
        // Background (left half) | Hide Guides (right half)
        const int half = (iw - 6) / 2;
        const int lw = GlyphArrangement::getStringWidthInt (bgLbl.getFont(), bgLbl.getText()) + 4;
        bgLbl.setBounds (ix, y, lw, btnH);
        bgBtn.setBounds (ix + lw + 2, y + 2, 26, btnH - 4);
        guidesBtn.setBounds (ix + iw - half, y, half, btnH);
        y += btnH + btnGap;
        // Image: Load Image, or its name and x; with an image, Amount and Fit
        auto r = Rectangle<int> (ix, y, iw, btnH);
        imageLbl.setBounds (r.removeFromLeft (52));
        if (shownImage) { imageXBtn.setBounds (r.removeFromRight (22)); r.removeFromRight (6); }
        imageBtn.setBounds (r);
        y += btnH;
        if (shownImage)
        {
            y += btnGap;
            r = Rectangle<int> (ix, y, iw, 20);
            amountLbl.setBounds (r.removeFromLeft (52));
            amountVal.setBounds (r.removeFromRight (56));
            r.removeFromRight (8);
            imageAmount.setBounds (r);
            y += 20 + btnGap;
            fitLbl.setBounds (ix, y, 52, 20);
            imageFit.setBounds (ix + iw - 120, y, 120, 20);
            y += 20;
        }
    }
    y = sep (y);
    y -= 2;
    layOutRow (limiterRow, ix, iw, y);
    layOutRow (xfadeRow, ix, iw, y);
    cards.separator (y);
    layOutRow (animRow, ix, iw, y);
    placeLimiterPill();
    // reset to default: the last row of SETTINGS, on the right
    y += 2;
    resetDefaultBtn.setBounds (ix + iw - 104, y, 104, 20);
    return y + 20 + cardPad - 2;
}

} // namespace lauki
