#include "InspectorComponent.h"
#include "ArenaComponent.h"
#include "ArenaComponent.h"

namespace lauki
{
using namespace juce;

// ---------------------------------------------------------------- RegionEditor
void RegionEditor::setData (const SampleItem* item, float s, float e)
{
    const int id = item != nullptr ? item->id : 0;
    if (id != sampleId) { sampleId = id; cache = {}; }
    hasPeaks = item != nullptr;
    if (item != nullptr) peaks = item->peaks;
    if (s != ts || e != te || cache.isNull()) { ts = s; te = e; repaint(); }
}

RegionEditor::Mode RegionEditor::hitTest (float x) const
{
    const float w = (float) getWidth();
    const float xs = ts * w, xe = te * w;
    if (std::abs (x - xs) <= 7 && x <= xe - 2) return Start;
    if (std::abs (x - xe) <= 7) return End;
    if (std::abs (x - xs) <= 7) return Start;
    if (x > xs && x < xe) return Band;
    return x < xs ? Start : End;
}

void RegionEditor::paint (Graphics& g)
{
    const int w = getWidth(), h = getHeight();
    const int key = sampleId * 100000 + w * 100 + h;
    if (cache.isNull() || cacheKey != key)
    {
        cacheKey = key;
        const float sc = (float) Component::getApproximateScaleFactorForComponent (this);
        cache = Image (Image::ARGB, std::max (1, roundToInt (w * sc)), std::max (1, roundToInt (h * sc)), true);
        Graphics cg (cache);
        cg.addTransform (AffineTransform::scale (sc));
        cg.fillAll (Pal::slate100);
        if (! hasPeaks)
        {
            cg.setColour (Colour (0xffcbd5e1));
            cg.drawHorizontalLine (h / 2, 0.0f, (float) w);
        }
        else
        {
            ColourGradient grad (Colour (0xff7c3aed), 0, 0, Colour (0xfff97316), (float) w, 0, false);
            grad.addColour (0.5, Colour (0xffec4899));
            cg.setGradientFill (grad);
            const float bw = (float) w / NUM_PEAKS, cy = h * 0.5f;
            for (int i = 0; i < NUM_PEAKS; ++i)
            {
                const float amp = std::max (0.06f, peaks[(size_t) i]) * (h * 0.82f);
                cg.fillRect (i * bw, cy - amp / 2, std::max (1.0f, bw - 0.5f), amp);
            }
        }
    }
    g.drawImage (cache, getLocalBounds().toFloat());
    const float xs = ts * w, xe = te * w;
    g.setColour (Colour (0xff0f172a).withAlpha (0.35f));
    g.fillRect (0.0f, 0.0f, xs, (float) h);
    g.fillRect (xe, 0.0f, w - xe, (float) h);
    g.setColour (Pal::blueLt.withAlpha (mode == Band ? 0.16f : 0.1f));
    g.fillRect (xs, 0.0f, xe - xs, (float) h);
    for (float x : { xs, xe })
    {
        auto r = Rectangle<float> (12.0f, (float) h).withCentre ({ jlimit (6.0f, w - 6.0f, x), h * 0.5f });
        g.setColour (Pal::darker); g.fillRect (r);
        g.setColour (Colours::white); g.drawRect (r, 1.0f);
    }
    g.setColour (Colour (0xffcbd5e1));
    g.drawRect (getLocalBounds(), 1);
}

void RegionEditor::mouseMove (const MouseEvent& e)
{
    const auto m = hitTest (e.position.x);
    setMouseCursor (m == Band ? MouseCursor::DraggingHandCursor : MouseCursor::LeftRightResizeCursor);
}

void RegionEditor::mouseDown (const MouseEvent& e)
{
    mode = hitTest (e.position.x);
    startTs = ts; startTe = te;
    if (mode != Band) mouseDrag (e);
}

void RegionEditor::mouseDrag (const MouseEvent& e)
{
    const float w = (float) std::max (1, getWidth());
    float s = ts, en = te;
    if (mode == Start) s = jlimit (0.0f, en - MIN_TRIM_GAP, e.position.x / w);
    else if (mode == End) en = jlimit (s + MIN_TRIM_GAP, 1.0f, e.position.x / w);
    else if (mode == Band)
    {
        const float span = startTe - startTs, d = (float) e.getDistanceFromDragStartX() / w;
        s = startTs + d; en = startTe + d;
        if (s < 0) { s = 0; en = span; }
        if (en > 1) { en = 1; s = 1 - span; }
    }
    else return;
    if (s != ts || en != te) { ts = s; te = en; repaint(); if (onChange) onChange (ts, te); }
}

void RegionEditor::mouseDoubleClick (const MouseEvent&)
{
    ts = 0; te = 1; repaint();
    if (onChange) onChange (0, 1);
}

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

// ---------------------------------------------------------------- AxisToggle
void AxisToggle::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::slate100); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (Pal::borderLt); g.drawRoundedRectangle (r, 3.0f, 1.0f);
    auto pitchR = r.reduced (2.0f);
    const auto panR = pitchR.removeFromLeft (pitchR.getWidth() * 0.44f);
    g.setFont (monoFont (10.0f));
    for (int i = 0; i < 2; ++i)
    {
        const auto c = i == 0 ? panR : pitchR;
        if (st[i] == On) { g.setColour (Colour (0xffbe123c)); g.fillRoundedRectangle (c, 2.0f); }
        g.setColour (st[i] == On ? Colours::white : Pal::muted);
        g.drawText (i == 0 ? "PAN" : "PITCH", c, Justification::centred, false);
    }
}

