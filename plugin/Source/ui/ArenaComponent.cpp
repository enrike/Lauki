#include "ArenaComponent.h"

namespace lauki
{

#if JUCE_MAC
static const char* const moveKeyName = "Cmd";
#else
static const char* const moveKeyName = "Ctrl";
#endif
using namespace juce;

static constexpr double FLASH_MS = 140, RING_MS = 420;
static const float half = FIXED_PAD_SIZE / 2.0f;

// ---------------------------------------------------------------- colour from position (== getPadColorFromPosition)
static Colour hslToColour (float h, float s, float l)
{
    auto k = [h] (float n) { return std::fmod (n + h / 30.0f, 12.0f); };
    const float a = s * std::min (l, 1 - l);
    auto f = [&] (float n) { return l - a * std::max (-1.0f, std::min ({ k (n) - 3, 9 - k (n), 1.0f })); };
    return Colour ((uint8) roundToInt (f (0) * 255), (uint8) roundToInt (f (8) * 255), (uint8) roundToInt (f (4) * 255));
}

Colour padColourFromPosition (float x, float y)
{
    static const float hues[] = { 0, 30, 60, 90, 120, 180, 240, 300, 360 };
    const float deg = std::atan2 (-y, x) * 180.0f / MathConstants<float>::pi;
    const float t = std::fmod (deg + 135.0f + 360.0f, 360.0f);
    const int idx = std::min (7, (int) std::floor (t / 45.0f));
    const float f = (t - idx * 45.0f) / 45.0f;
    const float hue = hues[idx] + (hues[idx + 1] - hues[idx]) * f;
    const float r = std::min (1.0f, std::hypot (x, y) / MathConstants<float>::sqrt2);
    return hslToColour (hue, 0.5f + 0.45f * r, 0.7f);
}

// ---------------------------------------------------------------- Arena
ArenaComponent::ArenaComponent (Model& m) : model (m)
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    addChildComponent (toastComp);
    toastComp.relayout = [this] { toastComp.placeIn (getLocalBounds()); };
    model.addListener (this);
}

ArenaComponent::~ArenaComponent() { releaseHeld(); model.removeListener (this); }

void ArenaComponent::showToast (const String& s, bool isError) { toastComp.show (s, isError); toastComp.toFront (false); }

ArenaComponent::Bounds ArenaComponent::bounds() const
{
    Bounds b;
    b.w = (float) getWidth(); b.h = (float) getHeight();
    b.left = half; b.right = std::max (b.left, b.w - half);
    b.top = half; b.bottom = std::max (b.top, b.h - half);
    b.cx = (b.left + b.right) / 2; b.cy = (b.top + b.bottom) / 2;
    b.halfW = std::max (1.0f, (b.right - b.left) / 2); b.halfH = std::max (1.0f, (b.bottom - b.top) / 2);
    return b;
}

Point<float> ArenaComponent::normToPixel (float nx, float ny) const
{
    const auto b = bounds();
    return { jlimit (b.left, b.right, b.cx + nx * b.halfW), jlimit (b.top, b.bottom, b.cy - ny * b.halfH) };
}

int ArenaComponent::pitchStepCents() const
{
    const float span = std::max (1.0f, model.pitchMax() - model.pitchMin());
    const float pxPerSt = (bounds().bottom - bounds().top) / span;
    return pxPerSt / 10 >= 2 ? 10 : 50;
}

Point<float> ArenaComponent::pixelToNorm (float px, float py) const
{
    const auto b = bounds();
    const float nx = jlimit (-1.0f, 1.0f, (jlimit (b.left, b.right, px) - b.cx) / b.halfW);
    float ny = jlimit (-1.0f, 1.0f, -(jlimit (b.top, b.bottom, py) - b.cy) / b.halfH);
    ny = model.snapNormY (ny, pitchStepCents());   // pitch grid: only the vertical axis, never pan
    return { nx, ny };
}

// The silence between the repetitions of a loop: a piece on the right of the pad, as high as it, so that the pad
// becomes a rectangle; longer with the gap (square root, so that short gaps can be seen too)
static float gapWidth (const Pad& p)
{
    return p.loop && p.loopGap > 0 ? 3.0f + 21.0f * std::sqrt (p.loopGap / (float) LOOP_GAP_MAX_S) : 0.0f;
}

Rectangle<int> ArenaComponent::padRect (const Pad& p, float grow) const
{
    const auto c = normToPixel (p.x, p.y);
    auto r = Rectangle<float> (FIXED_PAD_SIZE + grow * 2, FIXED_PAD_SIZE + grow * 2).withCentre (c);
    r.setRight (std::max (r.getRight(), c.x + FIXED_PAD_SIZE * 0.5f + gapWidth (p) + grow));
    return r.getSmallestIntegerContainer().expanded (1);
}

Pad* ArenaComponent::padAt (Point<float> pt)
{
    // the selected pad is drawn on top: search it first
    for (int pass = 0; pass < 2; ++pass)
        for (int i = (int) model.pads.size() - 1; i >= 0; --i)
        {
            auto& p = model.pads[(size_t) i];
            const bool sel = model.selectedIds.count (p.id) || p.id == model.selectedPadId;
            if (pass == 0 && ! sel) continue;
            const auto c = normToPixel (p.x, p.y);
            if (std::abs (pt.x - c.x) <= half && std::abs (pt.y - c.y) <= half) return &p;
        }
    // then the piece of the gap, which may lie over the next pad
    for (int i = (int) model.pads.size() - 1; i >= 0; --i)
    {
        auto& p = model.pads[(size_t) i];
        const auto d = pt - normToPixel (p.x, p.y);
        if (d.x > half && d.x <= half + gapWidth (p) && std::abs (d.y) <= half) return &p;
    }
    return nullptr;
}

void ArenaComponent::resized()
{
    gridImage = {};
    lastRects.clear();
    if (toastComp.relayout) toastComp.relayout();
}

