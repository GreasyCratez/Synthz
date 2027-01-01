// Synthz.cpp - Synthz: nine polyphonic analogue-style synthesizers played by whatever goes in. An effect for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// DRY and SYNTH set the blend; VOICE picks one of nine synths; CTRL 1 and CTRL 2 do one thing each per voice (tone, octave,
// interval, sweep time, glide, vibrato, modulation). Ours: Tone, Reso, Drive, Attack, Chorus, Space, Spread and a BENT page.
// The sound is in synthz_engine.h, everything after the voice in nine_tail.h.

#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "synthz_engine.h"
#include "synthz_params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace synp;

class Synthz : public mpc::Plugin
{
public:
    Synthz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, float def) { addParam(floatParam(id, name, 0.0f, 100.0f, def, "", 0)); };
        addParam(floatParam("level", "Level", -24.0f, 12.0f, 0.0f, "", 1));
        knob("dry", "Dry", 25);
        knob("synth", "Synth", 85);
        knob("ctrl1", "Ctrl 1", 50);
        knob("ctrl2", "Ctrl 2", 50);
        addParam(choiceParam("voice", "Voice", { "Fat Poly", "Fifths", "Vibe Synth", "Glide Lead", "Mini Sweep", "Fuzz Solo", "Moon Bass", "Strings", "Six Voice" }, 0));
        addParam(boolParam("engage", "Engage", true));
        knob("tone", "Tone", 50);
        knob("reso", "Reso", 30);
        knob("drive", "Drive", 10);
        knob("attack", "Attack", 0);
        knob("chorus", "Chorus", 0);
        knob("space", "Space", 12);
        knob("spread", "Spread", 60);
        // BENT: nothing below does anything until Bend is on
        knob("b_slip", "Slip", 0);
        knob("b_bleed", "Bleed", 0);
        knob("b_drift", "Drift", 0);
        knob("b_clock", "Clock", 0);
        knob("b_hum", "Hum", 0);
        knob("b_cross", "Cross", 0);
        addParam(choiceParam("b_rails", "Rails", { "Stock", "Sag", "Hot" }, 0));
        addParam(boolParam("b_bend", "Bend", false));
        if (numParams() != kNumParams) mpc::log("Synthz: parameter count mismatch");
        engine_.reset(new syn::Engine());
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 44100.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        nine::Settings s;
        for (int i = 0; i < kNumParams; ++i) s.v[i] = get(i);
        engine_->set(s);
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_->prepare(newFs); resetPending_.store(false, std::memory_order_release); }
        else if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_->reset();

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_->process(inL, inR, outL, outR, ctx.numFrames);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[40];
        auto pct = [&](float x) { std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(x)); return std::string(buf); };
        auto say = [&](const char* f, double x) { std::snprintf(buf, sizeof buf, f, x); return std::string(buf); };
        const float u = v * 0.01f;
        switch (index)
        {
            case kLevel: out = say("%+.1f dB", v); return true;
            case kVoice: case kEngage: case kBRails: return false;
            case kTone:
                if (std::fabs(v - 50.0f) < 1.5f) { out = "Flat"; return true; }
                std::snprintf(buf, sizeof buf, "%s %d", v < 50.0f ? "Dark" : "Bright", (int)std::lround(std::fabs(v - 50.0f) * 2.0f));
                out = buf; return true;
            case kAttack: out = say("%.0f ms", (0.003 + 0.45 * u * u) * 1000.0); return true;
            case kReso: out = pct(v); return true;
            case kCtrl1:                                          // the text follows the voice
                switch ((int)std::lround(get(kVoice)))
                {
                    case syn::kFifths: case syn::kMoonBass: out = say("%.2f s", syn::sweepSeconds(u)); return true;
                    case syn::kSweep:
                        if (u < 0.5f) std::snprintf(buf, sizeof buf, "Up %.2f s", (double)syn::sweepSeconds(1.0f - 2.0f * u) * 0.7);
                        else std::snprintf(buf, sizeof buf, "Dn %.2f s", (double)syn::sweepSeconds(2.0f * u - 1.0f));
                        out = buf; return true;
                    default: out = pct(v); return true;
                }
            case kCtrl2:
            {
                const int voice = (int)std::lround(get(kVoice));
                if (voice == syn::kFatPoly || voice == syn::kSweep || voice == syn::kFuzz || voice == syn::kMoonBass)
                {
                    const int o = syn::octaveOf(voice, u);
                    if (o == 0) out = "Unison"; else { std::snprintf(buf, sizeof buf, "%+d oct", o); out = buf; }
                    return true;
                }
                if (voice == syn::kFifths)
                {
                    static const char* kNames[8] = { "-1 oct", "Unison", "+5th", "+1 oct", "+1o 5th", "+2 oct", "+2o 5th", "+3 oct" };
                    out = kNames[syn::intervalOf(u)]; return true;
                }
                if (voice == syn::kGlide) { out = say("%.0f ms", (0.008 + 0.75 * u * u) * 1000.0); return true; }
                out = pct(v); return true;
            }
            case kBend: return false;
            default: out = v < 0.5f ? "Off" : pct(v); return true;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Synthz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 'y', 'n', 'z');
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        std::vector<float> def((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) def[(size_t)i] = param(i).def;
        struct KV { int p; float v; };
        auto prog = [&](const char* name, std::initializer_list<KV> kv) {
            std::vector<float> v = def;
            for (const KV& x : kv) v[(size_t)x.p] = x.v;
            addProgram(name, v);
        };
        prog("Init", {});
        prog("Brass Wall", { { kVoice, 0 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 62 }, { kCtrl2, 40 }, { kChorus, 35 }, { kSpace, 25 } });
        prog("Low Fat Chords", { { kVoice, 0 }, { kDry, 10 }, { kSynth, 95 }, { kCtrl1, 45 }, { kCtrl2, 10 }, { kDrive, 25 } });
        prog("Glass Poly", { { kVoice, 0 }, { kDry, 15 }, { kSynth, 90 }, { kCtrl1, 82 }, { kCtrl2, 70 }, { kChorus, 45 }, { kSpace, 45 } });
        prog("Fifth Gear", { { kVoice, 1 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 55 }, { kCtrl2, 30 } });
        prog("Octave Pluck", { { kVoice, 1 }, { kDry, 10 }, { kSynth, 95 }, { kCtrl1, 28 }, { kCtrl2, 42 }, { kSpace, 20 } });
        prog("Organ Fifths", { { kVoice, 1 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 80 }, { kCtrl2, 55 }, { kChorus, 30 } });
        prog("Quick Zap", { { kVoice, 1 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 12 }, { kCtrl2, 5 }, { kReso, 60 } });
        prog("Seasick Poly", { { kVoice, 2 }, { kDry, 10 }, { kSynth, 90 }, { kCtrl1, 55 }, { kCtrl2, 62 }, { kSpace, 30 } });
        prog("Slow Bloom", { { kVoice, 2 }, { kDry, 15 }, { kSynth, 90 }, { kCtrl1, 75 }, { kCtrl2, 18 }, { kAttack, 35 }, { kSpace, 45 } });
        prog("Power Harmonics", { { kVoice, 2 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 95 }, { kCtrl2, 0 }, { kDrive, 35 } });
        prog("Gliding Solo", { { kVoice, 3 }, { kDry, 0 }, { kSynth, 45 }, { kCtrl1, 90 }, { kCtrl2, 45 } });
        prog("Trombone Lead", { { kVoice, 3 }, { kDry, 0 }, { kSynth, 0 }, { kCtrl1, 95 }, { kCtrl2, 68 }, { kTone, 40 }, { kSpace, 25 } });
        prog("Chord And Lead", { { kVoice, 3 }, { kDry, 10 }, { kSynth, 80 }, { kCtrl1, 60 }, { kCtrl2, 25 }, { kChorus, 25 } });
        prog("Toy Sweep", { { kVoice, 4 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 70 }, { kCtrl2, 40 } });
        prog("Backward Sweep", { { kVoice, 4 }, { kDry, 5 }, { kSynth, 95 }, { kCtrl1, 22 }, { kCtrl2, 40 }, { kSpace, 25 } });
        prog("Small Sweep High", { { kVoice, 4 }, { kDry, 10 }, { kSynth, 90 }, { kCtrl1, 62 }, { kCtrl2, 75 }, { kReso, 50 } });
        prog("Square Solo", { { kVoice, 5 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 60 }, { kCtrl2, 40 } });
        prog("Octave Fuzz", { { kVoice, 5 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 72 }, { kCtrl2, 70 }, { kDrive, 35 } });
        prog("Sub Fuzz", { { kVoice, 5 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 42 }, { kCtrl2, 10 } });
        prog("Pedal Bass", { { kVoice, 6 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 42 }, { kCtrl2, 50 } });
        prog("Deep Space Bass", { { kVoice, 6 }, { kDry, 0 }, { kSynth, 100 }, { kCtrl1, 65 }, { kCtrl2, 10 }, { kTone, 45 } });
        prog("Funk Bass", { { kVoice, 6 }, { kDry, 10 }, { kSynth, 95 }, { kCtrl1, 22 }, { kCtrl2, 90 }, { kReso, 50 } });
        prog("String Machine", { { kVoice, 7 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 70 }, { kCtrl2, 20 }, { kSpace, 40 } });
        prog("Slow Strings", { { kVoice, 7 }, { kDry, 10 }, { kSynth, 90 }, { kCtrl1, 62 }, { kCtrl2, 65 }, { kAttack, 40 }, { kSpace, 55 }, { kSpread, 90 } });
        prog("Guitar And Strings", { { kVoice, 7 }, { kDry, 60 }, { kSynth, 70 }, { kCtrl1, 66 }, { kCtrl2, 35 }, { kSpace, 35 } });
        prog("Warm Six", { { kVoice, 8 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 48 }, { kCtrl2, 40 } });
        prog("Ensemble Six", { { kVoice, 8 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 65 }, { kCtrl2, 85 }, { kSpace, 35 }, { kSpread, 85 } });
        prog("Dust Pad", { { kVoice, 8 }, { kDry, 15 }, { kSynth, 88 }, { kCtrl1, 38 }, { kCtrl2, 60 }, { kAttack, 45 }, { kSpace, 60 }, { kDrive, 20 } });
        prog("Loop To Synth", { { kVoice, 0 }, { kDry, 45 }, { kSynth, 75 }, { kCtrl1, 55 }, { kCtrl2, 40 }, { kSpace, 15 } });
        prog("Bent: Slipping Divider", { { kVoice, 0 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 60 }, { kCtrl2, 10 }, { kBend, 1 }, { kBSlip, 62 }, { kBBleed, 35 } });
        prog("Bent: Flat Battery", { { kVoice, 8 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 50 }, { kCtrl2, 40 }, { kBend, 1 }, { kBDrift, 70 }, { kBRails, 1 }, { kBHum, 18 } });
        prog("Bent: Cheap Clock", { { kVoice, 4 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 65 }, { kCtrl2, 40 }, { kBend, 1 }, { kBClock, 62 }, { kBDrift, 20 } });
        prog("Bent: Crossed Voices", { { kVoice, 1 }, { kDry, 0 }, { kSynth, 95 }, { kCtrl1, 60 }, { kCtrl2, 30 }, { kBend, 1 }, { kBCross, 72 }, { kBRails, 2 } });
    }

    std::unique_ptr<syn::Engine> engine_;
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ true };
};

GC_PLUGIN_ENTRY(Synthz)
