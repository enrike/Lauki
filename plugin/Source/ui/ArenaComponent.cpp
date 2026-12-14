#include "ArenaComponent.h"

namespace lauki
{
using namespace juce;

static constexpr double FLASH_MS = 140, RING_MS = 420, TOAST_MS = 2400, TOAST_FADE_MS = 180;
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

// ---------------------------------------------------------------- Toast
void Toast::show (const String& msg)
{
    text = msg;
    shownAt = Time::getMillisecondCounterHiRes();
    alpha = 1;
    if (relayout) relayout();
    setVisible (true);
    repaint();
    startTimerHz (30);
}

void Toast::timerCallback()
{
    const double t = Time::getMillisecondCounterHiRes() - shownAt;
    if (t < TOAST_MS) { if (getTimerInterval() != 100) startTimer (100); return; }
    if (getTimerInterval() != 33) startTimer (33);
    alpha = (float) jlimit (0.0, 1.0, 1.0 - (t - TOAST_MS) / TOAST_FADE_MS);
    repaint();
    if (alpha <= 0) { stopTimer(); setVisible (false); }
}

void Toast::paint (Graphics& g)
{
    g.setOpacity (alpha);
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::dark.withMultipliedAlpha (alpha)); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (Pal::text2.withMultipliedAlpha (alpha)); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (Colours::white.withMultipliedAlpha (alpha));
    g.setFont (uiFont (12.0f, true));
    g.drawFittedText (text, getLocalBounds().reduced (14, 4), Justification::centredLeft, 3);
}

// ---------------------------------------------------------------- Arena
ArenaComponent::ArenaComponent (Model& m) : model (m)
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    addChildComponent (toastComp);
    toastComp.relayout = [this]
    {
        const int w = jlimit (120, std::max (120, getWidth() - 32),
                              (int) GlyphArrangement::getStringWidth (uiFont (12.0f, true), toastComp.text) + 30);
        const int lines = w >= getWidth() - 32 ? 2 : 1;
        const int h = 18 + 16 * lines;
        toastComp.setBounds (getWidth() - 16 - w, getHeight() - 16 - h, w, h);
    };
    model.addListener (this);
}

ArenaComponent::~ArenaComponent() { model.removeListener (this); }

void ArenaComponent::showToast (const String& s) { toastComp.show (s); toastComp.toFront (false); }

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

Rectangle<int> ArenaComponent::padRect (const Pad& p, float grow) const
{
    const auto c = normToPixel (p.x, p.y);
    return Rectangle<float> (FIXED_PAD_SIZE + grow * 2, FIXED_PAD_SIZE + grow * 2).withCentre (c).getSmallestIntegerContainer().expanded (1);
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
    if (! model.guidesVisible) return;

    const auto b = bounds();
    const float span = gridPitchMax - gridPitchMin;
    const float pxPerSt = (b.bottom - b.top) / span;
    auto yOfCents = [&] (float cents) { return b.cy - (((cents / 100.0f - gridPitchMin) / span) * 2 - 1) * b.halfH; };
    const int minC = roundToInt (gridPitchMin * 100), maxC = roundToInt (gridPitchMax * 100);
    const int tick = pitchStepCents();
    int labelSemi = 24;
    for (int s : { 1, 2, 3, 6, 12, 24 }) if (pxPerSt * s >= 14) { labelSemi = s; break; }

    // dashed line on every semitone
    const float dashes[] = { 3.0f, 3.0f };
    for (int k = (int) std::ceil (minC / 100.0) * 100; k <= maxC; k += 100)
    {
        const float y = std::round (yOfCents ((float) k)) + 0.5f;
        if (y < 0 || y >= h) continue;
        g.setColour (Colour (0xff94a3b8).withAlpha (k == 0 ? 0.55f : 0.30f));
        g.drawDashedLine (Line<float> (0, y, (float) w, y), dashes, 2, 1.0f);
    }
    // ticks on the left (cents, half semitones, semitones)
    for (int k = (int) std::ceil ((double) minC / tick) * tick; k <= maxC; k += tick)
    {
        const float y = std::round (yOfCents ((float) k));
        const bool semi = k % 100 == 0, halfT = k % 50 == 0;
        const float tw = semi ? 11.0f : halfT ? 7.0f : 4.0f, th = semi ? 1.5f : 1.0f;
        g.setColour (semi ? Pal::faint : Colour (0xffcbd5e1));
        g.fillRect (0.0f, y - th / 2, tw, th);
    }
    // Scale / Harmonic grids: solid lines where pads land and sound (root / octaves stronger)
    auto gridLine = [&] (double st, bool strong)
    {
        const float y = std::round (yOfCents ((float) (st * 100.0)));
        if (y < 0 || y >= h) return -1.0f;
        g.setColour (Colour (0xff475569).withAlpha (strong ? 0.70f : 0.38f));
        g.fillRect (0.0f, y, (float) w, 1.0f);
        return y;
    };
    if (gridMode == PitchGrid::Scale)
    {
        for (int st = (int) std::ceil (gridPitchMin); st <= (int) std::floor (gridPitchMax); ++st)
            if (inScale (st, gridScale)) gridLine (st, st % 12 == 0);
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
            g.setColour (Pal::muted);
            g.drawText ("h" + String (k), Rectangle<float> ((float) w - 52, y - 13, 40, 12), Justification::bottomRight);
        }
    }

    g.setColour (Pal::muted);
    g.setFont (monoFont (10.0f, true));
    const int labelStep = labelSemi * 100;
    for (int k = (int) std::ceil ((double) minC / labelStep) * labelStep; k <= maxC; k += labelStep)
    {
        const float y = std::round (yOfCents ((float) k));
        if (y < 22 || y > h - 22) continue;
        const int st = k / 100;
        g.drawText (st > 0 ? "+" + String (st) : String (st), Rectangle<float> (16, y - 7, 40, 14), Justification::centredLeft);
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
    g.setColour (Pal::faint);
    g.setFont (monoFont (9.0f, true));
    g.drawText ("st", 8, 6, 20, 12, Justification::topLeft);

    // pan ticks top/bottom and centre cross
    const Colour guide = Colour (0xff94a3b8).withAlpha (0.55f);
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
    g.setColour (Pal::faint);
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

    if (marquee)
    {
        const auto r = Rectangle<float> (marqueeStart, marqueeEnd);
        g.setColour (Pal::blueLt.withAlpha (0.15f)); g.fillRect (r);
        g.setColour (Pal::blue); g.drawRect (r, 1.0f);
    }
}

