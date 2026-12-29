#include "Model.h"
#include "BinaryData.h"

#include <cmath>

namespace lauki
{

using namespace juce;

static constexpr auto relaxed = std::memory_order_relaxed;
static const char* SESSION_APP_ID = "Lauki";
static constexpr int SESSION_VERSION = 2;

// ================================================================ parameters
AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : PARAMS)
    {
        const ParameterID pid { d.id, 1 };
        switch (d.kind)
        {
            case ParamDef::Float:
                layout.add (std::make_unique<AudioParameterFloat> (pid, d.name,
                    NormalisableRange<float> (d.min, d.max, d.step), d.def,
                    AudioParameterFloatAttributes().withLabel (d.unit)
                        .withStringFromValueFunction ([] (float v, int) { return v <= -60.0f ? String ("-inf") : String (v, 1); })));
                break;
            case ParamDef::Int:
                layout.add (std::make_unique<AudioParameterInt> (pid, d.name, (int) d.min, (int) d.max, (int) d.def,
                    AudioParameterIntAttributes().withLabel (d.unit)));
                break;
            case ParamDef::Bool:
                layout.add (std::make_unique<AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
            case ParamDef::Choice:
                layout.add (std::make_unique<AudioParameterChoice> (pid, d.name, choiceNames (d.id), (int) d.def));
                break;
        }
    }
    return layout;
}

StringArray choiceNames (const char* paramId)
{
    StringArray names;
    if (String (paramId) == "pitchGrid") for (auto* n : kPitchGridNames) names.add (n);
    if (String (paramId) == "scale")     for (const auto& sc : kScales) names.add (sc.name);
    return names;
}

