/*
    ixi audio — real full screen for the standalone window (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

    Only the window: hiding the top bar and the panel, the keys and the way out are the editor's (guide §3, "Full screen";
    `setFull` in Slicer's PluginEditor.cpp). Add FullScreen.cpp to the plugin's sources.

        void Editor::setFull (bool v)
        {
            if (v == full) return;
            field.cancelInteraction();
            full = v;
            resized();                                                       // only the field, or everything
            ixi::setWindowFullScreen (*this, processor.wrapperType, v);      // does nothing in a plugin
            grabKeyboardFocus();
        }

    The standalone window's destructor calls ixi::leaveFullScreen (*this): see StandaloneApp.cpp.
*/
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace ixi
{
/** Linux: asks the window manager for _NET_WM_STATE_FULLSCREEN, or to take it off. JUCE's kiosk mode only gives the
    window the size of the display there, and the desktop's panels may stay on top of it. */
bool x11RequestFullScreen (unsigned long window, bool shouldBeFullScreen);

inline void setWindowFullScreen (juce::DocumentWindow& window, bool v)
{
    auto* peer = window.getPeer();
    if (peer == nullptr) return;
   #if JUCE_LINUX || JUCE_BSD
    // before JUCE changes the size, so the window manager remembers the normal one
    x11RequestFullScreen ((unsigned long) (juce::pointer_sized_uint) peer->getNativeHandle(), v);
   #endif
    juce::Desktop::getInstance().setKioskModeComponent (v ? &window : nullptr, false);
}

inline void setWindowFullScreen (juce::AudioProcessorEditor& editor, juce::AudioProcessor::WrapperType wrapperType, bool v)
{
    if (wrapperType != juce::AudioProcessor::wrapperType_Standalone) return;   // the window is the host's
    if (auto* window = editor.findParentComponentOfClass<juce::DocumentWindow>())
    {
        if (editor.resizableCorner != nullptr) editor.resizableCorner->setVisible (! v);
        setWindowFullScreen (*window, v);
    }
}

/** For the window's destructor: JUCE saves the window's position there, and in full screen it would save 0,0. */
inline void leaveFullScreen (juce::Component& window)
{
    auto& desktop = juce::Desktop::getInstance();
    if (desktop.getKioskModeComponent() == &window) desktop.setKioskModeComponent (nullptr);
}
} // namespace ixi
