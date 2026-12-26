#include "PluginEditor.h"
#include "ixi/standalone/FullScreen.h"

#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
#endif

using namespace juce;
using namespace lauki;

static constexpr double SPACE_TAP_MAX_MS = 300;

// Is Space physically down right now?
// On Linux JUCE only remembers the key events it received, so a lost key-up (seen with touchpads on KDE)
// left Space "held" and move mode stuck on. There we ask the X server itself (libX11 is already loaded by JUCE).
static bool isSpaceReallyDown()
{
   #if JUCE_LINUX || JUCE_BSD
    struct X
    {
        using OpenFn = void* (*) (const char*);
        using KeymapFn = int (*) (void*, char*);
        using KeycodeFn = unsigned char (*) (void*, unsigned long);
        void* display = nullptr;
        KeymapFn queryKeymap = nullptr;
        int keycode = 0;
        X()
        {
            void* lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
            if (lib == nullptr) return;
            auto open = (OpenFn) dlsym (lib, "XOpenDisplay");
            auto toKeycode = (KeycodeFn) dlsym (lib, "XKeysymToKeycode");
            queryKeymap = (KeymapFn) dlsym (lib, "XQueryKeymap");
            if (open == nullptr || toKeycode == nullptr || queryKeymap == nullptr) return;
            display = open (nullptr);
            if (display != nullptr) keycode = toKeycode (display, 0x20 /* XK_space */);
        }
    };
    static X x;
    if (x.display != nullptr && x.keycode > 0)
    {
        char keys[32] = {};
        x.queryKeymap (x.display, keys);
        return (keys[x.keycode >> 3] & (1 << (x.keycode & 7))) != 0;
    }
   #endif
    return KeyPress::isKeyCurrentlyDown (KeyPress::spaceKey);
}

// ---------------------------------------------------------------- help
static const char* HELP_TEXT = R"(THE IDEA
Lauki is a sampler laid out on a 2D surface. Each square is a pad that plays a sample: its position sets how it sounds. Left <-> right = stereo pan (-1 to +1), bottom <-> top = pitch (from the minimum to the maximum of the Pitch Range, +/-12 semitones by default; the label in the centre shows the pitch there). The arena starts filled with empty pads.

GET STARTED
- Click Load Sample(s) or drop audio files onto the window. One file is assigned to the selected pad(s) and plays at once, and the next pad you click takes it too; several files are assigned in order to the pads that have no sample yet. Files longer than 30 minutes are not loaded.
- Click a pad to play it. A pad without a sample takes the last sample you chose or loaded.
- To give a pad another sample, select it and choose one in the Sample menu of the right panel (with several pads selected, all of them take it: the ones playing go on with the new sound, the stopped ones stay stopped).
- Under the Sample menu: Load Sample(s); delete (click twice) removes the sample shown in the menu from the library, and the pads that use it stop and become empty; delete all (click twice) empties the library.

PLAYING
- With Loop on (the default), a click starts the loop and another click stops it. A looping pad has a green border, a red playhead and fills with colour over each cycle; the colour depends on where the pad is.
- With Loop off, a click plays the region once and the pad flashes. Retrigger on cuts the previous sound of that pad; off lets them overlap.
- Gap adds silence after each repetition of a loop (a bar on the right of the pad shows it): pads with different gaps make rhythms that shift against each other.
- Detune (up to +/- 12 st) makes the pitch dance around the pad's place: a new random detune every time the pad starts and at every repetition of its loop. The pad does not move. With the Scale and Harmonic grids it jumps between their notes. It goes well with Gap.
- Momentary on: the pad sounds only while you press it, and stops when you let go or leave it. Momentary pads are round.
- Drag across pads to play them in a sweep.
- Up to 12 pads sound at the same time: when a 13th starts, the oldest one stops.
- Stop All (Esc) silences everything.
- MIDI: note 36 plays pad 1, 37 pad 2... (like a click; a momentary pad sounds until the note ends); CC 120/123 stops everything.