static void setParam (AudioProcessorValueTreeState& apvts, const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

// ================================================================ formatos
String formatDb (float db)
{
    if (db <= -60.0f) return String::fromUTF8 ("-\xe2\x88\x9e dB");
    return (db > 0 ? "+" : "") + String (db, 1) + " dB";
}

String formatPitch (float st)
{
    const int cents = (int) std::lround (st * 100.0f);
    return (st > 0 ? "+" : "") + String (st, 1) + " st (" + (cents > 0 ? "+" : "") + String (cents) + " ct)";
}

String formatPan (float pan)
{
    if (std::abs (pan) < 0.02f) return "C (0.00)";
    const int pct = (int) std::lround (std::abs (pan) * 100.0f);
    return pan < 0 ? "L " + String (pct) + "% (" + String (pan, 2) + ")"
                   : "R " + String (pct) + "% (+" + String (pan, 2) + ")";
}

static String colourToHex (Colour c) { return "#" + c.toDisplayString (false).toLowerCase(); }
static Colour hexToColour (const String& s, Colour fallback)
{
    auto t = s.trim().toLowerCase();
    if (t.startsWithChar ('#')) t = t.substring (1);
    if (t.length() == 3) t = String::charToString (t[0]) + t[0] + t[1] + t[1] + t[2] + t[2];
    if (t.length() != 6 || ! t.containsOnly ("0123456789abcdef")) return fallback;
    return Colour::fromString ("ff" + t);
}

static double clampNum (const var& v, double lo, double hi, double fallback)
{
    if (! (v.isDouble() || v.isInt() || v.isInt64() || v.isBool())) return fallback;
    const double n = (double) v;
    return std::isfinite (n) ? jlimit (lo, hi, n) : fallback;
}

// ================================================================ Model
Model::Model (LaukiDSP& d, AudioProcessorValueTreeState& a) : dsp (d), apvts (a)
{
    formats.registerBasicFormats();
    for (int s = MAX_PADS - 1; s >= 0; --s) freeSlots.push_back (s);
    for (int s = MAX_SAMPLES - 1; s >= 0; --s) freeSampleSlots.push_back (s);
    populateInitialGrid();
    // The first start: a sound on every pad. A saved state comes after this and has its own library (fromValueTree).
    if (auto* item = addBuiltInSound())
    {
        for (auto& p : pads) { p.sampleId = item->id; p.name = item->name.substring (0, 20); }
        lastSelectedSampleId = item->id;
        stoppedLoops = { { selectedPadId, 0.0f } };   // so that Play sounds too, not only a click
        syncPads();
    }
    sessionStore.looksValid = [] (const var& v) { const auto* arr = v["pads"].getArray(); return arr != nullptr && ! arr->isEmpty(); };
    sessionStore.snapshot = [this] { return toSessionJson(); };
    sessionStore.apply = [this] (const var& data, const File& file)
    {
        String err;
        if (applySessionJson (data, err, file)) return true;   // it toasts what it loaded (and what is missing)
        notifyToast (err, true);
        return false;
    };
    // the four presets (guide §5): in the menu from the first start, without samples
    sessionStore.addPreset ("1 Calm.json",    BinaryData::_1_Calm_json,    BinaryData::_1_Calm_jsonSize);
    sessionStore.addPreset ("2 Rhythm.json",  BinaryData::_2_Rhythm_json,  BinaryData::_2_Rhythm_jsonSize);
    sessionStore.addPreset ("3 Melody.json",  BinaryData::_3_Melody_json,  BinaryData::_3_Melody_jsonSize);
    sessionStore.addPreset ("4 Extreme.json", BinaryData::_4_Extreme_json, BinaryData::_4_Extreme_jsonSize);
    startTimerHz (15);
}

Model::~Model()
{
    stopTimer();
    recorder.stop();   // the file stays on disk; it is not loaded any more
    loader.removeAllJobs (true, 5000);
}

Pad* Model::getPad (int id)
{
    for (auto& p : pads) if (p.id == id) return &p;
    return nullptr;
}

int Model::padIndex (int id) const
{
    for (size_t i = 0; i < pads.size(); ++i) if (pads[i].id == id) return (int) i + 1;
    return 0;
}

SampleItem* Model::getSample (int id)
{
    if (id <= 0) return nullptr;
    for (auto& s : library) if (s->id == id) return s.get();
    return nullptr;
}

std::vector<Pad*> Model::targetPads()
{
    std::vector<Pad*> out;
    for (auto& p : pads) if (selectedIds.count (p.id)) out.push_back (&p);
    return out;
}

std::vector<Pad*> Model::cardTargets()
{
    if (! selectedIds.empty()) return targetPads();
    std::vector<Pad*> out;
    for (auto& p : pads) out.push_back (&p);
    return out;
}

void Model::setCardVolume (float shown)
{
    const auto targets = cardTargets();
    if (targets.empty()) return;
    bool fresh = volBase.size() != targets.size();
    for (size_t i = 0; ! fresh && i < targets.size(); ++i)
    {
        const float expect = jlimit (-60.0f, 6.0f, volBase[i].second + (volLastSet - volBaseMax));
        fresh = targets[i]->id != volBase[i].first || std::abs (targets[i]->volumeDb - expect) > 0.001f;
    }
    if (fresh)
    {
        volBase.clear();
        volBaseMax = -60.0f;
        for (auto* p : targets) { volBase.push_back ({ p->id, p->volumeDb }); volBaseMax = std::max (volBaseMax, p->volumeDb); }
        volLastSet = volBaseMax;
    }
    std::vector<int> ids;
    for (size_t i = 0; i < targets.size(); ++i)
    {
        targets[i]->volumeDb = jlimit (-60.0f, 6.0f, volBase[i].second + (shown - volBaseMax));   // not rounded: pixel by pixel
        ids.push_back (targets[i]->id);
    }
    volLastSet = shown;
    padsChanged (ids);
}

float Model::pitchMin() const { return apvts.getRawParameterValue ("pitchMin")->load(); }
float Model::pitchMax() const { return std::max (apvts.getRawParameterValue ("pitchMax")->load(), pitchMin() + 1.0f); }
float Model::semitonesOf (const Pad& p) const { return pitchMin() + (p.y + 1.0f) * 0.5f * (pitchMax() - pitchMin()); }
float Model::soundingSemitonesOf (const Pad& p) const
{
    return (float) quantisePitch (pitchGrid(), scaleIndex(), semitonesOf (p), pitchMin(), pitchMax());
}

PitchGrid Model::pitchGrid() const { return pitchGridFromIndex ((int) std::lround (apvts.getRawParameterValue ("pitchGrid")->load())); }
int Model::scaleIndex() const { return clampScale ((int) std::lround (apvts.getRawParameterValue ("scale")->load())); }
void Model::setPitchGrid (PitchGrid g) { setParam (apvts, "pitchGrid", (float) (int) g); }
void Model::setScale (int index) { setParam (apvts, "scale", (float) clampScale (index)); }

float Model::snapNormY (float ny, int centsStep) const
{
    const float lo = pitchMin(), hi = pitchMax();
    const float st = lo + (ny + 1) * 0.5f * (hi - lo);
    switch (pitchGrid())
    {
        case PitchGrid::Off:      return ny;
        case PitchGrid::Cents:    return normYForSemitones (jlimit (lo * 100.0f, hi * 100.0f, std::round (st * 100.0f / centsStep) * centsStep) / 100.0f);
        case PitchGrid::Scale:    return normYForSemitones ((float) snapToScale (st, scaleIndex(), lo, hi));
        case PitchGrid::Harmonic: return normYForSemitones ((float) snapToHarmonic (st, lo, hi));
    }
    return ny;
}

float Model::normYForSemitones (float st) const
{
    const float span = pitchMax() - pitchMin();
    return span <= 0 ? 0.0f : jlimit (-1.0f, 1.0f, (st - pitchMin()) / span * 2.0f - 1.0f);
}

// ---------------------------------------------------------------- DSP bridge
int Model::allocSlot()
{
    if (freeSlots.empty()) return -1;
    const int s = freeSlots.back();
    freeSlots.pop_back();
    return s;
}

void Model::freeSlot (int s) { if (s >= 0) freeSlots.push_back (s); }

void Model::padChanged (Pad& p)
{
    if (p.slot < 0) p.slot = allocSlot();
    if (p.slot < 0) return;
    auto& t = dsp.pads;
    const int s = p.slot;
    const auto* item = getSample (p.sampleId);
    t.x[s].store (p.x, relaxed);
    t.y[s].store (p.y, relaxed);
    t.gain[s].store (p.muted ? 0.0f : dbToGain (p.volumeDb), relaxed);
    t.loop[s].store (p.loop ? 1 : 0, relaxed);
    t.rev[s].store (p.reverse ? 1 : 0, relaxed);
    t.gate[s].store (p.gate ? 1 : 0, relaxed);
    t.gap[s].store (p.loopGap, relaxed);
    t.detune[s].store (p.detune, relaxed);
    t.ts[s].store (p.trimStart, relaxed);
    t.te[s].store (p.trimEnd, relaxed);
    t.smp[s].store (item != nullptr ? item->dspSlot : -1, relaxed);
    t.used[s].store (1, std::memory_order_release);
}

void Model::padsChanged (const std::vector<int>& ids)
{
    for (int id : ids) if (auto* p = getPad (id)) padChanged (*p);
    listeners.call ([&ids] (Listener& l) { l.padsChanged (ids); });
}

void Model::syncPads()
{
    std::set<int> alive;
    for (auto& p : pads) alive.insert (p.id);
    // slots of deleted pads
    std::vector<int> used (MAX_PADS, -1);
    for (auto& p : pads) if (p.slot >= 0) used[(size_t) p.slot] = p.id;
    for (int s = 0; s < MAX_PADS; ++s)
    {
        if (used[(size_t) s] >= 0 || ! dsp.pads.used[s].load (relaxed)) continue;
        dsp.pads.used[s].store (0, relaxed);
        sendCmd (Command::PadDel, s, 0);
        freeSlot (s);
    }
    for (auto it = activeLoops.begin(); it != activeLoops.end();)
        it = alive.count (it->first) ? std::next (it) : activeLoops.erase (it);
    for (auto it = activeVoices.begin(); it != activeVoices.end();)
        it = alive.count (it->first) ? std::next (it) : activeVoices.erase (it);
    for (size_t i = 0; i < pads.size(); ++i)
    {
        padChanged (pads[i]);
        dsp.order[(int) i].store (pads[i].slot, relaxed);
    }
    dsp.orderLen.store ((int32_t) pads.size(), std::memory_order_release);
    listeners.call ([] (Listener& l) { l.padsStructureChanged(); });
}

void Model::sendCmd (Command::Type t, int slot, int arg, float phase)
{
    Command c { t, slot, arg, cseqSent + 1, phase };
    if (dsp.pushCommand (c)) ++cseqSent;
}

float Model::getLoopPhase (int id) const
{
    auto it = activeLoops.find (id);
    if (it == activeLoops.end()) return -1.0f;
    const double ph = cyclePhase (it->second), frac = it->second.frac;
    return ph < frac ? (float) jlimit (0.0, 0.9999, ph / frac) : 0.0f;
}

float Model::getShotPhase (int id) const
{
    auto it = activeVoices.find (id);
    if (it == activeVoices.end()) return -1.0f;
    const auto& l = it->second;
    return (float) jlimit (0.0, 0.9999, l.ph + l.dps * (Time::getMillisecondCounterHiRes() - l.t) / 1000.0);
}

void Model::setPlayPhaseForTest (int id, float phase, float frac)
{
    for (auto* playing : { &activeLoops, &activeVoices })
        if (auto it = playing->find (id); it != playing->end()) it->second = { phase, 0.0f, 0.0, frac };
}

float Model::getLoopGapPhase (int id) const
{
    auto it = activeLoops.find (id);
    if (it == activeLoops.end()) return -1.0f;
    const double ph = cyclePhase (it->second), frac = it->second.frac;
    return ph < frac ? -1.0f : (float) ((ph - frac) / (1.0 - frac));
}

double Model::cyclePhase (const LoopInfo& l) const
{
    const double ph = l.ph + l.dps * (Time::getMillisecondCounterHiRes() - l.t) / 1000.0;
    return jlimit (0.0, 0.9999, ph - std::floor (ph));   // < 1, so frac = 1 (no gap) is never "in the gap"
}

void Model::takePeaks (float& l, float& r)
{
    l = dsp.status.peakL.exchange (0.0f, relaxed);
    r = dsp.status.peakR.exchange (0.0f, relaxed);
}

void Model::timerCallback()
{
    if (recorder.reachedLimit() && isRecorderActive())
    {
        stopRecorder();
        notifyToast ("Recording stopped at the " + String ((int) kRecMaxSeconds) + " s limit.");
    }
    auto& st = dsp.status;
    const auto serial = st.serial.load (std::memory_order_acquire);
    if (serial != lastSerial)
    {
        lastSerial = serial;
        const double now = Time::getMillisecondCounterHiRes();
        const bool trust = st.cseq.load (relaxed) >= cseqSent;
        std::vector<int> changed;
        for (auto& p : pads)
        {
            if (p.slot < 0) continue;
            const float ph = st.loopPhase[p.slot].load (relaxed);
            const float frac = st.loopFrac[p.slot].load (relaxed);
            const bool had = activeLoops.count (p.id) > 0;
            if (trust)
            {
                if (ph >= 0) { activeLoops[p.id] = { ph, st.loopDps[p.slot].load (relaxed), now, frac }; if (! had) changed.push_back (p.id); }
                else if (had) { activeLoops.erase (p.id); changed.push_back (p.id); }
                if (st.oneShot[p.slot].load (relaxed)) activeVoices[p.id] = { st.shotPhase[p.slot].load (relaxed), st.loopDps[p.slot].load (relaxed), now, 1.0f };
                else activeVoices.erase (p.id);
            }
            else if (had && ph >= 0)
            {
                activeLoops[p.id] = { ph, st.loopDps[p.slot].load (relaxed), now, frac };
            }
        }
        if (! changed.empty()) listeners.call ([&changed] (Listener& l) { l.padsChanged (changed); });

        if (! graveyard.empty() && serial >= graveyardSerial + 2 && st.retiredRefs.load (relaxed) == 0)
            graveyard.clear();
    }
    // flashes of pads triggered by MIDI
    auto t = st.flashTail.load (relaxed);
    const auto h = st.flashHead.load (std::memory_order_acquire);
    for (; t != h; ++t)
    {
        const int slot = st.flash[t % st.flash.size()].load (relaxed);
        for (auto& p : pads)
            if (p.slot == slot) { const int id = p.id; listeners.call ([id] (Listener& l) { l.padFlash (id); }); }
    }
    st.flashTail.store (t, std::memory_order_release);
}

// ---------------------------------------------------------------- actions
void Model::triggerPadAction (int id, bool forceStart, float loopPhase)
{
    Pad* pad = getPad (id);
    if (pad == nullptr) return;
    // Just imported a sound: the next pad clicked takes it, and starts (even if it had another sample, or was sounding)
    const bool takesArmed = ! forceStart && getSample (armedSampleId) != nullptr && id != armedSkipPadId && pad->sampleId != armedSampleId;
    // a click on a looping pad stops it; with Gate it always starts (its release stops it)
    if (! forceStart && ! takesArmed && isPadLooping (id) && ! pad->gate) { stopLoop (id); return; }

    SampleItem* item = getSample (pad->sampleId);
    if (item == nullptr && pad->pending)
    {
        notifyToast ("Missing sample \"" + pad->pending->name + "\": load it and it will link automatically.", true);
        return;
    }
    if (! forceStart && armedSampleId > 0)
    {
        SampleItem* armed = getSample (armedSampleId);
        if (takesArmed)
        {
            if (isPadLooping (id)) stopLoop (id);
            pad->sampleId = armed->id;
            pad->pending.reset();
            pad->name = armed->name.substring (0, 20);
            pad->trimStart = 0; pad->trimEnd = 1;
            item = armed;
            notifyToast ("Assigned \"" + armed->name + "\" to \"" + pad->name + "\"");
        }
        if (armed == nullptr || id != armedSkipPadId) { armedSampleId = 0; armedSkipPadId = -1; }
    }
    if (item == nullptr)
    {
        SampleItem* fb = getSample (lastSelectedSampleId);
        if (fb == nullptr && ! library.empty()) fb = library.front().get();
        if (fb != nullptr)
        {
            lastSelectedSampleId = fb->id;
            pad->sampleId = fb->id;
            pad->name = fb->name.substring (0, 20);
            pad->trimStart = 0; pad->trimEnd = 1;
            item = fb;
            notifyToast ("Assigned \"" + fb->name + "\" to \"" + pad->name + "\"");
        }
    }
    if (item == nullptr)
    {
        notifyToast ("\"" + pad->name + "\" has no sample assigned. Load or choose one in the right panel.");
        return;
    }
    padChanged (*pad);
    sendCmd (Command::Trig, pad->slot, 1, loopPhase);
    if (pad->loop) activeLoops[id] = { loopPhase, 0.0f, Time::getMillisecondCounterHiRes() };
    else activeVoices[id] = { 0.0f, 0.0f, Time::getMillisecondCounterHiRes() };
    listeners.call ([id] (Listener& l) { l.padFlash (id); });   // flash + ring whenever a pad starts, loops too
    padsChanged ({ id });
}

void Model::stopLoop (int id)
{
    if (! isPadLooping (id)) return;
    if (auto* p = getPad (id)) sendCmd (Command::Stop, p->slot, 1);
    activeLoops.erase (id);
    listeners.call ([id] (Listener& l) { l.padsChanged ({ id }); });
}

void Model::stopVoice (int id)
{
    if (auto* p = getPad (id)) sendCmd (Command::Stop, p->slot, 2);
    activeVoices.erase (id);
}

void Model::stopAll()
{
    sendCmd (Command::StopAll, -1, 0);
    std::vector<int> ids;
    for (auto& [id, info] : activeLoops) ids.push_back (id);
    activeLoops.clear();
    activeVoices.clear();
    listeners.call ([&ids] (Listener& l) { l.padsChanged (ids); });
}

void Model::togglePlay()
{
    if (isPlaying())
    {
        // with only one-shots sounding, the loops of the last time stay remembered
        std::vector<StoppedLoop> loopsOn;
        for (auto& p : pads) if (isPadLooping (p.id) && ! p.gate) loopsOn.push_back ({ p.id, (float) cyclePhase (activeLoops[p.id]) });
        if (! loopsOn.empty()) stoppedLoops = std::move (loopsOn);
        stopAll();
        return;
    }
    std::vector<StoppedLoop> again;       // a pad may have been deleted, left without sound or taken out of Loop since then
    for (auto& l : stoppedLoops)
        if (auto* p = getPad (l.id); p != nullptr && p->loop && getSample (p->sampleId) != nullptr) again.push_back (l);
    if (again.empty()) { notifyToast ("Nothing to play again: click a pad. Stop remembers the loops that are on."); return; }
    // each from where it was, not all from their beginning: many at once on the same instant add up and saturate
    for (auto& l : again) triggerPadAction (l.id, true, l.phase);
}

void Model::selectPad (int id)
{
    if (selectedPadId == id && selectedIds.size() == 1 && selectedIds.count (id)) return;
    selectedPadId = id;
    selectedIds = { id };
    notifySelection();
}

void Model::togglePadSelection (int id)
{
    if (selectedIds.count (id))
    {
        selectedIds.erase (id);
        if (selectedPadId == id)
            selectedPadId = ! selectedIds.empty() ? *selectedIds.rbegin() : (! pads.empty() ? pads.front().id : -1);
    }
    else
    {
        selectedIds.insert (id);
        selectedPadId = id;
    }
    notifySelection();
}

void Model::setSelection (std::set<int> ids, int primary)
{
    selectedIds = std::move (ids);
    if (primary >= 0) selectedPadId = primary;
    else if (! selectedIds.empty() && ! selectedIds.count (selectedPadId)) selectedPadId = *selectedIds.begin();
    notifySelection();
}

Pad& Model::createPad (const String& name, float x, float y)
{
    Pad p;
    p.id = nextPadId++;
    p.name = name.isNotEmpty() ? name : "Pad " + String (p.id);
    p.x = p.homeX = x;
    p.y = p.homeY = y;
    pads.push_back (p);
    return pads.back();
}

std::vector<Point<float>> Model::initialGridSlots()
{
    // Same algorithm as the HTML, on a fixed reference size (deterministic state)
    const float W = REFERENCE_ARENA_W, H = REFERENCE_ARENA_H, half = FIXED_PAD_SIZE / 2.0f;
    const float step = FIXED_PAD_SIZE + INITIAL_GRID_GAP;
    const float safeLeft = std::max (PERIMETER_MARGIN, LEFT_SCALE_CLEARANCE) + half;
    const float safeRight = W - PERIMETER_MARGIN - half;
    const float safeTop = std::max (PERIMETER_MARGIN, VERTICAL_LABEL_CLEARANCE) + half;
    const float safeBottom = H - std::max (PERIMETER_MARGIN, VERTICAL_LABEL_CLEARANCE) - half;
    const float usableW = std::max ((float) FIXED_PAD_SIZE, safeRight - safeLeft);
    const float usableH = std::max ((float) FIXED_PAD_SIZE, safeBottom - safeTop);
    const int cols = std::max (1, (int) std::floor ((usableW - FIXED_PAD_SIZE) / step) + 1);
    const int rows = std::max (1, (int) std::floor ((usableH - FIXED_PAD_SIZE) / step) + 1);
    const float gridW = (cols - 1) * step + FIXED_PAD_SIZE, gridH = (rows - 1) * step + FIXED_PAD_SIZE;
    const float startCx = (safeLeft + safeRight) / 2 - gridW / 2 + half;
    const float startCy = (safeTop + safeBottom) / 2 - gridH / 2 + half;
    const float left = half, right = W - half, top = half, bottom = H - half;
    const float cx0 = (left + right) / 2, cy0 = (top + bottom) / 2, halfW = (right - left) / 2, halfH = (bottom - top) / 2;

    std::vector<Point<float>> slots;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols && (int) slots.size() < MAX_PADS; ++c)
        {
            const float cx = startCx + c * step, cy = startCy + r * step;
            slots.push_back ({ jlimit (-1.0f, 1.0f, (cx - cx0) / halfW), jlimit (-1.0f, 1.0f, -(cy - cy0) / halfH) });
        }
    return slots;
}

