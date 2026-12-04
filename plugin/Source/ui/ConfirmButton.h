// Lauki — button that needs a second click within 3 s ("Sure?") before it acts
#pragma once

#include "LaukiLookAndFeel.h"

namespace lauki
{

class ConfirmButton : public juce::TextButton, private juce::Timer
{
public:
    ConfirmButton (const juce::String& label, BtnStyle normalStyle, const juce::String& armedLabel = "Sure? click again")
        : juce::TextButton (label), idleText (label), sureText (armedLabel), style (normalStyle)
    {
        setBtnStyle (*this, style);
        juce::TextButton::onClick = [this]
        {
            if (! armed)
            {
                armed = true;
                setButtonText (sureText);
                setBtnStyle (*this, BtnStyle::DangerArmed);
                startTimer (3000);
                return;
            }
            disarm();
            if (onConfirm) onConfirm();
        };
    }

    std::function<void()> onConfirm;
    bool isArmed() const noexcept { return armed; }

    void disarm()
    {
        stopTimer();
        armed = false;
        setButtonText (idleText);
        setBtnStyle (*this, style);
    }

private:
    void timerCallback() override { disarm(); }

    juce::String idleText, sureText;
    BtnStyle style;
    bool armed = false;
};

} // namespace lauki
