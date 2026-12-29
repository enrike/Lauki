// C++ DSP tests: the same as web/test/dsp-test.js for the AudioWorklet.
#include "../Source/dsp/LaukiDSP.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

using namespace lauki;

static int fails = 0;
static void ok (bool c, const std::string& msg, const std::string& extra = {})
{
    std::printf ("%s %s%s%s\n", c ? "OK  " : "FAIL", msg.c_str(), extra.empty() ? "" : "  ", extra.c_str());
    if (! c) ++fails;
}
static constexpr double kPi = 3.14159265358979323846, kSqrtHalf = 0.70710678118654752440;
static bool approx (double a, double b, double tol) { return std::abs (a - b) <= tol; }

static double SR = 44100;

struct Rig
{
    std::unique_ptr<LaukiDSP> dsp = std::make_unique<LaukiDSP>();
    std::vector<std::unique_ptr<SampleData>> owned;
    Params prm;
    int cseq = 0;
    Rig() { dsp->prepare (SR); }

    void sample (int id, std::vector<float> l, std::vector<float> r, double sr)
    {
        auto d = std::make_unique<SampleData>();
        d->len = (int) l.size(); d->sr = sr; d->stereo = ! r.empty();
        d->c0 = std::move (l); d->c1 = std::move (r);
        dsp->samples[id].store (d.get());
        owned.push_back (std::move (d));
    }
    struct PadCfg { float x = 0, y = 0, vol = 0; int loop = 0, rev = 0; float ts = 0, te = 1; int smp = 1; float gap = 0; int gate = 0; float det = 0; };
    void pad (int s, PadCfg c)
    {
        auto& t = dsp->pads;
        t.x[s] = c.x; t.y[s] = c.y; t.gain[s] = dbToGain (c.vol); t.loop[s] = (uint8_t) c.loop; t.rev[s] = (uint8_t) c.rev;
        t.ts[s] = c.ts; t.te[s] = c.te; t.smp[s] = c.smp; t.gap[s] = c.gap; t.gate[s] = (uint8_t) c.gate; t.detune[s] = c.det; t.used[s] = 1;
    }
    void trig (int s, int force = 1) { dsp->pushCommand ({ Command::Trig, s, force, ++cseq }); }
    void render (std::vector<float>& L, std::vector<float>& R, int frames, std::vector<MidiEvent> midi = {})
    {
        L.assign ((size_t) frames, 0); R.assign ((size_t) frames, 0);
        for (int o = 0; o < frames; o += 128)
        {
            const int n = std::min (128, frames - o);
            std::vector<MidiEvent> ev;
            if (o == 0) ev = midi;
            dsp->process (L.data() + o, R.data() + o, n, prm, ev.data(), (int) ev.size());
            dsp->meter (L.data() + o, R.data() + o, n);
        }
    }
    int voicesOn() { int c = 0; for (int p = 0; p < MAX_PADS; ++p) c += dsp->status.loopPhase[p] >= 0 ? 1 : 0; return c; }
};

