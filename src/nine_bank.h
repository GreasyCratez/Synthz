// nine_bank.h - polyphonic harmonic bank: nine partials per band, a struck envelope and onset partials (from Organz).
//
// SPDX-License-Identifier: MIT
//
// Pure algebraic powers on complex filter-bank outputs (after E. Thuillier, Aalto 2016; no frequency estimation,
// no oscillator banks):
// Per band the body can follow the playing, or be struck (decay by itself), or a mix (BankCtl::strike).
//   0: 16'    (0.5x = h)        1: 5-1/3' (1.5x = h*u)     2: 8'     (1.0x = u)
//   3: 4'     (2.0x = u^2)      4: 2-2/3' (3.0x = u^3)     5: 2'     (4.0x = u^4)
//   6: 1-3/5' (5.0x = u^5)      7: 1-1/3' (6.0x = u^6)     8: 1'     (8.0x = u^8)
// Per-band onset detection produces a dedicated percussion/click/chime bus whenever a new note enters a band.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>

namespace nine {

constexpr float kPi = 3.14159265358979f;
constexpr double kPiD = 3.14159265358979323846;

typedef float v4 __attribute__((vector_size(16), aligned(16)));
typedef int32_t v4i __attribute__((vector_size(16), aligned(16)));
inline v4 splat(float x) { return (v4){ x, x, x, x }; }
inline v4 vmin(v4 a, v4 b) { return a < b ? a : b; }
inline v4 vmax(v4 a, v4 b) { return a > b ? a : b; }
inline float hsum(v4 a) { return a[0] + a[1] + a[2] + a[3]; }

inline v4 rsqrt(v4 x)
{
    const v4i i = 0x5f375a86 - ((v4i)x >> 1);
    v4 y = (v4)i;
    y = y * (1.5f - 0.5f * x * y * y);
    return y * (1.5f - 0.5f * x * y * y);
}
inline v4 rsqrt14(v4 x)
{
    const v4 y = 1.3790f + x * (-0.4460f + x * 0.0573f);
    return y * (1.5f - 0.5f * x * y * y);
}

constexpr int kMaxGroups = 24, kMaxBands = kMaxGroups * 4;
constexpr int kDecTaps = 24, kIntTaps = 16;
enum DrawbarIdx { d16, d53, d8, d4, d223, d2, d135, d113, d1, kNumDrawbars };
constexpr double kMul[kNumDrawbars] = { 0.5, 1.5, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0 };
constexpr double kTau = 0.0096, kWindow = 0.050, kRing = 0.060, kStep = 25.0;
constexpr int kHist = 8192, kKeep = 2600;

struct Coefs { v4 ar[kMaxGroups], ai[kMaxGroups], k0[kMaxGroups], k1r[kMaxGroups], k1i[kMaxGroups], k2r[kMaxGroups], k2i[kMaxGroups]; };

struct Tables {
    typedef std::complex<double> Z;
    double fs = 0.0;
    int nLow = 0, nHigh = 0, groups = 0, lowGroups = 0;
    double fc[kMaxBands], sc[kMaxBands], acc[2][kMaxBands], rr[kMaxBands], gain[kMaxBands];
    int half[kMaxBands];
    Coefs co;
    v4 pan[kMaxGroups], low[kMaxGroups];
    v4 wr[kNumDrawbars][kMaxGroups], wi[kNumDrawbars][kMaxGroups];
    float dec[kDecTaps], itp[4][kIntTaps];
    std::complex<float> seam1;
    double lowDelay = 0.0;

    static double erb(double f) { return 24.7 * (0.00437 * f + 1.0); }
    static double scale(double f) { return std::min(1.0, 58.8 / erb(f)); }

    Z raw(int b, double f) const
    {
        const double rate = b < nLow ? fs / 4.0 : fs, w = 2.0 * kPiD * (fc[b] - f) / rate;
        const Z z = std::polar(rr[b], w), zL = std::polar(std::pow(rr[b], half[b]), w * half[b]);
        const Z q = (1.0 - zL) / (1.0 - z);
        return q * q;
    }
    Z response(int b, double f) const { return raw(b, f) * gain[b] * std::polar(1.0, b < nLow ? -2.0 * kPiD * f * lowDelay : 0.0); }

