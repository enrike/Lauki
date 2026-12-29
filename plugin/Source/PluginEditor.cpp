#include "PluginEditor.h"
#include "ui/HeldKeys.h"
#include "ixi/standalone/FullScreen.h"

#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
#endif

using namespace juce;
using namespace lauki;

// for isKeyReallyDown: X keysyms on Linux (JUCE's codes for these keys are its own there)
#if JUCE_LINUX || JUCE_BSD
static constexpr int escapeSym = 0xff1b, f11Sym = 0xffc8;
#else
static const int escapeSym = KeyPress::escapeKey, f11Sym = KeyPress::F11Key;
#endif

// ---------------------------------------------------------------- help
static const char* HELP_TEXT = R"(THE IDEA
Lauki is a sampler laid out on a 2D surface. Each square is a pad that plays a sample: its position sets how it sounds. Left <-> right = stereo pan (-1 to +1), bottom <-> top = pitch (from the minimum to the maximum of the Pitch Range, +/-12 semitones by default; the label in the centre shows the pitch there). The arena starts filled with pads, and the first time all of them have a sound that comes with Lauki: click one to hear it.

GET STARTED
- Click Load Sample(s) or drop audio files onto the window. One file is assigned to the selected pad(s) and plays at once, and the next pad you click takes it too (also if it was sounding: it goes on with the new one); several files are assigned in order to the pads that have no sample yet, or still have the sound that comes with Lauki. Files longer than 30 minutes are not loaded.
- Click a pad to play it. A pad without a sample takes the last sample you chose or loaded.
- To give a pad another sample, select it and choose one in the Sample menu of the right panel (with several pads selected, all of them take it: the ones playing go on with the new sound, the stopped ones stay stopped).
- Under the Sample menu: Load Sample(s); delete (click twice) removes the sample shown in the menu from the library, and the pads that use it stop and become empty; delete all (click twice) empties the library.

PLAYING
- GATE, LOOP and REVERSE say how a press plays the pad, as the three buttons of the Boss SP-303:
- LOOP on (the default): a click starts the loop and another click stops it (also in the silence of its Gap). LOOP off: the region plays once, and a click while it sounds cuts it and starts it again.
- GATE on: the pad sounds only while you press it, and stops when you let go or leave it (with LOOP it repeats meanwhile). These pads are round. GATE off: letting go does nothing.
- REVERSE on: the same, played backwards.
- A pad has one sound at a time. While it sounds, a red playhead crosses it (from right to left in reverse) and it fills with colour, which depends on where the pad is; a looping pad has a green border too.
- Gap adds silence after each repetition of a loop (0: none). The pad grows to the right, and the playhead crosses that piece too: pads with different gaps make rhythms that shift against each other.
- Detune (up to +/- 100 cents) makes the pitch dance around the pad's place: a new random detune every time the pad starts and at every repetition of its loop. The pad does not move. With the Scale and Harmonic grids it stays around the note that sounds. It goes well with Gap.
- Drag across pads to play them in a sweep. It only starts sounds: a loop that is on stays on. A pad with GATE sounds while the pointer is on it.
- Up to 64 pads sound at the same time: the next one stops the oldest.
- The sound that comes with Lauki is a sample like any other: load yours over it, or delete it, and it does not come back.
- Stop (the button in the top bar, or Space) silences everything and remembers the loops that were on; Play goes on with them, each from where it was. A click on a pad always sounds, also after Stop. Esc never stops the sound.
- MIDI: note 36 plays pad 1, 37 pad 2... (like a click; a pad with GATE sounds until the note ends); CC 120/123 stops everything.

PAD MENU (RIGHT-CLICK) AND COPYING SOUNDS
- Right-click a pad (Ctrl + click on a Mac) for its menu; it acts on all the selected pads when the pad is one of them. The sound: mute / unmute, reverse sound, import sound... (a file for these pads), sound (pick one from the library), gate, loop. Then start / stop the pad (in any mode; with GATE, only stop), lock pan, lock pitch, clone (the copies appear next to the originals) and delete. Last, stop / play, the same as the button in the top bar.
- Right-click empty space for new pad here.
- Copy a pad's sound to another: drag from it with the right button (Ctrl + drag on a Mac) and let go over the other pad. The sample, its region and reverse are copied. With Shift, all of it: also the volume, gate, loop, gap and detune. The other pad keeps its place, its mute and its locks. A label next to the pointer says copy sound or copy all; from a pad without a sample it is always copy all. Let go over a selected pad and every selected pad gets it; let go anywhere else (or press Esc) and nothing happens.
- Drop audio files from the file manager on a pad: that pad gets the first file (or all the selected pads, when it is one of them); every file goes to the library.

