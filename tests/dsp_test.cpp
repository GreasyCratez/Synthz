// dsp_test.cpp - Synthz. SPDX-License-Identifier: MIT
#include "synthz_engine.h"
#include "synthz_params.h"
#include "test_util.h"
using namespace synp;

static nine::Settings base(int voice = 0)
{
    nine::Settings s; const float d[] = { 0, 0, 100, 50, 50, (float)voice, 1, 50, 30, 0, 0, 0, 0, 0 };
    for (int i = 0; i < 14; ++i) s.v[i] = d[i];
    return s;
}
int main()
{
    const double fs = 44100;
    common<syn::Engine>(kVoice, 9, kEngage, kBSlip, kBRails, kBend, base());
    auto e = std::make_unique<syn::Engine>();
    e->prepare(fs);

    Buf one; pluck(one, fs, 0, 1.2, 220, 0.3);
    bool oct = true;
    for (int v : { (int)syn::kFatPoly, (int)syn::kSweep, (int)syn::kFuzz })
        for (int k = 0; k < 4; ++k)
        {
            nine::Settings s = base(v); s.v[kCtrl2] = 12.5f + 25.0f * (float)k; if (v != syn::kSweep) s.v[kCtrl1] = 80;
            const double want = 220 * std::pow(2.0, k - 1);
            Out o = play(*e, s, one, fs);
            const double t = tone(o.l, fs, 0.3, 0.5, want), below = tone(o.l, fs, 0.3, 0.5, want * 0.5);
            const bool good = t > 0.01 && below < t * (v == syn::kFuzz ? 9.0 : 0.25);
            if (!good) std::printf("    voice %d octave %d: %.4f at %.0f Hz, %.4f an octave below\n", v + 1, k - 1, t, want, below);
            oct = oct && good;
        }
    check(oct, "CTRL 2 plays four octaves (Fat Poly, Mini Sweep, Fuzz Solo)");

    bool iv = true; double ref = 0;
    for (int k = 0; k < 8; ++k)
    {
        nine::Settings s = base(syn::kFifths); s.v[kCtrl1] = 90; s.v[kCtrl2] = 6.0f + 12.5f * (float)k;
        Out o = play(*e, s, one, fs); const double t = tone(o.l, fs, 0.1, 0.5, 220 * syn::kInterval[k]);
        if (k == 1) ref = t;
        if (t < 0.004) { iv = false; std::printf("    interval %d: %.4f\n", k, t); }
    }
    check(iv && ref > 0.02, "FIFTHS: all eight intervals sound");

    Buf chord; for (double f : { 130.81, 164.81, 196.0 }) pluck(chord, fs, 0, 1.2, f, 0.18);
    bool poly = true;
    for (int v : { 0, 1, 2, 3, 4, 5, 7, 8 })
    {
        nine::Settings s = base(v); s.v[kCtrl2] = v == syn::kVibe || v == syn::kSixVoice || v == syn::kStrings ? 0.0f : 40.0f; s.v[kCtrl1] = v == syn::kGlide ? 0.0f : 60.0f;
        Out o = play(*e, s, chord, fs);
        for (double f : { 130.81, 164.81, 196.0 }) { const double t = tone(o.l, fs, 0.3, 0.6, f), g = tone(o.l, fs, 0.3, 0.6, f * 1.0905); if (t < 0.006 || g > 0.5 * t) { poly = false; std::printf("    voice %d, %.0f Hz: %.4f, between the notes %.4f\n", v + 1, f, t, g); } }
    }
    check(poly, "a chord stays a chord on every chord voice");

    {   // sweeps: up gets brighter, down gets duller
        nine::Settings s = base(syn::kSweep); s.v[kCtrl2] = 40; s.v[kCtrl1] = 25; Out u = play(*e, s, one, fs); s.v[kCtrl1] = 80; Out d = play(*e, s, one, fs);
        const double u0 = bright(u.l, fs, 0.02, 0.06), u1 = bright(u.l, fs, 0.30, 0.1), d0 = bright(d.l, fs, 0.02, 0.06), d1 = bright(d.l, fs, 0.8, 0.1);
        std::printf("    up: %.0f -> %.0f, down: %.0f -> %.0f\n", u0, u1, d0, d1);
        check(u1 > 1.3 * u0 && d0 > 1.5 * d1, "MINI SWEEP: left of noon opens, right of noon closes");
    }
    {   // the glide
        Buf two; pluck(two, fs, 0, 0.6, 110, 0.3); pluck(two, fs, 0.6, 1.0, 220, 0.3);
        double at[2]; int k = 0;
        for (float c2 : { 5.0f, 70.0f })
        {
            nine::Settings s = base(syn::kGlide); s.v[kSynth] = 0; s.v[kCtrl1] = 100; s.v[kCtrl2] = c2;
            Out o = play(*e, s, two, fs); at[k] = tone(o.l, fs, 0.68, 0.12, 220) / (rms(o.l, fs, 0.68, 0.12) + 1e-9); ++k;
        }
        std::printf("    arrived after 0.1 s: %.2f fast, %.2f slow\n", at[0], at[1]);
        check(at[0] > 0.35 && at[1] < 0.6 * at[0], "GLIDE LEAD: CTRL 2 is the glide time");
    }
    {   // bass octaves
        bool b = true; for (int k = 0; k < 3; ++k) { nine::Settings s = base(syn::kMoonBass); s.v[kCtrl2] = 16.0f + 33.0f * (float)k; s.v[kCtrl1] = 60; Out o = play(*e, s, one, fs); const double w = 220 * std::pow(2.0, k - 2); const double t = tone(o.l, fs, 0.3, 0.5, w); if (t < 0.02) { b = false; std::printf("    %d: %.4f\n", k, t); } }
        check(b, "MOON BASS: three octaves");
    }
    std::printf("Synthz DSP tests: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
