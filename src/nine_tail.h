// nine_tail.h - what the nine-voice pedals share after the voice: room, drive, tone, circuit bends, level, blend, bypass.
// SPDX-License-Identifier: MIT
#pragma once

#include "nine_bank.h"
#include "nine_fx.h"

namespace nine {

constexpr int kChunk = 16;

// The nine-voice pedals share one parameter order (each *_params.h has the same indices under its own names).
enum TailParam { tLevel, tDry, tWet, tCtrl1, tCtrl2, tVoice, tEngage, tTone, tOwn, tDrive, tAttack, tChorus, tSpace, tSpread,
                 tSlip, tBleed, tThird, tClock, tHum, tCross, tChip, tBend, kTailParams };

struct Settings { float v[kTailParams] = {}; };

struct Knobs                       // one chunk's worth, 0..1
{
    float dry, wet, c1, c2, tone, own, drive, attack, chorus, space, spread, level;
    float slip, bleed, third, clock, hum, cross;
    int voice, chip;
    bool bend;
};

template <class Voice, bool kThirdIsDrift>
class Pedal {
public:
    Pedal()
    {
        common_[0].build(44100.0, Voice::kBright);
        common_[1].build(48000.0, Voice::kBright);
        t_ = &common_[0];
        prepare(44100.0);
    }

    void prepare(double fs)
    {
        fs_ = (float)(fs > 8000.0 ? fs : 48000.0);
        if (std::fabs(fs - 44100.0) < 1.0) t_ = &common_[0];
        else if (std::fabs(fs - 48000.0) < 1.0) t_ = &common_[1];
        else { if (other_.fs != (double)fs_) other_.build(fs_, Voice::kBright); t_ = &other_; }
        room_.prepare(fs_);
        lev_.prepare(fs_);
        voice_.prepare(fs_);
        reset();
    }

    void reset()
    {
        bank_.clear(); voice_.reset(); room_.clear(); chorus_.clear(); lev_.clear();
        drvL_.clear(); drvR_.clear();
        std::memset(crossL_, 0, sizeof crossL_); std::memset(crossR_, 0, sizeof crossR_);
        std::memset(drift_, 0, sizeof drift_);
        crossPos_ = driftPos_ = 0; driftPh_ = 0.0f;
        tl_ = tr_ = wl_ = wr_ = inPow_ = humPh_ = holdClock_ = holdL_ = holdR_ = 0.0f;
        dcXL_ = dcYL_ = dcXR_ = dcYR_ = 0.0f;
        engMix_ = set_.v[tEngage] >= 0.5f ? 1.0f : 0.0f;
        first_ = true;
        rng_ = 0xb9049a1u;
    }

