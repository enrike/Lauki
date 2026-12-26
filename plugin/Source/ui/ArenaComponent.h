// Lauki — spatial arena: pitch/pan grid, pads, sweep, dragging, selection, context menu
#pragma once

#include "../Model.h"
#include "LaukiLookAndFeel.h"
#include "../ixi/ui/Toast.h"

namespace lauki
{

class ArenaComponent : public juce::Component,
                       public juce::TooltipClient,
                       private Model::Listener
{
public:
    explicit ArenaComponent (Model&);
    ~ArenaComponent() override;

    void tick();                        // animations (~15 Hz from the Editor)
    void showToast (const juce::String& s, bool isError = false);
    const ixi::Toast& getToast() const { return toastComp; }

    // item gestures shared by the ixi apps (guide §3)
    bool cancelDrag();                                            // Esc: true when something was being dragged; it goes back
    bool cancelSoundDrag();                                       // the right-button drag
    /** A mouse button is really down. On Linux the release may get lost, so the system is asked (the tests replace it). */
    std::function<bool()> buttonIsDown = [] { return juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown(); };
    void setDropTargets (std::vector<int> ids, juce::String label);   // audio files dragged over a pad
    std::function<void (std::vector<int>)> onImportSound;         // "import sound..." in the pad menu
    juce::Point<float> padCentre (int id) const { auto* p = model.getPad (id); return p != nullptr ? normToPixel (p->x, p->y) : juce::Point<float>(); }
    juce::String soundLabel() const { return copyAll ? "copy all" : "copy sound"; }   // next to the pointer
    int padIdAt (juce::Point<float> pt) { auto* p = padAt (pt); return p != nullptr ? p->id : -1; }

    void randomise();                   // Scramble button
    void cloneSelected (int id);
    void endMove();                     // a move ends where it is
    void releaseHeld();                 // the gate pad under the button stops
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
    void toast (const juce::String& s, bool isError) override { showToast (s, isError); }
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

    void startDrag (juce::Point<float> from, Pad& p);
    void activateInSweep (Pad& p, bool entering);
    void openContextMenu (Pad& p, juce::Point<int> screenPos);
    void openFieldMenu (juce::Point<float> pt, juce::Point<int> screenPos);
    void paintTargetRings (juce::Graphics&, const std::vector<int>& ids);
    void updateSoundTargets (juce::Point<float> pt);
    bool updateCopyAll (bool shift);    // true when it changed

    Model& model;
    juce::Image gridImage;
    float gridPitchMin = 0, gridPitchMax = 0;
    PitchGrid gridMode = PitchGrid::Off;
    int gridScale = -1;
    juce::Colour gridBg;
    ixi::BackImage::Scaled scaledImage;   // the user's image at the field's size
    bool gridGuides = true;

    // interaction
    // Ctrl (Cmd on a Mac) or the middle button pressed on a pad: a drag moves it, a click without moving selects at mouse up
    int movePress = -1;
    bool movePressToggles = false;
    juce::Point<float> movePressPos;
    bool sweeping = false, marquee = false;
    int draggingId = -1;
    juce::Point<float> dragOffset, marqueeStart, marqueeEnd, mousePos;
    std::set<int> marqueeBase, marqueeBefore;           // what the box adds to; what was selected before it (Esc)
    std::unordered_map<int, juce::Point<float>> groupStart, groupBefore;   // pixels where the drag starts; x, y before it (Esc)
    int sweepPad = -1;                                  // the last pad the sweep went into
    int heldPad = -1, heldUpTicks = 0;                  // gate pad pressed with the mouse
    bool fieldMenuArmed = false;                        // right button pressed on empty space: its menu opens at mouse up
    juce::Point<float> fieldPressPos;
    // right button on a pad: a click opens its menu at mouse up, a drag copies its sound
    int soundSrc = -1, lostUpTicks = 0;
    bool soundDragging = false, copyAll = false;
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

    ixi::Toast toastComp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArenaComponent)
};

juce::Colour padColourFromPosition (float x, float y);

} // namespace lauki
