#include "TopBar.h"
#include "../PluginProcessor.h"
#include "BinaryData.h"

namespace lauki
{
using namespace juce;

// ---------------------------------------------------------------- VuMeter (== the HTML's drawVuMeter)
static constexpr float VU_MIN = -48, VU_MAX = 6, VU_FLOOR = -90, VU_FALL = 22;
static constexpr double VU_HOLD_MS = 1500;

float VuMeter::xOf (float db) const
{
    const float left = 14, right = (float) getWidth() - 6;
    return left + (jlimit (VU_MIN, VU_MAX, db) - VU_MIN) / (VU_MAX - VU_MIN) * (right - left);
}

void VuMeter::update (float pl, float pr, double dt)
{
    const double now = Time::getMillisecondCounterHiRes();
    const float lv[2] = { pl > 0 ? 20.0f * std::log10 (pl) : VU_FLOOR, pr > 0 ? 20.0f * std::log10 (pr) : VU_FLOOR };
    for (int i = 0; i < 2; ++i)
    {
        auto& c = chans[i];
        const float v = std::max (VU_FLOOR, lv[i]);
        c.disp = v > c.disp ? v : std::max (VU_FLOOR, c.disp - VU_FALL * (float) dt);
        if (v >= c.hold) { c.hold = v; c.holdUntil = now + VU_HOLD_MS; }
        else if (now > c.holdUntil) c.hold = std::max (c.disp, c.hold - VU_FALL * (float) dt);
        if (v > c.max) c.max = v;
    }
    String key;
    for (auto& c : chans) key << roundToInt (xOf (c.disp)) << ":" << roundToInt (xOf (c.hold)) << (c.hold > 0 ? "!" : "") << "|";
    if (key != lastKey) { lastKey = key; repaint(); }
}

void VuMeter::resetMax()
{
    for (auto& c : chans) { c.max = -1000; c.hold = VU_FLOOR; }
    lastKey = {};
}

void VuMeter::paint (Graphics& g)
{
    const float left = 14, right = (float) getWidth() - 6, barH = 6;
    const float ys[2] = { 3, 13 };
    g.setFont (monoFont (7.5f));
    g.setColour (Pal::muted);
    g.drawText ("L", 2, (int) ys[0] - 2, 10, 10, Justification::centredLeft);
    g.drawText ("R", 2, (int) ys[1] - 2, 10, 10, Justification::centredLeft);
    ColourGradient grad (Colour (0xff15803d), xOf (-48), 0, Colour (0xffb91c1c), xOf (6), 0, false);
    const std::pair<float, uint32> stops[] = { { -18.f, 0xff22c55e }, { -9.f, 0xffa3e635 }, { -6.f, 0xfffacc15 }, { -3.f, 0xfffb923c }, { 0.f, 0xffef4444 } };
    for (auto& [db, col] : stops) grad.addColour ((xOf (db) - xOf (-48)) / (xOf (6) - xOf (-48)), Colour (col));
    for (int i = 0; i < 2; ++i)
    {
        const auto& c = chans[i];
        g.setColour (Colour (0xff171b22));
        g.fillRect (left, ys[i], right - left, barH);
        if (c.disp > VU_MIN)
        {
            g.setGradientFill (grad);
            g.fillRect (left, ys[i], std::max (0.0f, xOf (c.disp) - left), barH);
        }
        if (c.hold > VU_MIN)
        {
            g.setColour (c.hold > 0 ? Colour (0xfffecaca) : Pal::slate50);
            g.fillRect (xOf (c.hold) - 1, ys[i], 2.0f, barH);
        }
    }
    g.setColour (Colours::white.withAlpha (0.45f));
    g.fillRect ((float) roundToInt (xOf (0)), ys[0], 1.0f, ys[1] + barH - ys[0]);
    g.setColour (Pal::muted);
    for (float db : { -48.f, -24.f, -12.f, 0.f, 6.f })
    {
        const float x = jlimit (left + 5, right - 5, xOf (db));
        g.drawText (db > 0 ? "+" + String ((int) db) : String ((int) db), Rectangle<float> (x - 12, (float) getHeight() - 8, 24, 8), Justification::centred);
    }
}

// ---------------------------------------------------------------- TopBar
TopBar::TopBar (LaukiProcessor& p) : proc (p)
{
    logo = std::make_unique<ixi::ui::LogoLink> (ImageCache::getFromMemory (BinaryData::ixi_logo_png, BinaryData::ixi_logo_pngSize));
    addAndMakeVisible (*logo);
    playBtn.setTooltip ("Play / Stop (Space)");
    playBtn.onClick = [this] { proc.model.togglePlay(); updatePlay(); };
    addAndMakeVisible (playBtn);
    updatePlay();
    stateBadge.set ("idle", Badge::Grey);
    stateBadge.setTooltip ("Audio activity: active while pads are sounding");
    addAndMakeVisible (stateBadge);
    addAndMakeVisible (vu);
    vu.setTooltip ("Master L/R meter in dBFS");
    for (auto* b : { &peakL, &peakR })
    {
        setBtnStyle (*b, BtnStyle::Small);
        b->setTooltip ("Click to reset the peaks");
        b->onClick = [this] { vu.resetMax(); shownL = shownR = {}; updatePeakButtons(); };
        addAndMakeVisible (*b);
    }
    volLabel.setFont (uiFont (10.0f));
    volValue.setFont (monoFont (10.0f));
    volValue.setJustificationType (Justification::centredRight);
    addAndMakeVisible (volLabel);
    addAndMakeVisible (volValue);
    masterVol.setTooltip ("Master volume (-60 to +6 dB)");
    masterVol.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (masterVol);
    volAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "masterVolume", masterVol);
    masterVol.onValueChange = [this] { volValue.setText (formatDb ((float) masterVol.getValue()), dontSendNotification); };
    masterVol.onValueChange();

