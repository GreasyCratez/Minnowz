// Minnowz - what you just played comes back as a shoal. The sound is made in mn_engine.h; this file is the front panel:
// parameters, value texts, programs and the clock.
//
// input -> attack detector + 32 s memory -> one of six algorithms (up to 32 voices) -> Sample Rate, Filter, Tremolo
//       -> reverb -> Clarity (four-band ducker keyed by the dry) -> Width -> Mix -> Level
//
// MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "mn_engine.h"

#include <cstdio>
#include <initializer_list>
#include <utility>

namespace {
// Order and ids are permanent once released.
enum P { pLevel, pMode, pVoices, pLength, pStagger, pDecay, pOct, pDir, pGlide, pRefresh, pClarity, pReverb, pMix,
         pLoose, pSense, pDepth, pTarget, pInvert, pFreeze, pSync, pOn, pFilter, pRate, pPitch, pWobble, pTrem, pWidth,
         bDeaf, bShuffle, bDrag, bStuck, bFlip, bHoles, bSelf, bBend, kCount };
const float kBeats[10] = {.125f, 1.f / 6, .25f, 1.f / 3, .5f, .75f, 1.f, 1.5f, 2.f, 4.f};
const char* const kDiv[10] = {"1/32", "1/16T", "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1/1"};
inline int divOf(float v) { return std::min(9, std::max(0, int(v * .0999f))); }
inline float lengthMs(float v) { return 40.f * std::pow(50.f, v * .01f); }
inline float staggerMs(float v, int mode) { return mode == mn::Wake ? 40.f * std::pow(10.f, v * .01f) : 20.f * std::pow(75.f, v * .01f); }
inline float decaySec(float v) { return .3f * std::pow(100.f, v * .01f); }
inline int repeatsOf(float v) { return 1 + int(64.f * (v * .01f) * (v * .01f) + .5f); }
inline float swellSec(float v) { return 1.34f * std::pow(6.f, v * .01f); }
inline int zoneOf(float v, int mode) {
    const int n = mode == mn::Glint || mode >= mn::Eddy ? 5 : 4;
    return std::min(n - 1, std::max(0, int(v * .01f * float(n))));
}
}

class Minnowz : public mpc::Plugin
{
    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Minnowz"; i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('M', 'i', 'n', 'n');
        i.version = 1000; i.isInstrument = false;
        i.numInputs = i.numOutputs = 2; i.tailSamples = 44100 * 30;
        return i;
    }

