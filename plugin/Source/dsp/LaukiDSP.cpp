// Lauki — DSP engine (see LaukiDSP.h). Each function matches the AudioWorklet's.
#include "LaukiDSP.h"

#include <algorithm>
#include <cmath>

namespace lauki
{

namespace
{
constexpr double HALF_PI = 1.57079632679489661923;
constexpr auto relaxed = std::memory_order_relaxed;

inline float clamp1 (float x) noexcept { return x < -1.0f ? -1.0f : (x > 1.0f ? 1.0f : x); }

// 4-point cubic Hermite interpolation (indices clamped to the sample)
inline float hermite (const float* s, int len, double pos) noexcept
{
    const double fl = std::floor (pos);
    const int i = (int) fl;
    const float f = (float) (pos - fl);
    const int last = len - 1;
    auto at = [s, last] (int k) noexcept { return s[k < 0 ? 0 : (k > last ? last : k)]; };
    const float x0 = at (i - 1), x1 = at (i), x2 = at (i + 1), x3 = at (i + 2);
    const float c1 = 0.5f * (x2 - x0);
    const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * f + c2) * f + c1) * f + x1;
}

// After the end of the sample (or before its start) there is nothing: it is read back, as in a mirror
inline double mirrored (double pos, int len) noexcept
{
    if (pos > len - 0.5) pos = 2.0 * len - 1.0 - pos;
    else if (pos < -0.5) pos = -1.0 - pos;
    return std::clamp (pos, 0.0, (double) (len - 1));
}

// StereoPannerNode law as a 2x2 matrix: L = a·inL + b·inR, R = c·inL + d·inR
inline void panMatrix (float x, bool stereo, float* m) noexcept
{
    x = clamp1 (x);
    if (! stereo)
    {
        const double th = (x + 1.0) * 0.5 * HALF_PI;
        m[0] = (float) std::cos (th); m[1] = 0; m[2] = 0; m[3] = (float) std::sin (th);
    }
    else if (x <= 0)
    {
        const double th = (x + 1.0) * HALF_PI;
        m[0] = 1; m[1] = (float) std::cos (th); m[2] = 0; m[3] = (float) std::sin (th);
    }
    else
    {
        const double th = x * HALF_PI;
        m[0] = (float) std::cos (th); m[1] = 0; m[2] = (float) std::sin (th); m[3] = 1;
    }
}
} // namespace

float dbToGain (float db) noexcept { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

// ------------------------------------------------------------------ SPSC queue
bool CommandQueue::push (const Command& c) noexcept
{
    const auto h = head.load (relaxed);
    if (h - tail.load (std::memory_order_acquire) >= (uint32_t) SIZE) return false;
    buf[h % SIZE] = c;
    head.store (h + 1, std::memory_order_release);
    return true;
}

bool CommandQueue::pop (Command& c) noexcept
{
    const auto t = tail.load (relaxed);
    if (t == head.load (std::memory_order_acquire)) return false;
    c = buf[t % SIZE];
    tail.store (t + 1, std::memory_order_release);
    return true;
}

// ------------------------------------------------------------------ setup
LaukiDSP::LaukiDSP()
{
    for (int s = 0; s < MAX_PADS; ++s)
    {
        pads.te[s].store (1.0f, relaxed);
        pads.smp[s].store (-1, relaxed);
        order[s].store (-1, relaxed);
        status.loopPhase[s].store (-1.0f, relaxed);
        status.loopFrac[s].store (1.0f, relaxed);
    }
    noteSlot.fill (-1);
    for (auto& s : samples) s.store (nullptr, relaxed);
    prepare (44100.0);
}

void LaukiDSP::prepare (double sampleRate) noexcept
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;   // some hosts call with 0 Hz at first
    kPad = (float) (1.0 - std::exp (-CHUNK / (TAU_PAD * sr)));
    kMaster = (float) (1.0 - std::exp (-1.0 / (TAU_MASTER * sr)));
    attStep = (float) (1.0 / (ATTACK_S * sr));
    dkStep = (float) (1.0 / (DECLICK_S * sr));
    endFadeN = END_FADE_S * sr;
    relMulOne = (float) std::pow ((double) REL_FLOOR, 1.0 / (REL_ONESHOT_S * sr));
    relMulLoop = (float) std::pow ((double) REL_FLOOR, 1.0 / (REL_LOOP_S * sr));
    statusEvery = (int) std::lround (sr / STATUS_HZ);
}