    recBtn.setTooltip ("Record the stereo master output to ~/Music/Lauki/lauki_YYYY_MM_DD_HH_MM_SS.wav (24-bit)");
    recBtn.onClick = [this] { toggleRecording(); };
    helpBtn.setTooltip ("Quick help (H or ?)");
    helpBtn.onClick = [this] { if (onHelp) onHelp(); };
    ixi::ui::setPanelButton (panelBtn, true);
    panelBtn.onClick = [this] { if (onToggleInspector) onToggleInspector(); };
    ixi::ui::setFullScreenButton (fullBtn);
    fullBtn.onClick = [this] { if (onFullScreen) onFullScreen(); };
    for (auto* b : { (Component*) &recBtn, (Component*) &helpBtn, (Component*) &panelBtn, (Component*) &fullBtn }) addAndMakeVisible (*b);
    updatePeakButtons();
}

void TopBar::setInspectorVisible (bool on) { ixi::ui::setPanelButton (panelBtn, on); }

void TopBar::updatePlay()
{
    const bool playing = proc.model.isPlaying();
    if (playing == shownPlaying) return;
    shownPlaying = playing;
    playBtn.setButtonText (playing ? "Stop" : "Play");
    playBtn.setStyle (playing ? ixi::ui::StyledButton::stop() : ixi::ui::StyledButton::play());
    playBtn.setIcon (playing ? ixi::ui::stopIcon : ixi::ui::playIcon);
}

void TopBar::toggleRecording()
{
    if (proc.isRecording())
    {
        if (proc.stopRecording() > 0)
            proc.model.notifyToast ("Recording saved to " + lastRecFile.getFullPathName());
        else
        {
            // no audio block arrived while recording (audio device stopped, host not playing...): no empty WAV left behind
            lastRecFile.deleteFile();
            proc.model.notifyToast ("Nothing was recorded.");
        }
    }
    else
    {
        String err;
        if (! proc.startRecording (lastRecFile, err)) { proc.model.notifyToast ("Recording failed: " + err, true); return; }
        proc.model.notifyToast ("Recording to " + lastRecFile.getFileName());
    }
    tick();
}

void TopBar::updatePeakButtons()
{
    auto fmt = [] (float db) { return db <= -90 ? String::fromUTF8 ("-\xe2\x88\x9e") : String (db, 1); };
    const String l = "L " + fmt (vu.maxDb (0)), r = "R " + fmt (vu.maxDb (1));
    if (l != shownL) { shownL = l; peakL.setButtonText (l); peakL.setColour (TextButton::textColourOffId, vu.maxDb (0) > 0 ? Pal::redDark : Pal::text2); }
    if (r != shownR) { shownR = r; peakR.setButtonText (r); peakR.setColour (TextButton::textColourOffId, vu.maxDb (1) > 0 ? Pal::redDark : Pal::text2); }
}

void TopBar::tick()
{
    updatePlay();
    const double now = Time::getMillisecondCounterHiRes();
    const double dt = lastTick > 0 ? std::min (0.1, (now - lastTick) / 1000.0) : 0.066;
    lastTick = now;
    float l = 0, r = 0;
    proc.model.takePeaks (l, r);
    vu.update (l, r, dt);
    updatePeakButtons();

    const bool active = proc.model.hasActivity() || l > 0 || r > 0;
    stateBadge.set (active ? "active" : "idle", active ? Badge::Green : Badge::Grey);

    if (proc.isRecording())
    {
        recBlink = ! recBlink;
        const int secs = (int) proc.recordingSeconds();
        recBtn.setButtonText (String::fromUTF8 (recBlink ? "\xe2\x97\x8f " : "   ") + "Stop Rec "
                              + String (secs / 60).paddedLeft ('0', 2) + ":" + String (secs % 60).paddedLeft ('0', 2));
        setBtnStyle (recBtn, BtnStyle::Rec);
    }
    else if (getBtnStyle (recBtn) != BtnStyle::Normal)
    {
        recBtn.setButtonText ("Rec WAV");
        setBtnStyle (recBtn, BtnStyle::Normal);
    }
}