PAD MENU (RIGHT-CLICK) AND COPYING SOUNDS
- Right-click a pad (Ctrl + click on a Mac) for its menu; it acts on all the selected pads when the pad is one of them. The sound: mute / unmute, reverse sound, import sound... (a file for these pads), sound (pick one from the library), loop. Then start / stop the pad, momentary, lock position (or only its pan or its pitch), clone (the copies appear next to the originals) and delete. Last, stop all sounds.
- Right-click empty space for new pad here.
- Copy a pad's sound to another: drag from it with the right button (Ctrl + drag on a Mac) and let go over the other pad. The sample, its region and reverse are copied, not the place or volume. Let go over a selected pad and every selected pad gets it; let go anywhere else (or press Esc) and nothing happens.
- Drop audio files from the file manager on a pad: that pad gets the first file (or all the selected pads, when it is one of them); every file goes to the library.

MOVING PADS
- Turn move mode on with M, the Move button or a short tap on Space, then drag. You can also hold Space while dragging, or drag with the middle mouse button.
- While dragging, guide lines and a label show the exact pitch and pan. Moving a looping pad changes its sound live.
- Lock a pad so it can't be moved by accident. Lock axis locks only its PAN or its PITCH: the pad moves along the other, also with Scramble and Reset Positions (for example, new pans with the same notes). Scramble shuffles the selected pads inside the area they cover (or all pads across the arena if none are selected); Reset Positions puts the selected pads (or all of them if none are selected) back on the initial grid of rows and columns. Locked pads stay put.

SELECTING
- Click selects a pad. Shift / Ctrl / Cmd + click adds or removes pads; drag on empty space to box-select (with those keys it adds to the selection).
- Selected pads have a blue frame around them. The PADS card in the right panel acts on the selected pads, or on ALL PADS when none is selected; its badge says PAD #N, 3 PADS or ALL PADS (amber when it is every pad, so you see it before touching anything). With several pads Vol. moves them all keeping their differences (the slider shows the loudest; double-click: all back to the default), a switch that differs between them lights neither side and a click sets them all, and Sample assigns the sound to all. Before the title, the colour of the selected pad (or of the two or three selected). Region needs a selected pad. PAD CONTROL has the same badge: Kill Pad deletes the selected pads at once, or, with none selected, all of them after a second click (Sure?); two quick clicks never delete all. Load Sample(s) and recording into a pad keep going to the pad you click next. In move mode, selected pads move together.
- Del or Backspace removes the selected pads (never all of them when none is selected).

PAD PANEL
- Region: the part of the sample the pad plays. Drag the dark handles to set Start and End, drag the blue band to move it, and press Full or double-click to reset.
- Vol. (-60 to +6 dB), Retrigger, Reverse, Detune (random, in semitones; double-click: off), Loop with its Gap (0 to 4 s of silence after each repetition; double-click: off), Mute (silent, the volume is kept; a muted pad has a grey border), Lock, Momentary and Lock axis (only the pan or only the pitch).

SAMPLING, SESSIONS, SETTINGS
- These three cards fold: click their title line (the triangle). Closed, SAMPLING keeps its meter and state, SESSIONS the name of the session and SETTINGS the scale or grid. The first time SAMPLING and SESSIONS are closed; then they stay as you leave them. R samples with the card open or closed.

SAMPLING
- Records a sound into the library, ready to put on pads. Source: Input 1, Input 2, Input 1+2 (stereo), Lauki output (what Lauki is playing, after the master Vol) or Input + Lauki output. Inputs 1 and 2 make mono samples, the rest stereo.
- Gain (-24 to +24 dB, one value per source; double-click resets it) sets the level of the source before the meter and Start at, so what you see is what is recorded. Lauki output starts at +1.4 dB: a pad at its default volume plays a sample 1.4 dB lower, so sampling the output again and again keeps the same level. The inputs start at 0 dB.
- The inputs are the ones chosen in Options > Audio/MIDI Settings. In a plugin, the host has to give Lauki an audio input (not every host does it for an instrument); Lauki output can always be recorded. The input is never heard through Lauki.
- The meter next to the title shows the source's level. Start at (off when all the way left) makes Sample wait until the sound reaches that level (the amber mark on the meter), so the sample starts with the sound; a few milliseconds before it are kept.
- Sample (or R) starts, and again stops. Each recording is saved at once as Music/Lauki/recordings/rec-001.wav, rec-002.wav... (32-bit float, so nothing clips) and added to the samples: sessions and the DAW find it like any other file. Recordings stop by themselves after 1 minute.
- Into selected pad off: the recording goes to the next pad you click. On: it goes straight to the selected pad(s) (one pad starts playing it; with several, the ones playing go on with the new sound), and also to the next pad clicked.