void LaukiDSP::reset() noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v) { vOn[v] = 0; vData[v] = nullptr; }
    actLen = 0;
    noteSlot.fill (-1);
    statusDirty = true;
}

// ------------------------------------------------------------------ commands
void LaukiDSP::handle (const Command& m) noexcept
{
    if (m.cseq) cseq = m.cseq;
    switch (m.type)
    {
        case Command::Trig:    trigger (m.slot, m.arg != 0, false, m.phase); break;
        case Command::Stop:    stopPad (m.slot, m.arg); break;
        case Command::StopAll: stopAll(); break;
        case Command::PadDel:
            stopPad (m.slot, 3);
            removeFromAct (m.slot);
            for (auto& s : noteSlot) if (s == m.slot) s = -1;   // the slot may be used again before the note off
            break;
    }
}

void LaukiDSP::midiEvent (uint8_t b0, uint8_t b1, uint8_t b2) noexcept
{
    const int st = b0 & 0xf0;
    if (st == 0x90 && b2 > 0)
    {
        const int idx = b1 - MIDI_BASE_NOTE;
        if (idx >= 0 && idx < orderLen.load (relaxed))
        {
            const int slot = order[idx].load (relaxed);
            trigger (slot, false, true);
            noteSlot[b1 & 127] = slot >= 0 && slot < MAX_PADS && pads.gate[slot].load (relaxed) ? slot : -1;
        }
    }
    else if (st == 0x80 || st == 0x90)   // note off (or velocity 0): only gate pads care
    {
        auto& slot = noteSlot[b1 & 127];
        if (slot >= 0) stopPad (slot, 3);
        slot = -1;
    }
    else if (st == 0xb0 && (b1 == 120 || b1 == 123))
    {
        stopAll();
    }
}

// ------------------------------------------------------------------ trigger
void LaukiDSP::trigger (int slot, bool force, bool fromMidi, float phase) noexcept
{
    if (slot < 0 || slot >= MAX_PADS || ! pads.used[slot].load (relaxed)) return;
    const int sid = pads.smp[slot].load (relaxed);
    if (sid < 0 || sid >= MAX_SAMPLES) return;
    const SampleData* d = samples[sid].load (std::memory_order_acquire);
    if (d == nullptr || d->len < 2) return;

    // As in the Boss SP-303: a press on a sounding loop stops it; on a one-shot, or with Gate, it starts again.
    // A pad has one sound at a time: the one before fades out.
    const bool isLoop = pads.loop[slot].load (relaxed) != 0;
    const bool stops = isLoop && ! force && ! pads.gate[slot].load (relaxed) && findLoopVoice (slot) >= 0;
    releasePad (slot);
    if (stops) { removeFromAct (slot); return; }
    registerActive (slot);
    startVoice (slot, d, isLoop, isLoop ? phase : 0.0f);

    if (fromMidi)   // the pad flashes (and rings) for loops too (owner request; the web worklet only for one-shots)
    {
        const auto h = status.flashHead.load (relaxed);
        if (h - status.flashTail.load (std::memory_order_acquire) < status.flash.size())
        {
            status.flash[h % status.flash.size()].store (slot, relaxed);
            status.flashHead.store (h + 1, std::memory_order_release);
        }
    }
    statusDirty = true;
}

void LaukiDSP::registerActive (int slot) noexcept
{
    removeFromAct (slot);
    while (actLen >= MAX_ACTIVE_PADS)
    {
        const int oldest = act[0];
        for (int i = 1; i < actLen; ++i) act[i - 1] = act[i];
        --actLen;
        if (oldest != slot) stopPad (oldest, 3);
    }
    act[actLen++] = slot;
}

void LaukiDSP::releasePad (int slot) noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
        if (vOn[v] && vPad[v] == slot) release (v);
}

void LaukiDSP::removeFromAct (int slot) noexcept
{
    int w = 0;
    for (int i = 0; i < actLen; ++i)
        if (act[i] != slot) act[w++] = act[i];
    actLen = w;
}

void LaukiDSP::removeFromActIfSilent (int slot) noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
        if (vOn[v] && vPad[v] == slot && ! vRls[v]) return;
    removeFromAct (slot);
}