MOVING PADS
- Ctrl + drag (Cmd on a Mac) moves a pad, or all the selected pads when it is one of them; it makes no sound. Dragging with the middle mouse button does the same. Esc while dragging puts them back.
- While dragging, guide lines and a label show the exact pitch and pan. Moving a looping pad changes its sound live.
- Lock a pad so it can't be moved by accident: its PAN, its PITCH or both. With one of them the pad still moves along the other, also with Scramble and Reset Positions (for example, new pans with the same notes). Scramble shuffles the selected pads inside the area they cover (or all pads across the arena if none are selected); Reset Positions puts the selected pads (or all of them if none are selected) back on the initial grid of rows and columns. Locked pads stay put.

SELECTING
- Click selects a pad and plays it. Shift / Ctrl / Cmd + click adds or removes pads without sound; drag on empty space to box-select (with those keys it adds to the selection).
- Selected pads have a blue frame around them. The PADS card in the right panel acts on the selected pads, or on ALL PADS when none is selected; its badge says PAD #N, 3 PADS or ALL PADS (amber when it is every pad, so you see it before touching anything). With several pads Vol. moves them all keeping their differences (the slider shows the loudest; double-click: all back to the default), a switch that differs between them lights neither side and a click sets them all, and Sample assigns the sound to all. Before the title, the colour of the selected pad (or of the two or three selected). Region needs a selected pad. PAD CONTROL has the same badge: Kill Pad deletes the selected pads at once, or, with none selected, all of them after a second click (Sure?); two quick clicks never delete all. Load Sample(s) and recording into a pad keep going to the pad you click next. Ctrl / Cmd + drag on a selected pad moves them all. Esc clears the selection.
- Del or Backspace removes the selected pads (never all of them when none is selected).

PAD PANEL
- Region: the part of the sample the pad plays. Drag the dark handles to set Start and End, drag the blue band to move it, and press Full or double-click to reset.
- Vol. (-60 to +6 dB), GATE | LOOP | REVERSE (with several pads, a short line under a name: on in some of them), Gap (0 to 4 s of silence after each repetition, for loops; double-click: off), Detune (random, in cents; double-click: off), Mute (silent, the volume is kept; a muted pad has a grey border) and Lock (PAN, PITCH or both).

THE CARDS OF THE PANEL
- Drag the small bar at the top of a card to move it: a blue line shows where it will go (Esc cancels). Put them in the order you like; the sessions do not change it.
- Every card opens and closes: click its title line (the triangle), or double-click the small bar. Closed, PAD keeps its number, colour, state and sample, PAD CONTROL which pads it acts on, SAMPLING its meter and state, SESSIONS the name of the session and SETTINGS the scale or grid. The first time SAMPLING and SESSIONS are closed; then all stay as you leave them. R samples with the card open or closed.
- The mouse wheel scrolls the panel and never changes a value.

SAMPLING
- Records a sound into the library, ready to put on pads. Source: Input 1, Input 2, Input 1+2 (stereo), Lauki output (what Lauki is playing, after the master Vol) or Input + Lauki output. Inputs 1 and 2 make mono samples, the rest stereo.
- Gain (-24 to +24 dB, one value per source; double-click resets it) sets the level of the source before the meter and Start at, so what you see is what is recorded. Lauki output starts at +1.4 dB: a pad at its default volume plays a sample 1.4 dB lower, so sampling the output again and again keeps the same level. The inputs start at 0 dB.
- The inputs are the ones chosen in Options > Audio/MIDI Settings. In a plugin, the host has to give Lauki an audio input (not every host does it for an instrument); Lauki output can always be recorded. The input is never heard through Lauki.
- The meter next to the title shows the source's level. Start at (off when all the way left) makes Sample wait until the sound reaches that level (the amber mark on the meter), so the sample starts with the sound; a few milliseconds before it are kept.
- Sample (or R) starts, and again stops. Each recording is saved at once as Music/Lauki/recordings/rec-001.wav, rec-002.wav... (32-bit float, so nothing clips) and added to the samples: sessions and the DAW find it like any other file. Recordings stop by themselves after 1 minute, or if the sample rate changes.
- Into selected pad off: the recording goes to the next pad you click. On: it goes straight to the selected pad(s) (one pad starts playing it; with several, the ones playing go on with the new sound), and also to the next pad clicked.