void AxisToggle::mouseDown (const MouseEvent& e)
{
    if (! isEnabled() || ! e.mods.isLeftButtonDown()) return;
    const bool pan = e.position.x < (float) getWidth() * 0.45f;
    if (onChange) onChange (pan, st[pan ? 0 : 1] != On);
}

// ---------------------------------------------------------------- InspectorContent
static void styleLabel (Label& l, float size, bool bold, Colour c, bool mono = false)
{
    l.setFont (mono ? monoFont (size, bold) : uiFont (size, bold));
    l.setColour (Label::textColourId, c);
    l.setBorderSize ({ 0, 0, 0, 0 });
    l.setInterceptsMouseClicks (false, false);
}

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

    styleLabel (regionLbl, 11, false, Pal::text2);
    regionLbl.setTooltip ("Double-click the region to reset to 0-100%");
    addAndMakeVisible (regionLbl);
    setBtnStyle (fullBtn, BtnStyle::Small);
    fullBtn.setTooltip ("Reset to full region (0% - 100%). Also: double-click the region");
    fullBtn.onClick = [this] { applyToTargets ([] (Pad& p) { p.trimStart = 0; p.trimEnd = 1; }); };
    addAndMakeVisible (fullBtn);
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
    region.setTooltip ("Drag the handles to set Start/End, drag the band to move the region. Double-click: reset 0-100%");
    region.onChange = [this] (float s, float e) { applyToTargets ([s, e] (Pad& p) { p.trimStart = s; p.trimEnd = e; }); };
    addAndMakeVisible (region);
    for (auto* l : { &inLbl, &durLbl, &outLbl }) { styleLabel (*l, 9, false, Pal::text2, true); addAndMakeVisible (*l); }
    durLbl.setColour (Label::textColourId, Colour (0xff1d4ed8));
    durLbl.setJustificationType (Justification::centred);
    outLbl.setJustificationType (Justification::centredRight);

    styleLabel (volLbl, 11, false, Pal::text2);
    styleLabel (volValue, 10, false, Pal::text2, true);
    volValue.setJustificationType (Justification::centredRight);
    volSlider.setRange (-60.0, 6.0, 0.1);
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
    gapSlider.setRange (0.0, LOOP_GAP_MAX_S, 0.01);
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
    detLbl.setTooltip ("Random detune, up to +/- 12 st around the pad's pitch: a new one every time it starts and at every "
                       "repetition of a loop. With the Scale and Harmonic grids it jumps between their notes. Double-click: off");
    detLbl.setInterceptsMouseClicks (true, false);
    styleLabel (detValue, 10, false, Pal::text2, true);
    detValue.setJustificationType (Justification::centredRight);
    detSlider.setRange (0.0, DETUNE_MAX_ST, 0.01);
    detSlider.setSkewFactorFromMidPoint (1.0);   // half of it for the first semitone
    detSlider.setDoubleClickReturnValue (true, 0.0);
    detSlider.setTooltip (detLbl.getTooltip());
    detSlider.onValueChange = [this]
    {
        if (updating) return;
        const float st = (float) detSlider.getValue();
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
    initRow (retrigRow, "Retrigger", "Cut the previous voice when triggered again");
    initRow (revRow, "Reverse", "Reverse playback. Also in the right-click menu");
    initRow (loopRow, "Loop", "Continuous loop. Also in the right-click menu");
    initRow (lockRow, "Lock", "Lock the pad's position: it cannot be moved until unlocked. Also in the right-click menu");
    initRow (momentRow, "Momentary", "On: the pad sounds only while you press it (or hold its MIDI note), and is drawn round. "
                                     "Off: a click starts it. Also in the right-click menu");
    styleLabel (axisLbl, 11, false, Pal::text2);
    axisLbl.setTooltip ("Lock only the pan (the pad moves up and down) or only the pitch (it moves left and right); "
                        "Scramble and Reset Positions respect it. Also in the right-click menu");
    axisLbl.setInterceptsMouseClicks (true, false);
    addAndMakeVisible (axisLbl);
    addAndMakeVisible (axisToggle);
    loopRow.pill.setVisible (false);   // their places are for the Gap and the Detune
    revRow.pill.setVisible (false);
    momentRow.pill.setVisible (false);
    muteRow.pill.setVisible (false);   // MUTED / LOCKED show in the title row instead
    lockRow.pill.setVisible (false);
    muteRow.seg.onChange = [this] (bool on)
    {
        std::vector<int> ids;
        for (auto* p : model.cardTargets()) ids.push_back (p->id);
        model.setPadsMuted (ids, on);
        syncFromModel();
    };
    retrigRow.seg.onChange = [this] (bool on) { applyToTargets ([on] (Pad& p) { p.retrigger = on; }); };
    revRow.seg.onChange = [this] (bool on) { for (auto* p : model.cardTargets()) model.setPadReverse (*p, on); syncFromModel(); };
    loopRow.seg.onChange = [this] (bool on) { for (auto* p : model.cardTargets()) model.setPadLoop (*p, on); syncFromModel(); };
    lockRow.seg.onChange = [this] (bool on) { applyToTargets ([on] (Pad& p) { p.setLocked (on); }); };
    axisToggle.onChange = [this] (bool pan, bool on) { applyToTargets ([pan, on] (Pad& p) { (pan ? p.lockPan : p.lockPitch) = on; }); };
    momentRow.seg.onChange = [this] (bool on)
    {
        std::vector<int> ids;
        for (auto* p : model.cardTargets()) ids.push_back (p->id);
        model.setPadsMomentary (ids, on);
    };

    // Pad Control
    setBtnStyle (newBtn, BtnStyle::Dark);
    setBtnStyle (killBtn, BtnStyle::Danger);
    setBtnStyle (stopAllBtn, BtnStyle::Danger);
    killBtn.setTooltip ("Kill the selected pad(s), or all pads when none is selected (asks first). Del: only the selected ones. Also in the right-click menu");
    addAndMakeVisible (controlBadge);
    addChildComponent (sessTag);
    addChildComponent (settingsTag);
    for (auto* c : std::initializer_list<Component*> { &recMeter, &recBadge, &sessTag, &settingsTag })
        c->addMouseListener (this, false);   // a click anywhere on the title line folds the card
    moveBtn.setTooltip ("Toggle move mode (M or tap Space), then drag pads. Holding Space or middle-click also works");
    stopAllBtn.setTooltip ("Stop all active loops and sounds (Esc). Also in the right-click menu");
    randBtn.setTooltip ("Scramble the locations inside the selected pads' region, or across the whole arena if none are selected (locked pads stay in place)");
    resetBtn.setTooltip ("Put the selected pads (or all of them if none are selected) back on the initial grid (locked pads stay in place)");
    newBtn.onClick = [this] { model.addNewPad(); };
    killBtn.onClick = [this] { killPressed(); };
    moveBtn.onClick = [this] { arena.toggleMoveMode(); };
    stopAllBtn.onClick = [this] { model.stopAll(); };
    randBtn.onClick = [this] { arena.randomise(); };
    resetBtn.onClick = [this] { model.resetPadPositions(); };
    for (auto* b : { &newBtn, &killBtn, &moveBtn, &stopAllBtn, &randBtn, &resetBtn }) addAndMakeVisible (b);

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
    recGain.setRange (kRecGainMinDb, kRecGainMaxDb, 0.1);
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
    recThreshold.setRange (kRecThresholdOff, 0.0, 1.0);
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

    styleLabel (sessionLbl, 11, false, Pal::text2);
    sessionLbl.setTooltip ("Everything: global settings, every pad and the samples used (found by their path, or next to the .json file)");
    addAndMakeVisible (sessionLbl);
    setBtnStyle (saveSessBtn, BtnStyle::SmallDark);
    setBtnStyle (loadSessBtn, BtnStyle::Small);
    saveSessBtn.setTooltip ("Save the session (settings and loaded samples) to a JSON file");
    loadSessBtn.setTooltip ("Import Lauki JSON session(s): select one or several files");
    saveSessBtn.onClick = [this] { if (onSaveSession) onSaveSession(); };
    loadSessBtn.onClick = [this] { if (onLoadSession) onLoadSession(); };
    addAndMakeVisible (saveSessBtn);
    addAndMakeVisible (loadSessBtn);
    sessionBox.setTextWhenNothingSelected ("No sessions");
    sessionBox.setTooltip ("Pick a session to load it (pick the current one again to go back to it)");
    sessionBox.onChange = [this]
    {
        removeSessBtn.setEnabled (sessionBox.getSelectedItemIndex() >= 0);   // applySession does not rebuild the menu
        if (updating) return;
        model.applySession (sessionBox.getSelectedId() - 1);
    };
    sessionBox.onReselect = sessionBox.onChange;
    addAndMakeVisible (sessionBox);
    setBtnStyle (removeSessBtn, BtnStyle::SmallDanger);
    removeSessBtn.setTooltip ("Remove the selected session from the list (its file is not deleted)");
    removeSessBtn.onClick = [this] { model.removeSession (sessionBox.getSelectedId() - 1); };
    addAndMakeVisible (removeSessBtn);
    newSessBtn.setTooltip ("Start from scratch: empty pads and the default settings (the loaded samples, saved sessions and the list are kept)");
    newSessBtn.onConfirm = [this] { model.newSession(); };
    addAndMakeVisible (newSessBtn);
    resetDefaultBtn.setTooltip ("Back to the default settings and pad layout (keeps the samples and the session list)");
    resetDefaultBtn.onConfirm = [this] { model.resetToDefault(); };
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

    initRow (xfadeRow, "Loop crossfade", "5 ms equal-power crossfade at the loop point (max 10% of the region)");
    initRow (animRow, "Pad animation", "Colour fill and playhead on looping pads. Turn off to save CPU on slow computers");
    animRow.pill.setVisible (false);
    xfadeRow.seg.onChange = [this] (bool on) { setParam ("loopXfade", on ? 1.0f : 0.0f); syncParams(); };
    animRow.seg.onChange = [this] (bool on) { model.padAnimation = on; arena.repaint(); };

    guidesBtn.setTooltip ("Show or hide the background grid, the left ruler and the pitch/pan labels (G)");
    guidesBtn.onClick = [this] { if (onToggleGuides) onToggleGuides(); };
    addAndMakeVisible (guidesBtn);

    model.addListener (this);
    rebuildSampleList();
    rebuildSessions();
    syncRecorder();
    setSize (300, 800);
    resized();
    syncFromModel();
    syncParams();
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
    sessionBox.clear (dontSendNotification);
    for (size_t i = 0; i < model.sessions.size(); ++i) sessionBox.addItem (model.sessions[i].name, (int) i + 1);
    // nothing is picked for you: "None selected" until a session is chosen
    sessionBox.setTextWhenNothingSelected (model.sessions.empty() ? "No sessions" : "None selected");
    if (model.activeSession >= 0) sessionBox.setSelectedId (model.activeSession + 1, dontSendNotification);
    removeSessBtn.setEnabled (sessionBox.getSelectedItemIndex() >= 0);
    updateFoldTags();
}