SESSIONS, SETTINGS, TOP BAR
- Session: Save writes everything to a .json file (named lauki-<sample>-<date>.json, compatible with the web version): settings, every pad and the list of samples in the library. The audio itself is not copied: when a session is loaded its samples are found by their file path or, if they moved, next to the .json file; missing ones are listed and link automatically once you import them. Samples already loaded are not loaded again, so switching sessions is instant.
- Saved and imported sessions go to the menu next to them (it is kept when you close Lauki). Pick one to load it; pick the current one again to go back to how it was saved. Import (or dropping .json files) accepts several files: only the ones you select are added and the first one is loaded. Sessions of other apps (e.g. Slicer) are refused.
- Four presets come inside Lauki, first in the menu: 1 Calm (a few slow loops with silences between them), 2 Rhythm (short regions looping as pulses), 3 Melody (one-shot notes of the major pentatonic, low to high from left to right) and 4 Extreme (the widest pitch range, tiny grains, reversed and detuned loops; two pads sound only while held). They carry no samples: each pad keeps the sound it has, and a pad without one takes the last sample you chose; with nothing loaded, load a sample to hear them. The menu is sorted by name.
- The x next to the menu removes the selected session from it (the .json file is not deleted). Nothing is selected until you pick a session.
- new session (click twice) starts again with empty pads and default settings; the loaded samples and the session menu are kept (use delete all under the Sample menu to empty the library). A new pad takes the last selected sample, whole, with default settings.
- reset to default (click twice; the last row of SETTINGS) puts the parameters, the settings and the pad layout back to default; samples, pad sounds and sessions are kept.
- Standalone app: Options only has the audio and MIDI settings; use Session to save and load.
- The plugin state saved by your DAW includes the pads and the paths of the samples, which are reloaded automatically.
- Pitch Range sets the pitch at the bottom and top edges (-36 to +36 st; double-click to reset to +/-12). Grid sets what a dragged pad sticks to (pitch only, never pan): Off = free, Cents = the tick marks on the left, Scale = the notes of the chosen scale, Harmonic = the harmonic series (h1, h2, h3...) of the lowest pitch of the range. With Scale and Harmonic every pad also plays on the grid, wherever it is (the scale's root is each sample's own pitch, 0 st). Background changes the arena colour and Guides (G) shows or hides the grid, the ruler and the axis labels.
- Image puts a picture of yours (PNG or JPG) behind the field: a score, a graphic score, a map or a photo to play over. Load Image chooses it, or drop the file on the window; the x removes it. It is only seen: it never changes the sound, and G does not hide it. Amount is how much of it is seen over the background colour (double-click: 35 %). Fit: Stretch shows the whole image, and each pad stays on the same point of it when the window changes size; Crop fills the field and keeps its proportions. Sessions link the image, like the samples: keep the file, or put it next to the .json.
- Loop crossfade smooths the jump at the loop point (5 ms). Pad animation off saves CPU on slow computers (looping pads keep their green border).
- Top bar: the ixi logo opens www.ixi-audio.net; activity badge; L/R meters in dBFS with peak values (red above 0 dB, click to reset); master Vol; Rec WAV records the master output (24-bit stereo) to Music/Lauki until you press Stop Rec (if no audio arrived, nothing is saved). Full Screen (V or F11) leaves only the arena, for playing live or projecting; Esc, V or F11 bring the bar and the panel back (the first Esc does not stop the sound), and an Exit Full Screen button appears when the pointer is near the top. In a plugin the arena fills the plugin window.