    static void windowedSinc(float* h, int n, double cut, double gainVal)
    {
        double sum = 0.0, t[65];
        auto bessel = [](double x) { double s = 1.0, k = 1.0; for (int i = 1; i < 24; ++i) { k *= (x / (2.0 * i)) * (x / (2.0 * i)); s += k; } return s; };
        for (int i = 0; i < n; ++i)
        {
            const double c = i - 0.5 * (n - 1), w = 2.0 * c / (n + 1);
            t[i] = (std::fabs(c) < 1e-9 ? 2.0 * cut : std::sin(2.0 * kPiD * cut * c) / (kPiD * c)) * bessel(6.5 * std::sqrt(1.0 - w * w));
            sum += t[i];
        }
        for (int i = 0; i < n; ++i) h[i] = (float)(t[i] * gainVal / sum);
    }

    void build(double sampleRate, double bright = 1.0)
    {
        fs = sampleRate;
        const double seam = 1050.0, top = std::min(8200.0, 0.21 * fs);
        nLow = nHigh = 0;
        double f = 40.0;
        while (nLow < kMaxBands - 40 && (f < seam || (nLow & 3))) { fc[nLow++] = f; f += kStep / scale(f); }
        int n = nLow;
        while (n < kMaxBands && (f < top || (n & 3))) { fc[n++] = f; f += kStep / scale(f); }
        nHigh = n - nLow; groups = n / 4; lowGroups = nLow / 4;
        for (int b = 0; b < n; ++b)
        {
            const double rate = b < nLow ? fs / 4.0 : fs;
            sc[b] = scale(fc[b]);
            rr[b] = std::exp(-1.0 / (kRing * sc[b] * rate));
            half[b] = std::max(4, (int)(0.5 * kWindow * sc[b] * rate + 0.5));
            gain[b] = 1.0; gain[b] = 1.0 / std::abs(raw(b, fc[b]));
        }
        windowedSinc(dec, kDecTaps, 0.085, 1.0);
        float proto[4 * kIntTaps];
        windowedSinc(proto, 4 * kIntTaps, 0.125, 4.0);
        for (int p = 0; p < 4; ++p) for (int k = 0; k < kIntTaps; ++k) itp[p][k] = proto[p + 4 * k];
        lowDelay = (0.5 * (kDecTaps - 1) + 0.5 * (4 * kIntTaps - 1)) / fs;

        for (int kind = 0; kind < 2; ++kind)
        {
            auto phaseOf = [&](int b, double x)
            {
                const double lowD = b < nLow ? lowDelay : 0.0, tau = kTau * sc[b] + (kind == 0 ? 0.0 : lowDelay);
                return -2.0 * kPiD * ((x - fc[b]) * (tau - lowD) + x * lowD);
            };
            acc[kind][0] = 0.0;
            for (int b = 1; b < n; ++b)
            {
                const double x = 0.5 * (fc[b] + fc[b - 1]);
                acc[kind][b] = acc[kind][b - 1] - (phaseOf(b, x) - phaseOf(b - 1, x));
            }
        }
        const int nn = n;
        const double dInt = 0.5 * (4 * kIntTaps - 1) / fs, fx = 0.5 * (fc[nLow] + fc[nLow - 1]);
        seam1 = std::complex<float>(std::polar(1.0, -2.0 * kPiD * fx * dInt * 0.5));

        static const double kTop[kNumDrawbars] = { 1.0, 0.30, 1.0, 0.23, 0.15, 0.115, 0.092, 0.076, 0.056 };
        double cal[kNumDrawbars][kMaxBands];
        for (auto& c : cal) for (double& e : c) e = 1.0;
        for (int pass = 0; pass < 2; ++pass)
        {
            double got[kNumDrawbars][kMaxBands];
            for (int b = 0; b < nn; ++b)
            {
                Z sum[kNumDrawbars] = {};
                for (int k = std::max(0, b - 14); k <= std::min(nn - 1, b + 14); ++k)
                {
                    const Z h = response(k, fc[b]);
                    const double m = std::abs(h);
                    const double t[2] = { std::arg(h * std::polar(1.0, acc[0][k] - acc[0][b])), std::arg(h * std::polar(1.0, acc[1][k] - acc[1][b])) };
                    for (int v = 0; v < kNumDrawbars; ++v) sum[v] += cal[v][k] * m * std::polar(1.0, kMul[v] * t[v != d4]);
                }
                for (int v = 0; v < kNumDrawbars; ++v) got[v][b] = std::abs(sum[v]);
            }
            for (int v = 0; v < kNumDrawbars; ++v) for (int b = 0; b < nn; ++b) cal[v][b] /= std::max(0.02, got[v][b]);
        }
        for (int b = 0; b < nn; ++b)
        {
            const int G = b >> 2, L = b & 3;
            fill(co, b, rr[b], gain[b], 1.0);
            pan[G][L] = (float)std::sin(2.6 * 21.4 * std::log10(1.0 + 0.00437 * fc[b]));
            low[G][L] = (float)(1.0 / (1.0 + std::pow(fc[b] / 190.0, 4.0)));
            for (int v = 0; v < kNumDrawbars; ++v)
            {
                double lim = kTop[v] * fs;
                double k = 2.0 * cal[v][b] * (kMul[v] <= 1.0 ? 1.0 : std::min(1.0, std::max(0.0, (lim - fc[b]) / (0.14 * lim))));
                // Tonewheel organ foldback-like gentle top rolloff so upper drawbars sing rather than hiss
                if (v == d4) k /= std::sqrt(1.0 + std::pow(fc[b] / (2600.0 * bright), 2.0));
                if (v >= d223) k /= std::sqrt(1.0 + std::pow(fc[b] / (1250.0 * bright), 2.0));
                wr[v][G][L] = (float)(k * std::cos(kMul[v] * acc[v != d4][b]));
                wi[v][G][L] = (float)(k * std::sin(kMul[v] * acc[v != d4][b]));
            }
        }
    }