// ---------------------------------------------------------------- grid (cached in an image: == the pitchCentsLayer canvas)
void ArenaComponent::buildGrid()
{
    const int w = getWidth(), h = getHeight();
    const float scale = (float) Component::getApproximateScaleFactorForComponent (this);
    gridImage = Image (Image::RGB, std::max (1, roundToInt (w * scale)), std::max (1, roundToInt (h * scale)), true);
    gridPitchMin = model.pitchMin(); gridPitchMax = model.pitchMax();
    gridMode = model.pitchGrid(); gridScale = model.scaleIndex();
    gridBg = model.background; gridGuides = model.guidesVisible;

    Graphics g (gridImage);
    g.addTransform (AffineTransform::scale (scale));
    g.fillAll (model.background);
    const auto& im = model.fieldImage;
    ixi::BackImage::draw (g, getLocalBounds().toFloat(), im.image, im.amount, im.crop, scaledImage);
    if (! im.image.isValid()) scaledImage = {};   // removed: do not keep its memory
    if (! model.guidesVisible) return;
    // the guides are slate on a light field, and white on a dark one (its colour and the image together)
    const bool dark = model.isFieldDark();
    auto ink = [dark] (Colour c) { return dark ? Colours::white.withAlpha (jmin (1.0f, c.getFloatAlpha() * (1.05f - 0.6f * c.getPerceivedBrightness()))) : c; };

    const auto b = bounds();
    const float span = gridPitchMax - gridPitchMin;
    const float pxPerSt = (b.bottom - b.top) / span;
    auto yOfCents = [&] (float cents) { return b.cy - (((cents / 100.0f - gridPitchMin) / span) * 2 - 1) * b.halfH; };
    const int minC = roundToInt (gridPitchMin * 100), maxC = roundToInt (gridPitchMax * 100);
    const int tick = pitchStepCents();
    const float labelMarginPx = 22.0f;   // top and bottom bands where a number does not fit
    const int labelStep = pitchLabelStepCents (gridPitchMin, gridPitchMax, labelMarginPx / pxPerSt);
    const bool gridOwnLines = gridMode == PitchGrid::Scale || gridMode == PitchGrid::Harmonic;

    // dashed line on every semitone
    const float dashes[] = { 3.0f, 3.0f };
    for (int k = (int) std::ceil (minC / 100.0) * 100; k <= maxC; k += 100)
    {
        const float y = std::round (yOfCents ((float) k)) + 0.5f;
        if (y < 0 || y >= h) continue;
        g.setColour (ink (Colour (0xff94a3b8).withAlpha (k == 0 ? 0.55f : 0.30f)));
        g.drawDashedLine (Line<float> (0, y, (float) w, y), dashes, 2, 1.0f);
    }
    // ticks on the left (cents, half semitones, semitones)
    for (int k = (int) std::ceil ((double) minC / tick) * tick; k <= maxC; k += tick)
    {
        const float y = std::round (yOfCents ((float) k));
        const bool semi = k % 100 == 0, halfT = k % 50 == 0;
        const float tw = semi ? 11.0f : halfT ? 7.0f : 4.0f, th = semi ? 1.5f : 1.0f;
        g.setColour (ink (semi ? Pal::faint : Colour (0xffcbd5e1)));
        g.fillRect (0.0f, y - th / 2, tw, th);
    }
    // Scale / Harmonic grids: solid lines where pads land and sound (root / octaves stronger)
    auto gridLine = [&] (double st, bool strong)
    {
        const float y = std::round (yOfCents ((float) (st * 100.0)));
        if (y < 0 || y >= h) return -1.0f;
        g.setColour (ink (Colour (0xff475569).withAlpha (strong ? 0.70f : 0.38f)));
        g.fillRect (0.0f, y, (float) w, 1.0f);
        return y;
    };
    if (gridMode == PitchGrid::Scale)
    {
        // the notes may lie between semitones (Pelog)
        forEachScaleNote (gridScale, gridPitchMin, gridPitchMax, [&] (double st, bool isRoot) { gridLine (st, isRoot); });
    }
    else if (gridMode == PitchGrid::Harmonic)
    {
        g.setFont (monoFont (9.0f, true));
        float lastLabel = 1e9f;
        for (int k = 1, n = harmonicCount (gridPitchMin, gridPitchMax); k <= n; ++k)
        {
            const bool octave = (k & (k - 1)) == 0;                    // 1, 2, 4, 8...
            const float y = gridLine (harmonicSemitones (gridPitchMin, k), octave);
            if (y < 34 || y > h - 34 || std::abs (y - h / 2.0f) < 16 || lastLabel - y < 12) continue;
            lastLabel = y;
            g.setColour (ink (Pal::muted));
            g.drawText ("h" + String (k), Rectangle<float> ((float) w - 52, y - 13, 40, 12), Justification::bottomRight);
        }
    }

    // numbered references: at least 3 in any range. Off / Cents: on a full line (the semitone lines are already
    // there; a half / tenth of a semitone gets its own). Scale / Harmonic: a short tick, their lines are their notes.
    g.setFont (monoFont (10.0f, true));
    for (int k = (int) std::ceil ((double) minC / labelStep) * labelStep; k <= maxC; k += labelStep)
    {
        const float y = std::round (yOfCents ((float) k));
        if (y < labelMarginPx || y > h - labelMarginPx) continue;
        if (k % 100 != 0)
        {
            if (gridOwnLines) { g.setColour (ink (Pal::faint)); g.fillRect (0.0f, y - 0.75f, 11.0f, 1.5f); }
            else { g.setColour (ink (Colour (0xff94a3b8).withAlpha (0.30f))); g.drawDashedLine (Line<float> (0, y + 0.5f, (float) w, y + 0.5f), dashes, 2, 1.0f); }
        }
        g.setColour (ink (Pal::muted));
        const String num = k % 100 == 0 ? String (k / 100) : String (k / 100.0, 1);
        g.drawText ((k > 0 ? "+" : "") + num, Rectangle<float> (16, y - 7, 48, 14), Justification::centredLeft);
    }
    if (gridPitchMin < 0 && gridPitchMax > 0)
    {
        const float zn = ((0 - gridPitchMin) / span) * 2 - 1;
        const float y0 = std::round (b.cy - zn * b.halfH);
        if (std::abs (zn) > 0.02f && y0 >= 22 && y0 <= h - 22)
        {
            g.setFont (monoFont (9.0f, true));
            g.drawText ("0 st", Rectangle<float> (76, y0 - 7, 40, 14), Justification::centredLeft);
        }
    }
    g.setColour (ink (Pal::faint));
    g.setFont (monoFont (9.0f, true));
    g.drawText ("st", 8, 6, 20, 12, Justification::topLeft);

    // pan ticks top/bottom and centre cross
    const Colour guide = ink (Colour (0xff94a3b8).withAlpha (0.55f));
    g.setColour (guide);
    g.fillRect ((float) w / 2 - 1, 0.0f, 2.0f, 10.0f);
    g.fillRect ((float) w / 2 - 1, (float) h - 10, 2.0f, 10.0f);
    g.fillRect ((float) w / 2 - 11, (float) h / 2 - 1, 22.0f, 2.0f);
    g.fillRect ((float) w / 2 - 1, (float) h / 2 - 11, 2.0f, 22.0f);

    // axis labels
    auto fmtSt = [] (float st) { const int s = roundToInt (st); return (s > 0 ? "+" : "") + String (s) + " st (" + (s > 0 ? "+" : "") + String (s * 100) + " ct)"; };
    auto axis = [&] (const String& t, Rectangle<float> anchor, Justification j)
    {
        g.setFont (monoFont (11.0f));
        const float tw = GlyphArrangement::getStringWidth (g.getCurrentFont(), t) + 16, th = 19;
        Rectangle<float> r (tw, th);
        if (j == Justification::centredTop) r.setCentre (anchor.getCentreX(), anchor.getY() + th / 2);
        else if (j == Justification::centredBottom) r.setCentre (anchor.getCentreX(), anchor.getBottom() - th / 2);
        else if (j == Justification::centredLeft) r.setCentre (anchor.getX() + tw / 2, anchor.getCentreY());
        else r.setCentre (anchor.getRight() - tw / 2, anchor.getCentreY());
        g.setColour (Colours::white.withAlpha (0.9f)); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (Colour (0xffcbd5e1)); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        g.setColour (Colour (0xff475569)); g.drawText (t, r, Justification::centred);
    };
    auto area = Rectangle<float> (0, 0, (float) w, (float) h);
    axis ("+ PITCH (" + fmtSt (gridPitchMax) + ")", area.reduced (12), Justification::centredTop);
    axis ("- PITCH (" + fmtSt (gridPitchMin) + ")", area.reduced (12), Justification::centredBottom);
    axis ("L (-1.0)", area.withTrimmedLeft (64), Justification::centredLeft);
    axis ("R (+1.0)", area.reduced (12), Justification::centredRight);
    const float mid = std::round ((gridPitchMin + (gridPitchMax - gridPitchMin) * 0.5f) * 100) / 100;
    g.setColour (ink (Pal::faint));
    g.setFont (monoFont (10.0f));
    g.drawText ((mid > 0 ? "+" : "") + String (mid, mid == std::round (mid) ? 0 : 2) + " st",
                Rectangle<float> ((float) w / 2 + 10, (float) h / 2 + 6, 80, 14), Justification::topLeft);
}