void InspectorContent::updateTrimLabels (const Pad* p)
{
    const SampleItem* s = p != nullptr ? model.getSample (p->sampleId) : nullptr;
    const double dur = s != nullptr ? s->duration : 0.0;
    const float ts = p ? p->trimStart : 0, te = p ? p->trimEnd : 1;
    inLbl.setText ("In " + String (ts * dur, 2) + "s (" + String (roundToInt (ts * 100)) + "%)", dontSendNotification);
    durLbl.setText ("Dur: " + String ((te - ts) * dur, 2) + "s", dontSendNotification);
    outLbl.setText ("Out " + String (te * dur, 2) + "s (" + String (roundToInt (te * 100)) + "%)", dontSendNotification);
}

void InspectorContent::syncParams()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int lo = (int) apvts.getRawParameterValue ("pitchMin")->load();
    const int hi = (int) model.pitchMax();
    pitchRange.setMinAndMaxValues (lo, hi, dontSendNotification);
    auto f = [] (int v) { return (v > 0 ? "+" : "") + String (v); };
    pitchVal.setText (f (lo) + " to " + f (hi) + " st", dontSendNotification);
    const bool xf = apvts.getRawParameterValue ("loopXfade")->load() >= 0.5f;
    xfadeRow.seg.setOn (xf);
    xfadeRow.pill.set (xf ? "5 ms ON" : "5 ms OFF", xf ? Badge::Green : Badge::Grey);
    const auto grid = model.pitchGrid();
    gridBox.setSelectedId ((int) grid + 1, dontSendNotification);
    scaleBox.setSelectedId (model.scaleIndex() + 1, dontSendNotification);
    scaleBox.setEnabled (grid == PitchGrid::Scale);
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
    for (auto* c : std::initializer_list<Component*> { &sampleLbl, &sampleBox, &volLbl, &volSlider, &volValue,
                                                       &muteRow.seg, &retrigRow.seg, &revRow.seg, &loopRow.seg, &lockRow.seg,
                                                       &momentRow.seg, &axisToggle, &gapLbl, &gapSlider, &gapValue, &detLbl, &detSlider, &detValue })
        c->setEnabled (! targets.empty());
    // Region needs one waveform: off when none is selected; Kill Pad never acts on all because nothing is selected
    const bool hasSel = ! model.selectedIds.empty();
    for (auto* c : std::initializer_list<Component*> { &region, &fullBtn, &regionLbl }) c->setEnabled (hasSel);
    killBtn.setEnabled (! targets.empty());
    if (targets.empty())
    {
        padTitle.setText ("PAD", dontSendNotification);
        loopingTag.setVisible (false); reverseTag.setVisible (false); mutedTag.setVisible (false); lockedTag.setVisible (false);
        sourceBadge.set ("No pads", Badge::Grey);
        controlBadge.set ({}, Badge::Grey);
        sampleBox.setSelectedId (1, dontSendNotification);
        region.setData (nullptr, 0, 1);
        updateTrimLabels (nullptr);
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
        if (! hasSel || regionPad == nullptr) { region.setData (nullptr, 0, 1); updateTrimLabels (nullptr); }
        else { region.setData (model.getSample (regionPad->sampleId), regionPad->trimStart, regionPad->trimEnd); updateTrimLabels (regionPad); }
        float vmax = -60.0f;
        for (auto* p : targets) vmax = std::max (vmax, p->volumeDb);
        volSlider.setValue (vmax, dontSendNotification);
        volValue.setText (formatDb (vmax), dontSendNotification);
        auto setSeg = [&] (ToggleRow& r, auto get)
        {
            if (same (get)) r.seg.setOn (get (*targets.front())); else r.seg.setMixed();
        };
        setSeg (muteRow, [] (const Pad& p) { return p.muted; });
        setSeg (retrigRow, [] (const Pad& p) { return p.retrigger; });
        setSeg (revRow, [] (const Pad& p) { return p.reverse; });
        setSeg (loopRow, [] (const Pad& p) { return p.loop; });
        setSeg (lockRow, [] (const Pad& p) { return p.locked(); });
        auto axis = [&] (auto get) { return ! same (get) ? AxisToggle::Mixed : get (*targets.front()) ? AxisToggle::On : AxisToggle::Off; };
        axisToggle.set (axis ([] (const Pad& p) { return p.lockPan; }), axis ([] (const Pad& p) { return p.lockPitch; }));
        setSeg (momentRow, [] (const Pad& p) { return p.momentary; });
        const float det = targets.front()->detune;
        detSlider.setValue (det, dontSendNotification);
        detValue.setText (! same ([] (const Pad& p) { return p.detune; }) ? String ("mixed")
                          : det <= 0 ? String ("off") : String::fromUTF8 ("\xc2\xb1") + String (det, det < 9.995f ? 2 : 1), dontSendNotification);
        const float gap = targets.front()->loopGap;
        gapSlider.setValue (gap, dontSendNotification);
        gapValue.setText (! same ([] (const Pad& p) { return p.loopGap; }) ? String ("mixed")
                          : gap <= 0 ? String ("off") : String (gap, 2) + " s", dontSendNotification);
        // the pills say the state of one pad, or "MIXED"
        auto pill = [&] (ToggleRow& r, auto get, const String& onT, const String& offT, Badge::Kind onK)
        {
            if (! same (get)) { r.pill.set ("MIXED", Badge::Grey); return; }
            const bool v = get (*targets.front());
            r.pill.set (v ? onT : offT, v ? onK : Badge::Grey);
        };
        pill (retrigRow, [] (const Pad& p) { return p.retrigger; }, "RETRIGGER ON", "RETRIGGER OFF", Badge::Blue);
    }
    animRow.seg.setOn (model.padAnimation);
    bgBtn.setTooltip ("Field colour #" + model.background.toDisplayString (false).toLowerCase() + ". Click to change it");
    bgBtn.setColour (TextButton::buttonColourId, model.background);
    setGuidesText (model.guidesVisible);
    updateSampleButtons();
    tick();
    repaint();
}

