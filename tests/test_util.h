// test_util.h - signals and measurements for dsp_test.cpp. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

typedef std::vector<float> Buf;
constexpr double PI = 3.14159265358979323846;
inline int fails = 0;
inline void check(bool ok, const char* what) { std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++fails; }

// a plucked string: bright at the pick, duller and quieter later
inline void pluck(Buf& x, double fs, double at, double secs, double hz, double amp)
{
    const int a = (int)(at * fs), n = (int)(secs * fs);
    if ((int)x.size() < a + n) x.resize((size_t)(a + n), 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, g = std::min(1.0, t * 600.0) * std::min(1.0, (secs - t) * 200.0);
        double s = 0.0;
        for (int h = 1; h <= 12 && hz * h < 0.45 * fs; ++h) s += std::sin(2 * PI * hz * h * t + h) * std::exp(-t * (1.0 + 0.7 * h)) / h;
        x[(size_t)(a + i)] += (float)(amp * s * g);
    }
}
inline double tone(const Buf& v, double fs, double from, double secs, double hz)
{
    const int a = (int)(from * fs), n = (int)(secs * fs);
    std::complex<double> acc = 0, w = std::polar(1.0, -2 * PI * hz / fs), ph = 1; double ws = 0;
    for (int i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos(2 * PI * i / n); acc += h * (double)v[(size_t)(a + i)] * ph; ph *= w; ws += h; }
    return 2.0 * std::abs(acc) / ws;
}
inline double rms(const Buf& v, double fs, double from, double secs)
{
    double s = 0; const int a = (int)(from * fs), n = (int)(secs * fs);
    for (int i = 0; i < n; ++i) s += (double)v[(size_t)(a + i)] * v[(size_t)(a + i)];
    return std::sqrt(s / n);
}
// how bright: level of the sample-to-sample change against the level
inline double bright(const Buf& v, double fs, double from, double secs)
{
    double d = 0, s = 1e-12; const int a = (int)(from * fs) + 1, n = (int)(secs * fs);
    for (int i = 0; i < n; ++i) { const double x = v[(size_t)(a + i)], y = x - v[(size_t)(a + i - 1)]; d += y * y; s += x * x; }
    return std::sqrt(d / s) * fs / (2 * PI);
}
struct Out { Buf l, r; double cpu = 0; };
template <class E, class S> inline Out play(E& e, const S& s, const Buf& x, double fs, int block = 128)
{
    Out o; o.l.resize(x.size()); o.r.resize(x.size());
    e.set(s); e.reset();
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < x.size(); i += (size_t)block)
    {
        const int m = (int)std::min((size_t)block, x.size() - i);
        e.process(&x[i], &x[i], &o.l[i], &o.r[i], m);
    }
    o.cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (x.size() / fs) * 100.0;
    return o;
}
inline bool sane(const Out& o, float top) { for (size_t i = 0; i < o.l.size(); ++i) if (!(std::fabs(o.l[i]) <= top && std::fabs(o.r[i]) <= top)) return false; return true; }
inline double diff(const Buf& a, const Buf& b) { double d = 0, s = 1e-12; for (size_t i = 0; i < a.size(); ++i) { d += (a[i] - b[i]) * (double)(a[i] - b[i]); s += a[i] * (double)a[i]; } return std::sqrt(d / s); }

// the checks every GreasyCratez nine-voice pedal must pass: bypass, bends off, silence, odd rates and block sizes, CPU
template <class E, class S> inline void common(int voiceParam, int voices, int engage, int firstBend, int lastBend, int bend, S base)
{
    auto e = std::make_unique<E>();
    e->prepare(44100.0);
    Buf x; for (int i = 0; i < 4; ++i) pluck(x, 44100.0, i * 0.3, 0.3, 110.0 * std::pow(2.0, i / 3.0), 0.3);
    S s = base; s.v[engage] = 0;
    Out o = play(*e, s, x, 44100.0);
    check(o.l == x && o.r == x, "bypass is the input bit for bit");
    bool same = true, ok = true, quiet = true; double cpu = 0;
    for (int v = 0; v < voices; ++v)
    {
        S a = base; a.v[voiceParam] = (float)v; a.v[engage] = 1;
        S b = a; for (int i = firstBend; i < bend; ++i) b.v[i] = i == lastBend ? 2.0f : 80.0f;
        Out p = play(*e, a, x, 44100.0), q = play(*e, b, x, 44100.0);
        same = same && p.l == q.l && p.r == q.r;
        b.v[bend] = 1;
        ok = ok && sane(p, 0.9f) && sane(play(*e, b, x, 44100.0), 0.9f);
        cpu = std::max(cpu, p.cpu);
        Buf z(x.size(), 0.0f); Out k = play(*e, a, z, 44100.0);
        for (float y : k.l) quiet = quiet && std::fabs(y) < 1e-4f;
    }
    check(same, "with Bend off the bends change nothing, every voice");
    check(ok, "every voice stays inside the ceiling, bent or not");
    check(quiet, "silence in, silence out");
    std::printf("    dearest voice: %.2f %% of a PC core\n", cpu);
    check(cpu < 12.0, "CPU");
    bool rates = true;
    for (double fs : { 22050.0, 48000.0, 96000.0 })
    {
        e->prepare(fs);
        for (int block : { 1, 37, 512 })
        {
            Buf y; pluck(y, fs, 0, 0.12, 220, 0.9);
            S a = base; a.v[voiceParam] = (float)(block % voices); a.v[engage] = 1;
            Out p = play(*e, a, y, fs, block);
            rates = rates && sane(p, 0.9f) && rms(p.l, fs, 0.04, 0.07) > 0.01;
        }
    }
    check(rates, "22.05, 48 and 96 kHz, blocks of 1, 37 and 512");
}