SHORTCUTS
M / tap Space ........ Move mode on / off
Hold Space ........... Move pads while held
Del / Backspace ...... Kill selected pad(s)
Esc .................. Stop all sounds (closes this help, cancels a right-button drag or leaves full screen first)
G .................... Show / hide guides
V / F11 .............. Full screen: only the arena (Esc, V or F11: back)
R .................... Sampling on / off (SAMPLING card)
H / ? ................ This help

Made by www.ixi-audio.net for its 25th anniversary.
This program is dedicated to the memory of Gordon Davies.
Lauki is free software under the GNU GPL v3.)";

HelpOverlay::HelpOverlay()
{
    body.setMultiLine (true, true);
    body.setReadOnly (true);
    body.setScrollbarsShown (true);
    body.setCaretVisible (false);
    body.setFont (uiFont (12.5f));
    body.setColour (TextEditor::backgroundColourId, Colours::white);
    body.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
    body.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
    body.setColour (TextEditor::textColourId, Pal::text2);
    body.setText (String::fromUTF8 (HELP_TEXT), false);
    addAndMakeVisible (body);
    setBtnStyle (closeBtn, BtnStyle::Dark);
    closeBtn.onClick = [this] { setVisible (false); };
    addAndMakeVisible (closeBtn);
}

void HelpOverlay::paint (Graphics& g)
{
    g.fillAll (Colour (0xff0f172a).withAlpha (0.45f));
    g.setColour (Colours::white); g.fillRoundedRectangle (panel.toFloat(), 8.0f);
    g.setColour (Pal::dark); g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Pal::darker); g.setFont (uiFont (15.0f, true));
    g.drawText ("Lauki", panel.getX() + 16, panel.getY() + 10, 60, 22, Justification::centredLeft);
    g.setColour (Pal::muted); g.setFont (uiFont (11.0f));
    g.drawText ("quick help", panel.getX() + 66, panel.getY() + 10, 100, 22, Justification::centredLeft);
    g.setFont (monoFont (9.0f));
    g.drawText ("Esc to close", panel.getRight() - 116, panel.getY() + 10, 100, 22, Justification::centredRight);
    g.setColour (Pal::borderLt);
    g.fillRect (panel.getX(), panel.getY() + 40, panel.getWidth(), 1);
    g.fillRect (panel.getX(), panel.getBottom() - 48, panel.getWidth(), 1);
}

void HelpOverlay::resized()
{
    panel = getLocalBounds().reduced (16).withSizeKeepingCentre (std::min (640, getWidth() - 32), std::min (720, (int) (getHeight() * 0.86)));
    body.setBounds (panel.getX() + 12, panel.getY() + 44, panel.getWidth() - 24, panel.getHeight() - 96);
    closeBtn.setBounds (panel.getRight() - 16 - 70, panel.getBottom() - 38, 70, 28);
}

// ---------------------------------------------------------------- Editor
LaukiEditor::LaukiEditor (LaukiProcessor& p)
    : AudioProcessorEditor (p), proc (p), topBar (p), arena (p.model), inspector (p.model, p.apvts, arena)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (topBar);
    addAndMakeVisible (arena);
    addAndMakeVisible (inspector);
    addChildComponent (help);

    topBar.onHelp = [this] { help.setVisible (! help.isVisible()); if (help.isVisible()) help.toFront (false); };
    topBar.onToggleInspector = [this] { toggleInspector(); };
    topBar.onFullScreen = [this] { setFullScreenMode (true); };
    exitFullBtn.setTooltip ("Back to the top bar and the panel (Esc, V or F11)");
    exitFullBtn.onClick = [this] { setFullScreenMode (false); };
    exitFullBtn.setWantsKeyboardFocus (false);
    addChildComponent (exitFullBtn);
    arena.onImportSound = [this] (std::vector<int> ids) { importSoundFor (std::move (ids)); };
    arena.onMoveModeChanged = [this] (bool on) { topBar.setMoveMode (on); inspector.content.setMoveMode (on); topBar.resized(); };
    auto& c = inspector.content;
    c.onToggleGuides = [this] { toggleGuides(); };
    c.onLoadSamples = [this] { chooseSamples(); };
    c.onLoadImage = [this] { chooseImage(); };
    c.onSaveSession = [this] { saveSession(); };
    c.onLoadSession = [this] { loadSession(); };

    addMouseListener (&pointerWatch, true);
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (760, 480, 4000, 3000);
    // Tall enough for the whole right panel without a scroll bar, but never bigger than the screen
    int w = 1280, h = 950;
    if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        w = jmin (w, (int) d->userBounds.getWidth() - 40);
        h = jmin (h, (int) d->userBounds.getHeight() - 60);   // room for the window's title bar
    }
    setSize (jmax (760, w), jmax (480, h));
    startTimerHz (15);
}