SESSIONS, SETTINGS, TOP BAR
- Session: Save writes everything to a .json file (named lauki-<sample>-<date>.json, compatible with the web version): settings, every pad and the list of samples in the library. The audio itself is not copied: when a session is loaded its samples are found by their file path or, if they moved, next to the .json file; missing ones are listed and link automatically once you import them. The sound that comes with Lauki needs no file. Sessions of older versions open too: Momentary is now GATE, Retrigger is gone (a pad always cuts its own sound) and Detune stays within 100 cents. Samples already loaded are not loaded again, so switching sessions is instant.
- Saved and imported sessions go to the menu next to them (it is kept when you close Lauki). Pick one to load it; pick the current one again to go back to how it was saved. Import (or dropping .json files) accepts several files: only the ones you select are added and the first one is loaded. Sessions of other apps (e.g. Slicer) are refused.
- Four presets come inside Lauki, first in the menu: 1 Calm (a few slow loops with silences between them), 2 Rhythm (short regions looping as pulses), 3 Melody (one-shot notes of the major pentatonic, low to high from left to right) and 4 Extreme (the widest pitch range, tiny grains, reversed and detuned loops; two pads sound only while held). They carry no samples: each pad keeps the sound it has, and a pad without one takes the last sample you chose; with nothing loaded, load a sample to hear them. The menu is sorted by name.
- The x next to the menu removes the selected session from it (the .json file is not deleted). Nothing is selected until you pick a session.
- new session (click twice) starts again with empty pads and default settings; the loaded samples and the session menu are kept (use delete all under the Sample menu to empty the library). A new pad takes the last selected sample, whole, with default settings.
- reset to default (click twice; the last row of SETTINGS) takes Lauki back to how it is the first time: the parameters and the settings by default, and the field full of pads in rows and columns. The pads that were missing come back, and those without a sound take the last sample you chose; The cards of the panel go back to their order. Samples, pad sounds and sessions are kept.
- Standalone app: Options only has the audio and MIDI settings; use Session to save and load.
- The plugin state saved by your DAW includes the pads and the paths of the samples, which are reloaded automatically.
- Pitch Range sets the pitch at the bottom and top edges (-36 to +36 st; drag between the two thumbs to move it whole; double-click to reset to +/-12). Grid sets what a dragged pad sticks to (pitch only, never pan): Off = free, Cents = the tick marks on the left, Scale = the notes of the chosen scale, Harmonic = the harmonic series (h1, h2, h3...) of the lowest pitch of the range. With Scale and Harmonic every pad also plays on the grid, wherever it is (the scale's root is each sample's own pitch, 0 st). Background changes the arena colour and Guides (G) shows or hides the grid, the ruler and the axis labels.
- Image puts a picture of yours (PNG or JPG) behind the field: a score, a graphic score, a map or a photo to play over. Load Image chooses it, or drop the file on the window; the x removes it. It is only seen: it never changes the sound, and G does not hide it. Amount is how much of it is seen over the background colour (double-click: 35 %). Fit: Stretch shows the whole image, and each pad stays on the same point of it when the window changes size; Crop fills the field and keeps its proportions. Sessions link the image, like the samples: keep the file, or put it next to the .json.
- Limiter (on at first): when many pads sound at once and the output goes over 0 dB, it turns the volume down for a moment instead of distorting. Under 0 dB the sound is the same. While it works, an amber label next to its name says how much it takes off: lower Vol, or the volume of the pads, and it goes. The sound comes out 3 ms late, on or off.
- Loop crossfade smooths the jump at the loop point (5 ms); the loop keeps its exact length. Pad animation off saves CPU on slow computers: no playhead and no colour while a pad sounds (looping pads keep their green border).
- Top bar: the ixi logo opens www.ixi-audio.net; Play / Stop; activity badge; L/R meters in dBFS with peak values (red above 0 dB, click to reset); master Vol; Rec WAV records the master output (24-bit stereo) to Music/Lauki until you press Stop Rec (if no audio arrived, nothing is saved). The panel button hides or shows the panel. The full screen button (V or F11) leaves only the arena, for playing live or projecting; Esc, V or F11 bring the bar and the panel back, and an Exit Full Screen button appears when the pointer is near the top. In a plugin the arena fills the plugin window.

