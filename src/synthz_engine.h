// synthz_engine.h - the nine synthesizers of Synthz. SPDX-License-Identifier: MIT
//
//   in -> harmonic bank (every note of a chord gets the partials of a saw, at the octave or interval chosen)
//      -> four-pole ladder filter per side, swept by an envelope that each new attack restarts
//      -> vibrato / ensemble -> nine_tail.h (drift, drive, chorus, room, tone, bends, level, blend)
//   GLIDE LEAD and MOON BASS also follow one note at a time with real oscillators (mono_core.h).
#pragma once

#include "mono_core.h"
#include "nine_tail.h"

namespace syn {

using nine::clampf;
using nine::fastSin;

enum VoiceId { kFatPoly, kFifths, kVibe, kGlide, kSweep, kFuzz, kMoonBass, kStrings, kSixVoice };

inline int octaveOf(int voice, float c2)                         // what CTRL 2 selects, in octaves
{
    if (voice == kMoonBass) return std::min(2, (int)(c2 * 2.999f)) - 2;
    return std::min(3, (int)(c2 * 3.999f)) - 1;
}
// FIFTHS: the second oscillator, as a multiple of the note: octaves and fifths, low to high
constexpr float kInterval[8] = { 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };
inline int intervalOf(float c2) { return std::min(7, (int)(c2 * 7.999f)); }
inline float sweepSeconds(float x) { return 0.04f * std::pow(75.0f, x); }        // 40 ms .. 3 s

class Voices {
public:
    static constexpr double kBright = 3.2;
    static float target(int v) { static const float t[9] = { 0.43f, 0.39f, 0.47f, 0.45f, 0.41f, 0.42f, 0.45f, 0.38f, 0.42f }; return t[v]; }

    void prepare(float fs)
    {
        fs_ = fs;
        trk_.prepare(fs); trk_.timing(); trk_.range(32.0f, 1100.0f, 0.010f);
        reset();
    }
    void reset()
    {
        fl_.clear(); fr_.clear(); fm_.clear(); ens_.clear(); vib_.clear(); trk_.reset(); fuzz_.clear();
        for (mono::Osc& o : osc_) o = mono::Osc();
        osc_[1].ph = 0.37f; osc_[2].ph = 0.71f;
        fast_ = slow_ = envIn_ = 0.0f; since_ = 1 << 20; env_ = menv_ = 0.0f; rise_ = false; lfo_ = 0.0f; logHz_ = 0.0f; amp_ = 0.0f; ctl_ = 0; hpz_ = 0.0f;
        hzNow_ = -1.0f; fLp_ = 0.0f;
    }

    float extraDrive() const { return extra_; }