void LaukiEditor::parentHierarchyChanged()
{
    // JUCE's Standalone window only has minimise and close buttons: add maximise (in a plugin the host owns the window).
    // Done once the window is built and sized: changing the buttons while it is still being set up
    // shrank the window (and the editor with it) to the minimum size on every launch.
    if (proc.wrapperType != AudioProcessor::wrapperType_Standalone) return;
    if (findParentComponentOfClass<DocumentWindow>() == nullptr) return;
    MessageManager::callAsync ([safe = Component::SafePointer<LaukiEditor> (this)]
    {
        if (safe == nullptr) return;
        auto* w = safe->findParentComponentOfClass<DocumentWindow>();
        if (w == nullptr || w->isUsingNativeTitleBar()) return;
        if (w->getMaximiseButton() == nullptr)
        {
            const auto bounds = w->getBounds();
            w->setTitleBarButtonsRequired (DocumentWindow::allButtons, false);
            w->setBounds (bounds);
        }
        // On Linux JUCE forgets that a window with its own title bar is maximised (it asks the window
        // manager, which was never told), so a second click would maximise again instead of restoring.
        // The button keeps the state itself. onClick runs after JUCE's own handler.
        if (auto* b = w->getMaximiseButton())
            b->onClick = [safe]
            {
                if (safe == nullptr) return;
                safe->grabKeyboardFocus();   // the click left it on the title bar: the shortcuts would not work
                auto* win = safe->findParentComponentOfClass<DocumentWindow>();
                if (win == nullptr) return;
                if (! safe->windowMaximised) { safe->windowMaximised = true; return; }   // JUCE just maximised it
                safe->windowMaximised = false;
                win->setFullScreen (false);
                if (! safe->windowRestoreBounds.isEmpty()) win->setBounds (safe->windowRestoreBounds);
            };
    });
}

LaukiEditor::~LaukiEditor()
{
    removeMouseListener (&pointerWatch);
    setLookAndFeel (nullptr);
}

void LaukiEditor::paint (Graphics& g) { g.fillAll (Pal::panel); }

void LaukiEditor::paintOverChildren (Graphics& g)
{
    if (! dragging || ! dropTargets.empty()) return;   // over a pad, the arena shows the targets and a label
    g.fillAll (Colour (0xe6e5e7eb));
    g.setColour (Colour (0xff1b1d26));
    g.setFont (uiFont (18.0f));
    g.drawText (draggingImage ? "Drop the image: the background of the field" : "Drop audio files, .json sessions or an image", getLocalBounds(), Justification::centred);
}

void LaukiEditor::resized()
{
    auto r = getLocalBounds();
    exitFullBtn.setBounds (getWidth() - 12 - 124, 10, 124, 26);
    if (fullScreen)
    {
        arena.setBounds (r);
        help.setBounds (r);
        return;
    }
    topBar.setBounds (r.removeFromTop (44));
    if (inspectorVisible)
    {
        const int w = jlimit (290, 350, (int) (getWidth() * 0.24));
        inspector.setBounds (r.removeFromRight (w));
        r.removeFromRight (1);
    }
    arena.setBounds (r);
    help.setBounds (getLocalBounds());
}

