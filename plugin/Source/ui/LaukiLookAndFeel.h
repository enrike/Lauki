// Lauki — aspecto visual (imita la hoja de estilo del HTML) + widgets pequeños
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace lauki
{

namespace Pal
{
    const juce::Colour bg        { 0xffffffff };
    const juce::Colour panel     { 0xfff5f6f8 };
    const juce::Colour border    { 0xffcfd4dc };
    const juce::Colour borderLt  { 0xffe2e8f0 };
    const juce::Colour sep       { 0xffeef0f3 };
    const juce::Colour text      { 0xff1f242d };
    const juce::Colour text2     { 0xff334155 };
    const juce::Colour muted     { 0xff64748b };
    const juce::Colour faint     { 0xff94a3b8 };
    const juce::Colour slate100  { 0xfff1f5f9 };
    const juce::Colour slate50   { 0xfff8fafc };
    const juce::Colour dark      { 0xff1e293b };
    const juce::Colour darker    { 0xff0f172a };
    const juce::Colour blue      { 0xff2563eb };
    const juce::Colour blueLt    { 0xff3b82f6 };
    const juce::Colour green     { 0xff059669 };
    const juce::Colour violet    { 0xff7c3aed };
    const juce::Colour rose      { 0xffbe123c };
    const juce::Colour red       { 0xffef4444 };
    const juce::Colour redDark   { 0xffdc2626 };
}

juce::Font uiFont (float size, bool bold = false);
juce::Font monoFont (float size, bool bold = false);

// Estilos de botón (== clases .btn-*), guardados en las propiedades del componente
enum class BtnStyle { Normal, Dark, Danger, DangerArmed, Play, Stop, Rec, Active, Small, SmallDark, SmallDanger };
void setBtnStyle (juce::Button& b, BtnStyle s);
BtnStyle getBtnStyle (const juce::Button& b);

class LaukiLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LaukiLookAndFeel();

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 6; }

    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override;
    int getDefaultScrollbarWidth() override { return 8; }
};

// ---------------------------------------------------------------- Badge (== .badge)
class Badge : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Kind { Grey, Blue, Violet, Green, Amber, Red };
    void set (const juce::String& t, Kind k)
    {
        if (t == text && k == kind) return;
        text = t; kind = k; repaint();
    }
    int idealWidth() const;
    void paint (juce::Graphics&) override;
    std::function<void()> onClick;
    void mouseUp (const juce::MouseEvent& e) override { if (onClick && contains (e.getPosition())) onClick(); }
private:
    juce::String text;
    Kind kind = Grey;
};

// ---------------------------------------------------------------- SegToggle (== .seg OFF/ON)
class SegToggle : public juce::Component
{
public:
    explicit SegToggle (juce::Colour onColour) : onCol (onColour) {}
    void setOn (bool v) { if (v != on) { on = v; repaint(); } }
    bool isOn() const { return on; }
    std::function<void (bool)> onChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::Colour onCol;
    bool on = false;
};

} // namespace lauki