int LaukiDSP::findLoopVoice (int slot) const noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
        if (vOn[v] && vPad[v] == slot && vLoop[v] && ! vRls[v]) return v;
    return -1;
}

void LaukiDSP::stopPad (int slot, int mask) noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
    {
        if (! vOn[v] || vPad[v] != slot) continue;
        if ((vLoop[v] ? 1 : 2) & mask) release (v);
    }
    removeFromActIfSilent (slot);
}

void LaukiDSP::stopAll() noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
        if (vOn[v]) release (v);
    actLen = 0;
}

void LaukiDSP::release (int v) noexcept
{
    if (vRls[v]) return;
    vRls[v] = 1;
    vRelMul[v] = vLoop[v] ? relMulLoop : relMulOne;
    statusDirty = true;
}

void LaukiDSP::kill (int v) noexcept
{
    vOn[v] = 0;
    vData[v] = nullptr;
    statusDirty = true;
    removeFromActIfSilent (vPad[v]);
}

int LaukiDSP::allocVoice() noexcept
{
    for (int v = 0; v < MAX_VOICES; ++v)
        if (! vOn[v]) return v;
    // Stealing: first the quietest voice in release; if none, the oldest one
    int best = -1;
    float bestRel = 2.0f;
    for (int v = 0; v < MAX_VOICES; ++v)
        if (vRls[v] && vRel[v] < bestRel) { bestRel = vRel[v]; best = v; }
    if (best < 0)
    {
        double oldest = 1e300;
        for (int v = 0; v < MAX_VOICES; ++v)
            if (vAge[v] < oldest) { oldest = vAge[v]; best = v; }
    }
    kill (best);
    return best;
}

void LaukiDSP::region (int p, const SampleData& d, double& rs, double& re) const noexcept
{
    const double len = d.len;
    rs = pads.ts[p].load (relaxed) * len;
    re = pads.te[p].load (relaxed) * len;
    const double minLen = std::min (len, std::max ({ MIN_REGION_FRAC * len, MIN_REGION_S * d.sr, 2.0 }));
    if (re - rs < minLen) { re = std::min (len, rs + minLen); rs = std::max (0.0, re - minLen); }
}

float LaukiDSP::nextRandom() noexcept   // xorshift32
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float) ((double) rng / 2147483648.0 - 1.0);
}

void LaukiDSP::startVoice (int slot, const SampleData* d, bool isLoop, float phase) noexcept
{
    const int v = allocVoice();
    double rs, re;
    region (slot, *d, rs, re);
    vOn[v] = 1; vPad[v] = slot; vData[v] = d; vLoop[v] = isLoop ? 1 : 0;
    vPos[v] = pads.rev[slot].load (relaxed) ? re : rs;
    vAge[v] = ++ageCounter;
    vFirst[v] = 1;
    vAtt[v] = 0; vRel[v] = 1; vRls[v] = 0;
    vDk[v] = 1; vDkDir[v] = 0;
    vGapPos[v] = -1; vGapOn[v] = 0;
    vTailLeft[v] = 0;
    vRnd[v] = nextRandom();
    vStart[v] = std::clamp (phase, 0.0f, 0.9999f);
}