void LaukiEditor::toggleInspector()
{
    inspectorVisible = ! inspectorVisible;
    inspector.setVisible (inspectorVisible);
    topBar.setInspectorVisible (inspectorVisible);
    resized();
}

void LaukiEditor::setFullScreenMode (bool on)
{
    if (on == fullScreen) return;
    fullScreen = on;
    topBar.setVisible (! on);
    inspector.setVisible (! on && inspectorVisible);
    if (! on) exitFullBtn.setVisible (false);
    // Standalone: the real full screen (kiosk mode on its window). Plugin: the host owns the window, so the
    // field only fills the plugin's window.
    arena.cancelSoundDrag();
    ixi::setWindowFullScreen (*this, proc.wrapperType, on);   // Linux: _NET_WM_STATE_FULLSCREEN as well (FullScreen.h)
    resized();
    if (on) arena.showToast (String::fromUTF8 ("Full screen \xc2\xb7 Esc or V: back"));
    grabKeyboardFocus();
}

void LaukiEditor::toggleGuides()
{
    proc.model.guidesVisible = ! proc.model.guidesVisible;
    inspector.content.setGuidesText (proc.model.guidesVisible);
    arena.invalidateGrid();
}

void LaukiEditor::timerCallback()
{
    topBar.tick();
    arena.tick();
    // size to go back to when the Standalone window is un-maximised
    if (! windowMaximised && ! fullScreen && Desktop::getInstance().getKioskModeComponent() == nullptr)
        if (auto* w = findParentComponentOfClass<DocumentWindow>())
            if (! w->isFullScreen()) windowRestoreBounds = w->getBounds();
    // a missed Space key-up (focus change...) must not leave move mode stuck on
    if (spaceDown && ! isSpaceReallyDown()) releaseSpace (false);
    // full screen: the way out shows while the pointer is near the top and nothing is being dragged
    if (fullScreen)
    {
        const auto mp = getMouseXYRelative();
        const bool near = mp.y >= 0 && mp.y < 60 && getLocalBounds().contains (mp)
                          && ! ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown();
        if (near != exitFullBtn.isVisible()) { exitFullBtn.setVisible (near); if (near) exitFullBtn.toFront (false); }
    }
    inspector.content.tick();
    // parameters changed by the host (automation, state)
    const float pmin = proc.apvts.getRawParameterValue ("pitchMin")->load();
    const float pmax = proc.apvts.getRawParameterValue ("pitchMax")->load();
    const float xf = proc.apvts.getRawParameterValue ("loopXfade")->load();
    const float grid = proc.apvts.getRawParameterValue ("pitchGrid")->load();
    const float scale = proc.apvts.getRawParameterValue ("scale")->load();
    if (pmin != lastPitchMin || pmax != lastPitchMax || xf != lastXfade || grid != lastGrid || scale != lastScale)
    {
        lastPitchMin = pmin; lastPitchMax = pmax; lastXfade = xf; lastGrid = grid; lastScale = scale;
        inspector.content.syncParams();
        arena.invalidateGrid();
    }
    if (! focusedOnce && isShowing())   // once: shortcuts work without clicking first
    {
        focusedOnce = true;
        grabKeyboardFocus();
    }
}

