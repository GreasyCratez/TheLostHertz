// TheLostHertz.cpp - The Lost Hertz, a data-loss effect for standalone Akai MPC hardware (MPC Plugin SDK).
// Copyright (c) 2026 GreasyCratez. MIT licence (see LICENSE).
//
// This file is the glue: it declares the parameters, the built-in programs and the value text, and hands the
// audio to lh::Engine (src/dsp/, plain C++ with no framework dependency).
//
// Signal path (see src/dsp/Engine.h):
//
//   IN -> input gain -> [VERB pre] -> FREEZE -> FILTER -> PACKETS -> LOSS
//      -> CODEC (crunch -> noise -> Opus encode -> drop/repeat/disorder -> decode -> un-crunch) + REGEN
//      -> loss gain -> LIMITER -> GATE -> [VERB post] -> MIX with latency-matched dry -> OUT
//
// BENT page (1.1.0, src/dsp/Bend.h): eight parameters appended at the end. BEND is the master; while it is down the
// output is bit-identical to 1.0.0. The bends sit inside the chain above: BINS, BIT FLIP, PRE-ECHO, HEADER HIT,
// WOUND and SLED on the spectral frames, BIT FLIP also on the Opus packets, SWING (skip loops) after the codec.
//
// Never reorder or remove parameters: projects and the MPC Sample knob mapping refer to them by index.
// New parameters go at the end.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "dsp/Engine.h"

#include <initializer_list>
#include <utility>

class TheLostHertz : public mpc::Plugin
{
public:
    enum Params
    {
        // ---- the pedal face
        kFilter, kFreq, kSlope, kFreeze,
        kGlobal, kSpeed, kPackets, kSolid,
        kVerb, kLoss, kMode, kEngage,
        kMix, kOutput, kGate, kCodec,
        // ---- the codec bay
        kBitrate, kBandwidth, kAlgorithm, kConceal,
        kDrop, kPattern, kDisorder, kCrunch,
        kCrunchFreq, kCrunchWidth, kNoise, kNoiseColor,
        kRegen, kRegenTime, kRegenFeedback, kRegenSync,
        // ---- the DIP switches
        kRampFilter, kRampFreq, kRampSpeed, kRampLoss,
        kRampVerb, kBounce, kSweep, kRampSync,
        kMiso, kSpread, kTrails,
        kVerbPost, kSlow, kInvert, kAllWet,
        // ---- hidden options
        kGateThreshold, kLimitThreshold, kRampRate, kInput,
        kFreezer, kAutoGain, kWeighting, kStereo,
        kDecay, kLossGain,
        // ---- the BENT page (1.1.0)
        kBFlip, kBHeader, kBWound, kBSled,
        kBPreEcho, kBSwing, kBBins, kBBend,
        kNumParams
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "The Lost Hertz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('G', 'c', 'L', 'h');   // == "uid" in plugin.json
        i.version = 11020;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.latencySamples = 2296;   // default settings at 44.1 kHz; corrected in prepare()
        i.tailSamples = 0;         // unknown: depends on reverb decay, regen feedback and freeze
        return i;
    }