// ------------------------------------------------------------------ voice render
void LaukiDSP::renderVoice (int v, float* outL, float* outR, int n, const Params& prm) noexcept
{
    const SampleData* d = vData[v];
    if (d == nullptr) { kill (v); return; }
    const int p = vPad[v];
    const int len = d->len;
    const bool stereo = d->stereo;
    const float* s0 = d->c0.data();
    const float* s1 = stereo ? d->c1.data() : s0;
    const bool loop = vLoop[v] == 1;
    float m4[4];
    const int mi = v * 4;
    const float pmin = prm.pitchMin, pmax = std::max (prm.pitchMax, pmin + 1.0f), span = pmax - pmin;
    const bool xfadeOn = prm.loopXfade;

    for (int off = 0; off < n; off += CHUNK)
    {
        const int m = std::min (CHUNK, n - off);

        // Region and direction (live)
        double rs, re;
        region (p, *d, rs, re);
        const double L = re - rs;
        const int dir = pads.rev[p].load (relaxed) ? -1 : 1;
        const double head0 = dir > 0 ? rs : re;
        const double end = dir > 0 ? re : rs;
        const double gapN = loop ? std::clamp ((double) pads.gap[p].load (relaxed), 0.0, LOOP_GAP_MAX_S) * sr : 0.0;

        // Control targets (live)
        // The random detune (cents) goes in after the grid: around the note that sounds, whatever the grid
        const float baseSt = pmin + (pads.y[p].load (relaxed) + 1.0f) * 0.5f * span;
        const float detune = std::clamp (pads.detune[p].load (relaxed), 0.0f, DETUNE_MAX_ST);
        auto targetRate = [&]
        {
            const double st = quantisePitch (prm.pitchGrid, prm.scale, baseSt, pmin, pmax) + vRnd[v] * detune;
            return (float) (std::pow (2.0, st / 12.0) * d->sr / sr);
        };
        const float rateT = targetRate();
        const float gainT = pads.gain[p].load (relaxed);
        const float panT = clamp1 (pads.x[p].load (relaxed));

        if (vFirst[v])
        {
            vFirst[v] = 0;
            vRate[v] = rateT; vGain[v] = gainT; vPan[v] = panT;
            panMatrix (panT, stereo, m4);
            for (int k = 0; k < 4; ++k) vM[mi + k] = m4[k];
            vGapOn[v] = gapN > 0;
            if (vStart[v] > 0 && rateT > 0)   // a loop that goes on from where it was
            {
                const double regionN = L / rateT, at = vStart[v] * (regionN + gapN);
                if (at < regionN) vPos[v] = head0 + dir * at * rateT;
                else vGapPos[v] = at - regionN;
            }
        }

        // One-pole at the end of the chunk, linear interpolation inside
        const float k = m == CHUNK ? kPad : (float) (1.0 - std::exp (-m / (TAU_PAD * sr)));
        const float r0 = vRate[v], g0 = vGain[v];
        const float r1 = r0 + k * (rateT - r0), g1 = g0 + k * (gainT - g0);
        const float pan1 = vPan[v] + k * (panT - vPan[v]);
        panMatrix (pan1, stereo, m4);
        const float a0 = vM[mi], b0 = vM[mi + 1], c0 = vM[mi + 2], d0 = vM[mi + 3];
        const float inv = 1.0f / (float) m;
        float dr = (r1 - r0) * inv;
        const float dg = (g1 - g0) * inv;
        const float da = (m4[0] - a0) * inv, db = (m4[1] - b0) * inv, dc = (m4[2] - c0) * inv, dd = (m4[3] - d0) * inv;
        vRate[v] = r1; vGain[v] = g1; vPan[v] = pan1;
        for (int q = 0; q < 4; ++q) vM[mi + q] = m4[q];

        double pos = vPos[v];
        float att = vAtt[v], rel = vRel[v], dk = vDk[v];
        int dkDir = vDkDir[v];
        const bool rls = vRls[v] == 1;
        const float relMul = vRelMul[v];

        // Silence between repetitions. Whether this repetition ends in a gap (fade out) or wraps
        // is not changed in its last milliseconds, where the switch would click.
        double gapPos = vGapPos[v];
        bool gapOn = vGapOn[v] != 0;
        const double xfadeN = (loop && xfadeOn) ? std::min (XFADE_S * d->sr, XFADE_MAX_FRAC * L) : 0.0;
        const double edge = r0 * endFadeN + std::max (r0, r1) * m;
        if (gapPos >= 0 || (end - pos) * dir > edge) gapOn = gapN > 0;
        double tailPos = vTailPos[v], tailStep = vTailStep[v], tailLeft = vTailLeft[v], tailLen = vTailLen[v];

        // Playhead outside the region (the region changed): 2 ms fade and
        // loop → jump to the start / one-shot → end.
        if (dkDir == 0 && gapPos < 0)
        {
            const double dist0 = (end - pos) * dir;
            if (dist0 <= 0 || dist0 > L + 1e-9) dkDir = -1;
        }

        float r = r0, g = g0, a = a0, b = b0, c = c0, e = d0;
        bool alive = true;
        // a new repetition: new detune, at once (no glide from the last one)
        auto newRepetition = [&]
        {
            if (detune <= 0) return;
            vRnd[v] = nextRandom();
            r = vRate[v] = targetRate();
            dr = 0;
        };
        for (int i = 0; i < m; ++i)
        {
            r += dr; g += dg; a += da; b += db; c += dc; e += dd;

            if (gapPos >= 0)   // silent; then the next repetition starts with the usual fade-in
            {
                if (rls) { alive = false; break; }
                gapPos += 1.0;
                if (gapPos >= gapN)
                {
                    newRepetition();
                    pos = head0 + dir * r * std::min (1.0, gapPos - gapN);
                    gapPos = -1; att = 0; dk = 1; dkDir = 0;
                    gapOn = gapN > 0;
                }
                continue;
            }

            float env = att;
            if (att < 1.0f) { att += attStep; if (att > 1.0f) att = 1.0f; }
            if (rls) { rel *= relMul; if (rel < REL_FLOOR) { alive = false; break; } env *= rel; }
            if (dkDir != 0)
            {
                dk += (float) dkDir * dkStep;
                if (dk <= 0.0f)
                {
                    if (! loop) { alive = false; break; }
                    dk = 0.0f; dkDir = 1; pos = head0;
                }
                else if (dk >= 1.0f) { dk = 1.0f; dkDir = 0; }
                env *= dk;
            }

            double dist = (end - pos) * dir;
            float sL = hermite (s0, len, pos);
            float sR = stereo ? hermite (s1, len, pos) : sL;
            if (tailLeft > 0)   // equal-power crossfade: the pass that ended, under the start of this one
            {
                const double t = 1.0 - tailLeft / tailLen, tp = mirrored (tailPos, len);
                const float fo = (float) std::cos (t * HALF_PI), fi = (float) std::sin (t * HALF_PI);
                sL = sL * fi + hermite (s0, len, tp) * fo;
                sR = stereo ? sR * fi + hermite (s1, len, tp) * fo : sL;
                tailPos += tailStep;
                tailLeft -= std::abs (tailStep);
            }
            if ((! loop || gapOn) && dkDir == 0)
            {
                const double fadeN = loop ? std::min (r * endFadeN, 0.25 * L) : r * endFadeN;
                if (dist < fadeN) env *= (float) (dist / fadeN);
            }

            const float gl = g * env;
            outL[off + i] += gl * (a * sL + b * sR);
            outR[off + i] += gl * (c * sL + e * sR);

            pos += r * dir;
            dist = (end - pos) * dir;
            if (dist <= 0)
            {
                if (loop && gapOn)
                {
                    gapPos = -dist / r;
                    dk = 1; dkDir = 0;
                }
                else if (loop)
                {
                    gapOn = gapN > 0;   // from the next repetition on
                    double over = -dist;
                    if (over >= L) over = std::fmod (over, L);
                    tailLen = xfadeN; tailLeft = xfadeN - over;   // it goes on where it was, at its own speed
                    tailPos = pos; tailStep = r * dir;
                    pos = head0 + dir * over;                     // no time is lost: the crossfade is after the loop point
                    newRepetition();
                }
                else if (dkDir == 0) { alive = false; break; }
            }
        }
        if (! alive) { kill (v); return; }
        vPos[v] = pos; vAtt[v] = att; vRel[v] = rel; vDk[v] = dk; vDkDir[v] = (int8_t) dkDir;
        vGapPos[v] = gapPos; vGapOn[v] = gapOn ? 1 : 0;
        vTailPos[v] = tailPos; vTailStep[v] = tailStep; vTailLeft[v] = tailLeft; vTailLen[v] = tailLen;
    }
}