// ---------------------------------------------------------------- drawing
void ArenaComponent::paint (Graphics& g)
{
    if (gridImage.isNull() || gridPitchMin != model.pitchMin() || gridPitchMax != model.pitchMax()
        || gridMode != model.pitchGrid() || gridScale != model.scaleIndex()
        || gridBg != model.background || gridGuides != model.guidesVisible)
        buildGrid();
    g.drawImage (gridImage, getLocalBounds().toFloat());

    const double now = Time::getMillisecondCounterHiRes();
    const auto clip = g.getClipBounds();
    std::vector<const Pad*> top;
    for (const auto& p : model.pads)
    {
        // remember where every pad is on screen, so that moving it later also clears its old place
        lastRects[p.id] = padRect (p, 12.0f);
        const bool selected = model.selectedIds.count (p.id) || p.id == model.selectedPadId;
        if (! clip.intersects (padRect (p, flashes.count (p.id) ? 12.0f : (selected ? 4.0f : 0.0f)))) continue;
        if (selected) { top.push_back (&p); continue; }
        paintPad (g, p, now);
    }
    for (auto* p : top) paintPad (g, *p, now);

    // drag guides and tooltip
    if (draggingId >= 0)
        if (auto* p = model.getPad (draggingId))
        {
            const auto c = normToPixel (p->x, p->y);
            const float dashes[] = { 4.0f, 3.0f };
            g.setColour (Pal::faint);
            g.drawDashedLine (Line<float> (c.x, 0, c.x, (float) getHeight()), dashes, 2, 1.0f);
            g.drawDashedLine (Line<float> (0, c.y, (float) getWidth(), c.y), dashes, 2, 1.0f);
            const String tp = formatPitch (std::round (model.soundingSemitonesOf (*p) * 100) / 100), tn = formatPan (std::round (p->x * 100) / 100);
            g.setFont (monoFont (11.0f));
            const auto& f = g.getCurrentFont();
            const String parts[] = { "Pitch: ", tp, "  |  Pan: ", tn };
            const Colour cols[] = { Colours::white, Colour (0xfffcd34d), Colours::white, Colour (0xff7dd3fc) };
            float widths[4], tw = 20;
            for (int i = 0; i < 4; ++i) { widths[i] = GlyphArrangement::getStringWidth (f, parts[i]) + 1; tw += widths[i]; }
            Rectangle<float> r (std::min ((float) getWidth() - tw - 4, mousePos.x + 16), std::max (4.0f, mousePos.y - 38), tw, 22);
            g.setColour (Pal::darker); g.fillRoundedRectangle (r, 6.0f);
            g.setColour (Pal::text2); g.drawRoundedRectangle (r, 6.0f, 1.0f);
            auto tr = r.reduced (10, 0);
            for (int i = 0; i < 4; ++i)
            {
                g.setColour (cols[i]);
                g.drawText (parts[i], tr.removeFromLeft (widths[i]), Justification::centredLeft, false);
            }
        }

    // right-button drag: dotted blue line from the pad to the pointer, the pads that will get the sound ringed
    if (soundDragging)
        if (auto* src = model.getPad (soundSrc))
        {
            paintTargetRings (g, soundDropTargets);
            const auto c = normToPixel (src->x, src->y);
            const auto d = mousePos - c;
            const float m = std::max (std::abs (d.x), std::abs (d.y));
            if (m > FIXED_PAD_SIZE * 0.5f)
            {
                const auto start = c + d * (FIXED_PAD_SIZE * 0.5f / m);
                const float dashes[] = { 2.0f, 3.0f };
                g.setColour (Colour (0xff2563eb));
                g.drawDashedLine ({ start, mousePos }, dashes, 2, 1.5f);
            }
            // what the release will do, next to the pointer
            g.setFont (uiFont (11.0f));
            const float w = ixi::ui::textWidth (g.getCurrentFont(), soundLabel()) + 14.0f, h = 20.0f;
            const float x = mousePos.x + 16.0f + w <= (float) getWidth() ? mousePos.x + 16.0f : mousePos.x - 10.0f - w;
            const Rectangle<float> pill (x, jlimit (0.0f, jmax (0.0f, (float) getHeight() - h), mousePos.y + 14.0f), w, h);
            g.setColour (Pal::darker.withAlpha (0.9f));
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (Colours::white);
            g.drawText (soundLabel(), pill, Justification::centred, false);
        }
    // audio files dragged over a pad: the pads that will get the first file, and a label instead of the overlay
    if (! fileDropTargets.empty())
    {
        paintTargetRings (g, fileDropTargets);
        g.setFont (uiFont (12.0f));
        const float tw = GlyphArrangement::getStringWidth (g.getCurrentFont(), fileDropLabel) + 24;
        const Rectangle<float> lr ((getWidth() - tw) / 2, 10, tw, 26);
        g.setColour (Pal::darker.withAlpha (0.92f)); g.fillRoundedRectangle (lr, 6.0f);
        g.setColour (Colours::white); g.drawText (fileDropLabel, lr, Justification::centred, false);
    }

    if (marquee)
    {
        const auto r = Rectangle<float> (marqueeStart, marqueeEnd);
        g.setColour (Pal::blueLt.withAlpha (0.15f)); g.fillRect (r);
        g.setColour (Pal::blue); g.drawRect (r, 1.0f);
    }
}

