// mono_core.h - one-note pitch tracker, anti-aliased oscillators and a four-pole ladder filter.
// SPDX-License-Identifier: MIT
//
// Tracker: the input is decimated to about 11 kHz; every 4 ms a normalised autocorrelation is measured whose window grows
// with the lag, so high notes lock in about 10 ms and low ones after a little over two periods. The period is refined on
// the longest whole multiple of the lag that still correlates. Fixed memory, no allocation, one short burst per hop.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace mono {

constexpr float kPi = 3.14159265358979f;
inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

class Tracker
{
public:
    void prepare(float fs)
    {
        fs_ = fs;
        dec_ = std::max(1, (int)std::lround(fs / 11025.0f));
        rate_ = fs / (float)dec_;
        double sum = 0.0;
        const double fc = 0.20 / dec_;                         // about 2.2 kHz
        for (int i = 0; i < kTaps; ++i)
        {
            const double m = i - (kTaps - 1) * 0.5, w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * (i + 1) / (kTaps + 1));
            const double s = std::fabs(m) < 1e-9 ? 2.0 * fc : std::sin(2.0 * 3.14159265358979 * fc * m) / (3.14159265358979 * m);
            h_[i] = (float)(s * w); sum += s * w;
        }
        for (float& v : h_) v = (float)(v / sum);
        hop_ = std::max(1, (int)(rate_ * 0.004f));
        reset();
    }
    void reset()
    {
        std::memset(in_, 0, sizeof in_); std::memset(buf_, 0, sizeof buf_);
        ip_ = phase_ = hopCount_ = 0; w_ = kLen; hz_ = 0.0f; cand_ = 0.0f; clarity_ = 0.0f;
        fast_ = slow_ = env_ = hp_ = fastH_ = slowH_ = 0.0f; since_ = 1000000; fresh_ = 1000000; waiting_ = false; trig_ = false; armed_ = true; dcX_ = dcY_ = 0.0f;
    }
    void range(float lo, float hi, float window) { lo_ = lo; hi_ = hi; win_ = window; }

    // threshold: level a note must reach. Returns true on the sample a new note is ready to play (its pitch is known).
    bool tick(float x, float threshold)
    {
        const float y = x - dcX_ + 0.9975f * dcY_;
        dcX_ = x; dcY_ = y;
        const float a = std::fabs(y);
        fast_ += (a - fast_) * (a > fast_ ? kFa_ : kFr_);
        slow_ += (fast_ - slow_) * (fast_ > slow_ ? kSa_ : kSr_);
        env_ += (a - env_) * (a > env_ ? kEa_ : kEr_);
        hp_ += kHp_ * (y - hp_);                                // the pick itself: bright, so it shows before a low note does
        const float b = std::fabs(y - hp_);
        fastH_ += (b - fastH_) * (b > fastH_ ? kFa_ : kFh_);
        slowH_ += (fastH_ - slowH_) * (fastH_ > slowH_ ? kSa_ : kSr_);
        ++since_;
        trig_ = false;
        if (env_ < threshold * 0.45f) armed_ = true;
        const bool jump = fast_ > slow_ * 1.55f + threshold * 0.25f || fastH_ > slowH_ * 2.1f + threshold * 0.25f;
        if (env_ > threshold && since_ > minGap_ && (armed_ || jump))
        {
            armed_ = false; since_ = 0; waiting_ = true; fresh_ = 0; agree_ = 0;
        }
        in_[ip_] = in_[ip_ + kTaps] = y;
        ip_ = ip_ + 1 == kTaps ? 0 : ip_ + 1;
        if (++phase_ >= dec_)
        {
            phase_ = 0;
            float s = 0.0f;
            const float* d = in_ + ip_;
            for (int i = 0; i < kTaps; ++i) s += h_[i] * d[i];
            if (w_ >= kSize) { std::memmove(buf_, buf_ + kSize - kLen, kLen * sizeof(float)); w_ = kLen; }
            buf_[w_++] = s;
            if (fresh_ < 1000000) ++fresh_;
            if (++hopCount_ >= hop_) { hopCount_ = 0; analyse(threshold); }
        }
        if (waiting_ && since_ > maxWait_) { waiting_ = false; if (hz_ > 0.0f) trig_ = true; }
        return trig_;
    }
    float hz() const { return hz_; }
    float env() const { return env_; }
    float clarity() const { return clarity_; }
    void timing()
    {
        auto c = [&](float s) { return 1.0f - std::exp(-1.0f / (s * fs_)); };
        kFa_ = c(0.0010f); kFr_ = c(0.020f); kFh_ = c(0.010f); kHp_ = 1.0f - std::exp(-2.0f * kPi * 500.0f / fs_); kSa_ = c(0.030f); kSr_ = c(0.060f); kEa_ = c(0.0025f); kEr_ = c(0.060f);
        minGap_ = (int)(0.055f * fs_); maxWait_ = (int)(0.055f * fs_); settle_ = (int)(0.10f * fs_);
    }

