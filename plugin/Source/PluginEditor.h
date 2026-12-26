// Lauki — native Editor (== the UI side of the HTML)
#pragma once

#include "PluginProcessor.h"
#include "ui/LaukiLookAndFeel.h"
#include "ui/TopBar.h"
#include "ui/ArenaComponent.h"
#include "ui/InspectorComponent.h"

class HelpOverlay : public juce::Component
{
public:
    HelpOverlay();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override { if (! panel.contains (e.getPosition())) setVisible (false); }
private:
    juce::Rectangle<int> panel;
    juce::TextEditor body;
    juce::TextButton closeBtn { "Close" };
};

class LaukiEditor : public juce::AudioProcessorEditor,
                    public juce::FileDragAndDropTarget,
                    private juce::Timer
{
public:
    explicit LaukiEditor (LaukiProcessor&);
    ~LaukiEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray& f, int x, int y) override { dragging = true; draggingImage = ! imagesIn (f).isEmpty(); updateFileDropTargets (f, x, y); repaint(); }
    void fileDragMove (const juce::StringArray& f, int x, int y) override { updateFileDropTargets (f, x, y); }
    void fileDragExit (const juce::StringArray&) override { dragging = false; dropTargets.clear(); arena.setDropTargets ({}, {}); repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;
    bool isFullScreenMode() const { return fullScreen; }

private:
    void timerCallback() override;
    void toggleInspector();
    void setFullScreenMode (bool on);   // only the field (V, F11); not saved
    void toggleGuides();
    void openFiles (const juce::Array<juce::File>& files, std::vector<int> toPads = {});
    void updateFileDropTargets (const juce::StringArray& files, int x, int y);
    void importSoundFor (std::vector<int> ids);
    std::vector<int> dropTargets;   // pads that get the first audio file dropped (files dragged over a pad)
    static juce::Array<juce::File> imagesIn (const juce::StringArray& paths);   // loose files; not those inside a folder
    void chooseSamples();
    void chooseImage();
    void saveSession();
    void loadSession();
    juce::File sessionDir { juce::File::getSpecialLocation (juce::File::userDocumentsDirectory) };   // where Save / Import open

    LaukiProcessor& proc;
    lauki::LaukiLookAndFeel lnf;
    lauki::TopBar topBar;
    lauki::ArenaComponent arena;
    lauki::InspectorComponent inspector;
    HelpOverlay help;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::FileChooser> chooser;

    bool inspectorVisible = true, dragging = false, draggingImage = false, focusedOnce = false;
    void releaseSpace (bool mayBeTap);
    bool spaceDown = false, spaceUsedWithPointer = false;
    double spaceDownAt = 0;
    bool fullScreen = false, fullKeyHeld = false;
    juce::TextButton exitFullBtn { "Exit Full Screen" };
    bool windowMaximised = false;              // Standalone window maximised with our button
    juce::Rectangle<int> windowRestoreBounds;
    float lastPitchMin = 1e9f, lastPitchMax = 1e9f, lastXfade = -1, lastGrid = -1, lastScale = -1;

    struct PointerWatch : juce::MouseListener
    {
        LaukiEditor& e;
        explicit PointerWatch (LaukiEditor& x) : e (x) {}
        void mouseDown (const juce::MouseEvent&) override { if (e.spaceDown) e.spaceUsedWithPointer = true; }
    } pointerWatch { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaukiEditor)
};
