// Lauki — Standalone application (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP).
// Same as JUCE's StandaloneFilterApp, but the window's "Options" menu only has "Audio/MIDI Settings...":
// saving and loading the state is done with the Session section of the panel (which keeps everything).
// The audio input is never muted (it only feeds the SAMPLING card, never the output).
// Linux: JACK support (PipeWire's JACK too), and the system's sound card until the user chooses one (SystemSoundCard.h).
// The plugins (VST3, LV2) are not affected.

#include <juce_audio_processors/juce_audio_processors.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "ixi/standalone/FullScreen.h"
#include "ixi/standalone/SystemSoundCard.h"

namespace lauki
{

class LaukiStandaloneWindow : public juce::StandaloneFilterWindow
{
public:
    using StandaloneFilterWindow::StandaloneFilterWindow;
    ~LaukiStandaloneWindow() override { ixi::leaveFullScreen (*this); }   // closed in full screen: normal bounds first (else JUCE saves 0,0)

private:
    // Replaces the base class's private override (the Options button)
    void buttonClicked (juce::Button* button) override
    {
        juce::PopupMenu m;
        m.addItem (1, TRANS ("Audio/MIDI Settings..."));
        juce::Component::SafePointer<LaukiStandaloneWindow> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button), [safe] (int result)
        {
            if (safe != nullptr && result == 1) safe->pluginHolder->showAudioSettingsDialog();
        });
    }
};

class LaukiStandaloneApp final : public juce::JUCEApplication
{
public:
    LaukiStandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName          = "~/.config";
       #else
        options.folderName          = "";
       #endif
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override             { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override          { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override                   { return true; }
    void anotherInstanceStarted (const juce::String&) override   {}

    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
       #ifdef JucePlugin_PreferredChannelConfigurations
        constexpr juce::StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig (channels, juce::numElementsInArray (channels));
       #else
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig;
       #endif
        auto* settings = appProperties.getUserSettings();
        auto holder = std::make_unique<juce::StandalonePluginHolder> (settings, false, juce::String{},
                                                                      nullptr, channelConfig, false);
       #if JUCE_LINUX && JUCE_JACK
        // The default card and microphone of the system, until the user chooses. The inputs the app declares: opened without a microphone, JUCE has already set the
        // processor to none (getNumInputChannels() is 0) and the microphone would never come back.
        const auto* inputBus = holder->processor->getBus (true, 0);
        ixi::useSystemSoundCard (holder->deviceManager, *settings, inputBus != nullptr ? inputBus->getDefaultLayout().size() : 0);
       #endif
        // JUCE mutes the input of a plugin with inputs and outputs "to avoid a feedback loop". Lauki never sends
        // its input to the output (the input only feeds the SAMPLING card), so there is no loop: keep it open.
        holder->getMuteInputValue().setValue (false);
        return holder;
    }

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            pluginHolder = createPluginHolder();
            return;
        }
        mainWindow = std::make_unique<LaukiStandaloneWindow> (getApplicationName(),
                                                              juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                                                              createPluginHolder());
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (pluginHolder != nullptr) pluginHolder->savePluginState();
        if (mainWindow != nullptr) mainWindow->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay (100, []
            {
                if (auto app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

private:
    juce::ApplicationProperties appProperties;
    std::unique_ptr<LaukiStandaloneWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
};

} // namespace lauki

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new lauki::LaukiStandaloneApp(); }

#endif