private:
    static constexpr int kTaps = 32, kLen = 1100, kSize = 4096;

    float corr(int lag, int n) const
    {
        const float *a = buf_ + w_ - n, *b = a - lag;
        float r[4] = {}, e[4] = {};
        int i = 0;
        for (; i + 4 <= n; i += 4)
            for (int k = 0; k < 4; ++k) { r[k] += a[i + k] * b[i + k]; e[k] += a[i + k] * a[i + k] + b[i + k] * b[i + k]; }
        return 2.0f * (r[0] + r[1] + r[2] + r[3]) / (e[0] + e[1] + e[2] + e[3] + 1.0e-9f);
    }

    void analyse(float threshold)
    {
        if (env_ < threshold * 0.12f && !waiting_) { clarity_ = 0.0f; return; }
        const int l0 = std::max(3, (int)(rate_ / hi_)), l1 = std::min(kLagMax - 2, (int)(rate_ / lo_) + 1);
        const int w0 = std::max(16, (int)(win_ * rate_));
        float best = 0.0f;
        int usable = l1;
        for (int l = l0 - 1; l <= l1 + 1; ++l)
        {
            const int n = std::min(std::max(w0, (l * grow_) / 100), kLen - kLagMax) & ~3;
            if (n + l > fresh_ + 6) { usable = l - 2; break; }   // would still hear the note before
            nsdf_[l] = corr(l, n);
        }
        if (usable <= l0) return;
        for (int l = l0; l <= usable; ++l) if (nsdf_[l] > nsdf_[l - 1] && nsdf_[l] >= nsdf_[l + 1]) best = std::max(best, nsdf_[l]);
        if (best < 0.62f) { clarity_ = best; return; }
        int pick = 0;
        for (int l = l0; l <= usable; ++l)
            if (nsdf_[l] > nsdf_[l - 1] && nsdf_[l] >= nsdf_[l + 1] && nsdf_[l] > best * 0.90f) { pick = l; break; }
        if (!pick) return;
        for (int l = pick + 1, e = std::min(usable, pick + pick / 12 + 1); l <= e; ++l)           // the top, not a shoulder beside it
            if (nsdf_[l] > nsdf_[pick] && nsdf_[l] > nsdf_[l - 1] && nsdf_[l] >= nsdf_[l + 1]) pick = l;
        float lag = peak(pick), use = lag;
        for (int k = 2; k <= 12; ++k)                             // refine on whole multiples
        {
            const int c = (int)std::lround(use * (float)k);
            if (c > usable - 1) break;
            int m = c;
            if (nsdf_[c - 1] > nsdf_[m]) m = c - 1;
            if (nsdf_[c + 1] > nsdf_[m]) m = c + 1;
            if (m <= l0 || m >= usable || nsdf_[m] < 0.80f * nsdf_[pick]) break;
            if (!(nsdf_[m] >= nsdf_[m - 1] && nsdf_[m] >= nsdf_[m + 1])) break;
            use = peak(m) / (float)k;
        }
        if (use == lag && pick < usable - 1)                       // a low note: no multiple fits yet, so look again with a longer window
        {
            const int n = std::min(fresh_ + 6 - pick - 7, kLen - kLagMax) & ~3;
            if (n > std::max(w0, (pick * grow_) / 100) + 8)
            {
                int m = pick;
                float l = corr(m - 1, n), c = corr(m, n), r = corr(m + 1, n);
                for (int step = 0; step < 6 && (l > c || r > c) && m > l0 && m < usable - 1; ++step)      // walk to the top
                {
                    if (l > r) { --m; r = c; c = l; l = corr(m - 1, n); } else { ++m; l = c; c = r; r = corr(m + 1, n); }
                }
                const float d = l - 2.0f * c + r;
                if (c >= l && c >= r && d < -1e-9f) use = (float)m + clampf(0.5f * (l - r) / d, -0.5f, 0.5f);
            }
        }
        clarity_ = nsdf_[pick];
        const float f = rate_ / use;
        const bool same = cand_ > 0.0f && std::fabs(f / cand_ - 1.0f) < 0.045f;
        agree_ = same ? agree_ + 1 : 0;
        cand_ = f;
        if (waiting_)
        {
            if (agree_ >= 1 || clarity_ > sure_) { hz_ = f; waiting_ = false; trig_ = true; }
        }
        else
        {
            const float ratio = hz_ > 0.0f ? f / hz_ : 2.0f;
            if (ratio > 0.965f && ratio < 1.036f) hz_ += (since_ < settle_ ? 1.0f : 0.5f) * (f - hz_);       // bends and vibrato
            else if (agree_ >= 3 && clarity_ > 0.85f) hz_ = f;                    // a slide or a hammer-on without an attack
        }
    }
    float peak(int l) const
    {
        const float a = nsdf_[l - 1], b = nsdf_[l], c = nsdf_[l + 1], d = a - 2.0f * b + c;
        return (float)l + (std::fabs(d) > 1e-9f ? clampf(0.5f * (a - c) / d, -0.5f, 0.5f) : 0.0f);
    }

    static constexpr int kLagMax = 420;
    int grow_ = 60;                                              // window, percent of the lag
    float sure_ = 0.93f;                                         // clear enough to start a note on one look
    float fs_ = 44100.0f, rate_ = 11025.0f, lo_ = 70.0f, hi_ = 1400.0f, win_ = 0.008f;
    float h_[kTaps] = {}, in_[2 * kTaps] = {}, buf_[kSize] = {}, nsdf_[kLagMax + 4] = {};
    int dec_ = 4, ip_ = 0, phase_ = 0, hop_ = 44, hopCount_ = 0, w_ = kLen, since_ = 0, fresh_ = 0, agree_ = 0, minGap_ = 2400, maxWait_ = 2400, settle_ = 4800;
    float hz_ = 0, cand_ = 0, clarity_ = 0, fast_ = 0, slow_ = 0, env_ = 0, hp_ = 0, fastH_ = 0, slowH_ = 0, dcX_ = 0, dcY_ = 0;
    float kFa_ = 0.02f, kFr_ = 0.001f, kSa_ = 0.001f, kSr_ = 0.0005f, kEa_ = 0.01f, kEr_ = 0.0005f, kFh_ = 0.002f, kHp_ = 0.07f;
    bool waiting_ = false, trig_ = false, armed_ = true;
};