SHORTCUTS
Space ................ Play / Stop
Ctrl (Cmd) + drag .... Move the pad, or all the selected ones
Del / Backspace ...... Kill selected pad(s)
Esc .................. Cancels a drag, closes this help, leaves a text box or full screen, or clears the selection. It never stops the sound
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
    auto& c = inspector.content;
    c.onToggleGuides = [this] { toggleGuides(); };
    c.onLoadSamples = [this] { chooseSamples(); };
    c.onLoadImage = [this] { chooseImage(); };
    c.onSaveSession = [this] { saveSession(); };
    c.onLoadSession = [this] { loadSession(); };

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
    ixi::ui::wheelOnlyScrolls (*this);   // over a slider the wheel scrolls the panel (guide §3)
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
    inspector.content.cards.cancelDrag();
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
    releaseKeys();   // a missed key-up (focus change...) must not leave a key "held"
    // an Esc that closed a menu or a dialog did not come here; still held, its repeats would, as a new press
    if (escDown || ! isKeyReallyDown (escapeSym)) escTicks = 0;
    else if (++escTicks >= 2) escDown = true;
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
    const float lim = proc.apvts.getRawParameterValue ("limiter")->load();
    const float grid = proc.apvts.getRawParameterValue ("pitchGrid")->load();
    const float scale = proc.apvts.getRawParameterValue ("scale")->load();
    if (pmin != lastPitchMin || pmax != lastPitchMax || xf != lastXfade || lim != lastLimiter || grid != lastGrid || scale != lastScale)
    {
        lastPitchMin = pmin; lastPitchMax = pmax; lastXfade = xf; lastLimiter = lim; lastGrid = grid; lastScale = scale;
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
        // guide §3 "Esc never stops the sound": each press does one thing, the first that applies
        if (escDown) return true;                // held down: it does not go on to the next one
        escDown = true;
        if (arena.cancelDrag() || inspector.content.cards.cancelDrag()) return true;
        if (Desktop::getInstance().getMainMouseSource().isDragging()) return true;   // a slider in use: the pads it acts on stay
        if (help.isVisible()) { help.setVisible (false); return true; }
        const bool inTextBox = dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr;
        grabKeyboardFocus();   // out of a menu or a text box; with no focus at all the keys would not get here (guide §10)
        if (inTextBox) return true;
        if (fullScreen) { setFullScreenMode (false); return true; }
        model.setSelection ({}, model.selectedPadId);   // as a click on empty space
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
    // V / F11 held: the key repeats; only the first press toggles (fullKey, cleared in releaseKeys)
    auto toggleFull = [this] (int sym) { if (fullKey != sym) { fullKey = sym; setFullScreenMode (! fullScreen); } };
    if (k.getKeyCode() == KeyPress::F11Key) { toggleFull (f11Sym); return true; }
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;
    if (ch == 'v' || ch == 'V') { toggleFull ('v'); return true; }
    if (ch == 'h' || ch == 'H' || ch == '?') { help.setVisible (true); help.toFront (false); return true; }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { model.deleteSelectedPads(); return true; }
    if (ch == 'g' || ch == 'G') { toggleGuides(); return true; }
    if (ch == 'r' || ch == 'R')
    {
        if (! recDown) { recDown = true; model.toggleRecorder(); }   // held, it repeats: it counts once
        return true;
    }
    if (k.getKeyCode() == KeyPress::spaceKey)
    {
        if (! spaceDown) { spaceDown = true; model.togglePlay(); topBar.tick(); }   // auto-repeat does not toggle again
        return true;
    }
    return false;
}

bool LaukiEditor::keyStateChanged (bool)
{
    releaseKeys();
    return false;
}

void LaukiEditor::releaseKeys()
{
    if (fullKey != 0 && ! isKeyReallyDown (fullKey)) fullKey = 0;
    if (spaceDown && ! isKeyReallyDown (' ')) spaceDown = false;
    if (recDown && ! isKeyReallyDown ('r')) recDown = false;
    if (escDown && ! isKeyReallyDown (escapeSym)) escDown = false;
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