public:
    mn::Engine engine;                     // public: the tests look at what it did
    mn::Settings last;

    Minnowz() : mpc::Plugin(infoForHost())
    {
        addParam(mpc::floatParam("level", "Level", -24, 12, 0, "", 1));             // harmless when the host nudges it
        addParam(mpc::choiceParam("mode", "Mode", {"Shoal", "Glint", "Tide", "Wake", "Eddy", "Splash"}, 0));
        addParam(mpc::intParam("voices", "Voices", 1, 32, 12, ""));
        addParam(mpc::floatParam("length", "Length", 0, 100, 50, "", 1));
        addParam(mpc::floatParam("stagger", "Stagger", 0, 100, 45, "", 1));
        addParam(mpc::floatParam("decay", "Decay", 0, 100, 55, "", 1));
        addParam(mpc::floatParam("octaves", "Octaves", 0, 100, 30, "", 1));
        addParam(mpc::choiceParam("direction", "Direction", {"Forward", "Reverse", "Ping-Pong", "Random"}, 0));
        addParam(mpc::intParam("glide", "Glide", 0, 100, 0, ""));
        addParam(mpc::floatParam("refresh", "Refresh", -49, 0, -12, "", 0));
        addParam(mpc::intParam("clarity", "Clarity", 0, 100, 40, ""));
        addParam(mpc::intParam("reverb", "Reverb", 0, 100, 25, ""));
        addParam(mpc::intParam("mix", "Mix", 0, 100, 50, ""));
        addParam(mpc::intParam("loose", "Loose", 0, 100, 0, ""));
        addParam(mpc::floatParam("sense", "Sense", -60, -10, -40, "", 0));
        addParam(mpc::intParam("depth", "Depth", 0, 100, 0, ""));
        addParam(mpc::choiceParam("target", "Target", {"Character", "Length", "Spread", "Density", "Decay"}, 0));
        addParam(mpc::boolParam("invert", "Invert", false));
        addParam(mpc::boolParam("freeze", "Freeze", false));
        addParam(mpc::boolParam("sync", "Sync", false));
        addParam(mpc::boolParam("on", "On", true));
        addParam(mpc::intParam("filter", "Filter", -100, 100, 0, ""));
        addParam(mpc::intParam("srate", "Rate", 0, 100, 100, ""));                  // the sample rate of the loops
        addParam(mpc::floatParam("pitch", "Pitch", -12, 12, 0, "", 1));
        addParam(mpc::intParam("wobble", "Wobble", 0, 100, 0, ""));
        addParam(mpc::intParam("tremolo", "Tremolo", 0, 100, 0, ""));
        addParam(mpc::intParam("width", "Width", 0, 200, 100, ""));
        addParam(mpc::intParam("b_deaf", "Deaf", 0, 100, 0, ""));
        addParam(mpc::intParam("b_shuffle", "Shuffle", 0, 100, 0, ""));
        addParam(mpc::intParam("b_drag", "Drag", 0, 100, 0, ""));
        addParam(mpc::intParam("b_stuck", "Stuck", 0, 100, 0, ""));
        addParam(mpc::intParam("b_flip", "Duck Flip", 0, 100, 0, ""));
        addParam(mpc::intParam("b_holes", "Holes", 0, 100, 0, ""));
        addParam(mpc::intParam("b_self", "Self", 0, 100, 0, ""));
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { engine.prepare(float(rate > 0 ? rate : 44100)); }
    void reset() override { engine.reset(); }

    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        const int n = int(std::floor(v + .5f)), mode = getInt(pMode);
        const bool sync = get(pSync) > .5f;
        switch (i)
        {
        case pLevel: std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v)); break;
        case pVoices:
        {
            const int shown = mode == mn::Eddy ? (n + 3) / 4 : mode == mn::Splash ? (n * 5 + 31) / 32 : n;
            std::snprintf(s, sizeof s, "%d", shown);
            break;
        }
        case pLength:
            if (sync) std::snprintf(s, sizeof s, "%s", kDiv[divOf(v)]);
            else if (lengthMs(v) < 999.5f) std::snprintf(s, sizeof s, "%d ms", int(lengthMs(v) + .5f));
            else std::snprintf(s, sizeof s, "%.2f s", double(lengthMs(v) * .001f));
            break;
        case pStagger:
            if (sync) std::snprintf(s, sizeof s, "%s", kDiv[divOf(v)]);
            else if (staggerMs(v, mode) < 999.5f) std::snprintf(s, sizeof s, "%d ms", int(staggerMs(v, mode) + .5f));
            else std::snprintf(s, sizeof s, "%.2f s", double(staggerMs(v, mode) * .001f));
            break;
        case pDecay:
            if (mode == mn::Wake) std::snprintf(s, sizeof s, "%d x", repeatsOf(v));
            else if (mode >= mn::Eddy) std::snprintf(s, sizeof s, "-");                    // these two ring as long as Overlap says
            else std::snprintf(s, sizeof s, decaySec(v) < 10 ? "%.1f s" : "%.0f s", double(decaySec(v)));
            break;
        case pOct:
        {
            static const char* const oct[4] = {"0.5x", "1x", "2x", "4x"};
            static const char* const sets[5] = {"0.5+1x", "1+2x", "2x", "1+2+4x", "0.5+1+2x"};
            static const char* const tide[4] = {"Rise", "Fall", "Up Oct", "Split"};
            const int z = zoneOf(v, mode);
            std::snprintf(s, sizeof s, "%s", mode == mn::Tide ? tide[z] : mode == mn::Glint || mode >= mn::Eddy ? sets[z] : oct[z]);
            break;
        }
        case pGlide:
            if (mode == mn::Tide) std::snprintf(s, sizeof s, "%.2f s", double(swellSec(v)));
            else if (n == 0) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%d %%", n);
            break;
        case pRefresh: if (v <= -48.5f) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%d dB", n); break;
        case pSense: std::snprintf(s, sizeof s, "%d dB", n); break;
        case pLoose: if (mode == mn::Shoal) std::snprintf(s, sizeof s, "%d st", int(v * .12f + .5f)); else std::snprintf(s, sizeof s, "%d %%", n); break;
        case pFilter: if (n == 0) std::snprintf(s, sizeof s, "Open"); else std::snprintf(s, sizeof s, n < 0 ? "Low %d" : "High %d", std::abs(n)); break;
        case pRate: std::snprintf(s, sizeof s, n >= 100 ? "Full" : "%.2f x", double(.25f * std::pow(4.f, v * .01f))); break;
        case pPitch: std::snprintf(s, sizeof s, std::fabs(v) < .05f ? "0 st" : "%+.1f st", double(v)); break;
        case pMode: case pDir: case pTarget: case pInvert: case pFreeze: case pSync: case pOn: case bBend: return false;
        default: std::snprintf(s, sizeof s, "%d %%", n);
        }
        out = s;
        return true;
    }

    mn::Settings settings(const float* t, float bpm) const
    {
        mn::Settings s;
        auto choice = [&](int i) { return int(t[i] + .5f); };
        s.level = std::pow(10.f, t[pLevel] * .05f);
        s.mode = choice(pMode); s.voices = choice(pVoices);
        const bool sync = t[pSync] > .5f;
        s.lengthS = sync ? std::min(4.f, kBeats[divOf(t[pLength])] * 60.f / bpm) : lengthMs(t[pLength]) * .001f;
        s.staggerS = sync ? kBeats[divOf(t[pStagger])] * 60.f / bpm : staggerMs(t[pStagger], s.mode) * .001f;
        s.decayS = decaySec(t[pDecay]); s.repeats = repeatsOf(t[pDecay]);
        s.oct = zoneOf(t[pOct], s.mode); s.dir = choice(pDir);
        s.glide = s.mode == mn::Tide ? 0.f : t[pGlide] * .01f;
        s.swellS = swellSec(t[pGlide]);
        if (sync && s.mode == mn::Tide) { const float beat = 60.f / bpm; s.swellS = beat * std::pow(2.f, std::floor(std::log2(s.swellS / beat) + .5f)); }
        s.refreshDb = t[pRefresh]; s.clarity = t[pClarity] * .01f; s.reverb = t[pReverb] * .01f; s.mix = t[pMix] * .01f;
        s.loose = t[pLoose] * .01f; s.senseDb = t[pSense]; s.depth = t[pDepth] * .01f; s.target = choice(pTarget);
        s.invert = t[pInvert] > .5f; s.freeze = t[pFreeze] > .5f; s.on = t[pOn] > .5f;
        s.filter = t[pFilter] * .01f; s.srate = t[pRate] * .01f; s.pitch = t[pPitch]; s.wobble = t[pWobble] * .01f; s.trem = t[pTrem] * .01f;
        s.width = t[pWidth] * .01f;
        if (t[bBend] > .5f)
        {
            s.bDeaf = t[bDeaf] * .01f; s.bShuffle = t[bShuffle] * .01f; s.bDrag = t[bDrag] * .01f; s.bStuck = t[bStuck] * .01f;
            s.bFlip = t[bFlip] * .01f; s.bHoles = t[bHoles] * .01f; s.bSelf = t[bSelf] * .01f;
        }
        return s;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1 || !ctx.outputs) return;
        float t[kCount];
        for (int i = 0; i < kCount; i++) t[i] = get(i);
        const bool tempo = ctx.transport.valid && ctx.transport.tempoValid && ctx.transport.bpm >= 20 && ctx.transport.bpm <= 400;
        last = settings(t, tempo ? float(ctx.transport.bpm) : 120.f);

        // In-place buffers are fine: every frame is read before it is written.
        const float* in[2] = {nullptr, nullptr};
        for (int c = 0; c < 2; c++) if (ctx.inputs && ctx.numInputs > 0) in[c] = ctx.inputs[std::min(c, ctx.numInputs - 1)];
        float zero[64], spare[64];
        for (int at = 0; at < n;)
        {
            const int m = std::min(n - at, 64);
            if (!in[0] || !in[1]) std::fill(zero, zero + m, 0.f);
            engine.process(last, in[0] ? in[0] + at : zero, in[1] ? in[1] + at : zero, ctx.outputs[0] + at,
                           ctx.numOutputs > 1 && ctx.outputs[1] ? ctx.outputs[1] + at : spare, m);
            at += m;
        }
    }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    void prog(const char* name, Set set)
    {
        std::vector<float> v = {0, 0, 12, 50, 45, 55, 30, 0, 0, -12, 40, 25, 50,  0, -40, 0, 0, 0, 0, 0, 1, 0, 100, 0, 0, 0, 100,
                                0, 0, 0, 0, 0, 0, 0, 0};
        for (auto& p : set) v[(size_t)p.first] = p.second;
        addProgram(name, v);
    }
    void programs()
    {
        using namespace mn;
        prog("Init", {});
        // Shoal: the cloud
        prog("Tiny Buzz", {{pVoices, 8}, {pLength, 2}, {pStagger, 30}, {pDecay, 35}, {pReverb, 15}});
        prog("Long Phrases", {{pVoices, 6}, {pLength, 90}, {pStagger, 80}, {pDecay, 75}, {pReverb, 35}, {pRefresh, -49}});
        prog("Silver Run", {{pVoices, 20}, {pLength, 40}, {pStagger, 30}, {pOct, 60}, {pLoose, 8}, {pReverb, 40}, {pMix, 46}});
        prog("Deep Water", {{pVoices, 10}, {pLength, 70}, {pStagger, 55}, {pOct, 10}, {pDecay, 70}, {pFilter, -35}, {pReverb, 55}});
        prog("Detuned School", {{pVoices, 24}, {pLength, 55}, {pLoose, 25}, {pWobble, 35}, {pWidth, 160}, {pDir, PingPong}});
        prog("Against Current", {{pDir, Reverse}, {pVoices, 9}, {pLength, 68}, {pStagger, 60}, {pDecay, 60}, {pReverb, 45}});
        // Glint: octave sets
        prog("Glint of Scales", {{pMode, Glint}, {pVoices, 20}, {pDecay, 50}, {pOct, 30}, {pReverb, 40}});
        prog("Low and Bright", {{pMode, Glint}, {pVoices, 16}, {pOct, 90}, {pLength, 55}, {pLoose, 15}, {pDecay, 55}, {pReverb, 45}});
        prog("Sun on Water", {{pMode, Glint}, {pVoices, 28}, {pOct, 70}, {pLength, 35}, {pStagger, 30}, {pDir, Random}, {pLoose, 40}, {pReverb, 60}, {pMix, 45}});
        prog("Octave Lace", {{pMode, Glint}, {pOct, 50}, {pVoices, 14}, {pSync, 1}, {pLength, 45}, {pStagger, 35}, {pDecay, 45}});
        // Tide: gliding pitch
        prog("Rising Tide", {{pMode, Tide}, {pVoices, 8}, {pLength, 70}, {pStagger, 60}, {pDecay, 65}, {pGlide, 30}, {pOct, 10}, {pReverb, 45}});
        prog("Falling Leaves", {{pMode, Tide}, {pVoices, 10}, {pOct, 30}, {pLoose, 70}, {pGlide, 55}, {pDecay, 60}, {pReverb, 40}});
        prog("Up and Away", {{pMode, Tide}, {pOct, 60}, {pVoices, 8}, {pLength, 60}, {pGlide, 0}, {pLoose, 30}, {pReverb, 55}});
        prog("Cross Currents", {{pMode, Tide}, {pOct, 90}, {pVoices, 12}, {pGlide, 70}, {pLoose, 50}, {pWidth, 180}, {pDecay, 68}});
        // Wake: the strummed answer
        prog("Answer Back", {{pMode, Wake}, {pVoices, 4}, {pStagger, 60}, {pDecay, 30}, {pLength, 58}, {pRefresh, -49}, {pMix, 55}});
        prog("Slow Strum", {{pMode, Wake}, {pVoices, 8}, {pStagger, 100}, {pDecay, 40}, {pLength, 70}, {pReverb, 45}, {pLoose, 30}});
        prog("Endless Echo", {{pMode, Wake}, {pVoices, 6}, {pStagger, 40}, {pDecay, 90}, {pLength, 48}, {pDir, PingPong}});
        prog("Octave Reply", {{pMode, Wake}, {pVoices, 6}, {pOct, 60}, {pStagger, 30}, {pDecay, 20}, {pLength, 45}, {pReverb, 35}});
        // Eddy: the arpeggio of your own notes
        prog("Eddy Eighths", {{pMode, Eddy}, {pVoices, 4}, {pSync, 1}, {pStagger, 45}, {pLength, 45}, {pOct, 30}, {pReverb, 30}});
        prog("One at a Time", {{pMode, Eddy}, {pVoices, 1}, {pStagger, 48}, {pLength, 46}, {pOct, 50}, {pClarity, 20}, {pReverb, 20}});
        prog("Whirlpool", {{pMode, Eddy}, {pVoices, 16}, {pStagger, 30}, {pLength, 55}, {pOct, 70}, {pDir, PingPong}, {pReverb, 50}, {pWidth, 170}});
        prog("Half Speed Arp", {{pMode, Eddy}, {pVoices, 8}, {pOct, 10}, {pSync, 1}, {pStagger, 65}, {pLength, 65}, {pFilter, -20}, {pReverb, 45}});
        // Splash: random note, random octave
        prog("Splash About", {{pMode, Splash}, {pVoices, 12}, {pStagger, 38}, {pLength, 46}, {pOct, 30}, {pLoose, 20}, {pReverb, 30}});
        prog("Bubbles", {{pMode, Splash}, {pVoices, 20}, {pStagger, 22}, {pLength, 30}, {pOct, 70}, {pLoose, 45}, {pReverb, 30}, {pMix, 40}});
        prog("Lazy Fish", {{pMode, Splash}, {pVoices, 16}, {pStagger, 62}, {pLength, 68}, {pOct, 90}, {pLoose, 60}, {pReverb, 55}, {pFilter, -15}});
        // playing with the dynamics, the lowered rate, the freeze
        prog("Play Harder", {{pDepth, 80}, {pTarget, TDensity}, {pVoices, 24}, {pStagger, 62}, {pSense, -36}});
        prog("Soft Opens Up", {{pDepth, 75}, {pTarget, TDecay}, {pInvert, 1}, {pVoices, 16}, {pDecay, 30}, {pReverb, 40}});
        prog("Old Sampler", {{pRate, 45}, {pVoices, 10}, {pLength, 55}, {pFilter, -25}, {pWobble, 20}, {pReverb, 10}});
        prog("Chopper Pond", {{pTrem, 80}, {pVoices, 14}, {pSync, 1}, {pLength, 25}, {pStagger, 25}, {pDir, Random}});
        prog("Send: Just Fish", {{pMix, 100}, {pVoices, 18}, {pReverb, 40}, {pClarity, 25}});
        // bent
        prog("Bent: Deaf Fish", {{bBend, 1}, {bDeaf, 60}, {bHoles, 40}, {pVoices, 16}});
        prog("Bent: Shuffled", {{bBend, 1}, {bShuffle, 90}, {bDrag, 45}, {pMode, Eddy}, {pVoices, 8}, {pStagger, 40}, {pOct, 50}});
        prog("Bent: Snagged", {{bBend, 1}, {bStuck, 70}, {bFlip, 60}, {pVoices, 12}, {pLength, 55}});
        prog("Bent: Feeding", {{bBend, 1}, {bSelf, 75}, {bDrag, 25}, {pOct, 10}, {pVoices, 8}, {pMix, 42}});
    }
};
#ifndef MINNOWZ_NO_ENTRY
GC_PLUGIN_ENTRY(Minnowz)
#endif