bool LaukiEditor::keyPressed (const KeyPress& k)
{
    auto& model = proc.model;
    const auto mods = k.getModifiers();
    if (k == KeyPress::escapeKey)
    {
        if (help.isVisible()) { help.setVisible (false); return true; }
        if (arena.cancelSoundDrag()) return true;   // a right-button drag: cancelled, nothing else
        if (fullScreen) { setFullScreenMode (false); return true; }   // leaving full screen does not cut the sound
        unfocusAllComponents();
        model.stopAll();
        return true;
    }
    // text fields keep their keys
    if (dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr && ! help.isVisible()) return false;
    const juce_wchar ch = k.getTextCharacter();
    if (help.isVisible())
    {
        if (ch == 'h' || ch == 'H' || ch == '?') { help.setVisible (false); return true; }
        return false;
    }
    // V / F11 held: the key repeats; only the first press toggles (fullKeyHeld, cleared in keyStateChanged)
    if (k.getKeyCode() == KeyPress::F11Key) { if (! fullKeyHeld) { fullKeyHeld = true; setFullScreenMode (! fullScreen); } return true; }
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;
    if (ch == 'v' || ch == 'V') { if (! fullKeyHeld) { fullKeyHeld = true; setFullScreenMode (! fullScreen); } return true; }
    if (ch == 'h' || ch == 'H' || ch == '?') { help.setVisible (true); help.toFront (false); return true; }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { model.deleteSelectedPads(); return true; }
    if (ch == 'm' || ch == 'M') { arena.toggleMoveMode(); return true; }
    if (ch == 'g' || ch == 'G') { toggleGuides(); return true; }
    if (ch == 'r' || ch == 'R') { model.toggleRecorder(); return true; }
    if (k.getKeyCode() == KeyPress::spaceKey)
    {
        if (! spaceDown)
        {
            spaceDown = true;
            spaceUsedWithPointer = false;
            spaceDownAt = Time::getMillisecondCounterHiRes();
            arena.setSpaceHeld (true);
        }
        return true;
    }
    return false;
}

bool LaukiEditor::keyStateChanged (bool)
{
    if (fullKeyHeld && ! KeyPress::isKeyCurrentlyDown ('v') && ! KeyPress::isKeyCurrentlyDown ('V')
                    && ! KeyPress::isKeyCurrentlyDown (KeyPress::F11Key))
        fullKeyHeld = false;
    if (spaceDown && ! KeyPress::isKeyCurrentlyDown (KeyPress::spaceKey) && ! isSpaceReallyDown())
    {
        releaseSpace (true);
        return true;
    }
    return false;
}

void LaukiEditor::releaseSpace (bool mayBeTap)
{
    spaceDown = false;
    arena.setSpaceHeld (false);
    // a tap toggles move mode; a release noticed late (timer) never does
    const bool tap = mayBeTap && ! spaceUsedWithPointer && Time::getMillisecondCounterHiRes() - spaceDownAt < SPACE_TAP_MAX_MS;
    if (tap) arena.toggleMoveMode();
}

// ---------------------------------------------------------------- files
Array<File> LaukiEditor::imagesIn (const StringArray& paths)
{
    Array<File> images;
    for (auto& p : paths) if (File (p).hasFileExtension (ixi::BackImage::kExtensions) && ! File (p).isDirectory()) images.add (File (p));
    return images;
}

bool LaukiEditor::isInterestedInFileDrag (const StringArray& files)
{
    if (! imagesIn (files).isEmpty()) return true;
    for (auto& f : files)
        if (File (f).hasFileExtension ("json;wav;mp3;ogg;flac;aiff;aif;m4a;aac;opus;webm") || File (f).isDirectory()) return true;
    return false;
}

void LaukiEditor::updateFileDropTargets (const StringArray& files, int x, int y)
{
    // audio files over a pad: that pad gets the first one, or the whole selection when the pad is selected
    std::vector<int> ids;
    bool hasAudio = false;
    if (imagesIn (files).isEmpty())   // an image is the background, also over a pad
        for (auto& f : files) hasAudio |= File (f).hasFileExtension ("wav;mp3;ogg;flac;aiff;aif;m4a;aac;opus;webm");
    const int id = hasAudio ? arena.padIdAt (arena.getLocalPoint (this, Point<int> (x, y)).toFloat()) : -1;
    if (id >= 0) ids = proc.model.soundTargets (id);
    if (ids == dropTargets) return;
    dropTargets = ids;
    String label;
    if (ids.size() == 1) { if (auto* p = proc.model.getPad (ids.front())) label = "Drop here: " + proc.model.padLabel (*p) + " gets this sound"; }
    else if (ids.size() > 1) label = "Drop here: the " + String ((int) ids.size()) + " selected pads get this sound";
    arena.setDropTargets (ids, label);
    repaint();
}