void Model::populateInitialGrid()
{
    pads.clear();
    nextPadId = 1;
    for (auto& pt : initialGridSlots())
        createPad ("Pad " + String (nextPadId), pt.x, pt.y);
    selectedPadId = pads.empty() ? -1 : pads.front().id;
    selectedIds = { selectedPadId };
    syncPads();
}

void Model::addNewPad()
{
    const double angle = (double) pads.size() * 1.15, radius = 0.24;
    addNewPadAt ((float) std::round (std::cos (angle) * radius * 100) / 100.0f,
                 (float) std::round (std::sin (angle) * radius * 100) / 100.0f);
}

void Model::addNewPadAt (float x, float y)
{
    if ((int) pads.size() >= MAX_PADS) { notifyToast ("Maximum of " + String (MAX_PADS) + " pads reached."); return; }
    auto& p = createPad ("Pad " + String (nextPadId), jlimit (-1.0f, 1.0f, x), jlimit (-1.0f, 1.0f, y));
    const int id = p.id;
    selectedPadId = id;
    selectedIds = { id };
    syncPads();
    notifySelection();
    notifyToast ("Added \"" + getPad (id)->name + "\"");
}

void Model::clonePad (int id, float dxNorm)
{
    Pad* src = getPad (id);
    if (src == nullptr) return;
    if ((int) pads.size() >= MAX_PADS) { notifyToast ("Maximum of " + String (MAX_PADS) + " pads reached."); return; }
    Pad copy = *src;
    float nx = src->x + dxNorm;
    if (nx > 1) nx = src->x - dxNorm;
    copy.id = nextPadId++;
    copy.x = copy.homeX = jlimit (-1.0f, 1.0f, nx);
    copy.homeY = copy.y;
    copy.setLocked (false);
    copy.slot = -1;
    const String name = copy.name;
    pads.push_back (copy);
    selectedPadId = copy.id;
    selectedIds = { copy.id };
    syncPads();
    notifySelection();
    notifyToast ("Cloned \"" + name + "\"");
}

void Model::removePads (const std::vector<int>& ids)
{
    if (ids.empty()) return;
    std::set<int> rm (ids.begin(), ids.end());
    for (int id : ids) { stopLoop (id); stopVoice (id); selectedIds.erase (id); }
    pads.erase (std::remove_if (pads.begin(), pads.end(), [&rm] (const Pad& p) { return rm.count (p.id) > 0; }), pads.end());
    if (rm.count (selectedPadId) || getPad (selectedPadId) == nullptr)
    {
        selectedPadId = ! selectedIds.empty() ? *selectedIds.begin() : (! pads.empty() ? pads.front().id : -1);
        if (selectedIds.empty() && selectedPadId >= 0) selectedIds = { selectedPadId };
    }
    syncPads();
    notifySelection();
}

void Model::deleteSelectedPads()
{
    auto targets = targetPads();
    if (targets.empty()) { notifyToast ("No pads selected to delete."); return; }
    std::vector<int> ids;
    for (auto* p : targets) ids.push_back (p->id);
    const String firstName = targets.front()->name;
    selectedIds.clear();
    removePads (ids);
    notifyToast (ids.size() == 1 ? "Deleted \"" + firstName + "\"" : "Deleted " + String ((int) ids.size()) + " pads");
}

void Model::resetPadPositions()
{
    // Back to the program's initial layout (rows and columns filling the arena): pad N goes to
    // grid slot N. Only the selected pads, or all of them when none is selected.
    if (pads.empty()) { notifyToast ("No pads on the arena."); return; }
    const auto slots = initialGridSlots();
    if (slots.empty()) return;
    const bool hasSel = ! selectedIds.empty();
    int moved = 0, locked = 0;
    std::vector<int> ids;
    for (size_t i = 0; i < pads.size(); ++i)
    {
        auto& p = pads[i];
        if (hasSel && ! selectedIds.count (p.id)) continue;
        if (p.locked()) { ++locked; continue; }
        const auto pt = slots[i % slots.size()];
        if (! p.lockPan) p.x = pt.x;
        if (! p.lockPitch) p.y = pt.y;
        ids.push_back (p.id);
        ++moved;
    }
    padsChanged (ids);
    notifyToast ("Reset " + String (moved) + (hasSel ? " selected" : "") + " pad" + (moved == 1 ? "" : "s") + " to the initial grid"
                 + (locked > 0 ? String::fromUTF8 (" \xc2\xb7 ") + String (locked) + " locked kept in place" : String()));
}

void Model::randomiseLocations (float minX, float maxX, float minY, float maxY, bool hasSelection)
{
    if (pads.empty()) { notifyToast ("No pads on the arena."); return; }
    std::vector<Pad*> region;
    if (hasSelection) region = targetPads(); else for (auto& p : pads) region.push_back (&p);
    std::vector<int> ids;
    int lockedSkipped = 0;
    auto& rnd = Random::getSystemRandom();
    for (auto* p : region)
    {
        if (p->locked()) { ++lockedSkipped; continue; }
        // a pad locked on one axis is scrambled along the other: new pans with the same notes, or the other way round
        if (! p->lockPan) p->x = jlimit (-1.0f, 1.0f, minX + rnd.nextFloat() * std::max (0.0f, maxX - minX));
        if (! p->lockPitch) p->y = jlimit (-1.0f, 1.0f, minY + rnd.nextFloat() * std::max (0.0f, maxY - minY));
        ids.push_back (p->id);
    }
    if (ids.empty()) { notifyToast ("All target pads are locked."); return; }
    padsChanged (ids);
    const int n = (int) ids.size();
    notifyToast ((hasSelection ? "Scrambled " + String (n) + " selected pad" + (n == 1 ? "" : "s") + " within selected area"
                               : "Scrambled all " + String (n) + " pad" + (n == 1 ? "" : "s") + " across the arena")
                 + (lockedSkipped > 0 ? String::fromUTF8 (" \xc2\xb7 ") + String (lockedSkipped) + " locked kept in place" : String()));
}

void Model::setPadReverse (Pad& p, bool on)
{
    // The new engine changes direction without restarting the loop
    p.reverse = on;
    padsChanged ({ p.id });
}

void Model::setPadLoop (Pad& p, bool on)
{
    p.loop = on;
    if (! on && isPadLooping (p.id)) stopLoop (p.id);
    padsChanged ({ p.id });
}

// With Gate a pad only sounds while it is pressed: turned on while the pad sounds, it stops
void Model::setPadsGate (const std::vector<int>& ids, bool on)
{
    for (int id : ids)
        if (auto* p = getPad (id))
        {
            if (on && ! p->gate) { stopLoop (id); stopVoice (id); }
            p->gate = on;
        }
    padsChanged (ids);
    notifySelection();
}

// Several pads selected and their sound changes: the ones that were sounding go on with the new sound,
// the stopped ones stay stopped (owner decision). One selected pad always starts playing it, unless it is
// a gate pad (nothing would stop it).
std::vector<int> Model::soundingOf (const std::vector<Pad*>& targets) const
{
    std::vector<int> ids;
    for (auto* p : targets) if (isPadSounding (p->id)) ids.push_back (p->id);
    return ids;
}