    float setup(const nine::Knobs& k, nine::BankCtl& bc)
    {
        using namespace nine;
        auto saw = [&](int oct, float lvl)
        {
            static const float kTab[4][kNumDrawbars] = {
                //  16'    5-1/3  8'     4'     2-2/3  2'     1-3/5  1-1/3  1'
                { 1.00f, 0.36f, 0.52f, 0.27f, 0.19f, 0.15f, 0.12f, 0.10f, 0.08f },
                { 0.00f, 0.00f, 1.00f, 0.50f, 0.34f, 0.26f, 0.21f, 0.18f, 0.14f },
                { 0.00f, 0.00f, 0.00f, 1.00f, 0.00f, 0.52f, 0.00f, 0.36f, 0.27f },
                { 0.00f, 0.00f, 0.00f, 0.00f, 0.00f, 1.00f, 0.00f, 0.00f, 0.55f } };
            for (int d = 0; d < kNumDrawbars; ++d) bc.bar[d] += lvl * kTab[std::clamp(oct, -1, 2) + 1][d];
        };
        extra_ = 0.0f;
        switch (k.voice)
        {
            case kFatPoly: saw(octaveOf(k.voice, k.c2), 1.0f); extra_ = 0.20f; break;
            case kFifths:
            {
                saw(0, 0.75f);
                const float m = kInterval[intervalOf(k.c2)];
                for (int h = 1; h <= 8; ++h)
                    for (int d = 0; d < kNumDrawbars; ++d)
                        if (std::fabs((float)kMul[d] - m * (float)h) < 0.01f) bc.bar[d] += 0.75f / (float)h;
                break;
            }
            case kVibe: saw(0, 0.7f); bc.bar[d4] += 0.25f * k.c1; bc.bar[d223] += 0.35f * k.c1; bc.bar[d135] += 0.30f * k.c1; break;
            case kGlide: saw(-1, 0.55f); saw(0, 0.45f); break;
            case kSweep: saw(octaveOf(k.voice, k.c2), 1.0f); break;
            case kFuzz: saw(octaveOf(k.voice, k.c2), 0.9f); break;
            case kMoonBass: break;                                // oscillators only
            case kStrings:
                bc.bar[d8] = 0.75f; bc.bar[d4] = 0.80f; bc.bar[d223] = 0.26f; bc.bar[d2] = 0.36f; bc.bar[d135] = 0.18f; bc.bar[d113] = 0.22f; bc.bar[d1] = 0.20f;
                bc.attack += 0.055f; break;
            default: saw(0, 0.8f); bc.bar[d16] += 0.38f; bc.bar[d53] += 0.14f; break;
        }
        if (k.voice == kGlide)                                   // SYNTH = the chord synth, CTRL 1 = the gliding one
        {
            const float w = std::max(k.wet, k.c1);
            polyG_ = w > 0.001f ? k.wet / w : 0.0f; monoG_ = w > 0.001f ? k.c1 / w : 0.0f;
            return w;
        }
        polyG_ = k.voice == kMoonBass ? 0.0f : 1.0f; monoG_ = k.voice == kMoonBass ? 1.0f : 0.0f;
        return k.wet;
    }