    void fill(Coefs& c, int b, double r, double g, double taps) const
    {
        const double w = 2.0 * kPiD * fc[b] / (b < nLow ? fs / 4.0 : fs), rh = std::pow(r, half[b]) * g * taps;
        const int G = b >> 2, L = b & 3;
        c.ar[G][L] = (float)(r * std::cos(w)); c.ai[G][L] = (float)(r * std::sin(w));
        c.k0[G][L] = (float)g;
        c.k1r[G][L] = (float)(-2.0 * rh * std::cos(w * half[b])); c.k1i[G][L] = (float)(-2.0 * rh * std::sin(w * half[b]));
        const double r2 = std::pow(r, 2 * half[b]) * g * taps;
        c.k2r[G][L] = (float)(r2 * std::cos(2.0 * w * half[b])); c.k2i[G][L] = (float)(r2 * std::sin(2.0 * w * half[b]));
    }
};

struct BankCtl {
    float bar[kNumDrawbars] = {};   // 0..1 drawbar levels
    float attack = 0.004f;
    float percAmt = 0.0f;           // harmonic percussion amount on note onset
    float percDecay = 0.08f;        // seconds (short click vs bell chime)
    float pw[kNumDrawbars] = {};    // which partials ring on an onset (4' and up)
    float strike = 0.0f;            // 0 = the body follows the playing, 1 = it is struck and decays by itself
    float strikeDecay = 0.5f;       // seconds
    bool subLowOnly = false;        // the 16' partial only under low notes
    float bleed = 0.0f;             // BENT crosstalk leakage
    float slip = 0.0f;              // BENT half-angle slip
};

struct BankOut { float organ = 0.0f, side = 0.0f, perc = 0.0f, onset = 0.0f; };

class DrawbarBank {
public:
    void clear()
    {
        for (int G = 0; G < kMaxGroups; ++G)
        {
            z1r[G] = z1i[G] = z2r[G] = z2i[G] = ms[G] = me[G] = mm[G] = mSlow[G] = pEnv[G] = mk[G] = hi[G] = splat(0.0f);
            hr[G] = splat(1.0f);
            w16r[G] = w16i[G] = w53r[G] = w53i[G] = splat(0.0f);
        }
        for (int b = 0; b < kMaxBands; ++b) { sg[b] = 1.0f; c1[b] = 0.0f; }
        std::memset(din, 0, sizeof din); std::memset(xl, 0, sizeof xl); std::memset(xh, 0, sizeof xh);
        pl = ph = kKeep;
        for (v4& h : hist) h = splat(0.0f);
        decPos = phase = histPos = tick = 0;
        rng = 0x90b9123u;
        first = true;
    }