void Model::restartSounding (const std::vector<int>& ids)
{
    for (int id : ids)
    {
        stopVoice (id);                 // a one-shot of the old sound ends here
        triggerPadAction (id, true);    // forceStart: starts it again and keeps an armed sound armed
    }
}

void Model::assignSampleToTargets (int sampleId)
{
    auto targets = cardTargets();   // the Sample menu: the selection, or every pad when none is selected
    if (targets.empty()) return;
    SampleItem* item = getSample (sampleId);
    if (item != nullptr) lastSelectedSampleId = item->id;
    const auto sounding = soundingOf (targets);
    std::vector<int> ids;
    for (auto* p : targets)
    {
        if (isPadLooping (p->id)) stopLoop (p->id);
        p->sampleId = item != nullptr ? item->id : 0;
        p->pending.reset();
        p->trimStart = 0; p->trimEnd = 1;
        if (item != nullptr) p->name = item->name.substring (0, 20);
        ids.push_back (p->id);
    }
    padsChanged (ids);
    if (item != nullptr)
    {
        if (targets.size() == 1 && ! targets.front()->gate) triggerPadAction (targets.front()->id);
        else
        {
            restartSounding (sounding);
            if (targets.size() > 1) notifyToast ("Assigned \"" + item->name + "\" to " + (selectedIds.empty() ? "all " + String ((int) targets.size()) + " pads"
                                                                               : String ((int) targets.size()) + " selected pads"));
        }
    }
}

// ---------------------------------------------------------------- item gestures (guide §3)
std::vector<int> Model::soundTargets (int id) const
{
    if (selectedIds.count (id) && selectedIds.size() > 1) return { selectedIds.begin(), selectedIds.end() };
    return { id };
}

String Model::padLabel (const Pad& p) const
{
    String s = "pad " + String (padIndex (p.id));
    if (auto* item = const_cast<Model*> (this)->getSample (p.sampleId)) return s + " (" + item->name + ")";
    if (p.pending) return s + " (missing: " + p.pending->name + ")";
    return s + " (no sample)";
}

void Model::setPadsMuted (const std::vector<int>& ids, bool muted)
{
    for (int id : ids) if (auto* p = getPad (id)) p->muted = muted;
    padsChanged (ids);
    notifySelection();
}

void Model::setPadsReverse (const std::vector<int>& ids, bool on)
{
    for (int id : ids) if (auto* p = getPad (id)) p->reverse = on;
    padsChanged (ids);
    notifySelection();
}

void Model::copySound (int srcId, const std::vector<int>& targetIds) { copyPad (srcId, targetIds, false); }
void Model::copyAll (int srcId, const std::vector<int>& targetIds)   { copyPad (srcId, targetIds, true); }

void Model::copyPad (int srcId, const std::vector<int>& targetIds, bool all)
{
    const Pad* src = getPad (srcId);
    if (src == nullptr) return;
    std::vector<Pad*> targets;
    for (int id : targetIds) if (id != srcId) if (auto* p = getPad (id)) targets.push_back (p);
    if (targets.empty()) return;
    const auto sounding = soundingOf (targets);
    std::vector<int> ids;
    for (auto* p : targets)
    {
        if (isPadLooping (p->id)) stopLoop (p->id);
        stopVoice (p->id);
        p->sampleId = src->sampleId;
        p->pending = src->pending;
        p->trimStart = src->trimStart; p->trimEnd = src->trimEnd;
        p->reverse = src->reverse;
        if (hasSound (*src)) p->name = src->name;   // a pad is called as its sound
        else p->name = "Pad " + String (padIndex (p->id));
        if (all)   // the place, the mute, the locks and the selection stay
        {
            p->volumeDb = src->volumeDb;
            p->gate = src->gate; p->loop = src->loop;
            p->loopGap = src->loopGap; p->detune = src->detune;
        }
        ids.push_back (p->id);
    }
    padsChanged (ids);
    // the ones that were sounding go on with the new sound; not a gate pad, that nothing would stop
    if (hasSound (*src) && ! (all && src->gate)) restartSounding (sounding);
    notifySelection();
    String srcName = "pad " + String (padIndex (srcId));
    if (auto* item = all ? nullptr : getSample (src->sampleId)) srcName << " (" << item->name << ")";
    notifyToast ((all ? "P" + srcName.substring (1) : "Sound of " + srcName) + " copied to "
                 + (targets.size() == 1 ? "pad " + String (padIndex (targets.front()->id)) : String ((int) targets.size()) + " pads") + ".");
}

void Model::clonePads (const std::vector<int>& ids, float dxNorm)
{
    if (ids.size() == 1) { clonePad (ids.front(), dxNorm); return; }
    std::set<int> copies;
    for (int id : ids)
    {
        if ((int) pads.size() >= MAX_PADS) { notifyToast ("Maximum of " + String (MAX_PADS) + " pads reached."); break; }
        Pad* src = getPad (id);
        if (src == nullptr) continue;
        Pad copy = *src;
        float nx = src->x + dxNorm;
        if (nx > 1) nx = src->x - dxNorm;
        copy.id = nextPadId++;
        copy.x = copy.homeX = jlimit (-1.0f, 1.0f, nx);
        copy.homeY = copy.y;
        copy.setLocked (false);
        copy.slot = -1;
        pads.push_back (copy);
        copies.insert (copy.id);
    }
    if (copies.empty()) return;
    syncPads();
    setSelection (copies, *copies.begin());
    notifyToast ("Cloned " + String ((int) copies.size()) + " pads");
}

// ---------------------------------------------------------------- library
static bool isAudioFile (const File& f)
{
    return f.hasFileExtension ("wav;mp3;ogg;flac;aiff;aif;m4a;aac;opus;webm");
}

void Model::importAudioFiles (const Array<File>& filesIn, std::vector<int> toPads)
{
    Array<File> files;
    for (auto& f : filesIn) if (f.existsAsFile() && isAudioFile (f)) files.add (f);
    if (files.isEmpty()) { notifyToast ("No valid audio files found.", true); return; }
    struct NaturalSort { static int compareElements (const File& a, const File& b) { return a.getFileName().compareNatural (b.getFileName()); } };
    NaturalSort sorter;
    files.sort (sorter);
    loadFilesAsync (files, LoadKind::User, std::move (toPads));
}

// The whole file as float, with its duration and peaks; nullptr if it cannot be read or `cancelled`. Throws bad_alloc.
static std::unique_ptr<SampleItem> decodeSample (AudioFormatReader& reader, const std::function<bool()>& cancelled)
{
    constexpr int readBlock = 1 << 20;
    const int len = (int) reader.lengthInSamples;
    const int nch = std::min (2, (int) reader.numChannels);
    auto d = std::make_unique<SampleData>();
    d->c0.resize ((size_t) len);
    if (nch > 1) d->c1.resize ((size_t) len);
    // read straight into the sample, in blocks, so a long file can be cancelled
    for (int off = 0; off < len; off += readBlock)
    {
        if (cancelled()) return nullptr;
        const int m = std::min (readBlock, len - off);
        float* dest[2] = { d->c0.data() + off, nch > 1 ? d->c1.data() + off : nullptr };
        if (! reader.read (dest, nch, off, m)) return nullptr;
    }
    auto item = std::make_unique<SampleItem>();
    item->duration = len / reader.sampleRate;
    d->len = len; d->sr = reader.sampleRate; d->stereo = nch > 1;
    const int block = std::max (1, len / NUM_PEAKS);
    for (int i = 0; i < NUM_PEAKS; ++i)
    {
        float mx = 0;
        for (int j = i * block, e = std::min (len, j + block); j < e; ++j) mx = std::max (mx, std::abs (d->c0[(size_t) j]));
        item->peaks[(size_t) i] = mx;
    }
    item->data = std::move (d);
    return item;
}

// ---------------------------------------------------------------- the sound inside the app
static const char* const BUILT_IN_NAME = "brickslow";       // written in the sessions: do not change it after a release
static const char* const BUILT_IN_PREFIX = "builtin:";

bool Model::isBuiltIn (const String& path) { return path == String (BUILT_IN_PREFIX) + BUILT_IN_NAME; }

SampleItem* Model::addBuiltInSound()
{
    for (auto& it : library) if (isBuiltIn (it->path)) return it.get();
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (std::make_unique<MemoryInputStream> (BinaryData::brickslow_flac, (size_t) BinaryData::brickslow_flacSize, false)));
    if (reader == nullptr) return nullptr;
    auto item = decodeSample (*reader, [] { return false; });
    if (item == nullptr) return nullptr;
    item->name = BUILT_IN_NAME;
    item->path = String (BUILT_IN_PREFIX) + BUILT_IN_NAME;
    return addToLibrary (std::move (item));
}

bool Model::builtInOnly (const Pad& p) const
{
    for (auto& it : library) if (it->id == p.sampleId) return isBuiltIn (it->path);
    return false;
}

SampleItem* Model::addToLibrary (std::unique_ptr<SampleItem> it)
{
    if (freeSampleSlots.empty()) return nullptr;
    it->id = nextSampleId++;
    it->dspSlot = freeSampleSlots.back();
    freeSampleSlots.pop_back();
    dsp.samples[it->dspSlot].store (it->data.get(), std::memory_order_release);
    library.push_back (std::move (it));
    return library.back().get();
}

void Model::loadFilesAsync (Array<File> files, LoadKind kind, std::vector<int> toPads)
{
    WeakReference<Model> weak (this);
    auto* fmt = &formats;
    loader.addJob ([weak, files, kind, fmt, toPads]
    {
        // Samples longer than this are refused: everything is decoded to float in memory, and a damaged
        // FLAC / Ogg header can claim hours. A failed allocation is caught instead of ending the app (or the host).
        constexpr double maxSeconds = 30.0 * 60.0;
        auto* job = ThreadPoolJob::getCurrentThreadPoolJob();
        auto items = std::make_shared<std::vector<std::unique_ptr<SampleItem>>>();
        StringArray refused;
        for (auto& f : files)
        {
            if (job != nullptr && job->shouldExit()) return;
            std::unique_ptr<AudioFormatReader> reader (fmt->createReaderFor (f));
            if (reader == nullptr || reader->lengthInSamples < 2 || reader->sampleRate <= 0) continue;
            if ((double) reader->lengthInSamples / reader->sampleRate > maxSeconds) { refused.add (f.getFileName()); continue; }
            try
            {
                auto item = decodeSample (*reader, [job] { return job != nullptr && job->shouldExit(); });
                if (item == nullptr) continue;   // damaged, or cancelled: the check above ends the loop
                item->name = f.getFileNameWithoutExtension();
                item->path = f.getFullPathName();
                items->push_back (std::move (item));
            }
            catch (const std::bad_alloc&) { refused.add (f.getFileName()); }
        }
        if (job != nullptr && job->shouldExit()) return;
        const int numFiles = files.size();
        MessageManager::callAsync ([weak, items, kind, numFiles, refused, toPads]
        {
            if (auto* m = weak.get()) m->onFilesLoaded (std::move (*items), kind, numFiles, refused, toPads);
        });
    });
}