void TopBar::paint (Graphics& g)
{
    g.fillAll (Pal::panel);
    g.setColour (Pal::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    // title
    g.setColour (Pal::text);
    g.setFont (uiFont (14.0f, true));
    g.drawText ("Lauki", 14, 0, titleW, getHeight(), Justification::centredLeft);
    g.setColour (Pal::muted);
    g.setFont (uiFont (11.0f));
    g.drawText ("v" + String (LAUKI_VERSION), 14 + titleW, 0, versionW, getHeight(), Justification::centredLeft);   // from CMake, as in Slicer
    // master box
    g.setColour (Colours::white); g.fillRoundedRectangle (masterBox.toFloat(), 4.0f);
    g.setColour (Pal::border); g.drawRoundedRectangle (masterBox.toFloat().reduced (0.5f), 4.0f, 1.0f);
    // shortcuts
    if (! hintsArea.isEmpty())
    {
        g.setColour (Pal::muted);
        g.setFont (uiFont (11.0f));
       #if JUCE_MAC
        const String moveKeys = "Cmd";
       #else
        const String moveKeys = "Ctrl";
       #endif
        g.drawText (String::fromUTF8 ("Click Play pad \xc2\xb7 Right-click Pad menu \xc2\xb7 ") + moveKeys
                        + String::fromUTF8 ("+Drag Move \xc2\xb7 Del Kill \xc2\xb7 Space Play/Stop \xc2\xb7 G Guides \xc2\xb7 H Help"),
                    hintsArea, Justification::centredLeft, true);
    }
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (14, 0).withTrimmedBottom (1);
    auto place = [&] (Component& c, int w, int ch = 26) { c.setBounds (r.removeFromRight (w).withSizeKeepingCentre (w, ch)); r.removeFromRight (8); };
    // left: title + version, then the ixi logo
    titleW = (int) std::ceil (ixi::ui::textWidth (uiFont (14.0f, true), "Lauki")) + 6;
    versionW = (int) std::ceil (ixi::ui::textWidth (uiFont (11.0f), "v" + String (LAUKI_VERSION))) + 10;
    // master box: [status][vu][L][R][Vol slider value]
    int mw = 56 + 124 + 2 * 66 + 26 + 76 + 50 + 8 * 6;
    // in a narrow window the buttons stay and the numbers go, one after the other: the peaks, the Vol value, the status, the word Vol
    const int room = getWidth() - (14 + titleW + versionW + logo->idealWidth() + 8 + 78 + 128 + 52 + 2 * ixi::ui::kIconButtonWidth + 6 * 8 + 14);
    auto showIfRoom = [&] (int w, std::initializer_list<Component*> cs)
    {
        const bool fits = mw <= room;
        if (! fits) mw -= w;
        for (auto* c : cs) c->setVisible (fits);
    };
    showIfRoom (2 * (66 + 6), { &peakL, &peakR });
    showIfRoom (50 + 6, { &volValue });
    showIfRoom (56 + 6, { &stateBadge });
    showIfRoom (26 + 6, { &volLabel });
    const int tight = jlimit (0, 40, mw - room);   // and last, wide fonts take it from the slider
    mw -= tight;
    place (fullBtn, ixi::ui::kIconButtonWidth);
    place (panelBtn, ixi::ui::kIconButtonWidth);
    place (helpBtn, 52);
    place (recBtn, 128);
    masterBox = r.removeFromRight (mw).withSizeKeepingCentre (mw, 32);
    r.removeFromRight (8);
    auto m = masterBox.reduced (6, 0);
    auto put = [&] (Component& c, int w, int ch) { if (! c.isVisible()) return; c.setBounds (m.removeFromLeft (w).withSizeKeepingCentre (w, ch)); m.removeFromLeft (6); };
    put (stateBadge, 56, 16);
    put (vu, 124, 26);
    put (peakL, 66, 20);
    put (peakR, 66, 20);
    put (volLabel, 26, 20);
    put (masterVol, 76 - tight, 20);
    put (volValue, 50, 20);
    place (playBtn, 78);
    auto left = getLocalBounds().withTrimmedLeft (14 + titleW + versionW);
    const int logoW = logo->idealWidth();
    logo->setBounds (left.removeFromLeft (logoW).withSizeKeepingCentre (logoW, ixi::ui::LogoLink::kHeight));
    hintsArea = left.withRight (r.getRight()).withTrimmedLeft (10);
    if (hintsArea.getWidth() < 560) hintsArea = {};
}

} // namespace lauki