    void process(const Tables& t, const BankCtl& c, const float* in, BankOut* out, int n)
    {
        if (first) { first = false; retarget(t, true); }
        const float fsL = (float)t.fs * 0.25f, fsH = (float)t.fs;
        const Rates lo = rates(c, fsL), hiR = rates(c, fsH);
        for (int i = 0; i < n; ++i)
        {
            din[decPos] = din[decPos + kDecTaps] = in[i];
            decPos = decPos + 1 == kDecTaps ? 0 : decPos + 1;
            if (phase == 0)
            {
                float x = 0.0f;
                const float* d = din + decPos;
                for (int k = 0; k < kDecTaps; ++k) x += t.dec[k] * d[k];
                histPos = histPos == 0 ? kIntTaps - 1 : histPos - 1;
                hist[histPos] = hist[histPos + kIntTaps] = run(t, c, lo, 0, t.lowGroups, push(xl, pl, x));
            }
            v4 s = splat(0.0f);
            const float* h = t.itp[phase];
            for (int k = 0; k < kIntTaps; ++k) s += h[k] * hist[histPos + k];
            phase = (phase + 1) & 3;
            s += run(t, c, hiR, t.lowGroups, t.groups, push(xh, ph, in[i]));
            out[i].organ = s[0]; out[i].side = s[1]; out[i].perc = s[2]; out[i].onset = s[3];
            if (++tick >= 32) { tick = 0; align(t, c.slip); }
        }
    }

private:
    struct Rates { float atk, rel, turn, slowK, percDec, strDec; };
    static Rates rates(const BankCtl& c, float fs)
    {
        Rates r;
        r.atk = c.attack > 0.002f ? 1.0f / (c.attack * fs) : 1.0e9f;
        r.rel = 1.0f - 1.0f / (0.032f * fs);
        r.turn = 1.0f - std::exp(-1.0f / (0.003f * fs));
        r.slowK = 1.0f - std::exp(-1.0f / (0.045f * fs));
        r.percDec = std::exp(-1.0f / (std::max(0.012f, c.percDecay) * fs));
        r.strDec = std::exp(-1.0f / (std::max(0.02f, c.strikeDecay) * fs));
        return r;
    }

    static const float* push(float* buf, int& p, float x)
    {
        if (++p >= kHist) { std::memmove(buf, buf + kHist - kKeep, kKeep * sizeof(float)); p = kKeep; }
        buf[p] = x;
        return buf + p;
    }