enum Wave { kSaw, kPulse, kTri, kSine };

struct Osc                        // PolyBLEP saw / pulse, integrated pulse triangle, parabolic sine
{
    float ph = 0.0f, tri = 0.0f;
    static inline float blep(float t, float dt)
    {
        if (t < dt) { const float x = t / dt; return x + x - x * x - 1.0f; }
        if (t > 1.0f - dt) { const float x = (t - 1.0f) / dt; return x * x + x + x + 1.0f; }
        return 0.0f;
    }
    inline float tick(int wave, float dt, float pw)
    {
        dt = clampf(dt, 0.0f, 0.42f);
        ph += dt; if (ph >= 1.0f) ph -= 1.0f;
        if (dt <= 0.0f) return 0.0f;
        if (wave == kSaw) return 2.0f * ph - 1.0f - blep(ph, dt);
        if (wave == kSine) { const float x = 2.0f * ph - 1.0f, y = 4.0f * x * (1.0f - std::fabs(x)); return -(0.225f * (y * std::fabs(y) - y) + y); }
        if (wave == kTri) pw = 0.5f;
        float q = ph + 1.0f - pw; if (q >= 1.0f) q -= 1.0f;
        const float p = (ph < pw ? 1.0f : -1.0f) + blep(ph, dt) - blep(q, dt);
        if (wave == kPulse) return p - (2.0f * pw - 1.0f);
        tri += 4.0f * dt * p - tri * 0.0025f;
        return tri;
    }
};

struct Ladder                     // four TPT one-poles, feedback solved without delay, soft input stage
{
    float s[4] = {}, G = 0.1f, k = 0.0f, a0 = 1.0f, comp = 1.0f;
    void clear() { for (float& v : s) v = 0.0f; }
    void set(float hz, float reso, float fs)
    {
        const float g = std::tan(kPi * clampf(hz, 18.0f, 0.42f * fs) / fs);
        G = g / (1.0f + g);
        k = 3.85f * clampf(reso, 0.0f, 1.0f);
        a0 = 1.0f / (1.0f + k * G * G * G * G);
        comp = 1.0f + 0.55f * k;
    }
    static inline float soft(float x) { x = clampf(x, -3.0f, 3.0f); return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
    inline float tick(float x, float& two)
    {
        const float h = 1.0f - G;
        const float S = h * (s[3] + G * (s[2] + G * (s[1] + G * s[0])));
        float u = soft((x * comp - k * S) * a0);
        float y = u;
        for (int i = 0; i < 4; ++i)
        {
            const float v = (y - s[i]) * G, o = v + s[i];
            s[i] = o + v; y = o;
            if (i == 1) two = o;
        }
        return y;
    }
    inline float tick(float x) { float t; return tick(x, t); }
};

inline float semis(float st) { return std::exp2(st * (1.0f / 12.0f)); }

}  // namespace mono