static std::vector<float> sine (double f, double sr, double sec)
{
    std::vector<float> v ((size_t) std::lround (sr * sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) std::sin (2 * kPi * f * (double) i / sr);
    return v;
}
static std::vector<float> dc (float val, int n) { return std::vector<float> ((size_t) n, val); }
static int zc (const std::vector<float>& a, int from, int to)
{
    int n = 0;
    for (int i = from + 1; i < to; ++i) if (a[(size_t) i - 1] < 0 && a[(size_t) i] >= 0) ++n;
    return n;
}
static double maxJump (const std::vector<float>& a, int from, int to)
{
    double m = 0;
    for (int i = from + 2; i < to; ++i) m = std::max (m, (double) std::abs (a[(size_t) i] - 2 * a[(size_t) i - 1] + a[(size_t) i - 2]));
    return m;
}

int main (int argc, char** argv)
{
    if (argc > 1) SR = std::atof (argv[1]);
    const int iSR = (int) SR;
    std::vector<float> L, R;

    // numbered pitch references: at least 3 in view in any range (shared rule)
    ok (lauki::pitchLabelStepCents (-12, 12, 0.5) == 600, "pitch labels: +/-12 every 6 st (-6, 0, +6)");
    ok (lauki::pitchLabelStepCents (-36, 36, 1.5) == 1200, "pitch labels: +/-36 every octave");
    ok (lauki::pitchLabelStepCents (1, 8, 0.2) == 100, "pitch labels: +1 to +8 every semitone");
    ok (lauki::pitchLabelStepCents (0, 2, 0.1) == 50, "pitch labels: 0 to +2 every half semitone");
    ok (lauki::pitchLabelStepCents (4, 5, 0.03) == 10, "pitch labels: +4 to +5 every 10 cents");

    { Rig r; r.sample (1, dc (1, iSR), {}, SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      ok (approx (L[4000], kSqrtHalf, 1e-4) && approx (R[4000], kSqrtHalf, 1e-4), "mono pan centre = -3 dB"); }
    { Rig r; r.sample (1, dc (0.5f, iSR), dc (0.25f, iSR), SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      ok (approx (L[4000], 0.5, 1e-4) && approx (R[4000], 0.25, 1e-4), "stereo pan centre = 0 dB"); }
    { Rig r; r.sample (1, dc (0.5f, iSR), dc (0.25f, iSR), SR); Rig::PadCfg c; c.x = -1; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      ok (approx (L[4000], 0.75, 1e-4) && approx (R[4000], 0, 1e-4), "stereo pan L = inL+inR"); }
    { Rig r; r.sample (1, dc (1, iSR), {}, SR); Rig::PadCfg c; c.x = 0.5f; c.vol = -6; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      const double g = std::pow (10, -6.0 / 20), th = 0.75 * kPi / 2;
      ok (approx (L[4000], g * std::cos (th), 1e-4) && approx (R[4000], g * std::sin (th), 1e-4), "mono pan +0.5 and vol -6 dB"); }
    { Rig r; r.sample (1, sine (441, SR, 2), {}, SR); Rig::PadCfg c; c.y = 1; r.pad (0, c); r.trig (0); r.render (L, R, iSR / 2);
      ok (approx (zc (L, 0, iSR / 2) * 2, 882, 3), "+12 st doubles the frequency", std::to_string (zc (L, 0, iSR / 2) * 2) + " Hz"); }
    { Rig r; r.sample (1, sine (480, 48000, 2), {}, 48000); r.pad (0, {}); r.trig (0); r.render (L, R, iSR);
      ok (approx (zc (L, 0, iSR), 480, 2), "48 kHz sample at its pitch with the host at " + std::to_string (iSR), std::to_string (zc (L, 0, iSR)) + " Hz"); }
    { Rig r; r.sample (1, dc (1, 2000), {}, SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      const int attackN = (int) std::lround (0.002 * SR);
      ok (L[0] == 0 && L[(size_t) attackN + 2] > 0.7f, "2 ms fade-in");
      ok (std::abs (L[1999]) < 0.02f && L[2005] == 0 && L[1500] > 0.7f, "one-shot ends with a fade"); }
    for (int xf = 0; xf < 2; ++xf)
    {
        std::vector<float> ramp ((size_t) iSR);
        for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (-0.9 + 1.8 * i / SR);
        Rig r; r.prm.loopXfade = xf == 1; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.loop = 1; c.te = 0.1f; r.pad (0, c); r.trig (0);
        r.render (L, R, iSR); const double j = maxJump (L, 1000, iSR);
        ok (xf ? j < 0.02 : j > 0.1, std::string ("loop crossfade ") + (xf ? "ON -> no click" : "OFF -> click (original)"), "jump=" + std::to_string (j));
    }
    // Loop crossfade: it takes no time from the loop. A pulse in the middle of the region, 100 passes: always at the exact sample
    for (int rev = 0; rev < 2; ++rev) for (double sec : { 0.5, 0.02 }) for (int whole = 0; whole < 2; ++whole)
    {
        const int n = (int) std::lround (sec * SR), from = whole ? 0 : n / 2, total = whole ? n : n * 2;
        std::vector<float> p ((size_t) total, 0.0f); p[(size_t) (from + n / 2)] = 1;
        Rig r; r.prm.loopXfade = true; r.sample (1, p, {}, SR); Rig::PadCfg c; c.loop = 1; c.rev = rev;
        c.ts = (float) from / (float) total; c.te = (float) (from + n) / (float) total; r.pad (0, c); r.trig (0);
        r.render (L, R, n * 102);
        std::vector<int> at; for (int i = 1; i + 1 < n * 102; ++i) if (L[(size_t) i] > 0.2f && L[(size_t) i] >= L[(size_t) i - 1] && L[(size_t) i] > L[(size_t) i + 1]) at.push_back (i);
        const int off = at.size() > 100 ? at[100] - at[0] - n * 100 : 99999;
        ok (at.size() == 102 && std::abs (off) <= 1, "loop crossfade: 100 passes of " + std::to_string ((int) (sec * 1000)) + " ms keep time" + (whole ? ", whole sample" : "") + (rev ? ", reverse" : ""), "off by " + std::to_string (off));
    }
    for (int rev = 0; rev < 2; ++rev)   // the whole sample: nothing comes after its end, it is read back
    {
        std::vector<float> ramp ((size_t) iSR / 4); for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = (float) (-0.9 + 1.8 * (double) i / (double) ramp.size());
        Rig r; r.prm.loopXfade = true; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.loop = 1; c.rev = rev; r.pad (0, c); r.trig (0);
        r.render (L, R, iSR); const double j = maxJump (L, 1000, iSR);
        ok (j < 0.02, std::string ("loop crossfade of a whole sample: no click") + (rev ? ", reverse" : ""), "jump=" + std::to_string (j));
    }
    { // a NaN from the host, in the master or in the pitch range: the sound goes on, with the last good value
      Rig r; r.sample (1, sine (441, SR, 1), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      const float nan = std::nanf (""); r.prm.masterDb = r.prm.pitchMin = r.prm.pitchMax = nan; r.render (L, R, iSR / 4);
      bool finite = true; for (float x : L) finite &= std::isfinite (x);
      ok (finite && approx (zc (L, 0, iSR / 4) * 4, 441, 8) && maxJump (L, 0, iSR / 4) < 0.06, "a NaN in Vol and Pitch Range changes nothing");
      r.prm = {}; r.render (L, R, iSR / 4); float mx = 0; for (float x : L) mx = std::max (mx, x);
      ok (approx (mx, kSqrtHalf, 0.01), "...and nothing stays of it"); }
    { Rig r; r.dsp->prepare (0); r.sample (1, sine (441, 44100, 1), {}, 44100); r.pad (0, {}); r.trig (0); r.render (L, R, 11025);
      bool finite = true; for (float x : L) finite &= std::isfinite (x);
      ok (finite && approx (zc (L, 0, 11025) * 4, 441, 8), "prepared with 0 Hz: as 44100"); }
    { std::vector<float> ramp ((size_t) iSR); for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (i / SR);
      Rig r; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.rev = 1; c.ts = 0.5f; r.pad (0, c); r.trig (0); r.render (L, R, iSR);
      const double a = L[1000] / kSqrtHalf, b = L[10000] / kSqrtHalf;
      ok (a > 0.97 && b < a && approx (a - b, 9000 / SR, 0.002), "reverse reads the region backwards"); }
    { Rig r; r.sample (1, dc (1, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      r.trig (0, 0); r.render (L, R, 4096); const int n25 = (int) std::lround (0.025 * SR);
      ok (approx (L[(size_t) n25 / 2] / L[0], 0.01, 0.002) && L[(size_t) n25 + 130] == 0 && r.voicesOn() == 0, "click on an active loop -> release -80 dB/25 ms"); }
    { Rig r; r.sample (1, dc (0.01f, iSR), {}, SR);
      for (int i = 0; i < 65; ++i) { Rig::PadCfg c; c.loop = 1; r.pad (i, c); r.dsp->order[i] = i; }
      r.dsp->orderLen = 65;
      std::vector<MidiEvent> ev; for (int i = 0; i < 65; ++i) ev.push_back ({ i, 0x90, (uint8_t) (36 + i), 100 });
      r.render (L, R, 128 * 30, ev);
      bool has0 = r.dsp->status.loopPhase[0] >= 0, has64 = r.dsp->status.loopPhase[64] >= 0;
      ok (r.voicesOn() == 64 && ! has0 && has64 && approx (L[3800], 64 * 0.01 * kSqrtHalf, 1e-3), "MIDI note 36+n -> pad n; 64 pads at once, the 65th stops the oldest");
      ok (maxJump (L, 0, 128 * 30) < 0.02, "...without a click", std::to_string (maxJump (L, 0, 128 * 30)));
      r.render (L, R, 128 * 30, { { 0, 0xb0, 123, 0 } }); ok (r.voicesOn() == 0, "CC 123 = Stop All"); }
    { Rig r; r.sample (1, sine (441, SR, 3), {}, SR); r.pad (0, {}); r.trig (0);
      std::vector<float> a, b; r.render (a, b, iSR / 4); Rig::PadCfg c; c.y = 1; r.pad (0, c); r.render (L, R, iSR / 2);
      ok (approx (zc (L, iSR / 4, iSR / 2) * 4, 882, 6) && maxJump (L, 0, iSR / 2) < 0.05, "one-shot follows the pitch live, without steps"); }
    { Rig r; r.sample (1, sine (441, SR, 1), {}, SR); r.pad (0, {}); r.trig (0);
      std::vector<float> a, b; r.render (a, b, iSR / 10);
      r.dsp->pads.ts[0] = 0.8f; r.render (L, R, 512);
      ok (maxJump (L, 0, 512) < 0.05 && L[400] == 0, "moving the region ahead of a one-shot: fade, no hard cut"); }
    { // one sound per pad: a new press cuts the one before
      Rig r; r.sample (1, dc (0.01f, iSR), {}, SR); r.pad (0, {});
      for (int i = 0; i < 100; ++i) { r.trig (0, 0); if (i % 10 == 0) r.render (L, R, 128); }
      r.render (L, R, 128 * 40); ok (r.dsp->status.oneShot[0] == 1 && approx (L[5000], 0.01 * kSqrtHalf, 1e-4), "a press on a sounding one-shot cuts it and starts again: one voice", std::to_string (L[5000] / (0.01 * kSqrtHalf)) + " voices"); }
    { // the four modes of the SP-303: press while silent, press while sounding, let go (MIDI)
      for (int gate = 0; gate < 2; ++gate) for (int loop = 0; loop < 2; ++loop) for (int rev = 0; rev < 2; ++rev)
      {
          std::vector<float> ramp ((size_t) iSR); for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (0.1 + 0.5 * i / SR);
          Rig r; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.gate = gate; c.loop = loop; c.rev = rev; r.pad (0, c);
          r.dsp->order[0] = 0; r.dsp->orderLen = 1;
          const int q = iSR / 4;
          auto playing = [&] { return r.dsp->status.loopPhase[0] >= 0 || r.dsp->status.oneShot[0] == 1; };
          r.render (L, R, q, { { 0, 0x90, 36, 100 } }); const bool starts = playing(); const bool dir = rev ? L[2000] > L[8000] : L[2000] < L[8000];
          r.render (L, R, q, { { 0, 0x80, 36, 0 } });   const bool goesOn = playing();
          bool good = starts && dir && goesOn == ! gate;
          if (! gate)
          {
              r.render (L, R, q, { { 0, 0x90, 36, 100 } });   // sounding: a loop stops, a one-shot starts again
              good &= loop ? ! playing() : playing() && approx (r.dsp->status.shotPhase[0], 0.25, 0.06);
              r.render (L, R, iSR + q); good &= ! playing();   // the one-shot ends by itself
          }
          ok (good, std::string ("Gate ") + (gate ? "on" : "off") + ", Loop " + (loop ? "on" : "off") + (rev ? ", Reverse" : ""));
      } }
    // a loop can start anywhere in its cycle (Play after Stop): in the region or in the gap, in both directions
    for (int rev = 0; rev < 2; ++rev) for (float phase : { 0.0f, 0.3f, 0.8f })
    {
      std::vector<float> ramp ((size_t) iSR); for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (0.1 + 0.5 * i / SR);
      Rig r; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.loop = 1; c.rev = rev; c.gap = 1.0f; r.pad (0, c);   // 1 s of sound, 1 s of gap
      r.dsp->pushCommand ({ Command::Trig, 0, 1, 1, phase }); r.render (L, R, iSR / 10);
      const float ph = r.dsp->status.loopPhase[0];
      const double at = phase * 2 + 0.1, want = at < 1 ? (0.1 + 0.5 * (rev ? 1 - at : at)) * kSqrtHalf : 0.0;
      ok (ph > phase + 0.01 && ph < phase + 0.051 &&   // the status is up to 66 ms old
           approx (L[(size_t) (iSR / 10 - 1)], want, 0.003) && maxJump (L, 0, iSR / 10) < 0.02,
          "a loop starts at " + std::to_string (phase) + " of its cycle" + (rev ? ", reverse" : ""), std::to_string (ph));
    }
    { // the playhead of a one-shot, for the pad
      Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.rev = 1; r.pad (0, c); r.trig (0); r.render (L, R, iSR / 2);
      ok (approx (r.dsp->status.shotPhase[0], 0.5, 0.06) && approx (r.dsp->status.loopDps[0], 1.0, 0.01), "status: where a one-shot is, and how fast", std::to_string (r.dsp->status.shotPhase[0])); }
    { Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (3, c); r.cseq = 6; r.trig (3); r.render (L, R, iSR / 2);
      ok (r.dsp->status.cseq == 7 && r.dsp->status.loopPhase[3] >= 0 && r.dsp->status.peakL > 0.3f, "status: loop phase, peak and cseq"); }
    { // retired sample: counted while it sounds, no longer counted once stopped
      Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, 1024);
      r.owned[0]->retired = true; r.dsp->samples[1] = nullptr; r.dsp->pushCommand ({ Command::StopAll, -1, 0, 9 });
      r.render (L, R, 256); const int during = r.dsp->status.retiredRefs; r.render (L, R, 4096);
      ok (during == 1 && r.dsp->status.retiredRefs == 0, "retired samples: references counted until the voice dies"); }
    // Gap: silence after each repetition of a loop. Region 0.1 s + gap 0.2 s = a repetition every 0.3 s
    for (int rev = 0; rev < 2; ++rev)
    { Rig r; r.prm.loopXfade = true; r.sample (1, dc (0.5f, iSR), {}, SR);
      Rig::PadCfg c; c.loop = 1; c.rev = rev; c.ts = 0.4f; c.te = 0.5f; c.gap = 0.2f; r.pad (0, c); r.trig (0); r.render (L, R, iSR * 2);
      bool good = true;
      for (int k = 0; k < 6; ++k)
      {
          auto at = [&] (double t) { return std::abs (L[(size_t) ((k * 0.3 + t) * SR)]); };
          good &= at (0.01) > 0.3 && at (0.09) > 0.3 && at (0.105) == 0 && at (0.2) == 0 && at (0.295) == 0;
      }
      ok (good, std::string ("gap: 0.1 s of sound, 0.2 s of silence, always in time") + (rev ? " (reverse)" : ""));
      ok (maxJump (L, 0, iSR * 2) < 0.02, "gap: fades at both sides, no clicks", std::to_string (maxJump (L, 0, iSR * 2))); }
    { Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; c.te = 0.1f; c.gap = 0.3f; r.pad (0, c); r.trig (0);
      r.render (L, R, (int) (0.05 * SR)); const float pr = r.dsp->status.loopPhase[0], fr = r.dsp->status.loopFrac[0];
      r.render (L, R, (int) (0.2 * SR)); const float pg = r.dsp->status.loopPhase[0];
      ok (approx (fr, 0.25, 0.01) && pr > 0 && pr < fr && pg > fr && pg < 1, "gap: the status tells region and gap apart");
      r.trig (0, 0); r.render (L, R, 1024); ok (r.voicesOn() == 0, "gap: a click in the silence stops the loop");
      r.trig (0); r.render (L, R, (int) (0.2 * SR)); r.dsp->pads.gap[0] = 0; r.render (L, R, 1024);
      ok (L[1000] > 0.3f, "gap: set to 0 in the silence, the loop goes on at once");
      r.dsp->pads.gap[0] = 4.0f; r.render (L, R, (int) (0.2 * SR)); r.render (L, R, 1024); ok (L[1000] == 0 && r.voicesOn() == 1, "gap: turned on while looping"); }
    { // a region as short as it gets, at a high pitch: the gap still gets in and out
      Rig r; r.prm.pitchMax = 36; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; c.y = 1; c.te = 0.01f; r.pad (0, c); r.trig (0);
      r.render (L, R, 4096); r.dsp->pads.gap[0] = 0.5f; r.render (L, R, 8192); const float q = L[8000];
      r.dsp->pads.gap[0] = 0; r.render (L, R, 8192); float mx = 0; for (float s : L) mx = std::max (mx, s);
      ok (q == 0 && mx > 0.3f, "gap: tiny region at +36 st"); }
    // Detune: a new pitch at every repetition and every start, around the pad's
    for (int mode = 0; mode < 4; ++mode)   // free, Major scale, crossfade without gap, one-shots
    {
        // a ramp: its slope is the playback rate
        std::vector<float> ramp ((size_t) (iSR * 2)); for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = (float) ((double) i / (2 * SR));
        Rig r; if (mode == 1) { r.prm.pitchGrid = PitchGrid::Scale; r.prm.scale = 1; }
        const double centre = mode == 1 ? 4.0 : 0.0;
        r.prm.loopXfade = mode == 2;
        r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.loop = mode != 3; c.ts = 0.4f; c.te = 0.5f; c.det = 1; c.gap = mode < 2 ? 0.05f : 0; if (mode == 1) c.y = 3.6f / 12.0f; r.pad (0, c);   // 3.6 st: the grid says 4
        std::vector<double> st;
        auto slopes = [&]   // semitones of every stretch of constant slope
        {
            const double unit = kSqrtHalf / (2 * SR);
            int run = 0;
            for (size_t i = 400; i + 400 < L.size(); i += 200)
            {
                const double a = (L[i + 200] - L[i]) / 200 / unit, b = (L[i + 100] - L[i]) / 100 / unit;
                const bool flat = a > 0.3 && std::abs (a - b) < 0.02;
                if (flat && ++run == 2) st.push_back (12 * std::log2 (a));
                if (! flat) run = 0;
            }
        };
        if (mode == 3) for (int k = 0; k < 40; ++k) { r.trig (0); r.render (L, R, iSR / 2); slopes(); }
        else { r.trig (0); r.render (L, R, iSR * 12); slopes(); }
        double lo = 99, hi = -99, sum = 0; bool inKey = true;
        for (double x : st) { lo = std::min (lo, x - centre); hi = std::max (hi, x - centre); sum += x - centre; inKey &= std::abs (x - 4.0) < 1.05; }
        const char* names[] = { "gap", "Major scale", "crossfade, no gap", "one-shots" };
        ok (st.size() >= 30 && lo > -1.05 && hi < 1.05 && hi - lo > 1.2 && std::abs (sum / (double) st.size()) < 0.36 && (mode != 1 || inKey),
            std::string ("detune +/-100 cents: a new pitch each time, after the grid (") + names[mode] + ")", std::to_string (st.size()) + " notes, " + std::to_string (lo) + " to " + std::to_string (hi));
    }
    { Rig r; r.sample (1, sine (441, SR, 2), {}, SR); Rig::PadCfg c; c.loop = 1; c.det = 1; r.pad (0, c); r.trig (0); r.render (L, R, iSR / 10);
      r.dsp->pads.detune[0] = 0; r.render (L, R, iSR / 5); r.render (L, R, iSR);
      ok (approx (zc (L, 0, iSR), 441, 2), "detune turned off while it loops: back to the pad's pitch", std::to_string (zc (L, 0, iSR)) + " Hz"); }
    // Gate: the note off stops it; other pads ignore the note off
    { Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (1, c); c.gate = 1; r.pad (0, c); c.loop = 0; r.pad (2, c);
      for (int i = 0; i < 3; ++i) r.dsp->order[i] = i;
      r.dsp->orderLen = 3;
      const int n = 128 * 20; auto& st = r.dsp->status;
      r.render (L, R, n, { { 0, 0x90, 36, 100 }, { 0, 0x90, 37, 100 }, { 0, 0x90, 38, 100 } });
      const bool on = st.loopPhase[0] >= 0 && st.loopPhase[1] >= 0 && st.oneShot[2] == 1;
      r.render (L, R, n, { { 0, 0x80, 36, 0 }, { 0, 0x90, 37, 0 }, { 0, 0x90, 38, 0 } });
      ok (on && st.loopPhase[0] < 0 && st.loopPhase[1] >= 0 && st.oneShot[2] == 0, "gate: note off (or velocity 0) stops it, not the other pads");
      r.trig (0, 0); r.render (L, R, n); r.trig (0, 0); r.render (L, R, n);
      ok (st.loopPhase[0] >= 0, "gate: a second press starts it again, it does not toggle");
      r.render (L, R, n, { { 0, 0x90, 36, 100 } }); r.dsp->pushCommand ({ Command::PadDel, 0, 0, ++r.cseq }); r.render (L, R, n);
      c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, n, { { 0, 0x80, 36, 0 } });
      ok (st.loopPhase[0] >= 0, "gate: the note off of a deleted pad does not stop the one that took its slot"); }
    // Pitch grid (dsp/PitchGrid.h): Scale / Harmonic quantise the sounding pitch, inside the range
    ok (snapToScale (1.4, 6, -12, 12) == 0 && snapToScale (11.6, 6, -12, 12) == 12 && snapToScale (11.6, 6, -12, 11) == 10
            && snapToScale (-13.0, 1, -12, 12) == -12 && snapToScale (1.0, 1, -12, 12) == 2,
        "pitch grid: nearest scale note, kept inside the range");
    ok (kNumScales == 16 && std::string (kScales[8].name) == "Whole tone" && std::string (kScales[12].id) == "pelog"
            && approx (snapToScale (1.0, 12, -12, 12), 1.2, 1e-9) && approx (snapToScale (-5.0, 12, -12, 12), -5.3, 1e-9),
        "pitch grid: the seven new scales are at the end, and Pelog keeps its own tuning (between semitones)");
    ok (harmonicCount (-12, 12) == 4 && harmonicCount (-36, 36) == 64 && harmonicCount (0, 11) == 1
            && approx (snapToHarmonic (6, -12, 12), -12 + 12 * std::log2 (3.0), 1e-9) && snapToHarmonic (30, -12, 12) == 12,
        "pitch grid: harmonic series of the lowest pitch");
    for (int g = 0; g < 4; ++g)
    { Rig r; r.prm.pitchGrid = (PitchGrid) g; r.prm.scale = 1;   // Major
      r.sample (1, sine (441, SR, 2), {}, SR); Rig::PadCfg c; c.y = 0.1f; r.pad (0, c); r.trig (0); r.render (L, R, iSR);
      const double want[] = { 441 * std::pow (2.0, 1.2 / 12), 441 * std::pow (2.0, 1.2 / 12), 441 * std::pow (2.0, 2 / 12.0), 441 };
      ok (approx (zc (L, iSR / 10, iSR) / 0.9, want[g], 3), std::string ("pitch grid ") + kPitchGridNames[g] + ": the pad sounds at "
          + std::to_string ((int) std::lround (want[g])) + " Hz", std::to_string (zc (L, iSR / 10, iSR) / 0.9) + " Hz"); }
    { Rig r; r.sample (1, sine (300, SR, 4), sine (301, SR, 4), SR); Rig::PadCfg c; c.x = 0.3f; c.y = 0.2f; c.loop = 1;
      for (int i = 0; i < 64; ++i) { r.pad (i, c); r.trig (i); }
      std::vector<float> l (128), rr (128); r.dsp->process (l.data(), rr.data(), 128, r.prm, nullptr, 0);
      const int blocks = (int) (SR * 3 / 128);
      auto t0 = std::chrono::steady_clock::now();
      for (int b = 0; b < blocks; ++b) r.dsp->process (l.data(), rr.data(), 128, r.prm, nullptr, 0);
      const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
      std::printf ("INFO performance: 64 pads looping in stereo, 3 s of audio in %.0f ms -> %.1f %% of a core\n", ms, ms / 30.0); }
    { Rig r; r.prm.pitchGrid = PitchGrid::Harmonic; r.prm.pitchMin = -36; r.prm.pitchMax = 36;
      r.sample (1, sine (300, SR, 4), sine (301, SR, 4), SR); Rig::PadCfg c; c.x = 0.3f; c.y = 0.2f; c.loop = 1;
      for (int i = 0; i < 64; ++i) { r.pad (i, c); r.trig (i); }
      std::vector<float> l (128), rr (128);
      const int blocks = (int) (SR * 3 / 128);
      auto t0 = std::chrono::steady_clock::now();
      for (int b = 0; b < blocks; ++b) r.dsp->process (l.data(), rr.data(), 128, r.prm, nullptr, 0);
      const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
      std::printf ("INFO performance with the Harmonic grid (+/-36 st): %.0f ms -> %.1f %% of a core\n", ms, ms / 30.0); }

    std::printf (fails ? "\n%d FALLOS\n" : "\nAll OK\n", fails);
    return fails ? 1 : 0;
}