    void render(const nine::Knobs& k, const float* in, const nine::BankOut* bo, float* outL, float* outR, int n)
    {
        const bool useMono = k.voice == kGlide || k.voice == kMoonBass;
        const float fs = fs_, spr = k.spread;
        auto co = [&](float s) { return 1.0f - std::exp(-1.0f / (s * fs)); };
        const float fa = co(0.0012f), fr = co(0.030f), sa = co(0.040f), sr = co(0.090f), ea = co(0.004f), er = co(0.120f);

        // --- each synth's filter: resting point (Hz), sweep (octaves, sign = direction), times, resonance ---
        float base = 1500.0f, depth = 1.5f, up = 0.004f, down = 0.5f, reso = 0.15f, vibHz = 0.0f, vibDepth = 0.0f, ens = 0.0f, ensHz = 0.6f, ensFast = 0.0f;
        const float toneHz = 260.0f * std::pow(34.0f, k.c1);      // the CTRL 1 tone knobs: 260 Hz .. 8.8 kHz
        switch (k.voice)
        {
            case kFatPoly: base = toneHz; depth = 0.9f; down = 0.55f; reso = 0.16f; ens = 0.42f; ensHz = 0.45f; break;
            case kFifths: base = 420.0f; depth = 4.0f; down = sweepSeconds(k.c1); reso = 0.34f; ens = 0.18f; ensHz = 0.3f; break;
            case kVibe: base = 380.0f + 500.0f * k.c1; depth = 0.8f + 3.2f * k.c1; down = 0.75f; reso = 0.12f;
                vibHz = k.c2 > 0.01f ? 2.2f + 6.3f * k.c2 : 0.0f; vibDepth = k.c2; break;
            case kGlide: base = 900.0f; depth = 1.8f; down = 0.45f; reso = 0.22f; break;
            case kSweep:
                if (k.c1 < 0.5f) { up = sweepSeconds(1.0f - 2.0f * k.c1) * 0.7f; down = 1.4f; }
                else { up = 0.004f; down = sweepSeconds(2.0f * k.c1 - 1.0f); }
                base = 260.0f * std::exp2(0.75f * (float)std::max(0, octaveOf(k.voice, k.c2))); depth = 4.2f; reso = 0.52f; break;
            case kFuzz: base = toneHz * 1.15f; depth = 0.4f; down = 0.3f; reso = 0.20f; break;
            case kMoonBass: base = 90.0f; depth = 4.0f; down = sweepSeconds(k.c1); reso = 0.24f; break;
            case kStrings: base = toneHz * 0.55f; depth = 1.9f; up = 0.01f + 1.6f * k.c2 * k.c2; down = 8.0f; reso = 0.06f; ens = 0.85f; ensHz = 0.62f; ensFast = 1.0f; break;
            default: base = toneHz; depth = 0.7f; down = 0.7f; reso = 0.20f; ens = 0.95f * k.c2; ensHz = 0.5f + 0.5f * k.c2; ensFast = 0.6f; break;
        }
        reso = clampf(reso + (k.own - 0.3f) * (k.own > 0.3f ? 0.85f : 0.5f), 0.0f, 0.93f);      // RESO: 30 = the voice's own
        const float upK = 1.0f / (up * fs), downK = std::exp(-1.0f / (down * 0.5f * fs));
        const float glide = k.voice == kGlide ? 0.008f + 0.75f * k.c2 * k.c2 : 0.0015f;
        const float glK = co(glide), ampUp = co(0.003f), ampDn = co(0.045f);
        const int oct = k.voice == kMoonBass ? octaveOf(k.voice, k.c2) : -1;

        for (int i = 0; i < n; ++i)
        {
            const float a = std::fabs(in[i]);
            fast_ += (a - fast_) * (a > fast_ ? fa : fr);
            const float was = slow_;
            slow_ += (fast_ - slow_) * (fast_ > slow_ ? sa : sr);
            envIn_ += (a - envIn_) * (a > envIn_ ? ea : er);
            if (++since_ > (int)(0.06f * fs) && fast_ > 0.004f && fast_ > 1.7f * was + 0.002f) { since_ = 0; rise_ = true; if (up > 0.02f) env_ = 0.0f; }
            if (rise_) { env_ += upK; if (env_ >= 1.0f) { env_ = 1.0f; rise_ = false; } }
            else env_ *= downK;

            bool go = false;
            if (useMono)
            {
                go = trk_.tick(in[i], 0.012f);
                if (go) menv_ = 1.0f; else menv_ *= downK;
                if (trk_.hz() > 0.0f)
                {
                    if (go || (i & 15) == 0) goalHz_ = std::log2(trk_.hz());
                    if (logHz_ <= 0.0f) logHz_ = goalHz_;
                    logHz_ += glK * (goalHz_ - logHz_);
                }
                const float want = logHz_ > 0.0f ? envIn_ : 0.0f;
                amp_ += (want - amp_) * (want > amp_ ? ampUp : ampDn);
            }
            if (--ctl_ <= 0)
            {
                ctl_ = 8;
                lfo_ += 8.0f * std::max(0.05f, vibHz) / fs; if (lfo_ >= 1.0f) lfo_ -= 1.0f;
                const float hz = clampf(base * std::exp2(depth * env_), 30.0f, 15000.0f);
                hzNow_ = hzNow_ < 0.0f ? hz : hzNow_ + 0.35f * (hz - hzNow_);
                fl_.set(hzNow_, reso, fs); fr_.G = fl_.G; fr_.k = fl_.k; fr_.a0 = fl_.a0; fr_.comp = fl_.comp;
                if (useMono)
                {
                    const float note = std::exp2(logHz_);
                    fm_.set(clampf((k.voice == kMoonBass ? 60.0f + note * 0.55f : 260.0f + note * 1.1f) * std::exp2((k.voice == kMoonBass ? 3.9f : 2.6f) * menv_), 30.0f, 14000.0f),
                            clampf(reso + 0.06f, 0.0f, 0.93f), fs);
                    dt_ = note * std::exp2((float)oct) / fs;
                }
            }
            float s = bo[i].organ, side = bo[i].side * spr * 0.45f;
            if (k.voice == kFuzz)                                 // the guitar's own square wave, next to the oscillator
            {
                hpz_ += 0.012f * (in[i] - hpz_);
                const float x = in[i] - hpz_;
                fLp_ += 0.45f * (x - fLp_);
                const float q = fuzz_.tick(fLp_ * 60.0f) * std::min(0.6f, envIn_ * 1.5f);
                s = 0.75f * s + 0.55f * q;
            }
            float l = fl_.tick((s + side) * polyG_ * 0.8f), r = fr_.tick((s - side) * polyG_ * 0.8f);
            if (useMono)
            {
                float m;
                if (k.voice == kMoonBass)
                    m = 0.46f * osc_[0].tick(mono::kSaw, dt_, 0.5f) + 0.40f * osc_[1].tick(mono::kPulse, dt_ * 1.0035f, 0.46f) + 0.30f * osc_[2].tick(mono::kSaw, dt_ * 1.9960f, 0.5f);
                else
                    m = 0.50f * osc_[0].tick(mono::kSaw, dt_, 0.5f) + 0.44f * osc_[1].tick(mono::kSaw, dt_ * 2.0060f, 0.5f) + 0.30f * osc_[2].tick(mono::kPulse, dt_ * 0.9970f, 0.40f);
                m = fm_.tick(m) * std::min(0.6f, amp_ * 1.5f) * monoG_;
                l += m; r += m;
            }
            if (vibHz > 0.0f) vib_.tick(l, r, vibHz, vibDepth, fs);
            if (ens > 0.005f) ens_.tick(l, r, ens, ensHz, 0.75f, ensFast, fs);
            outL[i] = l; outR[i] = r;
        }
    }

private:
    struct Vibrato {                                              // both sides read a moving delay
        static constexpr int kLen = 1024;
        float bl[kLen] = {}, br[kLen] = {}; int w = 0; float ph = 0.0f;
        void clear() { std::memset(bl, 0, sizeof bl); std::memset(br, 0, sizeof br); w = 0; ph = 0.0f; }
        void tick(float& l, float& r, float hz, float depth, float fs)
        {
            w = (w + 1) & (kLen - 1); bl[w] = l; br[w] = r;
            ph += hz / fs; if (ph >= 1.0f) ph -= 1.0f;
            const float cents = 55.0f * depth, dev = cents * 0.000577790f / (6.2831853f * hz) * fs;     // samples for that bend
            const float d = clampf(0.0045f * fs + dev * fastSin(6.2831853f * ph), 2.0f, (float)kLen - 4.0f);
            const float p = (float)w - d + 2.0f * (float)kLen; const int i = (int)p; const float f = p - (float)i;
            const int a = i & (kLen - 1), b = (i + 1) & (kLen - 1);
            l = bl[a] + f * (bl[b] - bl[a]); r = br[a] + f * (br[b] - br[a]);
        }
    };

    float fs_ = 44100.0f;
    mono::Tracker trk_;
    mono::Osc osc_[3];
    mono::Ladder fl_, fr_, fm_;
    nine::TriChorus ens_;
    Vibrato vib_;
    nine::AdaaDrive fuzz_;
    float fast_ = 0, slow_ = 0, envIn_ = 0, env_ = 0, menv_ = 0, lfo_ = 0, logHz_ = 0, goalHz_ = 0, amp_ = 0, hpz_ = 0, fLp_ = 0, hzNow_ = -1, dt_ = 0;
    float polyG_ = 1, monoG_ = 0, extra_ = 0;
    int since_ = 0, ctl_ = 0;
    bool rise_ = false;
};

typedef nine::Pedal<Voices, true> Engine;

}  // namespace syn