// ------------------------------------------------------------------ processBlock
void LaukiDSP::process (float* outL, float* outR, int n, const Params& given,
                        const MidiEvent* midi, int numMidi) noexcept
{
    // A NaN from the host must not get into what glides (the master, the rate of a voice): it would never come out again
    Params prm = given;
    auto number = [] (float& x, float last) { if (! std::isfinite (x)) x = last; };
    number (prm.masterDb, good.masterDb); number (prm.pitchMin, good.pitchMin); number (prm.pitchMax, good.pitchMax);
    good = prm;

    Command c;
    while (queue.pop (c)) handle (c);

    std::fill (outL, outL + n, 0.0f);
    std::fill (outR, outR + n, 0.0f);

    const float mT = dbToGain (prm.masterDb);

    // Render in segments between MIDI events (sample-accurate)
    bool any = false;
    int pos = 0, ev = 0;
    while (pos < n)
    {
        while (ev < numMidi && midi[ev].pos <= pos)
        {
            midiEvent (midi[ev].b0, midi[ev].b1, midi[ev].b2);
            ++ev;
        }
        const int segEnd = ev < numMidi ? std::min (n, std::max (pos + 1, midi[ev].pos)) : n;
        const int len = segEnd - pos;
        for (int v = 0; v < MAX_VOICES; ++v)
        {
            if (! vOn[v]) continue;
            any = true;
            renderVoice (v, outL + pos, outR + pos, len, prm);
        }
        pos = segEnd;
    }
    while (ev < numMidi) { midiEvent (midi[ev].b0, midi[ev].b1, midi[ev].b2); ++ev; }

    // Master (per-sample one-pole)
    float mg = mGain;
    for (int i = 0; i < n; ++i)
    {
        mg += kMaster * (mT - mg);
        outL[i] *= mg; outR[i] *= mg;
    }
    mGain = mg;

    // Status to the UI
    statusCount += n;
    if (statusDirty || statusCount >= statusEvery)
    {
        if (statusDirty || any || lastActive) publishStatus();
        lastActive = any;
        statusDirty = false;
        statusCount = 0;
    }
}

