// Lauki — spatial arena: pitch/pan grid, pads, sweep, dragging, selection, context menu
#pragma once

#include "../Model.h"
#include "LaukiLookAndFeel.h"

namespace lauki
{

class Toast : public juce::Component, private juce::Timer
{
public:
    Toast() { setInterceptsMouseClicks (false, false); }
    void show (const juce::String& msg);
    void paint (juce::Graphics&) override;
    std::function<void()> relayout;
    juce::String text;
private:
    void timerCallback() override;
    double shownAt = 0;
    float alpha = 1;
};

class ArenaComponent : public juce::Component,
                       public juce::TooltipClient,
                       private Model::Listener
{
public:
    explicit ArenaComponent (Model&);
    ~ArenaComponent() override;

    void tick();                        // animations (~15 Hz from the Editor)
    void showToast (const juce::String& s);

    // move mode (M, Space, Move button)
    bool isMoveMode() const { return spaceHeld || moveToggle; }
    void toggleMoveMode() { moveToggle = ! moveToggle; moveModeChanged(); }
    void setSpaceHeld (bool held);
    std::function<void (bool)> onMoveModeChanged;

    // item gestures shared by the ixi apps (guide §3)
    bool cancelSoundDrag();                                       // Esc: true when a right-button drag was cancelled
    void setDropTargets (std::vector<int> ids, juce::String label);   // audio files dragged over a pad
    std::function<void (std::vector<int>)> onImportSound;         // "import sound..." in the pad menu
    int padIdAt (juce::Point<float> pt) { auto* p = padAt (pt); return p != nullptr ? p->id : -1; }

    void randomise();                   // Scramble button
    void cloneSelected (int id);
    void releaseHeld();                 // the momentary pad under the button stops
    void invalidateGrid() { gridImage = {}; repaint(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    // Model::Listener
    void padsStructureChanged() override { lastRects.clear(); repaint(); }
    void padsChanged (const std::vector<int>& ids) override;
    void selectionChanged() override { repaint(); }
    void settingsChanged() override { invalidateGrid(); }
    void toast (const juce::String& s) override { showToast (s); }
    void padFlash (int id) override;

    struct Bounds { float w, h, left, right, top, bottom, cx, cy, halfW, halfH; };
    Bounds bounds() const;
    juce::Point<float> normToPixel (float nx, float ny) const;
    juce::Point<float> pixelToNorm (float px, float py) const;
    juce::Rectangle<int> padRect (const Pad& p, float grow = 0) const;
    Pad* padAt (juce::Point<float> pt);
    int pitchStepCents() const;

    void buildGrid();
    void paintPad (juce::Graphics&, const Pad&, double now);
    void repaintPad (const Pad& p);
    void moveModeChanged();

    void startDrag (const juce::MouseEvent&, Pad& p);
    void activateInSweep (Pad& p, bool forceStart);
    void openContextMenu (Pad& p, juce::Point<int> screenPos);
    void openFieldMenu (juce::Point<float> pt, juce::Point<int> screenPos);
    void drawGapBar (juce::Graphics&, const Pad&, juce::Rectangle<float> pad) const;
    void paintTargetRings (juce::Graphics&, const std::vector<int>& ids);
    void updateSoundTargets (juce::Point<float> pt);

    Model& model;
    juce::Image gridImage;
    float gridPitchMin = 0, gridPitchMax = 0;
    PitchGrid gridMode = PitchGrid::Off;
    int gridScale = -1;
    juce::Colour gridBg;
    bool gridGuides = true;

    // interaction
    bool spaceHeld = false, moveToggle = false;
    bool sweeping = false, marquee = false;
    int draggingId = -1;
    juce::Point<float> dragOffset, marqueeStart, marqueeEnd, mousePos;
    std::set<int> marqueeBase;
    std::unordered_map<int, juce::Point<float>> groupStart;
    std::vector<int> sweepTrail;
    int heldPad = -1, heldUpTicks = 0;                  // momentary pad pressed with the mouse
    bool fieldMenuArmed = false;                        // right button pressed on empty space: its menu opens at mouse up
    juce::Point<float> fieldPressPos;
    // right button on a pad: a click opens its menu at mouse up, a drag copies its sound
    int soundSrc = -1, lostUpTicks = 0;
    bool soundDragging = false;
    juce::Point<float> soundPressPos;
    std::vector<int> soundDropTargets;
    // audio files dragged from the file manager over a pad
    std::vector<int> fileDropTargets;
    juce::String fileDropLabel;

    // animation
    struct Anim { int q = -1, ph = -1; };
    std::unordered_map<int, Anim> animState;            // looping pads drawn with colour/playhead
    std::unordered_map<int, double> flashes;            // id → time of the flash
    std::unordered_map<int, juce::Rectangle<int>> lastRects;

    Toast toastComp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArenaComponent)
};

juce::Colour padColourFromPosition (float x, float y);

} // namespace lauki