void ArenaComponent::paintPad (Graphics& g, const Pad& p, double now)
{
    const bool sel = model.selectedIds.count (p.id) > 0;   // as the panel: with none selected it acts on all, and no pad has the frame
    const bool looping = model.isPadLooping (p.id);
    auto r = Rectangle<float> ((float) FIXED_PAD_SIZE, (float) FIXED_PAD_SIZE).withCentre (normToPixel (p.x, p.y));
    const Colour target = padColourFromPosition (p.x, p.y);

    double flashAge = -1;
    if (auto it = flashes.find (p.id); it != flashes.end()) flashAge = now - it->second;
    const bool pulsing = flashAge >= 0 && flashAge < FLASH_MS;

    // where the playhead is, in any mode: in the region, or in the silence after it (white and with no colour then)
    const float gapPhase = model.padAnimation ? model.getLoopGapPhase (p.id) : -1.0f;
    const float phase = ! model.padAnimation || gapPhase >= 0 ? -1.0f : looping ? model.getLoopPhase (p.id) : model.getShotPhase (p.id);
    Colour fill = phase >= 0 ? Colours::white.interpolatedWith (target, std::round (phase * 32) / 32) : Colours::white;
    if (pulsing) fill = target;

    const auto body = pulsing ? r.withSizeKeepingCentre (r.getWidth() * 0.91f, r.getHeight() * 0.91f) : r;
    const float gapW = gapWidth (p);
    const auto whole = body.withRight (body.getRight() + gapW);
    // gate pads are round (as in the SuperCollider Lauki), the others square
    const bool round = p.gate;
    auto shape = [round] (Rectangle<float> a)
    {
        Path path;
        if (round) path.addRoundedRectangle (a, a.getHeight() * 0.5f); else path.addRectangle (a);
        return path;
    };
    g.setColour (Colours::black.withAlpha (0.2f));
    g.fillPath (shape (whole.translated (0, 1).expanded (0.5f)));
    if (gapW > 0)   // the pad, and the piece of the gap in light grey, with a line between them
    {
        g.setColour (Pal::slate100);
        g.fillPath (shape (whole));
        Graphics::ScopedSaveState ss (g);
        Path left; left.addRectangle (body);
        g.reduceClipRegion (left);
        g.setColour (fill);
        g.fillPath (shape (whole));
    }
    else { g.setColour (fill); g.fillPath (shape (body)); }
    if (gapW > 0) { g.setColour (Colour (0xff94a3b8)); g.fillRect (body.getRight() - 0.5f, body.getY(), 1.0f, body.getHeight()); }

    if (phase >= 0 || gapPhase >= 0)
    {
        // in reverse everything runs from right to left, the gap too
        const float along = phase >= 0 ? phase : gapPhase, from = phase >= 0 ? body.getX() : body.getRight(), w = phase >= 0 ? body.getWidth() : gapW;
        const float px = std::floor (from + (p.reverse ? 1.0f - along : along) * std::max (0.0f, w - 1.0f));   // on a whole pixel: sharp
        float len = body.getHeight();
        if (round)   // shorter in the round ends
        {
            const float rad = len * 0.5f, x = px + 0.5f, d = std::max ({ whole.getX() + rad - x, x - (whole.getRight() - rad), 0.0f });
            len = 2.0f * std::sqrt (std::max (0.0f, rad * rad - d * d));
        }
        g.setColour (Pal::red);
        g.fillRect (px, body.getCentreY() - len * 0.5f, 1.0f, len);
    }

    // badges: lock, ◀ reverse, ↻ loop (top right)
    // (in a round pad the corner is outside: centred, a little lower)
    const bool anyLock = p.lockPan || p.lockPitch;
    const float badgesW = (p.loop ? 8.0f : 0.0f) + (p.reverse ? 7.0f : 0.0f) + (anyLock ? 7.0f : 0.0f);
    float bx = round ? body.getCentreX() + badgesW * 0.5f : body.getRight() - 3;
    const float by = body.getY() + (round ? 6.0f : 2.0f);
    g.setFont (monoFont (8.0f, true));
    if (p.loop)
    {
        g.setColour (Colour (0xff047857));
        g.drawText (String::fromUTF8 ("\xe2\x86\xbb"), Rectangle<float> (bx - 8, by - 1, 8, 9), Justification::centredRight);
        bx -= 8;
    }
    if (p.reverse)
    {
        g.setColour (Colour (0xff6d28d9));
        Path tri; tri.addTriangle (bx - 1, by + 1, bx - 1, by + 7, bx - 6, by + 4);
        g.fillPath (tri);
        bx -= 7;
    }
    if (anyLock && ! p.locked())
    {
        // locked on one axis: a double arrow along the one that still moves
        g.setColour (Pal::rose);
        const Point<float> c (bx - 3.5f, by + 4.0f);
        const auto d = p.lockPan ? Point<float> (0, 4) : Point<float> (4, 0);
        g.drawArrow ({ c, c + d }, 1.0f, 4.5f, 2.5f);
        g.drawArrow ({ c, c - d }, 1.0f, 4.5f, 2.5f);
    }
    else if (anyLock)
    {
        g.setColour (Pal::rose);
        const float lx = bx - 7, ly = by;
        g.fillRect (lx, ly + 3.5f, 6.0f, 4.5f);
        Path shackle; shackle.addCentredArc (lx + 3, ly + 3.5f, 2, 2.2f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
        g.strokePath (shackle, PathStrokeType (1.1f));
    }

    // the pad's own border shows its state only (green = looping); the selection is a separate frame
    const Colour line = looping ? Pal::green : (p.muted ? Colour (0xff94a3b8) : Pal::dark);   // grey = muted
    const float lw = 1.0f;   // owner decision: 1 px, looping or not
    g.setColour (line);
    if (round) g.strokePath (shape (whole.reduced (lw * 0.5f)), PathStrokeType (lw));
    else g.drawRect (whole.reduced (lw * 0.5f - 0.0001f).expanded (lw * 0.5f), lw);

    if (sel)
    {
        // selection mark shared by every ixi app (ixi-juce-guide §3): 1 px blue frame 3 px outside the
        // pad, with a 1 px white line just inside it so it reads on any background
        g.setColour (Colour (0xff2563eb));
        const auto frame = r.withRight (r.getRight() + gapW);
        g.drawRect (frame.expanded (3.0f), 1.0f);
        g.setColour (Colours::white);
        g.drawRect (frame.expanded (2.0f), 1.0f);
    }

    if (flashAge >= 0 && flashAge < RING_MS)
    {
        const float t = (float) (flashAge / RING_MS);
        const float sc = 1 + 0.75f * (1 - (1 - t) * (1 - t));
        g.setColour (Colour ((uint8) roundToInt (target.getRed() * 0.55f), (uint8) roundToInt (target.getGreen() * 0.55f),
                             (uint8) roundToInt (target.getBlue() * 0.55f)).withAlpha (0.85f * (1 - t)));
        const auto ring = r.withRight (r.getRight() + gapW).expanded (r.getWidth() * (sc - 1) * 0.5f);   // around the gap too
        if (round) g.strokePath (shape (ring.reduced (1.0f)), PathStrokeType (2.0f)); else g.drawRect (ring, 2.0f);
    }
}

void ArenaComponent::repaintPad (const Pad& p)
{
    const auto r = padRect (p, 12.0f);
    if (auto it = lastRects.find (p.id); it != lastRects.end() && it->second != r) repaint (it->second);
    lastRects[p.id] = r;
    repaint (r);
}

void ArenaComponent::padsChanged (const std::vector<int>& ids)
{
    if (ids.size() > 64) { lastRects.clear(); repaint(); return; }
    for (int id : ids) if (auto* p = model.getPad (id)) repaintPad (*p);
}

void ArenaComponent::padFlash (int id)
{
    flashes[id] = Time::getMillisecondCounterHiRes();
    if (auto* p = model.getPad (id)) repaintPad (*p);
}

void ArenaComponent::tick()
{
    const double now = Time::getMillisecondCounterHiRes();
    // a right-button press whose release never arrived (no button down for a few ticks): nothing happens
    if (soundSrc >= 0)
    {
        if (buttonIsDown()) lostUpTicks = 0;
        else if (++lostUpTicks >= 3) cancelSoundDrag();
        // Shift pressed or released with the pointer still
        if (soundDragging && updateCopyAll (ModifierKeys::getCurrentModifiersRealtime().isShiftDown())) repaint();
    }
    // a gate pad whose release never arrived does not go on sounding
    if (heldPad >= 0)
    {
        if (buttonIsDown()) heldUpTicks = 0;
        else if (++heldUpTicks >= 3) releaseHeld();
    }
    // flashes / rings
    for (auto it = flashes.begin(); it != flashes.end();)
    {
        auto* p = model.getPad (it->first);
        if (p != nullptr) repaintPad (*p);
        it = (p == nullptr || now - it->second > RING_MS + 40) ? flashes.erase (it) : std::next (it);
    }
    // pads that sound: fill colour and playhead, only when a pixel changes
    for (auto it = animState.begin(); it != animState.end();)
    {
        auto* p = model.getPad (it->first);
        if (p == nullptr || ! model.isPadSounding (it->first) || ! model.padAnimation)
        {
            if (p != nullptr) repaintPad (*p);
            it = animState.erase (it);
        }
        else ++it;
    }
    if (! model.padAnimation) return;
    auto move = [this] (int id, float ph, float gp)
    {
        auto* p = model.getPad (id);
        if (p == nullptr || (ph < 0 && gp < 0)) return;
        auto at = [p] (float along, float w) { return (int) ((p->reverse ? 1 - along : along) * w); };
        const Anim a = gp >= 0 ? Anim { -2, at (gp, gapWidth (*p)) } : Anim { roundToInt (ph * 32), at (ph, (float) FIXED_PAD_SIZE) };
        auto& s = animState[id];
        if (s.q != a.q || s.ph != a.ph) { s = a; repaintPad (*p); }
    };
    for (const auto& [id, info] : model.loops())    move (id, model.getLoopPhase (id), model.getLoopGapPhase (id));
    for (const auto& [id, info] : model.oneShots()) if (! model.isPadLooping (id)) move (id, model.getShotPhase (id), -1.0f);
}

// ---------------------------------------------------------------- mouse
void ArenaComponent::mouseMove (const MouseEvent& e) { mousePos = e.position; }

String ArenaComponent::getTooltip()
{
    if (draggingId >= 0 || sweeping || marquee) return {};
    auto* p = padAt (getMouseXYRelative().toFloat());
    if (p == nullptr) return {};
    if (auto* s = model.getSample (p->sampleId)) return p->name + " (" + s->name + ")";
    if (p->pending) return p->name + " (missing sample: " + p->pending->name + ")";
    return p->name + " (no sample assigned)";
}

void ArenaComponent::mouseDown (const MouseEvent& e)
{
    // A new click always starts from scratch: if the previous button release never arrived (it can get
    // lost with touchpads on Linux), a stale drag must not carry on.
    cancelSoundDrag();
    fieldMenuArmed = false;
    movePress = -1;
    if (draggingId >= 0 || sweeping || marquee || heldPad >= 0) mouseUp (e);
    mousePos = e.position;
    Pad* pad = padAt (e.position);
    if (pad != nullptr)
    {
        if (e.mods.isPopupMenu())
        {
            // right button (Ctrl + click on a Mac): the menu opens at mouse up, a drag copies the sound (with Shift, all).
            // The press selects nothing: the selection may be the target.
            soundSrc = pad->id;
            soundPressPos = e.position;
            soundDragging = false;
            lostUpTicks = 0;
            return;
        }
        // Middle-button drag also moves pads. JUCE keeps the button state from window events, and a
        // missed release (seen with touchpads on Linux) would leave "middle down" stuck = moving pads for
        // good. So only trust it for a click that is not a left click and when the system confirms it.
        const bool middle = e.mods.isMiddleButtonDown() && ! e.mods.isLeftButtonDown()
                            && ModifierKeys::getCurrentModifiersRealtime().isMiddleButtonDown();
        if (e.mods.isCommandDown() || middle)   // Ctrl; Cmd on a Mac, where Ctrl + click is the right button
        {
            movePress = pad->id;
            movePressPos = e.position;
            movePressToggles = ! middle;
            return;
        }
        if (e.mods.isShiftDown()) { model.togglePadSelection (pad->id); return; }
        model.selectPad (pad->id);
        if (e.mods.isLeftButtonDown())
        {
            sweeping = true;
            activateInSweep (*pad, false);
        }
        return;
    }
    // right button on empty space (Ctrl + click on a Mac): the field's menu at mouse up, if it did not move
    fieldMenuArmed = e.mods.isPopupMenu();
    fieldPressPos = e.position;
    if (! e.mods.isLeftButtonDown()) return;
    marquee = true;
    marqueeStart = marqueeEnd = e.position;
    const bool additive = e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown();
    marqueeBefore = model.selectedIds;
    marqueeBase = additive ? model.selectedIds : std::set<int> {};
    if (! additive) model.setSelection ({}, model.selectedPadId);
}

void ArenaComponent::mouseDrag (const MouseEvent& e)
{
    // Ask the system whether a button is really down: if the release was lost, end the drag here
    if (soundSrc >= 0)
    {
        if (! buttonIsDown()) { cancelSoundDrag(); return; }
        mousePos = e.position;
        if (! soundDragging && e.position.getDistanceFrom (soundPressPos) < 4.0f) return;   // still a click
        if (! soundDragging) { soundDragging = true; setMouseCursor (MouseCursor::CopyingCursor); }
        updateSoundTargets (e.position);
        updateCopyAll (e.mods.isShiftDown());
        repaint();
        return;
    }
    if (e.position.getDistanceFrom (fieldPressPos) >= 4.0f) fieldMenuArmed = false;
    if (! buttonIsDown()) { mouseUp (e); return; }
    mousePos = e.position;
    if (movePress >= 0)
    {
        if (e.position.getDistanceFrom (movePressPos) < 4.0f) return;   // still a click
        const int id = std::exchange (movePress, -1);
        if (auto* p = model.getPad (id)) startDrag (movePressPos, *p);
    }
    if (sweeping && draggingId < 0)
    {
        auto* p = padAt (e.position);
        if (heldPad >= 0 && (p == nullptr || p->id != heldPad)) releaseHeld();   // a gate pad sounds while the pointer is on it
        if (p != nullptr && (p->gate ? p->id != heldPad : p->id != sweepPad))
            activateInSweep (*p, true);
        return;
    }
    if (marquee)
    {
        const auto old = Rectangle<float> (marqueeStart, marqueeEnd).getSmallestIntegerContainer().expanded (2);
        marqueeEnd = { jlimit (0.0f, (float) getWidth(), e.position.x), jlimit (0.0f, (float) getHeight(), e.position.y) };
        const auto box = Rectangle<float> (marqueeStart, marqueeEnd);
        repaint (old.getUnion (box.getSmallestIntegerContainer().expanded (2)));
        std::set<int> next = marqueeBase;
        for (auto& p : model.pads)
            if (box.intersects (Rectangle<float> ((float) FIXED_PAD_SIZE, (float) FIXED_PAD_SIZE).withCentre (normToPixel (p.x, p.y))))
                next.insert (p.id);
        if (next != model.selectedIds)
        {
            const int primary = ! next.empty() && ! next.count (model.selectedPadId) ? *next.begin() : model.selectedPadId;
            model.setSelection (next, primary);
        }
        return;
    }
    if (draggingId < 0) return;
    auto* anchor = model.getPad (draggingId);
    auto it = groupStart.find (draggingId);
    if (anchor == nullptr || it == groupStart.end()) return;
    const auto delta = (e.position - dragOffset) - it->second;
    std::vector<int> ids;
    for (auto& [id, start] : groupStart)
        if (auto* p = model.getPad (id))
        {
            const auto n = pixelToNorm (start.x + delta.x, start.y + delta.y);
            if (! p->lockPan) p->x = n.x;
            if (! p->lockPitch) p->y = n.y;
            ids.push_back (id);
        }
    model.padsChanged (ids);
    repaint(); // guides and tooltip
}

void ArenaComponent::mouseUp (const MouseEvent& e)
{
    if (soundSrc >= 0)
    {
        const int src = soundSrc;
        const bool dragged = soundDragging;
        const auto targets = soundDropTargets;
        const bool all = copyAll;            // what the label says at the release
        cancelSoundDrag();
        if (! dragged) { if (auto* p = model.getPad (src)) openContextMenu (*p, e.getScreenPosition()); }
        else if (! targets.empty()) { if (all) model.copyAll (src, targets); else model.copySound (src, targets); }
        return;
    }
    if (movePress >= 0)   // Ctrl / Cmd + click: in or out of the selection
    {
        const int id = std::exchange (movePress, -1);
        if (model.getPad (id) != nullptr) { if (movePressToggles) model.togglePadSelection (id); else model.selectPad (id); }
        return;
    }
    releaseHeld();
    sweeping = false;
    const bool fieldMenu = fieldMenuArmed && e.position.getDistanceFrom (fieldPressPos) < 4.0f;
    fieldMenuArmed = false;
    if (marquee)
    {
        marquee = false;
        repaint();
        if (model.selectedIds.size() > 1)
            showToast (String ((int) model.selectedIds.size()) + " pads selected (" + String (moveKeyName) + " + drag to move them, or edit properties for all)");
    }
    if (draggingId >= 0) endMove();
    if (fieldMenu) openFieldMenu (e.position, e.getScreenPosition());
}

void ArenaComponent::releaseHeld()
{
    if (heldPad < 0) return;
    const int id = std::exchange (heldPad, -1);
    heldUpTicks = 0;
    model.stopLoop (id);
    model.stopVoice (id);
}

void ArenaComponent::endMove()
{
    draggingId = -1;
    groupStart.clear();
    groupBefore.clear();
    setMouseCursor (MouseCursor::NormalCursor);
    repaint();
}

bool ArenaComponent::cancelDrag()
{
    if (cancelSoundDrag()) return true;
    if (movePress >= 0) { movePress = -1; return true; }
    if (draggingId >= 0)
    {
        std::vector<int> ids;
        for (auto& [id, xy] : groupBefore)
            if (auto* p = model.getPad (id)) { p->x = xy.x; p->y = xy.y; ids.push_back (id); }
        model.padsChanged (ids);
        endMove();
        return true;
    }
    if (marquee)
    {
        marquee = false;
        model.setSelection (marqueeBefore, model.selectedPadId);
        repaint();
        return true;
    }
    return sweeping;   // a sweep goes on: Esc never stops the sound
}

void ArenaComponent::startDrag (Point<float> from, Pad& pad)
{
    if (pad.locked()) { showToast ("\"" + pad.name + "\" is locked " + String::fromUTF8 ("\xc2\xb7") + " unlock it to move"); return; }
    if (! model.selectedIds.count (pad.id)) model.setSelection ({ pad.id }, pad.id);
    draggingId = pad.id;
    const auto c = normToPixel (pad.x, pad.y);
    dragOffset = from - c;
    groupStart.clear();
    groupBefore.clear();
    setMouseCursor (MouseCursor::DraggingHandCursor);
    int locked = 0;
    for (int id : model.selectedIds)
        if (auto* p = model.getPad (id))
        {
            if (p->locked()) ++locked;
            else { groupStart[id] = normToPixel (p->x, p->y); groupBefore[id] = { p->x, p->y }; }
        }
    if (locked > 0)
        showToast (String (locked) + " locked pad" + (locked == 1 ? " stays" : "s stay") + " in place");
    repaint();
}

void ArenaComponent::activateInSweep (Pad& pad, bool entering)
{
    const int id = pad.id;
    releaseHeld();
    sweepPad = id;
    if (pad.gate) heldPad = id;   // it stops when the button or the pointer leaves it
    else if (entering && model.isPadLooping (id)) return;   // a sweep only starts sounds: a loop goes on as it is
    model.triggerPadAction (id, entering);
}

// ---------------------------------------------------------------- right button: menu and sound copy (guide §3)
bool ArenaComponent::cancelSoundDrag()
{
    if (soundSrc < 0) return false;
    soundSrc = -1;
    soundDragging = false;
    soundDropTargets.clear();
    lostUpTicks = 0;
    setMouseCursor (MouseCursor::NormalCursor);
    repaint();
    return true;
}

bool ArenaComponent::updateCopyAll (bool shift)
{
    const auto* src = model.getPad (soundSrc);
    const bool all = shift || (src != nullptr && ! Model::hasSound (*src));   // a pad without a sample has no sound to copy
    return std::exchange (copyAll, all) != all;
}

void ArenaComponent::updateSoundTargets (Point<float> pt)
{
    soundDropTargets.clear();
    if (auto* p = padAt (pt))
        if (p->id != soundSrc)
            for (int id : model.soundTargets (p->id))
                if (id != soundSrc) soundDropTargets.push_back (id);
}

void ArenaComponent::setDropTargets (std::vector<int> ids, String label)
{
    if (ids == fileDropTargets && label == fileDropLabel) return;
    fileDropTargets = std::move (ids);
    fileDropLabel = std::move (label);
    repaint();
}

void ArenaComponent::paintTargetRings (Graphics& g, const std::vector<int>& ids)
{
    for (int id : ids)
        if (auto* p = model.getPad (id))
        {
            const auto r = Rectangle<float> ((float) FIXED_PAD_SIZE, (float) FIXED_PAD_SIZE).withCentre (normToPixel (p->x, p->y)).expanded (4.0f);
            g.setColour (Colour (0xff93c5fd).withAlpha (0.35f));
            g.fillRect (r);
            g.setColour (Colour (0xff2563eb));
            g.drawRect (r, 2.0f);
        }
}

void ArenaComponent::openContextMenu (Pad& pad, Point<int> screenPos)
{
    // acts on the selection when the pad is part of it; otherwise it selects that pad alone first
    if (! model.selectedIds.count (pad.id)) model.selectPad (pad.id);
    const auto ids = model.soundTargets (pad.id);
    const bool multi = ids.size() > 1;
    const int id = pad.id;
    bool allMuted = true, allRev = true, allLoop = true, allLockPan = true, allLockPitch = true, allGate = true;
    int commonSample = -1;
    for (int pid : ids)
        if (auto* p = model.getPad (pid))
        {
            allMuted &= p->muted; allRev &= p->reverse; allLoop &= p->loop; allGate &= p->gate;
            allLockPan &= p->lockPan; allLockPitch &= p->lockPitch;
            commonSample = commonSample == -1 ? p->sampleId : (commonSample == p->sampleId ? commonSample : -2);
        }
    const String what = multi ? String ((int) ids.size()) + " pads" : String ("pad");

    PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());   // or it comes out in JUCE's dark colours
    const String header = multi ? what : model.padLabel (pad);
    m.addSectionHeader (header.substring (0, 1).toUpperCase() + header.substring (1));
    // the sound (the same words in every ixi app)
    m.addItem (1, allMuted ? "unmute" : "mute");
    m.addItem (2, "reverse sound", true, allRev);
    m.addItem (3, String::fromUTF8 ("import sound\xe2\x80\xa6"));
    PopupMenu sounds;
    for (size_t i = 0; i < model.library.size(); ++i)
        sounds.addItem (1000 + (int) i, model.library[i]->name, true, model.library[i]->id == commonSample);
    m.addSubMenu ("sound", sounds, ! model.library.empty());
    m.addItem (10, "gate", true, allGate);
    m.addItem (4, "loop", true, allLoop);
    m.addSeparator();
    // Lauki's own items for the pad, then clone and delete
    if (! multi)
    {
        // whatever the mode; a gate pad cannot be left sounding from a menu
        const bool sounding = model.isPadSounding (id);
        m.addItem (5, sounding ? "stop pad" : "start pad", sounding || ! pad.gate);
    }
    m.addItem (11, "lock pan", true, allLockPan);
    m.addItem (12, "lock pitch", true, allLockPitch);
    m.addItem (7, "clone " + what);
    m.addItem (PopupMenu::Item ("delete " + what).setID (8).setColour (Pal::rose));
    m.addSeparator();
    // the whole field
    const bool playing = model.isPlaying();
    m.addItem (9, playing ? "stop" : "play");   // the same as the button in the top bar

    SafePointer<ArenaComponent> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withMinimumWidth (190),
                     [safe, id, ids, allMuted, allRev, allLoop, allLockPan, allLockPitch, allGate, multi, playing] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& md = safe->model;
                         std::vector<int> alive;
                         for (int pid : ids) if (md.getPad (pid) != nullptr) alive.push_back (pid);
                         if (alive.empty()) return;
                         if (r >= 1000)
                         {
                             const size_t i = (size_t) (r - 1000);
                             if (i < md.library.size()) md.assignSampleToTargets (md.library[i]->id);
                             return;
                         }
                         switch (r)
                         {
                             case 1: md.setPadsMuted (alive, ! allMuted); break;
                             case 2: md.setPadsReverse (alive, ! allRev); break;
                             case 3: if (safe->onImportSound) safe->onImportSound (alive); break;
                             case 4:
                                 for (int pid : alive) if (auto* p = md.getPad (pid)) md.setPadLoop (*p, ! allLoop);
                                 md.notifySelection();
                                 break;
                             case 5:
                                 if (md.isPadSounding (id)) { md.stopLoop (id); md.stopVoice (id); md.padsChanged ({ id }); }
                                 else md.triggerPadAction (id);
                                 break;
                             case 10: md.setPadsGate (alive, ! allGate); break;
                             case 11: case 12:
                             {
                                 const bool pan = r == 11, on = ! (pan ? allLockPan : allLockPitch);
                                 for (int pid : alive) if (auto* p = md.getPad (pid)) (pan ? p->lockPan : p->lockPitch) = on;
                                 md.padsChanged (alive);
                                 md.notifySelection();
                                 safe->showToast (String (pan ? "Pan " : "Pitch ") + (on ? "locked" : "unlocked") + (multi ? " on " + String ((int) alive.size()) + " pads" : String()));
                                 break;
                             }
                             case 7: md.clonePads (alive, (FIXED_PAD_SIZE + 8) / safe->bounds().halfW); break;
                             case 8:
                             {
                                 const String label = alive.size() == 1 ? md.padLabel (*md.getPad (alive.front())) : String ((int) alive.size()) + " pads";
                                 md.removePads (alive);
                                 safe->showToast ("Deleted " + label);
                                 break;
                             }
                             case 9: if (md.isPlaying() == playing) md.togglePlay(); break;   // it may have ended with the menu open
                             default: break;
                         }
                     });
}