void LaukiDSP::meter (const float* L, const float* R, int n) noexcept
{
    auto keep = [n] (const float* x, std::atomic<float>& peak)
    {
        float top = 0;
        for (int i = 0; i < n; ++i) top = std::max (top, std::abs (x[i]));
        float cur = peak.load (relaxed);   // the maximum since the last read: the UI does exchange(0)
        while (top > cur && ! peak.compare_exchange_weak (cur, top, relaxed)) {}
    };
    keep (L, status.peakL);
    keep (R != nullptr ? R : L, status.peakR);
}

void LaukiDSP::publishStatus() noexcept
{
    std::fill (stPhase.begin(), stPhase.end(), -1.0f);
    std::fill (stDps.begin(), stDps.end(), 0.0f);
    std::fill (stFrac.begin(), stFrac.end(), 1.0f);
    std::fill (stShot.begin(), stShot.end(), 0.0f);
    std::fill (stOne.begin(), stOne.end(), (uint8_t) 0);
    int retired = 0;
    for (int v = 0; v < MAX_VOICES; ++v)
    {
        if (! vOn[v]) continue;
        if (vData[v] != nullptr && vData[v]->retired.load (relaxed)) ++retired;
        if (vRls[v]) continue;
        const int p = vPad[v];
        if (vLoop[v])
        {
            double rs, re;
            region (p, *vData[v], rs, re);
            const double L = re - rs;
            double ph = pads.rev[p].load (relaxed) ? (re - vPos[v]) / L : (vPos[v] - rs) / L;
            ph = std::clamp (ph, 0.0, 1.0);
            // phase of the whole cycle: the region, then the gap
            const double gap = std::clamp ((double) pads.gap[p].load (relaxed), 0.0, LOOP_GAP_MAX_S);
            const double regionS = vRate[v] > 0 ? L / (vRate[v] * sr) : 0.0;
            const double cycleS = regionS + gap;
            if (regionS > 0 && gap > 0)
            {
                stFrac[p] = (float) (regionS / cycleS);
                ph = vGapPos[v] >= 0 ? std::min (1.0, (regionS + vGapPos[v] / sr) / cycleS) : ph * regionS / cycleS;
            }
            stPhase[p] = (float) ph;
            stDps[p] = regionS > 0 ? (float) (1.0 / cycleS) : 0.0f;
        }
        else
        {
            double rs, re;
            region (p, *vData[v], rs, re);
            const double L = re - rs;
            stOne[p] = 1;
            stShot[p] = (float) std::clamp ((pads.rev[p].load (relaxed) ? re - vPos[v] : vPos[v] - rs) / L, 0.0, 1.0);
            stDps[p] = (float) (vRate[v] * sr / L);
        }
    }
    for (int p = 0; p < MAX_PADS; ++p)
    {
        status.loopPhase[p].store (stPhase[p], relaxed);
        status.loopDps[p].store (stDps[p], relaxed);
        status.loopFrac[p].store (stFrac[p], relaxed);
        status.oneShot[p].store (stOne[p], relaxed);
        status.shotPhase[p].store (stShot[p], relaxed);
    }
    status.retiredRefs.store (retired, relaxed);
    status.cseq.store (cseq, relaxed);
    status.serial.fetch_add (1, std::memory_order_release);
}

} // namespace lauki
