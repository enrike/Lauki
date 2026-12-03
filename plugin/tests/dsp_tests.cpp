// Pruebas del DSP en C++: las mismas que web/test/dsp-test.js para el AudioWorklet.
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
static bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }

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
    struct PadCfg { float x = 0, y = 0, vol = 0; int loop = 0, rev = 0, retrig = 0; float ts = 0, te = 1; int smp = 1; };
    void pad (int s, PadCfg c)
    {
        auto& t = dsp->pads;
        t.x[s] = c.x; t.y[s] = c.y; t.gain[s] = dbToGain (c.vol); t.loop[s] = (uint8_t) c.loop; t.rev[s] = (uint8_t) c.rev;
        t.retrig[s] = (uint8_t) c.retrig; t.ts[s] = c.ts; t.te[s] = c.te; t.smp[s] = c.smp; t.used[s] = 1;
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
        }
    }
    int voicesOn() { int c = 0; for (int p = 0; p < MAX_PADS; ++p) c += dsp->status.loopPhase[p] >= 0 ? 1 : 0; return c; }
};

static std::vector<float> sine (double f, double sr, double sec)
{
    std::vector<float> v ((size_t) std::lround (sr * sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) std::sin (2 * M_PI * f * (double) i / sr);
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

    { Rig r; r.sample (1, dc (1, iSR), {}, SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      ok (near (L[4000], M_SQRT1_2, 1e-4) && near (R[4000], M_SQRT1_2, 1e-4), "pan mono centro = -3 dB"); }
    { Rig r; r.sample (1, dc (0.5f, iSR), dc (0.25f, iSR), SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      ok (near (L[4000], 0.5, 1e-4) && near (R[4000], 0.25, 1e-4), "pan estereo centro = 0 dB"); }
    { Rig r; r.sample (1, dc (0.5f, iSR), dc (0.25f, iSR), SR); Rig::PadCfg c; c.x = -1; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      ok (near (L[4000], 0.75, 1e-4) && near (R[4000], 0, 1e-4), "pan estereo L = inL+inR"); }
    { Rig r; r.sample (1, dc (1, iSR), {}, SR); Rig::PadCfg c; c.x = 0.5f; c.vol = -6; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      const double g = std::pow (10, -6.0 / 20), th = 0.75 * M_PI / 2;
      ok (near (L[4000], g * std::cos (th), 1e-4) && near (R[4000], g * std::sin (th), 1e-4), "pan mono +0.5 y vol -6 dB"); }
    { Rig r; r.sample (1, sine (441, SR, 2), {}, SR); Rig::PadCfg c; c.y = 1; r.pad (0, c); r.trig (0); r.render (L, R, iSR / 2);
      ok (near (zc (L, 0, iSR / 2) * 2, 882, 3), "+12 st duplica la frecuencia", std::to_string (zc (L, 0, iSR / 2) * 2) + " Hz"); }
    { Rig r; r.sample (1, sine (480, 48000, 2), {}, 48000); r.pad (0, {}); r.trig (0); r.render (L, R, iSR);
      ok (near (zc (L, 0, iSR), 480, 2), "sample a 48 kHz a su tono con host a " + std::to_string (iSR), std::to_string (zc (L, 0, iSR)) + " Hz"); }
    { Rig r; r.sample (1, dc (1, 2000), {}, SR); r.pad (0, {}); r.trig (0); r.render (L, R, 4096);
      const int attackN = (int) std::lround (0.002 * SR);
      ok (L[0] == 0 && L[(size_t) attackN + 2] > 0.7f, "fade-in de 2 ms");
      ok (std::abs (L[1999]) < 0.02f && L[2005] == 0 && L[1500] > 0.7f, "one-shot termina con fade"); }
    for (int xf = 0; xf < 2; ++xf)
    {
        std::vector<float> ramp ((size_t) iSR);
        for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (-0.9 + 1.8 * i / SR);
        Rig r; r.prm.loopXfade = xf == 1; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.loop = 1; c.te = 0.1f; r.pad (0, c); r.trig (0);
        r.render (L, R, iSR); const double j = maxJump (L, 1000, iSR);
        ok (xf ? j < 0.02 : j > 0.1, std::string ("loop crossfade ") + (xf ? "ON -> sin click" : "OFF -> click (original)"), "salto=" + std::to_string (j));
    }
    { std::vector<float> ramp ((size_t) iSR); for (int i = 0; i < iSR; ++i) ramp[(size_t) i] = (float) (i / SR);
      Rig r; r.sample (1, ramp, {}, SR); Rig::PadCfg c; c.rev = 1; c.ts = 0.5f; r.pad (0, c); r.trig (0); r.render (L, R, iSR);
      const double a = L[1000] / M_SQRT1_2, b = L[10000] / M_SQRT1_2;
      ok (a > 0.97 && b < a && near (a - b, 9000 / SR, 0.002), "reverse lee la region hacia atras"); }
    { Rig r; r.sample (1, dc (1, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, 4096);
      r.trig (0, 0); r.render (L, R, 4096); const int n25 = (int) std::lround (0.025 * SR);
      ok (near (L[(size_t) n25 / 2] / L[0], 0.01, 0.002) && L[(size_t) n25 + 130] == 0 && r.voicesOn() == 0, "clic en loop activo -> release -80 dB/25 ms"); }
    { Rig r; r.sample (1, dc (0.1f, iSR), {}, SR);
      for (int i = 0; i < 13; ++i) { Rig::PadCfg c; c.loop = 1; r.pad (i, c); r.dsp->order[i] = i; }
      r.dsp->orderLen = 13;
      std::vector<MidiEvent> ev; for (int i = 0; i < 13; ++i) ev.push_back ({ i, 0x90, (uint8_t) (36 + i), 100 });
      r.render (L, R, 128 * 30, ev);
      bool has0 = r.dsp->status.loopPhase[0] >= 0, has12 = r.dsp->status.loopPhase[12] >= 0;
      ok (r.voicesOn() == 12 && ! has0 && has12, "MIDI nota 36+n -> pad n; el 13.o para el mas antiguo");
      r.render (L, R, 128 * 30, { { 0, 0xb0, 123, 0 } }); ok (r.voicesOn() == 0, "CC 123 = Stop All"); }
    { Rig r; r.sample (1, sine (441, SR, 3), {}, SR); r.pad (0, {}); r.trig (0);
      std::vector<float> a, b; r.render (a, b, iSR / 4); Rig::PadCfg c; c.y = 1; r.pad (0, c); r.render (L, R, iSR / 2);
      ok (near (zc (L, iSR / 4, iSR / 2) * 4, 882, 6) && maxJump (L, 0, iSR / 2) < 0.05, "one-shot sigue el pitch en vivo, sin escalon"); }
    { Rig r; r.sample (1, sine (441, SR, 1), {}, SR); r.pad (0, {}); r.trig (0);
      std::vector<float> a, b; r.render (a, b, iSR / 10);
      r.dsp->pads.ts[0] = 0.8f; r.render (L, R, 512);
      ok (maxJump (L, 0, 512) < 0.05 && L[400] == 0, "mover la region delante de un one-shot: fade, sin corte seco"); }
    { Rig r; r.sample (1, dc (0.01f, iSR), {}, SR); Rig::PadCfg c; c.retrig = 1; r.pad (0, c);
      for (int i = 0; i < 5; ++i) { r.trig (0); r.render (L, R, 128); }
      r.render (L, R, 128 * 40); ok (r.dsp->status.oneShot[0] == 1 && near (L[5000], 0.01 * M_SQRT1_2, 1e-4), "retrigger ON deja una sola voz", std::to_string (L[5000] / (0.01 * M_SQRT1_2)) + " voces"); }
    { Rig r; r.sample (1, dc (0.01f, iSR), {}, SR); r.pad (0, {}); for (int i = 0; i < 100; ++i) r.trig (0);
      r.render (L, R, 1024); ok (near (L[1000], 64 * 0.01 * M_SQRT1_2, 1e-3), "pool limitado a 64 voces", std::to_string (L[1000] / (0.01 * M_SQRT1_2)) + " voces"); }
    { Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (3, c); r.cseq = 6; r.trig (3); r.render (L, R, iSR / 2);
      ok (r.dsp->status.cseq == 7 && r.dsp->status.loopPhase[3] >= 0 && r.dsp->status.peakL > 0.3f, "estado: fase de loop, pico y cseq"); }
    { // muestra retirada: se cuenta mientras suena y deja de contarse al parar
      Rig r; r.sample (1, dc (0.5f, iSR), {}, SR); Rig::PadCfg c; c.loop = 1; r.pad (0, c); r.trig (0); r.render (L, R, 1024);
      r.owned[0]->retired = true; r.dsp->samples[1] = nullptr; r.dsp->pushCommand ({ Command::StopAll, -1, 0, 9 });
      r.render (L, R, 256); const int during = r.dsp->status.retiredRefs; r.render (L, R, 4096);
      ok (during == 1 && r.dsp->status.retiredRefs == 0, "samples retirados: referencias contadas hasta que la voz muere"); }
    { Rig r; r.sample (1, sine (300, SR, 4), sine (301, SR, 4), SR); Rig::PadCfg c; c.x = 0.3f; c.y = 0.2f; r.pad (0, c);
      for (int i = 0; i < 64; ++i) r.trig (0);
      std::vector<float> l (128), rr (128); r.dsp->process (l.data(), rr.data(), 128, r.prm, nullptr, 0);
      const int blocks = (int) (SR * 3 / 128);
      auto t0 = std::chrono::steady_clock::now();
      for (int b = 0; b < blocks; ++b) r.dsp->process (l.data(), rr.data(), 128, r.prm, nullptr, 0);
      const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
      std::printf ("INFO rendimiento: 64 voces estereo, 3 s de audio en %.0f ms -> %.1f %% de un nucleo\n", ms, ms / 30.0); }

    std::printf (fails ? "\n%d FALLOS\n" : "\nTodo OK\n", fails);
    return fails ? 1 : 0;
}
