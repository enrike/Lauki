// Lauki — vertical pitch grid (same design as Slicer's: Off / Cents / Scale / Harmonic).
// No JUCE: used by the DSP (audio thread, no allocation) and by the UI.
//
//  - Off:      pads move freely, pitch as positioned.
//  - Cents:    dragged pads stick to the cent tick marks (the old "Snap to Grid"); pitch as positioned.
//  - Scale:    dragged pads stick to the scale's notes, and every pad's sounding pitch is quantised to
//              the nearest scale note. Root = the sample's own pitch (0 st).
//  - Harmonic: same with the harmonic series (h1, h2, h3...) of the lowest pitch of the range.
// Quantised pitches always stay inside the Pitch Range.
#pragma once

#include <algorithm>
#include <cmath>

namespace lauki
{

enum class PitchGrid { Off = 0, Cents = 1, Scale = 2, Harmonic = 3 };
constexpr int kNumPitchGrids = 4;
inline constexpr const char* kPitchGridIds[kNumPitchGrids]   = { "off", "cents", "scale", "harmonic" };
inline constexpr const char* kPitchGridNames[kNumPitchGrids] = { "Off", "Cents", "Scale", "Harmonic" };

/** Same scales (ids, names, steps) as Slicer and SonicPen (SonicPen's "Free" is Grid Off). */
struct ScaleDef { const char* id; const char* name; int steps[12]; int count; };
inline constexpr ScaleDef kScales[] = {
    { "chromatic", "Chromatic",        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, 12 },
    { "major",     "Major",            { 0, 2, 4, 5, 7, 9, 11 }, 7 },
    { "minor",     "Minor",            { 0, 2, 3, 5, 7, 8, 10 }, 7 },
    { "dorian",    "Dorian",           { 0, 2, 3, 5, 7, 9, 10 }, 7 },
    { "lydian",    "Lydian",           { 0, 2, 4, 6, 7, 9, 11 }, 7 },
    { "penta",     "Pentatonic",       { 0, 2, 4, 7, 9 }, 5 },
    { "minpenta",  "Minor pentatonic", { 0, 3, 5, 7, 10 }, 5 },
    { "hirajoshi", "Hirajoshi",        { 0, 2, 3, 7, 8 }, 5 },
    { "whole",     "Whole tone",       { 0, 2, 4, 6, 8, 10 }, 6 },
};
constexpr int kNumScales    = (int) (sizeof (kScales) / sizeof (kScales[0]));
constexpr int kDefaultScale = 6;    // Minor pentatonic, as in Slicer and SonicPen
constexpr int kMaxHarmonic  = 64;   // 6 octaves above the lowest pitch: the widest range (-36..+36)

inline PitchGrid pitchGridFromIndex (int g) { return (PitchGrid) std::clamp (g, 0, kNumPitchGrids - 1); }
inline int clampScale (int s) { return std::clamp (s, 0, kNumScales - 1); }

// Numbered pitch references always in view (rule shared by the ixi apps, from SpinDrum): the widest step of
// 12, 6, 3, 1, 0.5 or 0.1 semitones that leaves at least minLabels numbers inside [lo + margin, hi - margin]
// (margin: where a label does not fit, in semitones). Returns the step in cents.
inline int pitchLabelStepCents (double lo, double hi, double margin, int minLabels = 3)
{
    for (int step : { 1200, 600, 300, 100, 50 })
    {
        const double first = std::ceil ((lo + margin) * 100.0 / step), last = std::floor ((hi - margin) * 100.0 / step);
        if (last - first + 1 >= minLabels) return step;
    }
    return 10;
}

inline bool inScale (int st, int scale)
{
    const auto& sc = kScales[clampScale (scale)];
    const int pc = ((st % 12) + 12) % 12;              // the root is the sample's own pitch (0 st)
    for (int k = 0; k < sc.count; ++k)
        if (sc.steps[k] == pc) return true;
    return false;
}

/** Nearest scale note inside [lo, hi] (on a tie, the one closer to the real value; then the upper one, as Slicer).
    If no scale note fits in the range, the nearest whole semitone. */
inline double snapToScale (double st, int scale, double lo, double hi)
{
    const int lowest = (int) std::ceil (lo - 1e-9), highest = (int) std::floor (hi + 1e-9);
    const int r = std::clamp ((int) std::lround (st), lowest, highest);
    for (int k = 0; k <= highest - lowest; ++k)
    {
        int best = 0; bool found = false;
        for (int c : { r + k, r - k })                   // tie: the upper one, as in Slicer
            if (c >= lowest && c <= highest && inScale (c, scale)
                && (! found || std::abs (c - st) < std::abs (best - st))) { best = c; found = true; }
        if (found) return best;
    }
    return r;
}

/** Semitones of harmonic h (1, 2, 3...) of the lowest pitch of the range. */
inline double harmonicSemitones (double lo, int h) { return lo + 12.0 * std::log2 ((double) h); }

/** Highest harmonic that fits in the range (72 st -> 64; the default 24 st -> 4). */
inline int harmonicCount (double lo, double hi)
{
    const int n = (int) std::floor (std::exp2 ((hi - lo) / 12.0) + 1e-9);
    return std::clamp (n, 1, kMaxHarmonic);
}

/** Nearest harmonic (in semitones) of the lowest pitch of the range. */
inline double snapToHarmonic (double st, double lo, double hi)
{
    const int n = harmonicCount (lo, hi);
    const double f = std::exp2 ((st - lo) / 12.0);                 // nearest in semitones is floor or ceil of f
    const int a = std::clamp ((int) std::floor (f), 1, n), b = std::clamp ((int) std::ceil (f), 1, n);
    const double sa = harmonicSemitones (lo, a), sb = harmonicSemitones (lo, b);
    return std::abs (sb - st) < std::abs (sa - st) ? sb : sa;
}

/** The pitch that sounds: Scale / Harmonic quantise it, Off / Cents leave it as positioned. */
inline double quantisePitch (PitchGrid grid, int scale, double st, double lo, double hi)
{
    if (grid == PitchGrid::Scale)    return snapToScale (st, scale, lo, hi);
    if (grid == PitchGrid::Harmonic) return snapToHarmonic (st, lo, hi);
    return st;
}

} // namespace lauki
