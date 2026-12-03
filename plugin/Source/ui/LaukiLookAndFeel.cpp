#include "LaukiLookAndFeel.h"

namespace lauki
{
using namespace juce;

Font uiFont (float size, bool bold)
{
    return Font (FontOptions (size, bold ? Font::bold : Font::plain));
}

Font monoFont (float size, bool bold)
{
    return Font (FontOptions (Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain));
}

void setBtnStyle (Button& b, BtnStyle s)
{
    b.getProperties().set ("lstyle", (int) s);
    b.repaint();
}

BtnStyle getBtnStyle (const Button& b)
{
    return (BtnStyle) (int) b.getProperties().getWithDefault ("lstyle", 0);
}

LaukiLookAndFeel::LaukiLookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, Pal::bg);
    setColour (Label::textColourId, Pal::text2);
    setColour (TextEditor::textColourId, Pal::dark);
    setColour (TextEditor::highlightColourId, Pal::blueLt.withAlpha (0.3f));
    setColour (TextEditor::highlightedTextColourId, Pal::dark);
    setColour (CaretComponent::caretColourId, Pal::dark);
    setColour (ComboBox::textColourId, Pal::dark);
    setColour (ComboBox::arrowColourId, Pal::muted);
    setColour (PopupMenu::backgroundColourId, Colours::white);
    setColour (PopupMenu::textColourId, Pal::dark);
    setColour (PopupMenu::headerTextColourId, Pal::muted);
    setColour (PopupMenu::highlightedBackgroundColourId, Pal::slate100);
    setColour (PopupMenu::highlightedTextColourId, Pal::dark);
    setColour (TooltipWindow::backgroundColourId, Pal::darker);
    setColour (TooltipWindow::textColourId, Colours::white);
    setColour (TooltipWindow::outlineColourId, Pal::text2);
    setColour (ToggleButton::textColourId, Pal::text2);
    setColour (ScrollBar::thumbColourId, Pal::faint);
    setColour (AlertWindow::backgroundColourId, Colours::white);
    setColour (AlertWindow::textColourId, Pal::dark);
    setColour (ColourSelector::backgroundColourId, Colours::white);
}

static void styleColours (BtnStyle s, bool over, Colour& fill, Colour& line, Colour& txt)
{
    switch (s)
    {
        case BtnStyle::Dark: case BtnStyle::SmallDark:
            fill = over ? Pal::text2 : Pal::dark; line = Pal::dark; txt = Colours::white; break;
        case BtnStyle::Danger: case BtnStyle::SmallDanger:
            fill = over ? Colour (0xffffe4e6) : Colour (0xfffff1f2); line = Colour (0xfffecdd3); txt = Pal::rose; break;
        case BtnStyle::DangerArmed:
            fill = Colour (0xffe11d48); line = Pal::rose; txt = Colours::white; break;
        case BtnStyle::Play:
            fill = over ? Pal::blueLt : Pal::blue; line = Pal::blue; txt = Colours::white; break;
        case BtnStyle::Stop:
            fill = over ? Colour (0xff10b981) : Pal::green; line = Pal::green; txt = Colours::white; break;
        case BtnStyle::Rec:
            fill = over ? Pal::red : Pal::redDark; line = Colour (0xffb91c1c); txt = Colours::white; break;
        case BtnStyle::Active:
            fill = Colour (0xfffef3c7); line = Colour (0xfffbbf24); txt = Colour (0xff78350f); break;
        case BtnStyle::Normal: case BtnStyle::Small: default:
            fill = over ? Pal::slate100 : Colours::white; line = Pal::border; txt = Pal::text2; break;
    }
}

Font LaukiLookAndFeel::getTextButtonFont (TextButton& b, int h)
{
    const auto s = getBtnStyle (b);
    const bool small = s == BtnStyle::Small || s == BtnStyle::SmallDark || s == BtnStyle::SmallDanger;
    return uiFont (small ? 10.0f : std::min (12.0f, (float) h * 0.5f), true);
}

void LaukiLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    Colour fill, line, txt;
    styleColours (getBtnStyle (b), over && b.isEnabled(), fill, line, txt);
    if (down) fill = fill.darker (0.06f);
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (line);
    if (b.getProperties()["dashed"])
    {
        Path p; p.addRoundedRectangle (r, 4.0f);
        const float dashes[] = { 4.0f, 3.0f };
        PathStrokeType (1.0f).createDashedStroke (p, p, dashes, 2);
        g.fillPath (p);
    }
    else g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

void LaukiLookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool over, bool)
{
    Colour fill, line, txt;
    styleColours (getBtnStyle (b), over, fill, line, txt);
    if (b.isColourSpecified (TextButton::textColourOffId)) txt = b.findColour (TextButton::textColourOffId);
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (txt.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), Justification::centred, 1);
}

void LaukiLookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool, bool)
{
    auto box = Rectangle<float> (1.0f, (b.getHeight() - 13) * 0.5f, 13.0f, 13.0f);
    g.setColour (b.getToggleState() ? Pal::text : Colours::white);
    g.fillRoundedRectangle (box, 2.5f);
    g.setColour (b.getToggleState() ? Pal::text : Pal::faint);
    g.drawRoundedRectangle (box, 2.5f, 1.0f);
    if (b.getToggleState())
    {
        Path tick;
        tick.startNewSubPath (box.getX() + 3, box.getCentreY());
        tick.lineTo (box.getX() + 5.5f, box.getBottom() - 3.5f);
        tick.lineTo (box.getRight() - 3, box.getY() + 3.5f);
        g.setColour (Colours::white);
        g.strokePath (tick, PathStrokeType (1.6f));
    }
    g.setColour (Pal::text2);
    g.setFont (uiFont (11.0f, true));
    g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (20), Justification::centredLeft);
}

void LaukiLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (Pal::slate50);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.hasKeyboardFocus (true) ? Pal::blueLt : Pal::border);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    Path arrow;
    const float ax = (float) w - 13, ay = h * 0.5f;
    arrow.addTriangle (ax, ay - 2, ax + 7, ay - 2, ax + 3.5f, ay + 2.5f);
    g.setColour (Pal::muted);
    g.fillPath (arrow);
}

Font LaukiLookAndFeel::getComboBoxFont (ComboBox&) { return uiFont (12.0f); }
Font LaukiLookAndFeel::getPopupMenuFont() { return uiFont (12.0f); }

void LaukiLookAndFeel::positionComboBoxText (ComboBox& box, Label& label)
{
    label.setBounds (2, 1, box.getWidth() - 20, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void LaukiLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                         Slider::SliderStyle style, Slider& s)
{
    const float cy = y + h * 0.5f;
    g.setColour (Pal::borderLt);
    g.fillRoundedRectangle ((float) x, cy - 2, (float) w, 4.0f, 2.0f);
    if (style == Slider::TwoValueHorizontal)
    {
        g.setColour (Pal::blueLt);
        g.fillRoundedRectangle (minPos, cy - 2, std::max (0.0f, maxPos - minPos), 4.0f, 2.0f);
        // marca del 0
        const double r0 = s.getMinimum() < 0 && s.getMaximum() > 0 ? s.getPositionOfValue (0.0) : -1.0;
        if (r0 >= 0) { g.setColour (Pal::faint); g.fillRect ((float) r0, (float) y + 3, 1.0f, (float) h - 6); }
        for (float px : { minPos, maxPos })
        {
            auto t = Rectangle<float> (10, 16).withCentre ({ px, cy });
            g.setColour (Pal::text); g.fillRoundedRectangle (t, 3.0f);
            g.setColour (Colours::white); g.drawRoundedRectangle (t, 3.0f, 1.0f);
        }
        return;
    }
    g.setColour (Pal::text);
    g.fillRoundedRectangle ((float) x, cy - 2, std::max (0.0f, pos - x), 4.0f, 2.0f);
    g.fillEllipse (Rectangle<float> (12, 12).withCentre ({ pos, cy }));
}

void LaukiLookAndFeel::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& te)
{
    g.setColour (te.isColourSpecified (TextEditor::backgroundColourId) ? te.findColour (TextEditor::backgroundColourId) : Pal::slate50);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 3.0f);
}