void ArenaComponent::openFieldMenu (Point<float> pt, Point<int> screenPos)
{
    const auto n = pixelToNorm (pt.x, pt.y);
    const bool playing = model.isPlaying();
    PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());
    m.addItem (1, "new pad here", (int) model.pads.size() < MAX_PADS);
    m.addSeparator();
    m.addItem (2, playing ? "stop" : "play");
    SafePointer<ArenaComponent> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withMinimumWidth (150),
                     [safe, n, playing] (int r)
                     {
                         if (safe == nullptr) return;
                         if (r == 1) safe->model.addNewPadAt (n.x, n.y);
                         else if (r == 2 && safe->model.isPlaying() == playing) safe->model.togglePlay();
                     });
}

void ArenaComponent::cloneSelected (int id)
{
    model.clonePad (id, (FIXED_PAD_SIZE + 8) / bounds().halfW);
}

void ArenaComponent::randomise()
{
    if (model.pads.empty()) { showToast ("No pads on the arena."); return; }
    const auto b = bounds();
    float minX = b.left, maxX = b.right, minY = b.top, maxY = b.bottom;
    const bool hasSel = ! model.selectedIds.empty();
    if (hasSel)
    {
        float l = 1e9f, r = -1e9f, t = 1e9f, bo = -1e9f;
        for (int id : model.selectedIds)
            if (auto* p = model.getPad (id))
            {
                const auto c = normToPixel (p->x, p->y);
                l = std::min (l, c.x); r = std::max (r, c.x); t = std::min (t, c.y); bo = std::max (bo, c.y);
            }
        const float minSpan = FIXED_PAD_SIZE * 2.5f;
        if (r - l < minSpan) { const float m = (l + r) / 2; l = m - minSpan / 2; r = m + minSpan / 2; }
        if (bo - t < minSpan) { const float m = (t + bo) / 2; t = m - minSpan / 2; bo = m + minSpan / 2; }
        minX = jlimit (b.left, b.right, l); maxX = std::max (minX, std::min (b.right, r));
        minY = jlimit (b.top, b.bottom, t); maxY = std::max (minY, std::min (b.bottom, bo));
    }
    // pixels → normalised (y inverted)
    model.randomiseLocations ((minX - b.cx) / b.halfW, (maxX - b.cx) / b.halfW,
                              -(maxY - b.cy) / b.halfH, -(minY - b.cy) / b.halfH, hasSel);
}

} // namespace lauki