    TheLostHertz() : mpc::Plugin (makeInfo())
    {
        using namespace mpc;

        // ---- the pedal face -----------------------------------------------------------------
        // Parameter 0 is nudged by the MPC on every load; nothing here reacts to a parameter write
        // (values are only read at the start of each audio block), so that is harmless.
        addParam (floatParam  ("filter",  "Filter", 0, 100, 0, "%", 0));        // width of the band filter: 0 = off, up = narrower
        addParam (logParam    ("freq",    "Freq", 30, 18000, 735, "Hz", 0));     // centre of the band
        addParam (choiceParam ("slope",   "Slope", { "6 dB", "24 dB", "96 dB" }, 1));
        addParam (boolParam   ("freeze",  "Freeze", false));                     // spectral freeze
        addParam (floatParam  ("global",  "Global", 0, 100, 100, "%", 0));       // macro: intensity of loss, filter, verb and codec
        addParam (floatParam  ("speed",   "Speed", 0, 100, 50, "%", 0));         // slow smears, fast garbles
        addParam (choiceParam ("packets", "Packets", { "Repeat", "Clean", "Loss" }, 1));
        addParam (boolParam   ("solid",   "Freeze Solid", false));               // off = slushy (refills), on = held forever
        addParam (floatParam  ("verb",    "Verb", 0, 100, 0, "%", 0));           // reverb mix
        addParam (floatParam  ("loss",    "Loss", 0, 100, 50, "%", 0));          // depth of the loss + packet effects
        addParam (choiceParam ("mode",    "Mode", { "Inverse", "Standard", "Jitter" }, 1));
        addParam (boolParam   ("engage",  "Engage", true));                      // the pedal's own bypass (honours TRAILS)
        addParam (floatParam  ("mix",     "Mix", 0, 100, 100, "%", 0));          // latency-matched dry/wet
        addParam (floatParam  ("output",  "Output", -24, 12, 0, "dB", 1));
        addParam (boolParam   ("gate",    "Gate", false));
        addParam (boolParam   ("codec",   "Codec", true));                       // the Opus encode/decode stage

        // ---- the codec bay ------------------------------------------------------------------
        addParam (logParam    ("bitrate",   "Bitrate", 2, 128, 16, "kbps", 0));
        addParam (choiceParam ("bandwidth", "Bandwidth", { "Auto", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "20 kHz" }, 0));
        addParam (choiceParam ("algorithm", "Algorithm", { "Voice", "Music" }, 0));   // Music is much lighter on the CPU
        addParam (boolParam   ("conceal",   "Conceal", true));                   // on: decoder papers over lost packets; off: hard gaps
        addParam (floatParam  ("drop",      "Drop", 0, 100, 0, "%", 0));         // chance a packet is lost
        addParam (choiceParam ("pattern",   "Drop Mode", { "Random", "Smooth", "Repeat" }, 0));
        addParam (floatParam  ("disorder",  "Disorder", 0, 100, 0, "%", 0));     // packets arrive out of order
        addParam (floatParam  ("crunch",    "Crunch", 0, 100, 0, "%", 0));       // boost into the encoder, undone after decoding
        addParam (logParam    ("crunchFreq","Crunch Freq", 60, 12000, 1000, "Hz", 0));
        addParam (floatParam  ("crunchWidth","Crunch Width", 0, 100, 50, "%", 0));
        addParam (floatParam  ("noise",     "Noise", 0, 100, 0, "%", 0));        // gated noise fed to the encoder
        addParam (floatParam  ("noiseColor","Noise Color", 0, 100, 50, "%", 0)); // brown .. white
        addParam (floatParam  ("regen",     "Regen", 0, 100, 0, "%", 0));        // echoes that are re-encoded on every repeat
        addParam (logParam    ("regenTime", "Regen Time", 30, 2000, 250, "ms", 0));
        addParam (floatParam  ("regenFeedback", "Regen Fdbk", 0, 100, 40, "%", 0));
        addParam (boolParam   ("regenSync", "Regen Sync", false));

        // ---- the DIP switches ---------------------------------------------------------------
        addParam (boolParam   ("rampFilter", "Ramp Filter", false));             // which knobs the ramp / bounce moves
        addParam (boolParam   ("rampFreq",   "Ramp Freq", false));
        addParam (boolParam   ("rampSpeed",  "Ramp Speed", false));
        addParam (boolParam   ("rampLoss",   "Ramp Loss", false));
        addParam (boolParam   ("rampVerb",   "Ramp Verb", false));
        addParam (boolParam   ("bounce",     "Bounce", false));                  // on: swings continuously; off: one sweep on engage
        addParam (choiceParam ("sweep",      "Sweep", { "Bottom", "Top" }, 0));  // which end of the range it moves to
        addParam (boolParam   ("rampSync",   "Ramp Sync", false));               // lock the rate to tempo
        addParam (boolParam   ("miso",       "MISO", false));                    // sum the input to mono first
        addParam (boolParam   ("spread",     "Spread", false));                  // packet drop-outs alternate sides, verb widens
        addParam (boolParam   ("trails",     "Trails", false));                  // bypassing lets tails ring out
        addParam (choiceParam ("verbPost",   "Pre/Post", { "Pre", "Post" }, 0)); // reverb before or after the damage
        addParam (boolParam   ("slow",       "Slow", false));                    // 4x longer analysis frame
        addParam (boolParam   ("invert",     "Invert", false));                  // filter becomes band-reject
        addParam (boolParam   ("allWet",     "All Wet", false));                 // verb 100 % wet, VERB becomes dry/wet

        // ---- hidden options -----------------------------------------------------------------
        addParam (floatParam  ("gateThreshold",  "Gate Thresh", -80, 0, -40, "dB", 1));
        addParam (floatParam  ("limitThreshold", "Limit Thresh", -36, 0, 0, "dB", 1));
        addParam (floatParam  ("rampRate",   "Ramp Rate", 0, 1, 0.5f, "", 2));
        addParam (floatParam  ("input",      "Input", -24, 24, 0, "dB", 1));
        addParam (floatParam  ("freezer",    "Freezer", 0, 100, 100, "%", 0));   // live .. frozen balance
        addParam (floatParam  ("autoGain",   "Auto Gain", 0, 100, 50, "%", 0));
        addParam (choiceParam ("weighting",  "Weighting", { "Dark", "Neutral", "Bright" }, 1));
        addParam (choiceParam ("stereo",     "Stereo", { "Stereo", "Joint", "Mono" }, 0));
        addParam (floatParam  ("decay",      "Verb Decay", 0, 100, 50, "%", 0));
        addParam (floatParam  ("lossGain",   "Loss Gain", -36, 36, 0, "dB", 1));

        // ---- the BENT page (1.1.0): the board after a circuit bender got to it. Plugin-only, appended. ----
        addParam (floatParam  ("b_flip",    "Bit Flip", 0, 100, 0, "%", 0));     // bodge wire on the frame RAM: bits flip
        addParam (floatParam  ("b_header",  "Header Hit", 0, 100, 0, "%", 0));   // finger on the sync pins: frames mute / repeat
        addParam (floatParam  ("b_wound",   "Wound", 0, 100, 0, "%", 0));        // tape on the disc: error bursts, jumps back
        addParam (floatParam  ("b_sled",    "Sled", 0, 100, 0, "%", 0));         // laser sled pushed by hand: scrubbing, hiss
        addParam (floatParam  ("b_preecho", "Pre-Echo", 0, 100, 0, "%", 0));     // window line tied low: smear before attacks
        addParam (floatParam  ("b_swing",   "Swing", 0, 100, 0, "%", 0));        // MUTE pin lifted: skip loops, clicks
        addParam (choiceParam ("b_bins",    "Bins", { "NORM", "FLIP", "MIRR" }, 0));   // spectrum rewired
        addParam (boolParam   ("b_bend",    "Bend", false));                     // the master: down = the stock pedal

        if (numParams() != kNumParams) mpc::log ("TheLostHertz: parameter count mismatch");

        // ---- built-in programs ------------------------------------------------------------------
        addPreset ("Soft Rip", {});
        addPreset ("Burnt CD-R",      { { kLoss, 78 }, { kSpeed, 32 }, { kAlgorithm, 1 }, { kBitrate, 32 }, { kWeighting, 0 }, { kAutoGain, 60 } });
        addPreset ("Dial-Up Radio",   { { kBitrate, 8 }, { kBandwidth, 1 }, { kFilter, 38 }, { kFreq, 1227 }, { kLoss, 30 }, { kSpeed, 55 },
                                        { kNoise, 22 }, { kNoiseColor, 35 }, { kOutput, 3 } });
        addPreset ("Bad Signal",      { { kPackets, 2 }, { kLoss, 55 }, { kSpeed, 62 }, { kBitrate, 12 }, { kDrop, 14 }, { kPattern, 1 }, { kSpread, 1 } });
        addPreset ("Clock Slip",      { { kMode, 2 }, { kLoss, 72 }, { kSpeed, 80 }, { kPackets, 0 }, { kSpread, 1 }, { kCodec, 0 }, { kVerb, 12 } });
        addPreset ("Frozen Lake",     { { kFreeze, 1 }, { kSpeed, 22 }, { kVerb, 50 }, { kDecay, 72 }, { kLoss, 42 }, { kCodec, 0 }, { kFreezer, 85 } });
        addPreset ("Generation Loss", { { kRegen, 55 }, { kRegenTime, 380 }, { kRegenFeedback, 72 }, { kAlgorithm, 1 }, { kBitrate, 12 }, { kLoss, 18 } });
        addPreset ("Ghost Layer",     { { kMode, 0 }, { kLoss, 82 }, { kSpeed, 30 }, { kAutoGain, 85 }, { kVerb, 32 }, { kDecay, 60 }, { kCodec, 0 } });
        addPreset ("Wrong Order",     { { kDisorder, 62 }, { kAlgorithm, 1 }, { kBitrate, 24 }, { kDrop, 18 }, { kPattern, 2 }, { kLoss, 15 } });
        addPreset ("Crunch Time",     { { kCrunch, 70 }, { kCrunchFreq, 800 }, { kCrunchWidth, 45 }, { kBitrate, 10 }, { kLoss, 0 } });
        addPreset ("Slow Tide",       { { kSlow, 1 }, { kLoss, 66 }, { kSpeed, 20 }, { kRampLoss, 1 }, { kBounce, 1 }, { kRampRate, 0.3f },
                                        { kVerb, 25 }, { kCodec, 0 } });
        addPreset ("Voicemail 2003",  { { kBitrate, 6 }, { kBandwidth, 1 }, { kNoise, 15 }, { kNoiseColor, 30 }, { kFilter, 30 }, { kFreq, 1393 },
                                        { kSlope, 2 }, { kLoss, 10 }, { kLimitThreshold, -12 }, { kLossGain, 6 }, { kOutput, 5 } });
        addPreset ("Skipping Disc",   { { kPackets, 0 }, { kLoss, 60 }, { kSpeed, 45 }, { kCodec, 0 } });

        // ---- BENT programs (1.1.0), appended
        addPreset ("Bent: Wounded CD",  { { kBBend, 1 }, { kBWound, 70 }, { kBSwing, 30 }, { kLoss, 30 }, { kCodec, 0 } });
        addPreset ("Bent: Bad Headers", { { kBBend, 1 }, { kBHeader, 60 }, { kBFlip, 25 }, { kBitrate, 24 }, { kLoss, 20 }, { kOutput, -2 } });
        addPreset ("Bent: Inside Out",  { { kBBend, 1 }, { kBBins, 2 }, { kBPreEcho, 80 }, { kBSled, 35 }, { kLoss, 25 },
                                          { kCodec, 0 }, { kVerb, 18 } });
        addPreset ("Bent: Pushed Sled", { { kBBend, 1 }, { kBSled, 75 }, { kBSwing, 20 }, { kBFlip, 15 }, { kAlgorithm, 1 },
                                          { kBitrate, 20 }, { kLoss, 15 } });
    }