void InspectorContent::applyRelativeVolume (float shown)
{
    model.setCardVolume (shown);
    syncFromModel();
}

bool InspectorContent::isFolded (int k) const
{
    return k == 0 ? model.foldSampling : k == 1 ? model.foldSessions : model.foldSettings;
}

bool InspectorContent::toggleFold (int k)
{
    bool& f = k == 0 ? model.foldSampling : k == 1 ? model.foldSessions : model.foldSettings;
    f = ! f;
    updateFoldTags();
    resized();
    if (auto* panel = findParentComponentOfClass<InspectorComponent>()) panel->resized();   // the viewport takes the new height
    return f;
}

int InspectorContent::foldAt (Point<int> p) const
{
    for (int k = 0; k < 3; ++k) if (foldHeads[k].contains (p)) return k;
    return -1;
}

void InspectorContent::mouseDown (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    if (const int k = foldAt (p); k >= 0) toggleFold (k);
}

void InspectorContent::mouseMove (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    setMouseCursor (foldAt (p) >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void InspectorContent::updateFoldTags()
{
    // SESSIONS: the session's name (no .json); SETTINGS: the scale or the grid, none when Off. Only while closed.
    String sess = model.sessions.empty() ? "No sessions"
                : (model.activeSession >= 0 && model.activeSession < (int) model.sessions.size()
                     ? model.sessions[(size_t) model.activeSession].name.upToLastOccurrenceOf (".json", false, true) : String ("None selected"));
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

void InspectorContent::setMoveMode (bool on)
{
    setBtnStyle (moveBtn, on ? BtnStyle::Active : BtnStyle::Normal);
}

void InspectorContent::syncRecorder()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const bool active = model.isRecorderActive();
    recSourceBox.setSelectedId ((int) model.recSource() + 1, dontSendNotification);
    recSourceBox.setEnabled (! active);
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

void InspectorContent::tick()
{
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
            if (recBadge.getWidth() != bw && ! cards.empty())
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
    for (auto& c : cards)   // ALL PADS: only the badge is amber, the card stays white (ixi-juce-guide §3)
    {
        g.setColour (Colours::white); g.fillRoundedRectangle (c.toFloat(), 4.0f);
        g.setColour (Pal::border); g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 4.0f, 1.0f);
    }
    if (! padCols.empty())
    {
        auto r = padColsArea.toFloat().withHeight (14.0f).translated (0, 0.5f);
        const float w = padCols.size() == 1 ? 14.0f : 9.0f;
        for (auto& c : padCols) { g.setColour (c); g.fillRoundedRectangle (r.removeFromLeft (w), 3.0f); r.removeFromLeft (2.0f); }
    }
    g.setColour (Pal::sep);
    for (const int y : separators)   // the x comes from the card that contains the separator
        for (auto& c : cards) if (y > c.getY() && y < c.getBottom()) g.fillRect (c.getX() + 10, y, c.getWidth() - 20, 1);
    // pitch range scale
    g.setColour (Pal::muted);
    g.setFont (monoFont (9.0f));
    const auto sr = pitchScale.getBounds();
    g.drawText ("-36", sr, Justification::centredLeft);
    g.drawText ("0 st", sr, Justification::centred);
    g.drawText ("+36", sr, Justification::centredRight);
    g.setColour (Pal::muted);
    g.setFont (uiFont (10.0f).withExtraKerningFactor (0.06f));   // card titles as ixi::ui::Heading: not bold
    if (cards.size() >= 5)
    {
        g.drawText ("PAD CONTROL", cards[1].getX() + 10, cards[1].getY() + 8, 200, 14, Justification::centredLeft);
        const char* names[] = { "SAMPLING", "SESSIONS", "SETTINGS" };
        for (int k = 0; k < 3; ++k)
        {
            const auto& c = cards[(size_t) k + 2];
            // the triangle (8 px): closed, open
            const float tx = (float) c.getX() + 11.0f, ty = (float) c.getY() + 15.0f;
            Path tri;
            if (isFolded (k)) tri.addTriangle (tx, ty - 4.0f, tx, ty + 4.0f, tx + 6.0f, ty);
            else              tri.addTriangle (tx - 1.0f, ty - 2.5f, tx + 7.0f, ty - 2.5f, tx + 3.0f, ty + 3.0f);
            g.fillPath (tri);
            g.drawText (names[k], c.getX() + 10 + 14, c.getY() + 8, 200, 14, Justification::centredLeft);
        }
    }
}

void InspectorContent::resized()
{
    const int W = getWidth();
    cards.clear();
    separators.clear();
    // compact metrics (owner request: as much as possible fits without scrolling)
    constexpr int cardGap = 6, cardPad = 8, btnH = 24, btnGap = 5, bigBtnH = 26, rowH = 24, regionH = 26;
    int y = cardGap;
    const int x0 = 8, cw = W - 16, ix = x0 + 10, iw = cw - 20;
    auto sep = [&] { y += 6; separators.push_back (y); y += 5; };

    // ---- Pad
    int top = y;
    y += cardPad;
    const int tw = (int) GlyphArrangement::getStringWidth (padTitle.getFont(), padTitle.getText()) + 4;
    // the colour of the selected pad(s) before the title: one 14 x 14 square, or 9 wide per colour (2 to 3), 2 apart
    padColsArea = { ix, y, padCols.empty() ? 0 : (padCols.size() == 1 ? 14 : (int) padCols.size() * 11 - 2), 15 };
    const int tx = ix + (padCols.empty() ? 0 : padColsArea.getWidth() + 6);
    padTitle.setBounds (tx, y, tw, 15);
    int bx = tx + tw;
    const int mw = multiLabel.getText().isEmpty() ? 0 : (int) GlyphArrangement::getStringWidth (multiLabel.getFont(), multiLabel.getText()) + 6;
    multiLabel.setBounds (bx, y, mw, 15); bx += mw + 4;
    const int sbw = std::min (iw / 2, sourceBadge.idealWidth());
    sourceBadge.setBounds (ix + iw - sbw, y, sbw, 15);
    if (loopingTag.isVisible()) { loopingTag.setBounds (bx, y, loopingTag.idealWidth(), 15); bx += loopingTag.idealWidth() + 4; }
    for (auto* t : { &loopingTag, &reverseTag, &mutedTag, &lockedTag })
        if (t != &loopingTag && t->isVisible()) { t->setBounds (bx, y, t->idealWidth(), 15); bx += t->idealWidth() + 4; }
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
    sep();
    regionLbl.setBounds (ix, y, iw - 50, 18);
    fullBtn.setBounds (ix + iw - 40, y, 40, 18);
    y += 21;
    region.setBounds (ix, y, iw, regionH);
    y += regionH + 3;
    inLbl.setBounds (ix, y, iw / 3 + 10, 12);
    durLbl.setBounds (ix + iw / 3, y, iw / 3, 12);
    outLbl.setBounds (ix + iw - iw / 3 - 10, y, iw / 3 + 10, 12);
    y += 12;
    sep();
    volLbl.setBounds (ix, y, 32, 20);
    volValue.setBounds (ix + iw - 56, y, 56, 20);
    volSlider.setBounds (ix + 40, y, iw - 40 - 64, 20);
    y += 20;
    sep();
    auto row = [&] (ToggleRow& r, bool sepAbove)
    {
        if (sepAbove) { separators.push_back (y); }
        const int nw = (int) GlyphArrangement::getStringWidth (r.name.getFont(), r.name.getText()) + 6;
        r.name.setBounds (ix, y + 2, nw, 20);
        if (r.pill.isVisible()) r.pill.setBounds (ix + nw + 4, y + 4, r.pill.idealWidth(), 16);
        r.seg.setBounds (ix + iw - 76, y + 2, 76, 20);
        y += rowH;
    };
    y -= 2;
    // Reverse | Detune | switch, Loop | Gap (only for loops) | switch
    auto sliderInRow = [&] (ToggleRow& tr, Label& name, int nameW, Label& value, Slider& slider)
    {
        auto r = Rectangle<int> (tr.name.getRight() + 8, tr.seg.getY(), 0, 20).withRight (tr.seg.getX() - 6);
        name.setBounds (r.removeFromLeft (nameW));
        value.setBounds (r.removeFromRight (42));
        slider.setBounds (r);
    };
    row (retrigRow, false); row (revRow, true); row (loopRow, true);
    sliderInRow (revRow, detLbl, 36, detValue, detSlider);
    sliderInRow (loopRow, gapLbl, 25, gapValue, gapSlider);
    {
        // Mute | Lock share one line (ixi-juce-guide §3): two halves, 18 apart, label left and switch right, no pill
        separators.push_back (y);
        const int half = (iw - 18) / 2;
        int hx = ix;
        for (auto* r : { &muteRow, &lockRow })
        {
            const int nw = (int) GlyphArrangement::getStringWidth (r->name.getFont(), r->name.getText()) + 6;
            r->name.setBounds (hx, y + 2, nw, 20);
            r->seg.setBounds (hx + half - 76, y + 2, 76, 20);
            hx += half + 18;
        }
        y += rowH;
        // Momentary | Lock axis, the same way (Lock axis under Lock)
        momentRow.name.setBounds (ix, y + 2, half - 60, 20);
        momentRow.seg.setBounds (ix + half - 58, y + 2, 58, 20);
        axisLbl.setBounds (ix + half + 18, y + 2, half - 76, 20);
        axisToggle.setBounds (ix + iw - 76, y + 2, 76, 20);
        y += rowH;
    }
    y += 4;
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // ---- Pad Control
    top = y;
    {
        const int cbw = controlBadge.idealWidth();
        controlBadge.setBounds (ix + iw - cbw, y + cardPad, cbw, 15);
    }
    y += cardPad + 14 + 6;
    auto grid2 = [&] (Button& a, Button& b)
    {
        const int w2 = (iw - 6) / 2;
        a.setBounds (ix, y, w2, btnH);
        b.setBounds (ix + iw - w2, y, w2, btnH);
        y += btnH + btnGap;
    };
    grid2 (newBtn, killBtn);
    grid2 (moveBtn, stopAllBtn);
    grid2 (randBtn, resetBtn);
    y += cardPad - btnGap;
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // Cards that fold: closed, only the title line is left; its body gets no room and no size
    auto foldCard = [&] (int k, bool folded, std::initializer_list<Component*> body, size_t sepsBefore, int cardTop)
    {
        foldHeads[k] = { x0, cardTop, cw, cardPad + 14 + 4 };
        if (! folded) return;
        for (auto* c : body) c->setBounds ({});
        separators.resize (sepsBefore);
        y = cardTop + cardPad + 14 + cardPad - 4;
    };
    const int triW = 14;   // the 8 px triangle before the title, and its gap

    // ---- Sampling: title | meter | status badge (the meter takes the room the widest badge leaves)
    top = y;
    size_t sepsAt = separators.size();
    y += cardPad;
    {
        const int bw = recBadge.idealWidth();
        recBadge.setBounds (ix + iw - bw, y - 1, bw, 16);
        const int titleW = triW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SAMPLING") + 10;
        const int slotW = (int) std::ceil (GlyphArrangement::getStringWidth (monoFont (9.0f), String::fromUTF8 ("\xe2\x97\x8f REC 0:00.0"))) + 14;
        recMeter.setBounds (ix + titleW, y + 2, iw - titleW - slotW - 8, 10);
    }
    y += 14 + 6;
    {
        auto r = Rectangle<int> (ix, y, iw, 22);
        recSourceLbl.setBounds (r.removeFromLeft (52));
        recSourceBox.setBounds (r);
        y += 22 + 6;
        r = Rectangle<int> (ix, y, iw, 20);
        recGainLbl.setBounds (r.removeFromLeft (52));
        recGainVal.setBounds (r.removeFromRight (56));
        r.removeFromRight (8);
        recGain.setBounds (r);
        y += 20 + 6;
        r = Rectangle<int> (ix, y, iw, 20);
        recStartLbl.setBounds (r.removeFromLeft (52));
        recStartVal.setBounds (r.removeFromRight (56));
        r.removeFromRight (8);
        recThreshold.setBounds (r);
        y += 20;
    }
    sep();
    y -= 2;
    row (intoPadRow, false);
    y += 2;
    recBtn.setBounds (ix, y, iw, bigBtnH);
    y += bigBtnH + cardPad;
    foldCard (0, model.foldSampling, { &recSourceLbl, &recSourceBox, &recGainLbl, &recGain, &recGainVal, &recStartLbl, &recThreshold,
                                       &recStartVal, &intoPadRow.name, &intoPadRow.pill, &intoPadRow.seg, &recBtn }, sepsAt, top);
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // ---- Sessions: the two Session rows, alone in their card
    top = y;
    sepsAt = separators.size();
    y += cardPad;
    {
        const int tw2 = triW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SESSIONS") + 12;
        const int bw = std::min (iw - tw2, sessTag.idealWidth());
        sessTag.setBounds (ix + iw - bw, y - 1, bw, 16);
    }
    y += 14 + 6;
    {
        // same layout as Slicer: Session | menu | x | Save | Import, then new session / reset to default
        auto sessRow = Rectangle<int> (ix, y, iw, 22);
        const int lblW = GlyphArrangement::getStringWidthInt (sessionLbl.getFont(), sessionLbl.getText()) + 2;
        sessionLbl.setBounds (sessRow.removeFromLeft (lblW));
        loadSessBtn.setBounds (sessRow.removeFromRight (50));
        sessRow.removeFromRight (6);
        saveSessBtn.setBounds (sessRow.removeFromRight (40));
        sessRow.removeFromRight (6);
        removeSessBtn.setBounds (sessRow.removeFromRight (22));
        sessRow.removeFromRight (6);
        sessRow.removeFromLeft (6);
        sessionBox.setBounds (sessRow);
        y += 22 + 3;
        newSessBtn.setBounds (ix, y, 84, 20);
        y += 20;
    }
    y += cardPad - 2;
    foldCard (1, model.foldSessions, { &sessionLbl, &sessionBox, &removeSessBtn, &saveSessBtn, &loadSessBtn, &newSessBtn }, sepsAt, top);
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;

    // ---- Settings
    top = y;
    sepsAt = separators.size();
    y += cardPad;
    {
        const int tw2 = triW + GlyphArrangement::getStringWidthInt (uiFont (10.0f).withExtraKerningFactor (0.06f), "SETTINGS") + 12;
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
    sep();
    {
        // Background (left half) | Hide Guides (right half)
        const int half = (iw - 6) / 2;
        const int lw = GlyphArrangement::getStringWidthInt (bgLbl.getFont(), bgLbl.getText()) + 4;
        bgLbl.setBounds (ix, y, lw, btnH);
        bgBtn.setBounds (ix + lw + 2, y + 2, 26, btnH - 4);
        guidesBtn.setBounds (ix + iw - half, y, half, btnH);
        y += btnH;
    }
    sep();
    y -= 2;
    row (xfadeRow, false); row (animRow, true);
    // reset to default: the last row of SETTINGS, on the right
    y += 2;
    resetDefaultBtn.setBounds (ix + iw - 104, y, 104, 20);
    y += 20;
    y += cardPad - 2;
    foldCard (2, model.foldSettings, { &pitchLbl, &pitchVal, &pitchRange, &pitchScale, &gridLbl, &gridBox, &scaleBox, &bgLbl, &bgBtn, &guidesBtn,
                                       &xfadeRow.name, &xfadeRow.pill, &xfadeRow.seg, &animRow.name, &animRow.pill, &animRow.seg, &resetDefaultBtn },
              sepsAt, top);
    cards.push_back ({ x0, top, cw, y - top });
    y += cardGap;
    contentHeight = y;
    repaint();
}

} // namespace lauki