void Model::onFilesLoaded (std::vector<std::unique_ptr<SampleItem>> items, LoadKind kind, int numFiles, StringArray refused, std::vector<int> toPads)
{
    loadNote = refused.isEmpty() ? String()
             : "Not loaded (longer than 30 min or out of memory): " + refused.joinIntoString (", ");
    addLoadedFiles (std::move (items), kind, numFiles, toPads);
    if (loadNote.isNotEmpty())   // no toast of this load took the note: show it alone
    {
        const auto note = loadNote;
        loadNote.clear();
        notifyToast (note, true);
    }
}

void Model::addLoadedFiles (std::vector<std::unique_ptr<SampleItem>> items, LoadKind kind, int numFiles, const std::vector<int>& toPads)
{
    const bool userImport = kind != LoadKind::Restore;
    if (items.empty())
    {
        if (userImport && loadNote.isEmpty()) notifyToast ("Could not decode any audio file.", true);   // else the note says why
        return;
    }
    std::vector<SampleItem*> added;
    for (auto& it : items)
    {
        auto* item = addToLibrary (std::move (it));
        if (item == nullptr) break;
        added.push_back (item);
    }
    const int relinked = relinkPendingPads();
    listeners.call ([] (Listener& l) { l.libraryChanged(); });
    std::vector<int> all;
    for (auto& p : pads) all.push_back (p.id);

    if (! userImport || added.empty()) { padsChanged (all); return; }

    lastSelectedSampleId = added.front()->id;
    const int n = (int) added.size();
    if (kind == LoadKind::Recording)
    {
        // not on any pad yet: the next pad clicked takes it
        armedSampleId = added.front()->id;
        armedSkipPadId = -1;
        padsChanged (all);
        notifyToast ("Recorded \"" + added.front()->name + "\" (" + String (added.front()->duration, 2) + "s): click a pad to put it there.");
    }
    else if (kind == LoadKind::User && ! toPads.empty())
    {
        // files dropped on a pad (or "import sound..." in its menu): those pads get the first file, the
        // others only go to the library. The selection does not change.
        std::vector<Pad*> targets;
        for (int id : toPads) if (auto* p = getPad (id)) targets.push_back (p);
        auto* item = added.front();
        const auto sounding = soundingOf (targets);
        std::vector<int> ids;
        for (auto* p : targets)
        {
            if (isPadLooping (p->id)) stopLoop (p->id);
            p->sampleId = item->id; p->pending.reset();
            p->name = item->name.substring (0, 20);
            p->trimStart = 0; p->trimEnd = 1;
            ids.push_back (p->id);
        }
        padsChanged (all);
        if (targets.size() == 1 && ! targets.front()->gate) triggerPadAction (targets.front()->id);
        else restartSounding (sounding);
        const String where = targets.empty() ? String (" (the pad is gone)")
                           : targets.size() == 1 ? String::fromUTF8 (" \xc2\xb7 on pad ") + String (padIndex (targets.front()->id)) + "."
                                                 : String::fromUTF8 (" \xc2\xb7 on ") + String ((int) targets.size()) + " pads.";
        notifyToast ("Loaded \"" + item->name + "\" (" + String (item->duration, 2) + " s)" + where
                     + (n > 1 ? String::fromUTF8 (" \xc2\xb7 ") + String (n - 1) + " more in the library." : String()));
    }
    else if (numFiles > 1)
    {
        if (relinked == 0)
        {
            size_t idx = 0;
            for (auto& p : pads)
            {
                if ((getSample (p.sampleId) != nullptr && ! builtInOnly (p)) || p.pending) continue;
                if (idx >= added.size()) break;
                p.sampleId = added[idx]->id; p.name = added[idx]->name.substring (0, 20);
                p.trimStart = 0; p.trimEnd = 1;
                ++idx;
            }
        }
        padsChanged (all);
        notifyToast (relinked > 0 ? "Imported " + String (n) + " sound" + (n == 1 ? "" : "s") + String::fromUTF8 (" \xc2\xb7 ") + String (relinked) + " pads linked to the session."
                                  : "Imported " + String (n) + " sounds: added to the library and assigned to empty pads.");
    }
    else if (relinked > 0)
    {
        padsChanged (all);
        notifyToast (String (n) + " audio file added" + String::fromUTF8 (" \xc2\xb7 ") + String (relinked) + " pads linked to the session.");
    }
    else
    {
        // one imported file, or a recording "into pad": the selected pad(s) take it, and the next pad clicked too
        auto targets = targetPads();
        armedSampleId = added.front()->id;
        armedSkipPadId = targets.size() == 1 ? targets.front()->id : -1;   // its own auto-play doesn't count
        const auto sounding = soundingOf (targets);
        for (auto* p : targets)
        {
            if (isPadLooping (p->id)) stopLoop (p->id);
            p->sampleId = added.front()->id; p->pending.reset();
            p->name = added.front()->name.substring (0, 20);
            p->trimStart = 0; p->trimEnd = 1;
        }
        padsChanged (all);
        if (targets.size() == 1 && ! targets.front()->gate) triggerPadAction (targets.front()->id);
        else
            restartSounding (sounding);
        notifyToast (targets.size() > 1 ? "Loaded \"" + added.front()->name + "\" into " + String ((int) targets.size()) + " selected pads"
                                        : "Loaded \"" + added.front()->name + "\" (" + String (added.front()->duration, 2) + "s)");
    }
}

SampleItem* Model::findSampleForRef (const SampleRef& ref)
{
    if (ref.name.isEmpty()) return nullptr;
    SampleItem* best = nullptr;
    for (auto& s : library)
    {
        if (! s->name.equalsIgnoreCase (ref.name)) continue;
        if (best == nullptr || (ref.duration > 0 && std::abs (s->duration - ref.duration) < std::abs (best->duration - ref.duration)))
            best = s.get();
    }
    return best;
}

int Model::relinkPendingPads()
{
    int count = 0;
    for (auto& p : pads)
    {
        if (p.sampleId > 0 || ! p.pending) continue;
        if (auto* item = findSampleForRef (*p.pending)) { p.sampleId = item->id; p.pending.reset(); ++count; }
    }
    return count;
}

void Model::deleteSample (int sampleId)
{
    const auto name = removeSample (sampleId);
    if (name.isNotEmpty()) notifyToast ("Deleted " + name + " from the library.");
}

String Model::removeSample (int sampleId)
{
    auto it = std::find_if (library.begin(), library.end(), [sampleId] (auto& s) { return s->id == sampleId; });
    if (it == library.end()) return {};
    std::vector<int> ids;
    for (auto& p : pads)
        if (p.sampleId == sampleId)
        {
            stopLoop (p.id);
            stopVoice (p.id);
            p.sampleId = 0;
            ids.push_back (p.id);
        }
    const String name = (*it)->name;
    (*it)->data->retired.store (true, relaxed);
    dsp.samples[(*it)->dspSlot].store (nullptr, std::memory_order_release);
    freeSampleSlots.push_back ((*it)->dspSlot);
    graveyard.push_back (std::move (*it));
    graveyardSerial = dsp.status.serial.load (relaxed);
    library.erase (it);
    if (lastSelectedSampleId == sampleId) lastSelectedSampleId = 0;
    if (armedSampleId == sampleId) { armedSampleId = 0; armedSkipPadId = -1; }
    padsChanged (ids);
    listeners.call ([] (Listener& l) { l.libraryChanged(); });
    return name;
}

void Model::deleteAllSamples()
{
    const int count = (int) library.size();
    if (count == 0) return;
    stopAll();
    for (auto& it : library)
    {
        it->data->retired.store (true, relaxed);
        dsp.samples[it->dspSlot].store (nullptr, std::memory_order_release);
        freeSampleSlots.push_back (it->dspSlot);
        graveyard.push_back (std::move (it));
    }
    graveyardSerial = dsp.status.serial.load (relaxed);
    library.clear();
    lastSelectedSampleId = 0;
    armedSampleId = 0; armedSkipPadId = -1;
    std::vector<int> ids;
    for (auto& p : pads) { p.sampleId = 0; ids.push_back (p.id); }
    padsChanged (ids);
    listeners.call ([] (Listener& l) { l.libraryChanged(); });
    notifyToast ("Deleted " + String (count) + " sample" + (count == 1 ? "" : "s") + " from the library.");
}

// ---------------------------------------------------------------- sessions
// ---------------------------------------------------------------- the image behind the field (guide §3)
bool Model::isFieldDark() const
{
    const float mix = fieldImage.image.isValid() ? fieldImage.amount * fieldImage.cover : 0.0f;
    return background.getPerceivedBrightness() * (1.0f - mix) + fieldImage.brightness * mix < 0.5f;
}

/** Decoding and scaling are slow: on the loader's thread. Only the last request counts. */
void Model::readImage (std::function<ixi::BackImage::Picture()> read, std::function<void (ixi::BackImage::Picture)> done)
{
    WeakReference<Model> weak (this);
    const int request = ++imageRequest;
    ++imageJobs;
    loader.addJob ([weak, request, read, done]
    {
        auto packed = read();
        MessageManager::callAsync ([weak, request, done, packed]
        {
            auto* m = weak.get();
            if (m == nullptr) return;
            --m->imageJobs;
            if (request == m->imageRequest) done (packed);
        });
    });
}

/** Changes when the file does, so that a corrected score is read again. */
static String linkId (const File& f) { return f.getFullPathName() + "|" + String (f.getLastModificationTime().toMilliseconds()); }

/** The same for the copy inside an older session. */
static String copyId (const String& data) { return "i" + String::toHexString (data.hashCode64()); }