void ArenaComponent::paintPad (Graphics& g, const Pad& p, double now)
{
    const bool sel = model.selectedIds.count (p.id) || p.id == model.selectedPadId;
    const bool looping = model.isPadLooping (p.id);
    auto r = Rectangle<float> ((float) FIXED_PAD_SIZE, (float) FIXED_PAD_SIZE).withCentre (normToPixel (p.x, p.y));
    const Colour target = padColourFromPosition (p.x, p.y);

    double flashAge = -1;
    if (auto it = flashes.find (p.id); it != flashes.end()) flashAge = now - it->second;
    const bool pulsing = flashAge >= 0 && flashAge < FLASH_MS;

    Colour fill = Colours::white;
    float phase = -1;
    if (looping && model.padAnimation)
    {
        phase = model.getLoopPhase (p.id);
        if (phase >= 0)
        {
            const float q = std::round (phase * 32) / 32;
            fill = Colours::white.interpolatedWith (target, q);
        }
    }
    if (pulsing) fill = target;

    auto body = pulsing ? r.withSizeKeepingCentre (r.getWidth() * 0.91f, r.getHeight() * 0.91f) : r;
    g.setColour (Colours::black.withAlpha (0.2f));
    g.fillRect (body.translated (0, 1).expanded (0.5f));
    g.setColour (fill);
    g.fillRect (body);

    if (phase >= 0)
    {
        const float x = p.reverse ? 1 - phase : phase;
        g.setColour (Pal::red);
        g.fillRect (body.getX() + std::round (x * FIXED_PAD_SIZE * (body.getWidth() / FIXED_PAD_SIZE)), body.getY(), 1.0f, body.getHeight());
    }

    // badges: lock, ◀ reverse, ↻ loop (top right)
    float bx = body.getRight() - 3;
    const float by = body.getY() + 2;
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
    if (p.locked)
    {
        g.setColour (Pal::rose);
        const float lx = bx - 7, ly = by;
        g.fillRect (lx, ly + 3.5f, 6.0f, 4.5f);
        Path shackle; shackle.addCentredArc (lx + 3, ly + 3.5f, 2, 2.2f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
        g.strokePath (shackle, PathStrokeType (1.1f));
    }

    // the pad's own border shows its state only (green = looping); the selection is a separate frame
    const Colour line = looping ? Pal::green : Pal::dark;
    const float lw = 1.0f;   // owner decision: 1 px, looping or not
    g.setColour (line);
    g.drawRect (body.reduced (lw * 0.5f - 0.0001f).expanded (lw * 0.5f), lw);

    if (sel)
    {
        // selection mark shared by every ixi app (ixi-juce-guide §3): 1 px blue frame 3 px outside the
        // pad, with a 1 px white line just inside it so it reads on any background
        g.setColour (Colour (0xff2563eb));
        g.drawRect (r.expanded (3.0f), 1.0f);
        g.setColour (Colours::white);
        g.drawRect (r.expanded (2.0f), 1.0f);
    }

    if (flashAge >= 0 && flashAge < RING_MS)
    {
        const float t = (float) (flashAge / RING_MS);
        const float sc = 1 + 0.75f * (1 - (1 - t) * (1 - t));
        g.setColour (Colour ((uint8) roundToInt (target.getRed() * 0.55f), (uint8) roundToInt (target.getGreen() * 0.55f),
                             (uint8) roundToInt (target.getBlue() * 0.55f)).withAlpha (0.85f * (1 - t)));
        g.drawRect (r.withSizeKeepingCentre (r.getWidth() * sc, r.getHeight() * sc), 2.0f);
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
    // flashes / rings
    for (auto it = flashes.begin(); it != flashes.end();)
    {
        auto* p = model.getPad (it->first);
        if (p != nullptr) repaintPad (*p);
        it = (p == nullptr || now - it->second > RING_MS + 40) ? flashes.erase (it) : std::next (it);
    }
    // loops: fill colour and playhead, only when a pixel changes
    for (auto it = animState.begin(); it != animState.end();)
    {
        auto* p = model.getPad (it->first);
        if (p == nullptr || ! model.isPadLooping (it->first) || ! model.padAnimation)
        {
            if (p != nullptr) repaintPad (*p);
            it = animState.erase (it);
        }
        else ++it;
    }
    if (! model.padAnimation) return;
    for (const auto& [id, info] : model.loops())
    {
        auto* p = model.getPad (id);
        if (p == nullptr) continue;
        const float ph = model.getLoopPhase (id);
        if (ph < 0) continue;
        Anim a { roundToInt (ph * 32), roundToInt ((p->reverse ? 1 - ph : ph) * FIXED_PAD_SIZE) };
        auto& s = animState[id];
        if (s.q != a.q || s.ph != a.ph) { s = a; repaintPad (*p); }
    }
}

// ---------------------------------------------------------------- move mode
void ArenaComponent::setSpaceHeld (bool held)
{
    if (held == spaceHeld) return;
    spaceHeld = held;
    moveModeChanged();
}

void ArenaComponent::moveModeChanged()
{
    setMouseCursor (isMoveMode() ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    if (onMoveModeChanged) onMoveModeChanged (isMoveMode());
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
    // lost with touchpads on Linux), a stale drag must not carry on as if move mode were on.
    if (draggingId >= 0 || sweeping || marquee) mouseUp (e);
    mousePos = e.position;
    Pad* pad = padAt (e.position);
    if (pad != nullptr)
    {
        if (e.mods.isPopupMenu()) { openContextMenu (*pad, e.getScreenPosition()); return; }
        const bool multi = e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown();
        // Middle-button drag also moves pads. JUCE keeps the button state from window events, and a
        // missed release (seen with touchpads on Linux) would leave "middle down" stuck = move mode for
        // good. So only trust it for a click that is not a left click and when the system confirms it.
        const bool middleDrag = e.mods.isMiddleButtonDown() && ! e.mods.isLeftButtonDown()
                                && ModifierKeys::getCurrentModifiersRealtime().isMiddleButtonDown();
        const bool wantsMove = isMoveMode() || middleDrag;
        if (multi)
        {
            model.togglePadSelection (pad->id);
            if (wantsMove && model.selectedIds.count (pad->id)) startDrag (e, *pad);
            return;
        }
        if (wantsMove && model.selectedIds.count (pad->id) && model.selectedIds.size() > 1)
        {
            model.setSelection (model.selectedIds, pad->id);
            startDrag (e, *pad);
            return;
        }
        model.selectPad (pad->id);
        if (wantsMove) startDrag (e, *pad);
        else if (e.mods.isLeftButtonDown())
        {
            sweeping = true;
            sweepTrail.clear();
            activateInSweep (*pad, false);
        }
        return;
    }
    if (! e.mods.isLeftButtonDown()) return;
    marquee = true;
    marqueeStart = marqueeEnd = e.position;
    const bool additive = e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown();
    marqueeBase = additive ? model.selectedIds : std::set<int> {};
    if (! additive) model.setSelection ({}, model.selectedPadId);
}

void ArenaComponent::mouseDrag (const MouseEvent& e)
{
    // Ask the system whether a button is really down: if the release was lost, end the drag here
    if (! ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) { mouseUp (e); return; }
    mousePos = e.position;
    if (sweeping && draggingId < 0)
    {
        if (auto* p = padAt (e.position))
            if (sweepTrail.empty() || sweepTrail.back() != p->id) activateInSweep (*p, true);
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
            p->x = n.x; p->y = n.y;
            ids.push_back (id);
        }
    model.padsChanged (ids);
    repaint(); // guides and tooltip
}

void ArenaComponent::mouseUp (const MouseEvent&)
{
    if (sweeping) { sweeping = false; sweepTrail.clear(); }
    if (marquee)
    {
        marquee = false;
        repaint();
        if (model.selectedIds.size() > 1)
            showToast (String ((int) model.selectedIds.size()) + " pads selected (Move mode + drag to move them, or edit properties for all)");
    }
    if (draggingId >= 0) { draggingId = -1; groupStart.clear(); repaint(); }
}

void ArenaComponent::startDrag (const MouseEvent& e, Pad& pad)
{
    if (pad.locked) { showToast ("\"" + pad.name + "\" is locked " + String::fromUTF8 ("\xc2\xb7") + " unlock it to move"); return; }
    if (! model.selectedIds.count (pad.id)) model.setSelection ({ pad.id }, pad.id);
    draggingId = pad.id;
    const auto c = normToPixel (pad.x, pad.y);
    dragOffset = e.position - c;
    groupStart.clear();
    int locked = 0;
    for (int id : model.selectedIds)
        if (auto* p = model.getPad (id))
        {
            if (p->locked) ++locked;
            else groupStart[id] = normToPixel (p->x, p->y);
        }
    if (locked > 0)
        showToast (String (locked) + " locked pad" + (locked == 1 ? " stays" : "s stay") + " in place");
    repaint();
}

void ArenaComponent::activateInSweep (Pad& pad, bool forceStart)
{
    const int id = pad.id;
    sweepTrail.erase (std::remove (sweepTrail.begin(), sweepTrail.end(), id), sweepTrail.end());
    sweepTrail.push_back (id);
    const size_t limit = (size_t) std::max (1, std::min ({ SWEEP_TRAIL_LIMIT, MAX_ACTIVE_PADS, (int) model.pads.size() }));
    while (sweepTrail.size() > limit)
    {
        const int oldest = sweepTrail.front();
        sweepTrail.erase (sweepTrail.begin());
        if (std::find (sweepTrail.begin(), sweepTrail.end(), oldest) == sweepTrail.end())
        {
            model.stopLoop (oldest);
            model.stopVoice (oldest);
        }
    }
    model.triggerPadAction (id, forceStart);
}

// ---------------------------------------------------------------- context menu
void ArenaComponent::openContextMenu (Pad& pad, Point<int> screenPos)
{
    model.selectPad (pad.id);
    const int id = pad.id;
    const bool looping = model.isPadLooping (id);
    PopupMenu m;
    m.addSectionHeader ("#" + String (model.padIndex (id)) + " " + pad.name);
    m.addItem (PopupMenu::Item ("P: " + formatPitch (std::round (model.soundingSemitonesOf (pad) * 100) / 100) + "  |  Pan: " + formatPan (std::round (pad.x * 100) / 100))
                   .setEnabled (false));
    m.addSeparator();
    m.addItem (1, String::fromUTF8 ("\xe2\x86\xbb Loop"), true, pad.loop);
    m.addItem (2, String::fromUTF8 ("\xe2\x97\x80 Reverse"), true, pad.reverse);
    m.addItem (3, "Lock position", true, pad.locked);
    m.addItem (4, String::fromUTF8 ("\xe2\xa7\x89 Clone pad"));
    m.addItem (PopupMenu::Item (String::fromUTF8 ("\xe2\x9c\x95 Kill pad")).setID (5).setColour (Pal::rose));
    m.addSeparator();
    m.addItem (PopupMenu::Item (looping ? String::fromUTF8 ("\xe2\x96\xa0 Stop loop")
                                        : (pad.loop ? String::fromUTF8 ("\xe2\x96\xb6 Start loop now") : String::fromUTF8 ("\xe2\x96\xb6 Trigger now")))
                   .setID (6).setColour (Colour (0xff1d4ed8)));
    SafePointer<ArenaComponent> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withMinimumWidth (190),
                     [safe, id] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& md = safe->model;
                         auto* p = md.getPad (id);
                         if (p == nullptr) return;
                         switch (r)
                         {
                             case 1: md.setPadLoop (*p, ! p->loop); break;
                             case 2: md.setPadReverse (*p, ! p->reverse); break;
                             case 3:
                                 p->locked = ! p->locked;
                                 md.padsChanged ({ id });
                                 md.notifySelection();
                                 safe->showToast ("\"" + p->name + (p->locked ? "\" locked" : "\" unlocked"));
                                 break;
                             case 4: safe->cloneSelected (id); break;
                             case 5:
                             {
                                 const String name = p->name;
                                 md.removePads ({ id });
                                 safe->showToast ("Killed \"" + name + "\"");
                                 break;
                             }
                             case 6: md.triggerPadAction (id); break;
                             default: break;
                         }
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