void LaukiLookAndFeel::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& te)
{
    if (te.isReadOnly()) return;
    g.setColour (te.hasKeyboardFocus (true) ? Pal::blueLt : Pal::border);
    g.drawRoundedRectangle (0.5f, 0.5f, w - 1.0f, h - 1.0f, 3.0f, 1.0f);
}

void LaukiLookAndFeel::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical,
                                      int thumbStart, int thumbSize, bool over, bool down)
{
    auto r = vertical ? Rectangle<int> (x + 2, thumbStart, w - 4, thumbSize) : Rectangle<int> (thumbStart, y + 2, thumbSize, h - 4);
    g.setColour (Pal::faint.withAlpha (over || down ? 0.8f : 0.5f));
    g.fillRoundedRectangle (r.toFloat(), 3.0f);
}

// ---------------------------------------------------------------- Badge
static void badgeColours (Badge::Kind k, Colour& fill, Colour& line, Colour& txt)
{
    switch (k)
    {
        case Badge::Blue:   txt = Colour (0xff1e40af); fill = Colour (0xffdbeafe); line = Colour (0xff93c5fd); break;
        case Badge::Violet: txt = Colour (0xff5b21b6); fill = Colour (0xffede9fe); line = Colour (0xffc4b5fd); break;
        case Badge::Green:  txt = Colour (0xff065f46); fill = Colour (0xffd1fae5); line = Colour (0xff6ee7b7); break;
        case Badge::Amber:  txt = Colour (0xff92400e); fill = Colour (0xfffef3c7); line = Colour (0xfffcd34d); break;
        case Badge::Red:    txt = Colour (0xff9f1239); fill = Colour (0xffffe4e6); line = Colour (0xfffda4af); break;
        case Badge::Grey: default: txt = Pal::muted; fill = Pal::slate100; line = Pal::borderLt; break;
    }
}

int Badge::idealWidth() const
{
    return (int) std::ceil (GlyphArrangement::getStringWidth (monoFont (9.0f), text)) + 14;
}

void Badge::paint (Graphics& g)
{
    if (text.isEmpty()) return;
    Colour fill, line, txt;
    badgeColours (kind, fill, line, txt);
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    r = r.withSizeKeepingCentre (std::min (r.getWidth(), (float) idealWidth()), std::min (r.getHeight(), 15.0f));
    g.setColour (fill); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (line); g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
    g.setColour (txt);
    g.setFont (monoFont (9.0f));
    g.drawText (text, r, Justification::centred, true);
}

// ---------------------------------------------------------------- SegToggle
void SegToggle::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::slate100); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (Pal::borderLt); g.drawRoundedRectangle (r, 3.0f, 1.0f);
    auto inner = r.reduced (2.0f);
    auto offR = inner.removeFromLeft (inner.getWidth() * 0.5f), onR = inner;
    g.setFont (monoFont (10.0f, true));
    if (on) { g.setColour (onCol); g.fillRoundedRectangle (onR, 2.0f); }
    else
    {
        g.setColour (Colours::black.withAlpha (0.12f)); g.fillRoundedRectangle (offR.translated (0, 1), 2.0f);
        g.setColour (Colours::white); g.fillRoundedRectangle (offR, 2.0f);
    }
    g.setColour (on ? Pal::muted : Pal::dark); g.drawText ("OFF", offR, Justification::centred);
    g.setColour (on ? Colours::white : Pal::muted); g.drawText ("ON", onR, Justification::centred);
}

void SegToggle::mouseDown (const MouseEvent& e)
{
    const bool v = e.x >= getWidth() / 2;
    if (v == on) return;
    on = v;
    repaint();
    if (onChange) onChange (on);
}

} // namespace lauki