void Model::setImage (const ixi::BackImage::Picture& p)
{
    fieldImage.image = p.image;
    fieldImage.brightness = p.brightness;
    fieldImage.cover = p.cover;
    notifySettings();
}

void Model::loadFieldImage (const File& file)
{
    readImage ([file] { return ixi::BackImage::load (file); },
               [this, file] (ixi::BackImage::Picture p)
               {
                   if (! p.ok()) { notifyToast ("Could not read \"" + file.getFileName() + "\" as an image (PNG or JPG).", true); return; }
                   fieldImage.name = file.getFileName();
                   fieldImage.path = file.getFullPathName();
                   fieldImage.data = {};
                   fieldImage.id = linkId (file);
                   setImage (p);
                   notifyToast ("Background image: \"" + file.getFileName() + "\". Amount and Fit are in SETTINGS.");
               });
}

void Model::removeFieldImage()
{
    ++imageRequest;   // one still being read does not come back
    fieldImage = {};
    notifySettings();
}

var Model::imageToJson() const
{
    auto* o = new DynamicObject();
    var v (o);
    if (fieldImage.data.isEmpty()) o->setProperty ("path", fieldImage.path);
    o->setProperty ("name", fieldImage.name);
    o->setProperty ("amount", std::round (fieldImage.amount * 10000.0) / 10000.0);
    o->setProperty ("fit", fieldImage.crop ? "crop" : "stretch");
    if (fieldImage.data.isNotEmpty()) o->setProperty ("data", fieldImage.data);
    return v;
}

void Model::imageFromJson (const var& v, const File& sessionFile)
{
    ++imageRequest;
    missingImage = {};
    String name;
    const File file = ixi::SessionStore::resolveFile (v, sessionFile, name);
    const String path = v["path"].toString(), data = path.isEmpty() ? v["data"].toString() : String();
    if (! v.isObject() || (name.isEmpty() && data.isEmpty())) { fieldImage = {}; return; }

    const bool found = data.isNotEmpty() || file != File();
    const String id = data.isNotEmpty() ? copyId (data) : found ? linkId (file) : "missing|" + path + "|" + name;
    if (fieldImage.id != id) fieldImage.image = {};
    fieldImage.id = id;
    fieldImage.name = name;
    fieldImage.path = data.isEmpty() && found ? file.getFullPathName() : path;
    fieldImage.data = data;
    fieldImage.amount = (float) clampNum (v["amount"], 0, 1, ixi::BackImage::kDefaultAmount);
    fieldImage.crop = v["fit"].toString() == "crop";
    if (! found) { missingImage = name; return; }        // the plain colour; the link stays
    if (fieldImage.image.isValid()) return;
    readImage ([data, file] { return data.isNotEmpty() ? ixi::BackImage::unpack (data) : ixi::BackImage::load (file); },
               [this, name] (ixi::BackImage::Picture p)
               {
                   if (p.ok()) setImage (p);
                   else notifyToast ("Could not read the background image \"" + name + "\".", true);
               });
}

var Model::toSessionJson() const
{
    auto root = std::make_unique<DynamicObject>();
    root->setProperty ("app", SESSION_APP_ID);
    root->setProperty ("version", SESSION_VERSION);
    root->setProperty ("savedAt", Time::getCurrentTime().toISO8601 (true));
    auto global = std::make_unique<DynamicObject>();
    global->setProperty ("pitchMin", (int) pitchMin());
    global->setProperty ("pitchMax", (int) apvts.getRawParameterValue ("pitchMax")->load());
    global->setProperty ("masterVolumeDb", std::round (apvts.getRawParameterValue ("masterVolume")->load() * 100) / 100);
    global->setProperty ("backgroundColor", colourToHex (background));
    if (hasFieldImage()) global->setProperty ("image", imageToJson());               // native only: a link
    global->setProperty ("snapToGrid", pitchGrid() == PitchGrid::Cents);           // the web version's snap
    global->setProperty ("pitchGrid", kPitchGridIds[(int) pitchGrid()]);             // native only
    global->setProperty ("scale", kScales[scaleIndex()].id);
    global->setProperty ("loopXfade", apvts.getRawParameterValue ("loopXfade")->load() >= 0.5f);
    global->setProperty ("limiter", apvts.getRawParameterValue ("limiter")->load() >= 0.5f);   // native only
    global->setProperty ("padAnimation", padAnimation);
    root->setProperty ("global", var (global.release()));
    auto params = std::make_unique<DynamicObject>();
    for (const auto& d : PARAMS) params->setProperty (d.id, apvts.getRawParameterValue (d.id)->load());
    root->setProperty ("params", var (params.release()));
    root->setProperty ("selectedPadIndex", std::max (0, padIndex (selectedPadId) - 1));
    Array<var> padArr;
    auto r4 = [] (double v) { return std::round (v * 10000) / 10000; };
    for (const auto& p : pads)
    {
        auto o = std::make_unique<DynamicObject>();
        o->setProperty ("name", p.name);
        const SampleItem* item = nullptr;
        for (auto& s : library) if (s->id == p.sampleId) item = s.get();
        if (item != nullptr || p.pending)
        {
            auto s = std::make_unique<DynamicObject>();
            s->setProperty ("name", item ? item->name : p.pending->name);
            s->setProperty ("duration", r4 (item ? item->duration : p.pending->duration));
            const String path = item ? item->path : p.pending->path;
            if (path.isNotEmpty()) s->setProperty ("path", path);
            o->setProperty ("sample", var (s.release()));
        }
        else o->setProperty ("sample", var());
        o->setProperty ("normX", r4 (p.x));
        o->setProperty ("normY", r4 (p.y));
        o->setProperty ("volumeDb", std::round (p.volumeDb * 100) / 100);   // 0.01 dB: what the slider gives
        o->setProperty ("loop", p.loop);
        o->setProperty ("reverse", p.reverse);
        o->setProperty ("locked", p.locked());
        // native extras (the web version ignores them)
        if (p.lockPan != p.lockPitch) o->setProperty (p.lockPan ? "lockPan" : "lockPitch", true);
        if (p.gate) o->setProperty ("gate", true);
        if (p.loopGap > 0) o->setProperty ("loopGap", r4 (p.loopGap));
        if (p.detune > 0) o->setProperty ("detune", r4 (p.detune));
        if (p.muted) o->setProperty ("muted", true);
        o->setProperty ("trimStart", r4 (p.trimStart));
        o->setProperty ("trimEnd", r4 (p.trimEnd));
        padArr.add (var (o.release()));
    }
    root->setProperty ("pads", padArr);
    // Native extra (the web version ignores it): every sample in the library, also unused ones
    Array<var> libArr;
    for (auto& it : library)
    {
        auto o = std::make_unique<DynamicObject>();
        o->setProperty ("name", it->name);
        o->setProperty ("path", it->path);
        o->setProperty ("duration", r4 (it->duration));
        libArr.add (var (o.release()));
    }
    root->setProperty ("samples", libArr);
    return var (root.release());
}

File Model::resolveSampleFile (const SampleRef& ref, const File& sessionFile)
{
    // 1) its own path  2) the same file name next to the session .json  3) the sample name + an audio extension there
    if (ref.path.isNotEmpty() && File::isAbsolutePath (ref.path))
        if (const File f (ref.path); f.existsAsFile()) return f;
    if (sessionFile == File()) return {};
    const auto dir = sessionFile.getParentDirectory();
    const String fileName = ref.path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
    if (fileName.isNotEmpty())
        if (auto f = dir.getChildFile (fileName); f.existsAsFile()) return f;
    if (ref.name.isNotEmpty())
        for (auto ext : { "wav", "aif", "aiff", "flac", "ogg", "mp3", "m4a" })
            if (auto f = dir.getChildFile (ref.name + "." + ext); f.existsAsFile()) return f;
    return {};
}