    v4 run(const Tables& t, const BankCtl& c, const Rates& r, int from, int to, const float* x)
    {
        const bool useSub = c.bar[d16] > 1e-5f || c.bar[d53] > 1e-5f;
        const bool use53 = c.bar[d53] > 1e-5f;
        const bool useHi = c.bar[d2] > 1e-5f || c.bar[d135] > 1e-5f || c.bar[d113] > 1e-5f || c.bar[d1] > 1e-5f || c.pw[d2] + c.pw[d135] + c.pw[d113] + c.pw[d1] > 1e-5f;
        const v4 vx = splat(*x);
        const v4 atk = splat(r.atk), rel = splat(r.rel), turn = splat(r.turn);
        const v4 strDec = splat(r.strDec), strA = splat(c.strike), strB = splat(1.0f - c.strike);
        const bool struck = c.strike > 0.0f, hi1 = c.bar[d1] > 1e-5f || c.pw[d1] > 1e-5f;
        const v4 slowK = splat(r.slowK), pDec = splat(r.percDec), pAmt = splat(c.percAmt);
        v4 orgSum = splat(0.0f), sideSum = splat(0.0f), percSum = splat(0.0f), onsetSum = splat(0.0f);
        v4 yr[kMaxGroups], yi[kMaxGroups], rs[kMaxGroups], m[kMaxGroups];

        for (int G = from; G < to; ++G)
        {
            const int* d = t.half + 4 * G;
            const v4 x1 = { x[-d[0]], x[-d[1]], x[-d[2]], x[-d[3]] };
            const v4 x2 = { x[-2 * d[0]], x[-2 * d[1]], x[-2 * d[2]], x[-2 * d[3]] };
            const v4 ar = t.co.ar[G], ai = t.co.ai[G], pr = z1r[G], pi = z1i[G], qr0 = z2r[G], qi0 = z2i[G];
            const v4 ar1 = (ar * pr - ai * pi) + (t.co.k0[G] * vx + (t.co.k1r[G] * x1 + t.co.k2r[G] * x2));
            const v4 ai1 = (ar * pi + ai * pr) + (t.co.k1i[G] * x1 + t.co.k2i[G] * x2);
            z1r[G] = ar1; z1i[G] = ai1;
            yr[G] = z2r[G] = (ar * qr0 - ai * qi0) + ar1;
            yi[G] = z2i[G] = (ar * qi0 + ai * qr0) + ai1;
        }
        for (int G = from; G < to; ++G)
        {
            const v4 m2 = yr[G] * yr[G] + yi[G] * yi[G] + 1.0e-24f;
            rs[G] = rsqrt(m2);
            mm[G] = m[G] = m2 * rs[G];
        }
        if (c.bleed > 0.0f)
        {
            const v4 kb = splat(c.bleed * 0.45f);
            for (int G = from; G < to; ++G)
            {
                const int other = from + (G - from + 2) % std::max(1, to - from);
                const v4 o = mm[other], sw = { o[3], o[2], o[1], o[0] };
                m[G] += kb * (sw - m[G]);
            }
        }
        const v4 b16 = splat(c.bar[d16]), b53 = splat(c.bar[d53]), b8 = splat(c.bar[d8]);
        const v4 b4 = splat(c.bar[d4]), b223 = splat(c.bar[d223]), b2 = splat(c.bar[d2]);
        const v4 b135 = splat(c.bar[d135]), b113 = splat(c.bar[d113]), b1 = splat(c.bar[d1]);

        for (int G = from; G < to; ++G)
        {
            const v4 ur = yr[G] * rs[G], ui = yi[G] * rs[G];
            yr[G] = ur; yi[G] = ui;
            const v4 rawM = m[G];
            // Onset transient detection per band (for authentic key click & percussion)
            const v4 delta = vmax(splat(0.0f), rawM - mSlow[G] * splat(1.22f));
            mSlow[G] += slowK * (rawM - mSlow[G]);
            pEnv[G] = vmax(pEnv[G] * pDec, delta * splat(2.4f));
            onsetSum += delta;

            ms[G] = vmin(rawM, ms[G] + atk * (rawM + splat(1.0e-4f)));
            v4 env = ms[G];
            if (struck)
            {
                mk[G] = vmax(mk[G] * strDec, vmin(delta * splat(3.2f), rawM * splat(1.3f)));
                env = env * strB + mk[G] * strA;
            }
            m[G] = env;

            // 8' fundamental
            v4 a = b8 * (ur * t.wr[d8][G] - ui * t.wi[d8][G]);
            // 4' (u^2) and 2-2/3' (u^3)
            const v4 u2r = ur * ur - ui * ui, u2i = 2.0f * ur * ui;
            const v4 w4 = u2r * t.wr[d4][G] - u2i * t.wi[d4][G];
            a += b4 * w4;
            const v4 p3r = u2r * ur - u2i * ui, p3i = u2r * ui + u2i * ur;
            const v4 w3 = p3r * t.wr[d223][G] - p3i * t.wi[d223][G];
            a += b223 * w3;

            v4 pSig = splat(c.pw[d4]) * w4 + splat(c.pw[d223]) * w3;
            if (useHi)
            {
                const v4 p4r = u2r * u2r - u2i * u2i, p4i = 2.0f * u2r * u2i;
                const v4 w2 = p4r * t.wr[d2][G] - p4i * t.wi[d2][G];
                a += b2 * w2;
                const v4 p5r = p4r * ur - p4i * ui, p5i = p4r * ui + p4i * ur;
                const v4 w5 = p5r * t.wr[d135][G] - p5i * t.wi[d135][G];
                a += b135 * w5;
                const v4 p6r = p3r * p3r - p3i * p3i, p6i = 2.0f * p3r * p3i;
                const v4 w6 = p6r * t.wr[d113][G] - p6i * t.wi[d113][G];
                a += b113 * w6;
                pSig += splat(c.pw[d2]) * w2 + splat(c.pw[d135]) * w5 + splat(c.pw[d113]) * w6;
                if (hi1)
                {
                    const v4 p8r = p4r * p4r - p4i * p4i, p8i = 2.0f * p4r * p4i;
                    const v4 w8 = p8r * t.wr[d1][G] - p8i * t.wi[d1][G];
                    a += b1 * w8;
                    pSig += splat(c.pw[d1]) * w8;
                }
            }
            const v4 scaled = a * env;
            orgSum += scaled;
            sideSum += scaled * t.pan[G];
            percSum += pSig * pEnv[G] * pAmt;
        }
        if (useSub) for (int G = from; G < to; ++G)
        {
            const v4 ur = yr[G], ui = yi[G], pr = hr[G], pi = hi[G];
            const v4 cr = pr + (ur * pr + ui * pi) + 1.0e-7f, ci = pi + (ui * pr - ur * pi), k = rsqrt14(cr * cr + ci * ci);
            hr[G] = cr * k; hi[G] = ci * k;
            me[G] = vmax(c.subLowOnly ? m[G] * t.low[G] : m[G], me[G] * rel);
            w16r[G] += turn * (t16r[G] - w16r[G]); w16i[G] += turn * (t16i[G] - w16i[G]);
            v4 sub = b16 * (hr[G] * w16r[G] - hi[G] * w16i[G]);
            if (use53)
            {
                // 5-1/3' = 1.5x = h * u (uses same sign alignment as h!)
                const v4 f5r = hr[G] * ur - hi[G] * ui, f5i = hr[G] * ui + hi[G] * ur;
                w53r[G] += turn * (t53r[G] - w53r[G]); w53i[G] += turn * (t53i[G] - w53i[G]);
                sub += b53 * (f5r * w53r[G] - f5i * w53i[G]);
            }
            orgSum += me[G] * sub;
        }
        return (v4){ hsum(orgSum), hsum(sideSum), hsum(percSum), hsum(onsetSum) };
    }