    void set(const Settings& s) { set_ = s; }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const bool eng = set_.v[tEngage] >= 0.5f;
        if (first_) engMix_ = eng ? 1.0f : 0.0f;
        if (!eng && engMix_ <= 0.0f)
        {
            if (outL != inL) std::memmove(outL, inL, (size_t)n * sizeof(float));
            if (outR != inR) std::memmove(outR, inR, (size_t)n * sizeof(float));
            return;
        }
        for (int i = 0; i < n; i += kChunk) chunk(inL + i, inR + i, outL + i, outR + i, std::min(kChunk, n - i));
    }

private:
    inline float white() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return (float)(int32_t)rng_ * (1.0f / 2147483648.0f); }

    void chunk(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        auto u = [&](int i) { return clampf(set_.v[i] * 0.01f, 0.0f, 1.0f); };
        Knobs k;
        k.bend = set_.v[tBend] >= 0.5f;
        auto b = [&](int i) { return k.bend ? u(i) : 0.0f; };
        k.dry = u(tDry); k.wet = u(tWet); k.c1 = u(tCtrl1); k.c2 = u(tCtrl2); k.tone = u(tTone); k.own = u(tOwn); k.drive = u(tDrive);
        k.attack = u(tAttack); k.chorus = u(tChorus); k.space = u(tSpace); k.spread = u(tSpread);
        k.slip = b(tSlip); k.bleed = b(tBleed); k.third = b(tThird); k.clock = b(tClock); k.hum = b(tHum); k.cross = b(tCross);
        k.chip = k.bend ? std::clamp((int)std::lround(set_.v[tChip]), 0, 2) : 0;
        k.voice = std::clamp((int)std::lround(set_.v[tVoice]), 0, 8);
        k.level = std::pow(10.0f, clampf(set_.v[tLevel], -24.0f, 12.0f) * 0.05f);

        float L[kChunk], R[kChunk], mono[kChunk], wL[kChunk], wR[kChunk];
        const float kIn = 1.0f - std::exp(-1.0f / (0.085f * fs_));
        for (int i = 0; i < n; ++i)
        {
            L[i] = clean(inL[i]); R[i] = clean(inR[i]);
            mono[i] = 0.5f * (L[i] + R[i]);
            inPow_ += kIn * (0.5f * (L[i] * L[i] + R[i] * R[i]) - inPow_);
        }

        BankCtl bc;
        bc.attack = 0.003f + 0.45f * k.attack * k.attack;
        bc.bleed = k.bleed; bc.slip = k.slip;
        const float wetKnob = voice_.setup(k, bc);           // some voices have their own idea of the effect level
        BankOut bo[kChunk];
        bank_.process(*t_, bc, mono, bo, n);
        voice_.render(k, mono, bo, wL, wR, n);

        // equal power: with both knobs up the sum is not louder than what came in
        const float norm = 1.0f / std::max(1.0f, std::sqrt(k.dry * k.dry + wetKnob * wetKnob));
        const float dT = k.dry * norm, eT = wetKnob * norm;
        if (first_) { dG_ = dT; eG_ = eT; lG_ = k.level; first_ = false; }
        const float sm = 1.0f - std::exp(-1.0f / (0.006f * fs_));

        const float chAmt = std::min(1.0f, k.chorus * 1.25f), rm = k.space;
        const float fb = 0.30f + 0.53f * rm, roomMix = rm * (0.25f + 0.45f * rm);
        const float drv = clampf(k.drive + voice_.extraDrive() + (k.chip == 2 ? 0.36f : 0.0f), 0.0f, 1.35f);
        const float dg = 1.0f + 7.5f * drv * drv, dt = 1.0f / std::pow(dg, 0.78f);
        const bool toneOn = std::fabs(k.tone - 0.5f) > 0.01f;
        const float ta = 1.0f - std::exp(-2.0f * kPiF * (k.tone < 0.5f ? 700.0f * std::pow(18.0f, k.tone * 2.0f) : 2400.0f) / fs_);
        const float shelf = k.tone > 0.5f ? (k.tone - 0.5f) * 2.9f : 0.0f;
        const float clk = k.clock > 0.0f ? std::pow(2.0f, -4.6f * k.clock) * 0.72f : 0.0f;
        const int crossD = std::min(kCross - 4, (int)(0.045f * fs_));
        const float engStep = 1.0f / (0.020f * fs_), goal = set_.v[tEngage] >= 0.5f ? 1.0f : 0.0f;
        const float ms = fs_ * 0.001f, aim = Voice::target(k.voice);
        lev_.pace(bc.strike);

        for (int i = 0; i < n; ++i)
        {
            float l = wL[i], r = wR[i];
            if (k.bend && kThirdIsDrift && k.third > 0.0f)        // BENT: the oscillators will not stay in tune
            {
                drift_[driftPos_] = 0.5f * (l + r);
                driftPh_ += 1.0f / fs_; if (driftPh_ > 1000.0f) driftPh_ -= 1000.0f;
                const float s = fastSin(6.2831853f * 0.37f * driftPh_) + 0.6f * fastSin(6.2831853f * 0.93f * driftPh_ + 1.0f) + 0.35f * fastSin(6.2831853f * 2.3f * driftPh_);
                const float d = (12.0f + 5.5f * k.third * s) * ms, p = (float)driftPos_ - d + (float)(2 * kDrift);
                const int a = (int)p; const float f = p - (float)a;
                const float y = drift_[a & (kDrift - 1)] + f * (drift_[(a + 1) & (kDrift - 1)] - drift_[a & (kDrift - 1)]);
                driftPos_ = (driftPos_ + 1) & (kDrift - 1);
                const float side = 0.5f * (l - r);
                l = y + side; r = y - side;
            }
            if (drv > 0.01f) { l = drvL_.tick(l * dg) * dt; r = drvR_.tick(r * dg) * dt; }
            if (chAmt > 0.005f) chorus_.tick(l, r, chAmt, 0.32f + 0.7f * k.chorus, 0.35f + 0.5f * k.chorus, 0.25f, fs_);
            if (rm > 0.005f)
            {
                float a, c;
                room_.tick(l, r, fb, 0.42f, a, c);
                l = l * (1.0f - 0.35f * roomMix) + a * roomMix; r = r * (1.0f - 0.35f * roomMix) + c * roomMix;
            }
            if (toneOn)
            {
                tl_ += ta * (l - tl_); tr_ += ta * (r - tr_);
                if (k.tone < 0.5f) { l = tl_; r = tr_; }
                else { l += shelf * (l - tl_); r += shelf * (r - tr_); }
            }
            if (k.bend)
            {
                if (k.chip == 1) { wl_ += 0.16f * (l - wl_); wr_ += 0.16f * (r - wr_); l = wl_; r = wr_; }
                if (!kThirdIsDrift && k.third > 0.0f)             // BENT: dirty contacts
                {
                    const float g = 1.0f + 4.5f * k.third, inv = 1.0f / (1.0f + 0.72f * (g - 1.0f));
                    const float c = bo[i].onset > 0.01f ? white() * k.third * 0.16f * std::min(1.0f, std::sqrt(inPow_) * 6.0f) : 0.0f;
                    l = std::tanh((l + c) * g) * inv; r = std::tanh((r + c) * g) * inv;
                }
                if (clk > 0.0f)
                {
                    holdClock_ += clk;
                    if (holdClock_ >= 1.0f) { holdClock_ -= (float)(int)holdClock_; holdL_ = l; holdR_ = r; }
                    l = holdL_; r = holdR_;
                }
                if (k.cross > 0.0f)
                {
                    const int rp = (crossPos_ - crossD + kCross) & (kCross - 1);
                    const float cl = crossL_[rp], cr = crossR_[rp];
                    crossL_[crossPos_] = clampf(l + cr * 0.50f * k.cross, -2.0f, 2.0f);
                    crossR_[crossPos_] = clampf(r + cl * 0.50f * k.cross, -2.0f, 2.0f);
                    l = l * 0.85f + cl * 0.41f * k.cross; r = r * 0.85f + cr * 0.41f * k.cross;
                    crossPos_ = (crossPos_ + 1) & (kCross - 1);
                }
                if (k.hum > 0.0f)
                {
                    humPh_ += 2.0f * kPiF * 60.0f / fs_; if (humPh_ > 2.0f * kPiF) humPh_ -= 2.0f * kPiF;
                    const float h = k.hum * 0.012f * std::min(1.0f, std::sqrt(inPow_) * 8.0f) * (fastSin(humPh_) + 0.35f * fastSin(humPh_ * 2.0f));
                    l += h; r += h;
                }
            }
            const float yl = l - dcXL_ + 0.997f * dcYL_; dcXL_ = l; dcYL_ = yl;
            const float yr = r - dcXR_ + 0.997f * dcYR_; dcXR_ = r; dcYR_ = yr;
            const float g = lev_.tick(mono[i] * 0.5f + 0.25f * (L[i] + R[i]), 0.5f * (yl + yr), aim, 4.0f);

            dG_ += sm * (dT - dG_); eG_ += sm * (eT - eG_); lG_ += sm * (k.level - lG_);
            const float el = ceiling((L[i] * dG_ + yl * g * eG_) * lG_), er = ceiling((R[i] * dG_ + yr * g * eG_) * lG_);
            engMix_ = clampf(engMix_ + (goal > engMix_ ? engStep : -engStep), 0.0f, 1.0f);
            if (engMix_ >= 1.0f) { outL[i] = el; outR[i] = er; }
            else { outL[i] = L[i] + (el - L[i]) * engMix_; outR[i] = R[i] + (er - R[i]) * engMix_; }
        }
    }

    static constexpr int kCross = 8192, kDrift = 4096;
    Tables common_[2], other_;
    const Tables* t_ = nullptr;
    DrawbarBank bank_;
    Voice voice_;
    Chamber room_;
    TriChorus chorus_;
    Leveler lev_;
    AdaaDrive drvL_, drvR_;
    Settings set_;
    float fs_ = 44100.0f;
    float crossL_[kCross] = {}, crossR_[kCross] = {}, drift_[kDrift] = {};
    int crossPos_ = 0, driftPos_ = 0;
    float driftPh_ = 0, tl_ = 0, tr_ = 0, wl_ = 0, wr_ = 0, inPow_ = 0, humPh_ = 0, holdClock_ = 0, holdL_ = 0, holdR_ = 0;
    float dcXL_ = 0, dcYL_ = 0, dcXR_ = 0, dcYR_ = 0, engMix_ = 1.0f, dG_ = 0, eG_ = 0, lG_ = 1;
    uint32_t rng_ = 1;
    bool first_ = true;
};

}  // namespace nine