    //==============================================================================
    void prepare (double sampleRate, int /*maxBlockSize*/) override
    {
        // All allocation happens here. Encoder effort 0: these are small ARM cores, and a
        // rougher encode is hardly a problem for this effect.
        engine.prepare (sampleRate, 0);
        engine.configure (getBool (kSlow), getBool (kCodec));
        reportLatency();
    }

    void reset() override
    {
        engine.reset();
        engine.configure (getBool (kSlow), getBool (kCodec));
        reportLatency();
    }

    void process (mpc::ProcessContext& ctx) override
    {
        const lh::EngineParams p = readParams (ctx);

        const float* inL = ctx.inputs != nullptr ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.inputs != nullptr && ctx.numInputs > 1) ? ctx.inputs[1] : inL;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

        // The host processes in place (inputs and outputs are the same memory). Working through
        // a pair of scratch buffers keeps this correct however the buffers alias each other.
        int done = 0;
        while (done < ctx.numFrames)
        {
            const int n = std::min ((int) kScratch, ctx.numFrames - done);

            if (inL != nullptr) std::memcpy (bufL, inL + done, sizeof (float) * (size_t) n);
            else                std::memset (bufL, 0, sizeof (float) * (size_t) n);
            if (inR != nullptr) std::memcpy (bufR, inR + done, sizeof (float) * (size_t) n);
            else                std::memset (bufR, 0, sizeof (float) * (size_t) n);

            engine.process (bufL, bufR, n, p);

            if (outR != nullptr)
            {
                std::memcpy (outL + done, bufL, sizeof (float) * (size_t) n);
                std::memcpy (outR + done, bufR, sizeof (float) * (size_t) n);
            }
            else
            {
                for (int i = 0; i < n; ++i) outL[done + i] = 0.5f * (bufL[i] + bufR[i]);
            }
            done += n;
        }
    }

    //==============================================================================
    /** Value text as shown on the MPC (the host does not append the unit, so it is written here). */
    bool formatValue (int index, float v, std::string& out) override
    {
        char buf[32];
        auto hz = [&buf] (float f)
        {
            if (f >= 10000.0f)     std::snprintf (buf, sizeof (buf), "%.1f kHz", (double) f / 1000.0);
            else if (f >= 1000.0f) std::snprintf (buf, sizeof (buf), "%.2f kHz", (double) f / 1000.0);
            else                   std::snprintf (buf, sizeof (buf), "%d Hz", (int) std::lround (f));
        };

        switch (index)
        {
            case kFilter: case kGlobal: case kSpeed: case kVerb: case kLoss: case kMix:
            case kDrop: case kDisorder: case kCrunch: case kCrunchWidth: case kNoise: case kNoiseColor:
            case kRegen: case kRegenFeedback: case kFreezer: case kAutoGain: case kDecay:
                std::snprintf (buf, sizeof (buf), "%d %%", (int) std::lround (v));
                break;

            case kOutput: case kInput: case kLossGain: case kGateThreshold: case kLimitThreshold:
                if (std::abs (v) < 0.05f) std::snprintf (buf, sizeof (buf), "0.0 dB");
                else                      std::snprintf (buf, sizeof (buf), "%+.1f dB", (double) v);
                break;

            case kFreq: case kCrunchFreq:
                hz (v);
                break;

            case kBitrate:
                if (v < 10.0f) std::snprintf (buf, sizeof (buf), "%.1f kbps", (double) v);
                else           std::snprintf (buf, sizeof (buf), "%d kbps", (int) std::lround (v));
                break;

            case kRegenTime:
                if (getBool (kRegenSync)) std::snprintf (buf, sizeof (buf), "%s", lh::SyncTable::regenName (lh::SyncTable::regenIndex (v)));
                else                      std::snprintf (buf, sizeof (buf), "%d ms", (int) std::lround (v));
                break;

            case kBFlip: case kBHeader: case kBWound: case kBSled: case kBPreEcho: case kBSwing:
                if (v < 0.5f) std::snprintf (buf, sizeof (buf), "Off");
                else          std::snprintf (buf, sizeof (buf), "%d %%", (int) std::lround (v));
                break;

            case kRampRate:
                if (getBool (kRampSync))
                    std::snprintf (buf, sizeof (buf), "%s", lh::SyncTable::rampName (lh::SyncTable::rampIndex (v)));
                else
                {
                    const float rate = lh::SyncTable::rampHz (v);
                    if (rate >= 1.0f) std::snprintf (buf, sizeof (buf), "%.1f Hz", (double) rate);
                    else              std::snprintf (buf, sizeof (buf), "%.1f s", 1.0 / (double) rate);
                }
                break;

            default:
                return false;   // switches and choices: the framework's own text
        }

        out = buf;
        return true;
    }

