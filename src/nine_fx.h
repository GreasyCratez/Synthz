// nine_fx.h - the modulation, room, phaser and level parts shared by the nine-voice pedals (first half from Organz).
// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace nine {

constexpr float kPiF = 3.14159265358979f;
inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float clean(float x) { return x > -8.0f && x < 8.0f ? x : (x >= 8.0f && x < 1.0e30f ? 8.0f : x <= -8.0f && x > -1.0e30f ? -8.0f : 0.0f); }
inline float fastSin(float x)
{
    x = x - 6.2831853f * std::floor(x * 0.15915494f + 0.5f);
    const float y = 1.2732395f * x - 0.4052847f * x * std::fabs(x);
    return 0.225f * (y * std::fabs(y) - y) + y;
}

struct Svf {
    float s1 = 0, s2 = 0, a1 = 1, a2 = 0, a3 = 0, k = 1;
    void set(float hz, float q, float fs)
    {
        const float g = std::tan(kPiF * clampf(hz, 20.0f, 0.44f * fs) / fs);
        k = 1.0f / std::max(0.35f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick(float x, float& lp, float& bp, float& hp)
    {
        const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    inline float lp(float x) { float l, b, h; tick(x, l, b, h); return l; }
    inline float bp(float x) { float l, b, h; tick(x, l, b, h); return b; }
    inline float hp(float x) { float l, b, h; tick(x, l, b, h); return h; }
    void clear() { s1 = s2 = 0.0f; }
};

struct AdaaDrive {
    float x1 = 0.0f, f1 = 1.0f;
    void clear() { x1 = 0.0f; f1 = 1.0f; }
    void shift(float d) { x1 += d; f1 = std::sqrt(1.0f + x1 * x1); }   // a new bias starts without a click
    inline float tick(float x)
    {
        const float f = std::sqrt(1.0f + x * x), d = x - x1;
        float y;
        if (std::fabs(d) > 1.0e-3f) y = (f - f1) / d;
        else { const float m = 0.5f * (x + x1); y = m / std::sqrt(1.0f + m * m); }
        x1 = x; f1 = f;
        return y;
    }
};

// Scanner Chorus / Combo Vibrato + Compact Two-Rotor Stereo Speaker
struct ModRotary {
    static constexpr int kLen = 2048;
    float dBuf[kLen] = {}, hBuf[kLen] = {};
    int w = 0;
    float modPh = 0.0f, hornPh = 0.0f, drumPh = 0.0f;
    Svf xover;

    void clear()
    {
        std::memset(dBuf, 0, sizeof dBuf); std::memset(hBuf, 0, sizeof hBuf);
        w = 0; modPh = hornPh = drumPh = 0.0f; xover.clear();
    }
    inline float read(const float* b, float d) const
    {
        const float p = (float)w - d + (float)kLen * 2.0f;
        const int i = (int)p; const float f = p - (float)i;
        return b[i & (kLen - 1)] + f * (b[(i + 1) & (kLen - 1)] - b[i & (kLen - 1)]);
    }
    void tick(float x, float side, int modType, float modRate, float modDepth, float rotAmt, float spr, float fs, float& oL, float& oR)
    {
        w = (w + 1) & (kLen - 1);
        dBuf[w] = x;
        const float ms = fs * 0.001f;
        float mL = x + side * spr * 0.35f, mR = x - side * spr * 0.35f;

        if (modRate > 0.01f && modDepth > 0.005f)
        {
            modPh += 2.0f * kPiF * modRate / fs; if (modPh > 2.0f * kPiF) modPh -= 2.0f * kPiF;
            const float s = fastSin(modPh), c = fastSin(modPh + 1.570796f);
            if (modType == 0) // Scanner Chorus
            {
                const float dl = clampf((4.8f + 2.4f * modDepth * s) * ms, 2.0f, (float)kLen - 4.0f);
                const float dr = clampf((5.2f + 2.4f * modDepth * c) * ms, 2.0f, (float)kLen - 4.0f);
                mL = 0.60f * mL + 0.56f * read(dBuf, dl);
                mR = 0.60f * mR + 0.56f * read(dBuf, dr);
            }
            else if (modType == 1) // Tremolo (Cathedral pipe tremulant / Bell tremolo)
            {
                const float gL = 1.0f - 0.52f * modDepth * (0.5f + 0.5f * s);
                const float gR = 1.0f - 0.52f * modDepth * (0.5f + 0.5f * (s * (1.0f - spr) + c * spr));
                mL *= gL; mR *= gR;
            }
            else // Combo Vibrato (pitch modulation)
            {
                const float dl = clampf((4.2f + 2.8f * modDepth * s) * ms, 2.0f, (float)kLen - 4.0f);
                const float dr = clampf((4.2f + 2.8f * modDepth * (s * 0.85f + c * 0.15f)) * ms, 2.0f, (float)kLen - 4.0f);
                mL = read(dBuf, dl); mR = read(dBuf, dr);
            }
        }

        // Stereo Rotary Speaker (800 Hz crossover, opposing horn & drum, Doppler + AM)
        if (rotAmt > 0.01f)
        {
            const float hHz = 0.85f + 5.6f * std::min(1.0f, modRate / 6.5f);
            const float dHz = 0.72f + 4.4f * std::min(1.0f, modRate / 6.5f);
            hornPh += 2.0f * kPiF * hHz / fs; if (hornPh > 2.0f * kPiF) hornPh -= 2.0f * kPiF;
            drumPh -= 2.0f * kPiF * dHz / fs; if (drumPh < 0.0f) drumPh += 2.0f * kPiF;
            float lp, bp, hp;
            xover.tick(0.5f * (mL + mR), lp, bp, hp);
            hBuf[w] = hp;
            const float hsL = fastSin(hornPh), hsR = fastSin(hornPh + 1.9f * spr);
            const float dL = clampf((2.6f + 1.15f * rotAmt * hsL) * ms, 2.0f, (float)kLen - 4.0f);
            const float dR = clampf((2.6f + 1.15f * rotAmt * hsR) * ms, 2.0f, (float)kLen - 4.0f);
            const float amHL = 0.72f + 0.32f * rotAmt * fastSin(hornPh + 1.1f);
            const float amHR = 0.72f + 0.32f * rotAmt * fastSin(hornPh + 1.1f + 1.9f * spr);
            const float amDL = 0.82f + 0.20f * rotAmt * fastSin(drumPh);
            const float amDR = 0.82f + 0.20f * rotAmt * fastSin(drumPh + 1.4f * spr);
            const float rL = lp * amDL + read(hBuf, dL) * amHL;
            const float rR = lp * amDR + read(hBuf, dR) * amHR;
            mL = mL * (1.0f - rotAmt) + rL * rotAmt;
            mR = mR * (1.0f - rotAmt) + rR * rotAmt;
        }
        oL = mL; oR = mR;
    }
};

// Compact 4-line chamber / cathedral reverb + sustain hold
struct Chamber {
    static constexpr int kMax = 4096;
    float d[4][kMax] = {};
    int len[4] = { 997, 1361, 1777, 2281 };
    int p[4] = {};
    float lp[4] = {}, dcX[4] = {}, dcY[4] = {};
    void prepare(float fs)
    {
        const float sc = fs / 44100.0f;
        static const int kBase[4] = { 997, 1361, 1777, 2281 };
        for (int i = 0; i < 4; ++i) len[i] = std::min(kMax - 16, std::max(64, (int)(kBase[i] * sc)));
        clear();
    }
    void clear()
    {
        std::memset(d, 0, sizeof d);
        for (int i = 0; i < 4; ++i) { p[i] = 0; lp[i] = dcX[i] = dcY[i] = 0.0f; }
    }
    void tick(float xL, float xR, float fb, float damp, float& oL, float& oR)
    {
        float y[4];
        for (int i = 0; i < 4; ++i)
        {
            const int rp = (p[i] - len[i] + kMax) & (kMax - 1);
            const float v = d[i][rp];
            const float dc = v - dcX[i] + 0.996f * dcY[i]; dcX[i] = v; dcY[i] = dc;
            lp[i] += damp * (dc - lp[i]);
            y[i] = lp[i];
        }
        const float s0 = 0.5f * (y[0] + y[1] + y[2] + y[3]);
        const float s1 = 0.5f * (y[0] - y[1] + y[2] - y[3]);
        const float s2 = 0.5f * (y[0] + y[1] - y[2] - y[3]);
        const float s3 = 0.5f * (y[0] - y[1] - y[2] + y[3]);
        const float in[4] = { xL, xR, xL, xR }, m[4] = { s0, s1, s2, s3 };
        for (int i = 0; i < 4; ++i) { d[i][p[i]] = clampf(in[i] * 0.55f + m[i] * fb, -2.5f, 2.5f); p[i] = (p[i] + 1) & (kMax - 1); }
        oL = 0.55f * (y[0] + y[2]); oR = 0.55f * (y[1] + y[3]);
    }
};

// Three delay lines a third of a turn apart: the late-70s studio chorus, and string-machine ensemble when fast and deep.
struct TriChorus {
    static constexpr int kLen = 2048;
    float b[kLen] = {}; int w = 0; float ph = 0.0f, ph2 = 0.0f;
    void clear() { std::memset(b, 0, sizeof b); w = 0; ph = ph2 = 0.0f; }
    inline float read(float d) const
    {
        const float p = (float)w - d + 2.0f * (float)kLen; const int i = (int)p; const float f = p - (float)i;
        return b[i & (kLen - 1)] + f * (b[(i + 1) & (kLen - 1)] - b[i & (kLen - 1)]);
    }
    // amt 0..1 mix, hz slow rate, depth 0..1; adds a small fast shimmer on top as the string machines did
    void tick(float& l, float& r, float amt, float hz, float depth, float fast, float fs)
    {
        w = (w + 1) & (kLen - 1); b[w] = 0.5f * (l + r);
        ph += hz / fs; if (ph >= 1.0f) ph -= 1.0f;
        ph2 += 5.9f / fs; if (ph2 >= 1.0f) ph2 -= 1.0f;
        const float ms = fs * 0.001f, D = 3.4f * depth, F = 0.28f * fast * depth;
        float t[3];
        for (int k = 0; k < 3; ++k)
        {
            const float o = 2.0943951f * (float)k;
            t[k] = read((7.5f + 1.3f * (float)k + D * fastSin(6.2831853f * ph + o) + F * fastSin(6.2831853f * ph2 + o)) * ms);
        }
        const float g = 0.72f * amt, d = 1.0f - 0.45f * amt;
        l = l * d + g * (t[0] + 0.45f * t[1] - 0.15f * t[2]);
        r = r * d + g * (t[2] + 0.45f * t[1] - 0.15f * t[0]);
    }
};

struct Phaser {                                                  // four swept all-passes per side, light feedback
    float zl[4] = {}, zr[4] = {}, fl = 0, fr = 0, ph = 0, al = 0, ar = 0; int n = 0;
    void clear() { for (int i = 0; i < 4; ++i) zl[i] = zr[i] = 0.0f; fl = fr = ph = al = ar = 0.0f; n = 0; }
    static inline float run(float x, float* z, float a) { for (int i = 0; i < 4; ++i) { const float y = a * x + z[i]; z[i] = x - a * y; x = y; } return x; }
    void tick(float& l, float& r, float hz, float depth, float fs)
    {
        if (--n <= 0)
        {
            n = 8; ph += 8.0f * hz / fs; if (ph >= 1.0f) ph -= 1.0f;
            auto co = [&](float p) { const float f = 260.0f * std::exp2(2.5f * (0.5f + 0.5f * fastSin(6.2831853f * p))), t = kPiF * f / fs; return (t - 1.0f) / (t + 1.0f); };
            al = co(ph); ar = co(ph + 0.12f);
        }
        fl = run(l + 0.35f * fl, zl, al); fr = run(r + 0.35f * fr, zr, ar);
        l = 0.72f * (l + depth * fl); r = 0.72f * (r + depth * fr);
    }
};

// Keeps the effect about as loud as what comes in (ear-weighted), so no voice jumps out and no knob becomes a volume knob.
// The reference lets go slowly, so tails and releases are not pulled down with the input.
struct Leveler {
    struct W { float a = 0, b = 0; float tick(float x, float k1, float k2) { a += k1 * (x - a); const float h = x - a; b += k2 * (x - b); return h + 0.55f * (x - b); } } wi, wo;
    float pi = 0, po = 0, ref = 0, g = 1, kl = 0.01f, kh = 0.2f, kp = 0.001f, ka = 0.001f, kr = 0.0001f, hold = 1, fs_ = 44100.0f;
    void prepare(float fs)
    {
        auto c = [&](float s) { return 1.0f - std::exp(-1.0f / (s * fs)); };
        kl = 1.0f - std::exp(-2.0f * kPiF * 36.0f / fs); kh = 1.0f - std::exp(-2.0f * kPiF * 1500.0f / fs);
        kp = c(0.060f); ka = c(0.012f); kr = c(0.180f); hold = std::exp(-1.0f / (0.45f * fs)); fs_ = fs;
        clear();
    }
    void pace(float struck) { kr = 1.0f - std::exp(-1.0f / ((0.180f + 4.0f * struck * struck) * fs_)); }   // a struck bar must be allowed to die away
    void clear() { wi = wo = W(); pi = po = ref = 0.0f; g = 1.0f; }
    inline float tick(float in, float out, float target, float maxUp)
    {
        const float a = wi.tick(in, kl, kh), b = wo.tick(out, kl, kh);
        pi += kp * (a * a - pi); po += kp * (b * b - po);
        ref = std::max(pi, ref * hold);
        if (po > 1.0e-9f)
        {
            const float t = std::min(maxUp, std::sqrt(ref * target / po));
            g += (t < g ? ka : kr) * (t - g);
        }
        return g;
    }
};

inline float ceiling(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.78f) return x;
    return (x > 0.0f ? 1.0f : -1.0f) * (0.78f + 0.11f * std::tanh((a - 0.78f) / 0.11f));
}

}  // namespace nine