void LaukiEditor::importSoundFor (std::vector<int> ids)
{
    chooser = std::make_unique<FileChooser> ("Import sound", File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.mp3;*.ogg;*.flac;*.aiff;*.aif;*.m4a;*.aac;*.opus;*.webm;"
                                             "*.WAV;*.MP3;*.OGG;*.FLAC;*.AIFF;*.AIF;*.M4A;*.AAC;*.OPUS;*.WEBM");
    SafePointer<LaukiEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe, ids] (const FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult() != File()) safe->proc.model.importAudioFiles ({ fc.getResult() }, ids);
                          });
}

void LaukiEditor::filesDropped (const StringArray& paths, int x, int y)
{
    updateFileDropTargets (paths, x, y);
    auto toPads = dropTargets;
    dragging = false;
    dropTargets.clear();
    arena.setDropTargets ({}, {});
    repaint();
    Array<File> files;
    for (auto& p : paths)
    {
        File f (p);
        if (f.hasFileExtension (ixi::BackImage::kExtensions) && ! f.isDirectory()) continue;
        if (f.isDirectory()) files.addArray (f.findChildFiles (File::findFiles, false));
        else files.add (f);
    }
    if (! files.isEmpty()) openFiles (files, toPads);
    // after a session dropped with it, which brings its own image or none
    if (const auto images = imagesIn (paths); ! images.isEmpty()) proc.model.loadFieldImage (images.getFirst());
}

void LaukiEditor::openFiles (const Array<File>& files, std::vector<int> toPads)
{
    Array<File> audio, sessions;
    for (auto& f : files) (f.hasFileExtension ("json") ? sessions : audio).add (f);
    if (! sessions.isEmpty()) proc.model.loadSessionFiles (sessions);
    if (! audio.isEmpty()) proc.model.importAudioFiles (audio, std::move (toPads));
}

void LaukiEditor::chooseSamples()
{
    chooser = std::make_unique<FileChooser> ("Load Sample(s)", File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.mp3;*.ogg;*.flac;*.aiff;*.aif;*.m4a;*.aac;*.opus;*.webm;"
                                             "*.WAV;*.MP3;*.OGG;*.FLAC;*.AIFF;*.AIF;*.M4A;*.AAC;*.OPUS;*.WEBM");
    SafePointer<LaukiEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                          [safe] (const FileChooser& fc)
                          {
                              if (safe != nullptr && ! fc.getResults().isEmpty()) safe->proc.model.importAudioFiles (fc.getResults());
                          });
}

void LaukiEditor::chooseImage()
{
    chooser = std::make_unique<FileChooser> ("Load Image", File::getSpecialLocation (File::userPicturesDirectory), ixi::BackImage::kPatterns);
    SafePointer<LaukiEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [safe] (const FileChooser& fc)
    {
        if (safe != nullptr && fc.getResult() != File()) safe->proc.model.loadFieldImage (fc.getResult());
    });
}

void LaukiEditor::saveSession()
{
    // the common SessionStore dialogs (ixi-juce-guide §5): same names, filters and texts in every app
    auto& m = proc.model;
    SafePointer<LaukiEditor> safe (this);
    m.sessionStore.saveWithDialog (chooser, sessionDir, m.sessionSampleName(), [safe] (const String& msg)
    {
        if (safe == nullptr) return;
        safe->proc.model.notifySessions();
        safe->proc.model.notifyToast (msg, safe->proc.model.sessionStore.messageIsError);
    });
}

void LaukiEditor::loadSession()
{
    SafePointer<LaukiEditor> safe (this);
    proc.model.sessionStore.importWithDialog (chooser, sessionDir, [safe] (int index, const String& msg)
    {
        if (safe == nullptr) return;
        auto& m = safe->proc.model;
        const bool isError = m.sessionStore.messageIsError;   // before applySession changes it
        if (index >= 0) m.applySession (index);   // the first imported one is applied (its own toast says what it loaded)
        m.notifySessions();
        if (index < 0 || ! msg.startsWith ("Imported 1 session.") || isError) m.notifyToast (msg, isError);
    });
}