    void align(const Tables& t, float slip)
    {
        const int n = t.groups * 4;
        const float ka = 1.0f - std::exp(-32.0f / ((float)t.fs * 0.015f));
        std::complex<float> p1;
        float amp[kMaxBands];
        for (int b = 0; b < n; ++b)
        {
            const int G = b >> 2, L = b & 3;
            amp[b] = mm[G][L];
            std::complex<float> a(hr[G][L] * u3r[b] - hi[G][L] * u3i[b], hr[G][L] * u3i[b] + hi[G][L] * u3r[b]);
            if (b == t.nLow) p1 = { p1.real() * t.seam1.real() - p1.imag() * t.seam1.imag(), p1.real() * t.seam1.imag() + p1.imag() * t.seam1.real() };
            if (b > 0) c1[b] += ka * (std::complex<float>(a.real() * p1.real() + a.imag() * p1.imag(), a.imag() * p1.real() - a.real() * p1.imag()) - c1[b]);
            p1 = a;
        }
        for (int b = 1; b < n; ++b) if (amp[b] < amp[b - 1] && c1[b].real() * sg[b] * sg[b - 1] < -0.6f) sg[b] = -sg[b];
        for (int b = n - 2; b >= 0; --b) if (amp[b] < amp[b + 1] && c1[b + 1].real() * sg[b] * sg[b + 1] < -0.6f) sg[b] = -sg[b];
        if (slip > 0.0f)
        {
            const uint32_t lim = (uint32_t)(slip * slip * 0.09f * 4294967295.0);
            for (int b = 0; b < n; ++b) { rng = rng * 1664525u + 1013904223u; if (rng < lim) sg[b] = -sg[b]; }
        }
        retarget(t, false);
    }

    void retarget(const Tables& t, bool now)
    {
        for (int b = 0; b < t.groups * 4; ++b)
        {
            const int G = b >> 2, L = b & 3;
            if (now) { u3r[b] = (float)std::cos(0.5 * t.acc[1][b]); u3i[b] = (float)std::sin(0.5 * t.acc[1][b]); }
            t16r[G][L] = sg[b] * t.wr[d16][G][L]; t16i[G][L] = sg[b] * t.wi[d16][G][L];
            t53r[G][L] = sg[b] * t.wr[d53][G][L]; t53i[G][L] = sg[b] * t.wi[d53][G][L];
            if (now) { w16r[G] = t16r[G]; w16i[G] = t16i[G]; w53r[G] = t53r[G]; w53i[G] = t53i[G]; }
        }
    }

    v4 z1r[kMaxGroups], z1i[kMaxGroups], z2r[kMaxGroups], z2i[kMaxGroups];
    v4 ms[kMaxGroups], me[kMaxGroups], mm[kMaxGroups], mSlow[kMaxGroups], pEnv[kMaxGroups], mk[kMaxGroups];
    v4 hr[kMaxGroups], hi[kMaxGroups], w16r[kMaxGroups], w16i[kMaxGroups], t16r[kMaxGroups], t16i[kMaxGroups];
    v4 w53r[kMaxGroups], w53i[kMaxGroups], t53r[kMaxGroups], t53i[kMaxGroups];
    v4 hist[2 * kIntTaps];
    float din[2 * kDecTaps], xl[kHist], xh[kHist];
    int pl = kKeep, ph = kKeep;
    float sg[kMaxBands], u3r[kMaxBands], u3i[kMaxBands];
    std::complex<float> c1[kMaxBands];
    int decPos = 0, phase = 0, histPos = 0, tick = 0;
    uint32_t rng = 0x90b9123u;
    bool first = true;
};

}  // namespace nine