void Model::restorePads (const var& padsVar, int selectedIndex, bool loadMissing, const File& sessionFile, const var& librarySamples)
{
    stopAll();
    stoppedLoops.clear();
    // A session without "samples" (a preset) keeps the user's sound (guide §5): pad i keeps the sound of the pad
    // that was i-th, a pad that had none takes the active sample.
    const bool keepSounds = librarySamples.isVoid();
    struct OldSound { int sampleId; std::optional<SampleRef> pending; String name; };
    std::vector<OldSound> oldSounds;
    for (auto& p : pads) oldSounds.push_back ({ p.sampleId, p.pending, p.name });
    const SampleItem* activeSample = getSample (lastSelectedSampleId);
    if (activeSample == nullptr && ! library.empty()) activeSample = library.front().get();
    pads.clear();
    nextPadId = 1;
    int missing = 0;
    Array<File> toLoad;
    StringArray missingNames;
    // a sample the session needs that is not in the library: find its file, or report it
    auto need = [&] (SampleRef& ref)
    {
        const File f = resolveSampleFile (ref, sessionFile);
        if (f == File()) { missingNames.addIfNotAlreadyThere (ref.name); return; }
        ref.path = f.getFullPathName();
        for (auto& it : library) if (it->path == ref.path) return;   // already loaded
        if (! toLoad.contains (f)) toLoad.add (f);
    };
    const auto* arr = padsVar.getArray();
    for (int i = 0; arr != nullptr && i < arr->size() && i < MAX_PADS; ++i)
    {
        const var& v = arr->getReference (i);
        const float ts = (float) clampNum (v["trimStart"], 0, 1 - MIN_TRIM_GAP, 0);
        const float te = (float) clampNum (v["trimEnd"], ts + MIN_TRIM_GAP, 1, 1);
        String name = v["name"].toString();
        if (name.isEmpty()) name = "Pad " + String (i + 1);
        auto& p = createPad (name.substring (0, 24), (float) clampNum (v["normX"], -1, 1, 0), (float) clampNum (v["normY"], -1, 1, 0));
        p.volumeDb = (float) clampNum (v["volumeDb"], -60, 6, -1.4);
        p.loop = v["loop"].isVoid() ? true : (bool) v["loop"];
        p.reverse = (bool) v["reverse"];
        p.lockPan = (bool) v["locked"] || (bool) v["lockPan"];
        p.lockPitch = (bool) v["locked"] || (bool) v["lockPitch"];
        p.gate = (bool) v["gate"] || (bool) v["momentary"];   // its name until Dec 2026; `retrigger` is ignored
        p.detune = (float) clampNum (v["detune"], 0, DETUNE_MAX_ST, 0);   // semitones; older sessions have up to 12
        p.loopGap = (float) clampNum (v["loopGap"], 0, LOOP_GAP_MAX_S, 0);
        p.muted = (bool) v["muted"];
        p.trimStart = ts; p.trimEnd = te;
        const var& s = v["sample"];
        const bool padHasSampleKey = v.getDynamicObject() != nullptr && v.getDynamicObject()->hasProperty ("sample");
        if (keepSounds && ! padHasSampleKey)
        {
            const OldSound* o = (size_t) i < oldSounds.size() ? &oldSounds[(size_t) i] : nullptr;
            if (o != nullptr && (getSample (o->sampleId) != nullptr || o->pending))
            {
                p.sampleId = o->sampleId; p.pending = o->pending; p.name = o->name;
            }
            else if (activeSample != nullptr) { p.sampleId = activeSample->id; p.name = activeSample->name.substring (0, 20); }
        }
        else if (s.isObject() && s["name"].toString().isNotEmpty())
        {
            SampleRef ref { s["name"].toString().substring (0, 160), clampNum (s["duration"], 0, 86400, 0), s["path"].toString() };
            auto* item = findSampleForRef (ref);
            if (item == nullptr && isBuiltIn (ref.path)) item = addBuiltInSound();
            if (item != nullptr) p.sampleId = item->id;
            else
            {
                need (ref);
                p.pending = ref;
                ++missing;
            }
        }
    }
    if (const auto* libArr = librarySamples.getArray())
        for (const auto& s : *libArr)
        {
            SampleRef ref { s["name"].toString().substring (0, 160), clampNum (s["duration"], 0, 86400, 0), s["path"].toString() };
            if (ref.name.isEmpty() && ref.path.isEmpty()) continue;
            if (ref.name.isEmpty()) ref.name = File::isAbsolutePath (ref.path) ? File (ref.path).getFileNameWithoutExtension() : ref.path;
            if (findSampleForRef (ref) != nullptr) continue;
            if (isBuiltIn (ref.path)) addBuiltInSound(); else need (ref);
        }
    const int idx = jlimit (0, std::max (0, (int) pads.size() - 1), selectedIndex);
    selectedPadId = pads.empty() ? -1 : pads[(size_t) idx].id;
    selectedIds.clear();
    if (selectedPadId >= 0) selectedIds.insert (selectedPadId);
    syncPads();
    notifySelection();
    notifySettings();
    if (! toLoad.isEmpty() && loadMissing) loadFilesAsync (toLoad, LoadKind::Restore);
    const int n = (int) pads.size();
    String msg = "Session loaded: " + String (n) + " pad" + (n == 1 ? "" : "s");
    if (loadMissing && ! toLoad.isEmpty()) msg << String::fromUTF8 (" \xc2\xb7 loading ") << toLoad.size() << " sample" << (toLoad.size() == 1 ? "" : "s");
    if (! missingNames.isEmpty())
        msg << String::fromUTF8 (" \xc2\xb7 missing: ") << missingNames.joinIntoString (", ") << " (import them and they link automatically)";
    else if (missing > 0 && toLoad.isEmpty())
        msg << String::fromUTF8 (" \xc2\xb7 ") << missing << " pad" << (missing == 1 ? "" : "s") << " waiting for samples";
    if (missingImage.isNotEmpty()) msg << String::fromUTF8 (" \xc2\xb7 ") << "background image not found: " << missingImage;
    notifyToast (msg + ".", ! missingNames.isEmpty() || missingImage.isNotEmpty());
    missingImage = {};
}

bool Model::isSessionObject (const var& data)
{
    if (! data.isObject()) return false;
    // sessions of another app (e.g. Slicer) are refused; files without "app" are accepted (compatibility)
    const var& app = data["app"];
    if (app.isString() && ! app.toString().equalsIgnoreCase (SESSION_APP_ID)) return false;
    const auto* arr = data["pads"].getArray();
    return arr != nullptr && ! arr->isEmpty();
}

void Model::applyPitchGridJson (const var& g)
{
    int grid = -1;
    for (int i = 0; i < kNumPitchGrids; ++i)
        if (g["pitchGrid"].toString() == kPitchGridIds[i]) grid = i;
    if (grid < 0) grid = (bool) g["snapToGrid"] ? (int) PitchGrid::Cents : (int) PitchGrid::Off;   // web / older sessions
    setPitchGrid ((PitchGrid) grid);
    for (int i = 0; i < kNumScales; ++i)
        if (g["scale"].toString() == kScales[i].id) setScale (i);
}

bool Model::applySessionJson (const var& data, String& error, const File& sessionFile)
{
    if (data.isObject() && data["app"].isString() && ! data["app"].toString().equalsIgnoreCase (SESSION_APP_ID))
    { error = "This is a session of another app (" + data["app"].toString() + "), not of Lauki."; return false; }
    if (! data.isObject()) { error = "Not a Lauki session."; return false; }
    if (data["pads"].getArray() == nullptr || data["pads"].getArray()->isEmpty()) { error = "The session has no pads."; return false; }
    const var& g = data["global"];
    int pmin = (int) std::lround (clampNum (g["pitchMin"], -36, 36, -12));
    int pmax = (int) std::lround (clampNum (g["pitchMax"], -36, 36, 12));
    if (pmin >= pmax) { pmin = -12; pmax = 12; }
    setParam (apvts, "pitchMin", (float) pmin);
    setParam (apvts, "pitchMax", (float) pmax);
    setParam (apvts, "masterVolume", (float) clampNum (g["masterVolumeDb"], -60, 6, 0));
    setParam (apvts, "loopXfade", (bool) g["loopXfade"] ? 1.0f : 0.0f);
    setParam (apvts, "limiter", g["limiter"].isVoid() || (bool) g["limiter"] ? 1.0f : 0.0f);   // older sessions: on
    background = hexToColour (g["backgroundColor"].toString(), Colours::white);
    // a preset (no `samples`) keeps the user's image, as it keeps the sounds
    if (! data["samples"].isVoid() || g.hasProperty ("image")) imageFromJson (g["image"], sessionFile);
    applyPitchGridJson (g);
    padAnimation = g["padAnimation"].isVoid() ? true : (bool) g["padAnimation"];
    restorePads (data["pads"], (int) clampNum (data["selectedPadIndex"], 0, MAX_PADS, 0), true, sessionFile, data["samples"]);
    return true;
}

bool Model::applySession (int index)
{
    if (index < 0 || index >= numSessions()) return false;
    const auto msg = sessionStore.select (index);   // apply() toasts the details; select() only marks it as current
    listeners.call ([] (Listener& l) { l.sessionsChanged(); });
    const auto key = sessionStore.keyAt (index);
    if (sessionStore.selected == key && sessionStore.sessions[key].preset)
    {
        bool anySound = false;
        for (auto& p : pads) anySound |= getSample (p.sampleId) != nullptr;
        notifyToast ("Preset \"" + ixi::SessionStore::niceName (key) + "\" loaded." + (anySound ? String() : String (" Load a sample to hear it.")));
    }
    return sessionStore.selectedIndex() == index && ! msg.startsWith ("Could not");
}

void Model::addSavedSession (const File& file, const var& data)
{
    {
        const ScopedLock sl (sessionStore.lock);
        sessionStore.sessions[file.getFileName()] = { file, data };
        sessionStore.selected = file.getFileName();
    }
    listeners.call ([] (Listener& l) { l.sessionsChanged(); });
}

void Model::newSession()
{
    stopAll();                             // samples stay loaded; delete all samples empties the library
    stoppedLoops.clear();
    armedSampleId = 0; armedSkipPadId = -1;
    populateInitialGrid();                 // empty pads with default fields on the initial grid
    resetToDefault();
    { const ScopedLock sl (sessionStore.lock); sessionStore.selected = {}; }
    listeners.call ([] (Listener& l) { l.padsStructureChanged(); l.selectionChanged(); l.sessionsChanged(); });
    notifyToast ("New session: empty pads, default settings (samples kept).");
}

void Model::removeSession (int index)
{
    const auto msg = sessionStore.remove (index);
    if (msg.isEmpty()) return;
    listeners.call ([] (Listener& l) { l.sessionsChanged(); });
    notifyToast (msg);
}

String Model::sessionSampleName() const
{
    String sample;
    for (auto& p : pads)
        if (p.id == selectedPadId)
            for (auto& it : library) if (it->id == p.sampleId) sample = it->name;
    if (sample.isEmpty() && ! library.empty()) sample = library.front()->name;
    return sample;
}

String Model::suggestedSessionName() const
{
    return sessionStore.suggestedFileName (sessionSampleName());   // lauki-<sample>-<date>.json, as every app
}

void Model::fillField()
{
    const auto slots = initialGridSlots();
    while (pads.size() < slots.size())
    {
        const auto pt = slots[pads.size()];
        createPad ("Pad " + String (nextPadId), pt.x, pt.y);
    }
    // the last sample chosen, or any there is, or the one that comes with Lauki. A pad whose sample is missing keeps waiting for it
    SampleItem* item = getSample (lastSelectedSampleId);
    if (item == nullptr) item = ! library.empty() ? library.front().get() : addBuiltInSound();
    if (item != nullptr)
    {
        lastSelectedSampleId = item->id;
        for (auto& p : pads)
            if (p.sampleId == 0 && ! p.pending) { p.sampleId = item->id; p.name = item->name.substring (0, 20); }
    }
    if (getPad (selectedPadId) == nullptr) { selectedPadId = pads.front().id; selectedIds = { selectedPadId }; }
    cardOrder.clear();                     // the panel: the order of the app, and open what is open the first time
    foldPad = foldControl = foldSettings = false;
    syncPads();
    listeners.call ([] (Listener& l) { l.padsStructureChanged(); l.libraryChanged(); l.selectionChanged(); });
    resetToDefault();                      // the settings, and every pad on its place of the grid
    notifyToast ("Reset to default: settings, panel, and the field full of pads (samples, pad sounds and sessions kept).");
}