private:
    void addPreset (const char* name, std::initializer_list<std::pair<int, float>> changes)
    {
        std::vector<float> values ((size_t) kNumParams);
        for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = param (i).def;
        for (const auto& c : changes) values[(size_t) c.first] = c.second;
        addProgram (name, std::move (values));
    }

    /** Keeps the delay figure the host can read truthful. No host callback: it is only a field. */
    void reportLatency()
    {
        info_.latencySamples = engine.currentLatency();
        if (effect_ != nullptr) effect_->initialDelay = info_.latencySamples;
    }

    static float knobFromHz (float hz) noexcept
    {
        return lh::clampf (std::log (std::max (hz, 30.0f) / 30.0f) / std::log (600.0f), 0.0f, 1.0f);
    }

    lh::EngineParams readParams (const mpc::ProcessContext& ctx) const
    {
        lh::EngineParams p;

        p.filter = get (kFilter) * 0.01f;   p.global = get (kGlobal) * 0.01f;   p.verb = get (kVerb) * 0.01f;
        p.freq = knobFromHz (get (kFreq));  p.speed = get (kSpeed) * 0.01f;     p.loss = get (kLoss) * 0.01f;
        p.slope = getInt (kSlope);          p.packets = getInt (kPackets);      p.mode = getInt (kMode);
        p.freeze = getBool (kFreeze);       p.solid = getBool (kSolid);         p.gate = getBool (kGate);
        p.engage = getBool (kEngage);       p.codecOn = getBool (kCodec);
        p.mix = get (kMix) * 0.01f;         p.outputDb = get (kOutput);         p.inputDb = get (kInput);

        p.bitrateKbps = get (kBitrate);
        p.algorithm = getInt (kAlgorithm);
        p.bandwidth = getInt (kBandwidth);
        p.conceal = getBool (kConceal);
        p.drop = get (kDrop) * 0.01f;
        p.pattern = getInt (kPattern);
        p.disorder = get (kDisorder) * 0.01f;
        p.crunch = get (kCrunch) * 0.01f;
        p.crunchFreq = get (kCrunchFreq);
        p.crunchWidth = get (kCrunchWidth) * 0.01f;
        p.noise = get (kNoise) * 0.01f;
        p.noiseColor = get (kNoiseColor) * 0.01f;
        p.regen = get (kRegen) * 0.01f;
        p.regenTimeMs = get (kRegenTime);
        p.regenFeedback = get (kRegenFeedback) * 0.01f;
        p.regenSync = getBool (kRegenSync);

        p.rampFilter = getBool (kRampFilter);  p.rampFreq = getBool (kRampFreq);  p.rampSpeed = getBool (kRampSpeed);
        p.rampLoss = getBool (kRampLoss);      p.rampVerb = getBool (kRampVerb);
        p.bounce = getBool (kBounce);          p.sweepTop = getInt (kSweep) == 1; p.rampSync = getBool (kRampSync);
        p.miso = getBool (kMiso);              p.spread = getBool (kSpread);      p.trails = getBool (kTrails);
        p.verbPost = getInt (kVerbPost) == 1;  p.slow = getBool (kSlow);          p.invert = getBool (kInvert);
        p.allWet = getBool (kAllWet);

        p.gateThresholdDb = get (kGateThreshold);
        p.limitDb = get (kLimitThreshold);
        p.rampRate = get (kRampRate);
        p.freezer = get (kFreezer) * 0.01f;
        p.autoGain = get (kAutoGain) * 0.01f;
        p.weighting = getInt (kWeighting);
        p.stereoMode = getInt (kStereo);
        p.decay = get (kDecay) * 0.01f;
        p.lossGainDb = get (kLossGain);

        p.bend.on = getBool (kBBend);
        p.bend.flip = get (kBFlip) * 0.01f;
        p.bend.header = get (kBHeader) * 0.01f;
        p.bend.wound = get (kBWound) * 0.01f;
        p.bend.sled = get (kBSled) * 0.01f;
        p.bend.preEcho = get (kBPreEcho) * 0.01f;
        p.bend.swing = get (kBSwing) * 0.01f;
        p.bend.bins = getInt (kBBins);

        if (ctx.transport.valid)
        {
            if (ctx.transport.tempoValid) p.bpm = ctx.transport.bpm;
            if (ctx.transport.ppqValid)   p.ppq = ctx.transport.ppqPos;
            p.playing = ctx.transport.playing;
        }
        return p;
    }

    static constexpr int kScratch = 512;

    lh::Engine engine;
    float bufL[kScratch] = {};
    float bufR[kScratch] = {};
};

GC_PLUGIN_ENTRY(TheLostHertz)
