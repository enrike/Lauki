// Lauki — top bar (title, status, L/R meter, master volume, Rec, Help, panel)
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LaukiLookAndFeel.h"

class LaukiProcessor;

namespace lauki
{

class VuMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void update (float peakL, float peakR, double dtSec);   // linear peaks since the last read
    void resetMax();
    float maxDb (int ch) const { return chans[ch].max; }
    void paint (juce::Graphics&) override;
private:
    struct Ch { float disp = -90, hold = -90, max = -1000; double holdUntil = 0; };
    Ch chans[2];
    juce::String lastKey;
    float xOf (float db) const;
};

class TopBar : public juce::Component
{
public:
    explicit TopBar (LaukiProcessor&);
    void tick();                       // ~15 Hz from the Editor
    void setMoveMode (bool on);
    void setInspectorVisible (bool on);
    std::function<void()> onHelp, onToggleInspector;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void toggleRecording();
    void updatePeakButtons();

    LaukiProcessor& proc;
    juce::HyperlinkButton site { "www.ixi-audio.net", juce::URL ("https://www.ixi-audio.net") };
    Badge moveBadge, stateBadge;
    VuMeter vu;
    juce::TextButton peakL, peakR, recBtn { "Rec WAV" }, helpBtn { "Help" }, panelBtn { "Hide Panel" };
    juce::Label volLabel { {}, "Vol" }, volValue;
    juce::Slider masterVol { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volAttach;
    juce::File lastRecFile;
    double lastTick = 0;
    bool moveOn = false, recBlink = false;
    juce::Rectangle<int> masterBox, hintsArea, logoArea;
    juce::Image ixiLogo;
    juce::String shownL, shownR;
};

} // namespace lauki