void Model::resetToDefault()
{
    for (const auto& d : PARAMS)
        if (auto* prm = apvts.getParameter (d.id))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->getDefaultValue());
            prm->endChangeGesture();
        }
    background = Colours::white;
    removeFieldImage();
    guidesVisible = true;
    padAnimation = true;
    // every pad back on the initial grid (locked ones too: this is a full reset); sounds and samples stay
    const auto slots = initialGridSlots();
    std::vector<int> ids;
    for (size_t i = 0; i < pads.size() && ! slots.empty(); ++i)
    {
        const auto pt = slots[i % slots.size()];
        pads[i].x = pads[i].homeX = pt.x;
        pads[i].y = pads[i].homeY = pt.y;
        ids.push_back (pads[i].id);
    }
    padsChanged (ids);
    notifySettings();
    notifyToast ("Reset to default: parameters, settings and pad layout (samples and sessions kept).");
}

void Model::loadSessionFiles (const Array<File>& files)
{
    // only the files dropped; the first one becomes the current session
    int index = -1;
    const auto msg = sessionStore.importFiles (files, index);
    const bool isError = sessionStore.messageIsError;
    if (index >= 0) applySession (index);
    listeners.call ([] (Listener& l) { l.sessionsChanged(); });
    if (index < 0 || isError || ! msg.startsWith ("Imported 1 session.")) notifyToast (msg, isError);
}

// ---------------------------------------------------------------- SAMPLING card
File Model::recordingsFolder() const
{
    if (recordingsDir != File()) return recordingsDir;
    return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Lauki").getChildFile ("recordings");
}

File Model::nextRecordingFile() const
{
    // rec-001.wav, rec-002.wav...: one more than the highest number in the folder (short names for the pads)
    int highest = 0;
    for (const auto& f : recordingsFolder().findChildFiles (File::findFiles, false, "rec-*.wav"))
        highest = std::max (highest, f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("rec-", false, false).getIntValue());
    return recordingsFolder().getChildFile ("rec-" + String (highest + 1).paddedLeft ('0', 3) + ".wav").getNonexistentSibling();
}

void Model::setRecSource (RecSource s)
{
    if (isRecorderActive()) return;   // fixed while recording (the file's channels depend on it)
    recorder.source = jlimit (0, kNumRecSources - 1, (int) s);
    notifyRecorder();
}

void Model::setRecThresholdDb (float db)
{
    recorder.thresholdDb = jlimit (kRecThresholdOff, 0.0f, db);
    notifyRecorder();
}

void Model::setRecGainDb (float db)
{
    recorder.gainDb[(int) recSource()] = jlimit (kRecGainMinDb, kRecGainMaxDb, db);   // not rounded (guide §3)
    notifyRecorder();
}

void Model::toggleRecorder()
{
    if (isRecorderActive()) stopRecorder(); else startRecorder();
}

void Model::startRecorder()
{
    const auto src = recSource();
    if (src != RecSource::Output && recorder.numInputs() == 0)
    {
        const String msg ("No audio input: enable one in Options > Audio/MIDI Settings (in a plugin, give Lauki an input in the host)");
        if (src != RecSource::InputPlusOutput) { notifyToast (msg + ", or record the Lauki output.", true); return; }
        notifyToast (msg + ": recording the Lauki output only.");
    }
    String error;
    if (! recorder.start (nextRecordingFile(), error)) { notifyToast ("Cannot record: " + error, true); return; }
    notifyRecorder();
}

void Model::stopRecorder()
{
    const bool wasWaiting = recorder.getState() == SampleRecorder::State::Waiting;
    const File f = recorder.stop();
    notifyRecorder();
    if (f.existsAsFile())
        loadFilesAsync ({ f }, recIntoPad ? LoadKind::RecordingIntoPad : LoadKind::Recording);
    else if (wasWaiting)
        notifyToast ("Nothing recorded: the signal never reached the Start at level.");
}

void Model::stopRecorderIfRateChanged()
{
    if (! recorder.rateChanged()) return;
    const File f = recorder.stop();
    notifyRecorder();
    if (f.existsAsFile()) loadFilesAsync ({ f }, recIntoPad ? LoadKind::RecordingIntoPad : LoadKind::Recording);
    notifyToast (String ("Sampling stopped: the sample rate changed.") + (f.existsAsFile() ? " What there was is saved." : ""), true);
}

// ---------------------------------------------------------------- plugin state
void Model::convertOldSessions (ValueTree& state)
{
    // only when the state has no "sessions" property (ixi-juce-guide §5, "One session code")
    const auto ses = state.getChildWithName ("SESSIONS");
    if (state.hasProperty ("sessions") || ! ses.isValid()) return;
    Array<var> list;
    StringArray keys;
    String selected;
    const int active = (int) ses.getProperty ("active", -1);
    for (int i = 0; i < ses.getNumChildren(); ++i)
    {
        const auto t = ses.getChild (i);
        const String path = t.getProperty ("file").toString();
        String name = t.getProperty ("name").toString();
        if (name.isEmpty()) name = File (path).getFileNameWithoutExtension();
        // the key is the file name with .json, and unique: two sessions with the same name get different ones
        String key = name + ".json";
        for (int n = 2; keys.contains (key); ++n) key = name + " (" + String (n) + ").json";
        keys.add (key);
        auto* o = new DynamicObject();
        o->setProperty ("key", key);
        o->setProperty ("file", path);
        o->setProperty ("data", JSON::parse (t.getProperty ("json").toString()));
        list.add (var (o));
        if (i == active) selected = key;
    }
    state.setProperty ("sessions", JSON::toString (var (list), true), nullptr);
    state.setProperty ("selectedSession", selected, nullptr);
    state.removeChild (ses, nullptr);
}

ValueTree Model::toValueTree() const
{
    ValueTree v ("MODEL");
    v.setProperty ("guidesVisible", guidesVisible, nullptr);
    v.setProperty ("foldPad", foldPad, nullptr);
    v.setProperty ("foldControl", foldControl, nullptr);
    v.setProperty ("foldSampling", foldSampling, nullptr);
    v.setProperty ("foldSessions", foldSessions, nullptr);
    v.setProperty ("foldSettings", foldSettings, nullptr);
    if (! cardOrder.isEmpty()) v.setProperty ("cardOrder", cardOrder.joinIntoString (","), nullptr);
    v.setProperty ("recSource", kRecSourceIds[(int) recSource()], nullptr);
    v.setProperty ("recThreshold", recThresholdDb(), nullptr);
    for (int i = 0; i < kNumRecSources; ++i)
        v.setProperty ("recGain_" + String (kRecSourceIds[i]), recorder.gainDb[i].load(), nullptr);
    v.setProperty ("recIntoPad", recIntoPad, nullptr);
    v.setProperty ("session", JSON::toString (toSessionJson(), true), nullptr);
    ValueTree lib ("LIBRARY");
    for (auto& s : library)
    {
        ValueTree e ("SAMPLE");
        e.setProperty ("name", s->name, nullptr);
        e.setProperty ("path", s->path, nullptr);
        e.setProperty ("duration", s->duration, nullptr);
        lib.appendChild (e, nullptr);
    }
    v.appendChild (lib, nullptr);
    // the Session menu, so it survives closing the app / the plugin window (common format: sessions, selectedSession, removedPresets)
    sessionStore.toState (v);
    return v;
}

void Model::fromValueTree (const ValueTree& v)
{
    if (! v.hasType ("MODEL")) return;
    guidesVisible = (bool) v.getProperty ("guidesVisible", true);
    foldPad = (bool) v.getProperty ("foldPad", false);
    foldControl = (bool) v.getProperty ("foldControl", false);
    foldSampling = (bool) v.getProperty ("foldSampling", true);
    foldSessions = (bool) v.getProperty ("foldSessions", true);
    foldSettings = (bool) v.getProperty ("foldSettings", false);
    cardOrder = StringArray::fromTokens (v.getProperty ("cardOrder").toString(), ",", {});
    if (! isRecorderActive())
    {
        const String id = v.getProperty ("recSource", kRecSourceIds[(int) RecSource::Input12]).toString();
        for (int i = 0; i < kNumRecSources; ++i) if (id == kRecSourceIds[i]) recorder.source = i;
    }
    recorder.thresholdDb = jlimit (kRecThresholdOff, 0.0f, (float) (double) v.getProperty ("recThreshold", kRecThresholdOff));
    for (int i = 0; i < kNumRecSources; ++i)
        recorder.gainDb[i] = jlimit (kRecGainMinDb, kRecGainMaxDb,
                                     (float) (double) v.getProperty ("recGain_" + String (kRecSourceIds[i]), kRecGainDefaultDb[i]));
    recIntoPad = (bool) v.getProperty ("recIntoPad", false);
    notifyRecorder();
    {
        ValueTree st = v.createCopy();
        convertOldSessions (st);           // a state of v0.3.2 or earlier: its SESSIONS child
        if (st.hasProperty ("sessions"))
        {
            sessionStore.fromState (st);
            listeners.call ([] (Listener& l) { l.sessionsChanged(); });
        }
    }
    // The sound inside the app is only for the first start: a state without it (deleted, or older) does not get it
    bool hasBuiltIn = false;
    for (auto e : v.getChildWithName ("LIBRARY")) hasBuiltIn |= isBuiltIn (e.getProperty ("path").toString());
    if (hasBuiltIn) addBuiltInSound();
    else
        for (auto& it : library) if (isBuiltIn (it->path)) { removeSample (it->id); break; }
    const var data = JSON::parse (v.getProperty ("session").toString());
    if (data.isObject())
    {
        const var& g = data["global"];
        background = hexToColour (g["backgroundColor"].toString(), Colours::white);
        imageFromJson (g["image"], {});
        if (! g.hasProperty ("pitchGrid") && (bool) g["snapToGrid"])   // state saved before the pitch grid (v0.1.0)
            setPitchGrid (PitchGrid::Cents);
        padAnimation = g["padAnimation"].isVoid() ? true : (bool) g["padAnimation"];
        restorePads (data["pads"], (int) clampNum (data["selectedPadIndex"], 0, MAX_PADS, 0), false);
    }
    // Reload the whole library (also samples no pad uses) + the ones the pads ask for
    StringArray paths;
    for (auto e : v.getChildWithName ("LIBRARY")) paths.add (e.getProperty ("path").toString());
    for (auto& p : pads) if (p.pending) paths.add (p.pending->path);
    Array<File> files;
    for (auto& path : paths)
    {
        bool already = false;
        for (auto& s : library) already |= s->path == path;
        if (already || path.isEmpty() || ! File::isAbsolutePath (path)) continue;
        const File f (path);
        if (f.existsAsFile() && ! files.contains (f)) files.add (f);
    }
    if (! files.isEmpty()) loadFilesAsync (files, LoadKind::Restore);
}

} // namespace lauki
